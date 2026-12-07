#include <cvi/vi/vi.hpp>

#include <cvi/sys/status.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <utility>

#include <cvi_ae.h>
#include <cvi_awb.h>
#include <cvi_isp.h>
#include <cvi_sys.h>
#include <cvi_vi.h>

#include "sample_comm.h"

namespace cvi::vi {

namespace {

struct SensorSetup {
    SAMPLE_VI_CONFIG_S config{};
    SIZE_S size{};
    VI_PIPE pipe{0};
    VI_CHN chn{0};
    PIXEL_FORMAT_E format{PIXEL_FORMAT_NV21};
};

[[nodiscard]] PixelFormat format_of(PIXEL_FORMAT_E format) noexcept {
    return format_from_sdk(static_cast<std::uint32_t>(format)).value_or(PixelFormat::nv21);
}

/// Read the ini and tell the driver how many devices there are. No hardware is
/// switched on, so this is safe to call for sizing before `open`.
[[nodiscard]] std::expected<SensorSetup, std::string> parse(const Config& config) {
    if (config.sensor_ini_path != nullptr && config.sensor_ini_path[0] != '\0') {
        if (auto ok = check_status("SAMPLE_COMM_VI_SetIniPath", SAMPLE_COMM_VI_SetIniPath(config.sensor_ini_path));
            !ok) {
            return std::unexpected(std::move(ok).error());
        }
    }

    SAMPLE_INI_CFG_S ini{};
    // The parser fills its built-in default even without a file, which is the
    // same fallback the vendor samples rely on.
    SAMPLE_COMM_VI_ParseIni(&ini);
    if (ini.devNum == 0 || ini.devNum > VI_MAX_DEV_NUM) {
        return std::unexpected(std::string{"SAMPLE_COMM_VI_ParseIni: no video input device"});
    }

    if (auto ok = check_status("CVI_VI_SetDevNum", CVI_VI_SetDevNum(ini.devNum)); !ok) {
        return std::unexpected(std::move(ok).error());
    }

    SensorSetup setup{};
    if (auto ok = check_status("SAMPLE_COMM_VI_IniToViCfg", SAMPLE_COMM_VI_IniToViCfg(&ini, &setup.config)); !ok) {
        return std::unexpected(std::move(ok).error());
    }

#if defined(SENSOR_SMS_SC035HGS)
    // The ini names SMS_SC035HGS_MIPI_480P_180FPS_10BIT, and that name is
    // resolved by `snsr_type_name[]` inside the middleware. The index it returns
    // is compared against the enumerator this library was compiled with: a
    // middleware older than the mode resolves the name to an index it does not
    // know, `SAMPLE_COMM_SNS_GetSnsObj` returns NULL, and the bring-up fails with
    // -1 and no further message. Naming the enumerator turns that silent mismatch
    // into a build error.
    static_assert(SMS_SC035HGS_MIPI_480P_180FPS_10BIT < SAMPLE_SNS_TYPE_BUTT,
                  "the linked CVI middleware does not provide the 180 fps SC035HGS mode");
#endif

    PIC_SIZE_E picture{};
    if (auto ok = check_status("SAMPLE_COMM_VI_GetSizeBySensor",
                               SAMPLE_COMM_VI_GetSizeBySensor(ini.enSnsType[0], &picture));
        !ok) {
        return std::unexpected(std::move(ok).error());
    }
    if (auto ok = check_status("SAMPLE_COMM_SYS_GetPicSize", SAMPLE_COMM_SYS_GetPicSize(picture, &setup.size));
        !ok) {
        return std::unexpected(std::move(ok).error());
    }
    if (setup.size.u32Width == 0 || setup.size.u32Height == 0) {
        return std::unexpected(std::string{"SAMPLE_COMM_SYS_GetPicSize: empty picture size"});
    }

    // The sample table asks the VI for a mono channel on this board even though
    // the SC035HGS is a colour sensor. A mono VI channel means the ISP never runs
    // the colour pipeline, every chroma sample is 128, and a colour beacon can
    // never be detected -- the preview looks grey. This pipeline owns the choice,
    // so it asks for NV21 from the VI as well as from the VPSS channel.
    auto& channel_info = setup.config.astViInfo[0].stChnInfo;
    channel_info.enPixFormat = PIXEL_FORMAT_NV21;
    setup.pipe = setup.config.astViInfo[0].stPipeInfo.aPipe[0];
    setup.chn = channel_info.ViChn;
    setup.format = channel_info.enPixFormat;
    return setup;
}

[[nodiscard]] std::expected<void, std::string> apply_exposure(VI_PIPE pipe, const Exposure& exposure) {
    ISP_EXPOSURE_ATTR_S ae{};
    if (auto ok = check_status("CVI_ISP_GetExposureAttr", CVI_ISP_GetExposureAttr(pipe, &ae)); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    ae.bByPass = CVI_FALSE;

    if (exposure.exposure_us == 0) {
        ae.enOpType = OP_TYPE_AUTO;
        ae.u8AERunInterval = 1;
        if (auto ok = check_status("CVI_ISP_SetExposureAttr", CVI_ISP_SetExposureAttr(pipe, &ae)); !ok) {
            return std::unexpected(std::move(ok).error());
        }
    } else {
        ae.enOpType = OP_TYPE_MANUAL;
        ae.stManual.enExpTimeOpType = OP_TYPE_MANUAL;
        ae.stManual.u32ExpTime = exposure.exposure_us;
        ae.stManual.enGainType = AE_TYPE_GAIN;
        ae.stManual.enAGainOpType = OP_TYPE_MANUAL;
        ae.stManual.u32AGain = exposure.again;
        ae.stManual.enDGainOpType = OP_TYPE_MANUAL;
        ae.stManual.u32DGain = exposure.dgain;
        ae.stManual.enISPDGainOpType = OP_TYPE_MANUAL;
        ae.stManual.u32ISPDGain = exposure.isp_dgain;
        // With 3A locked, the per-frame statistics work is the dominant user-space
        // cost at 180 fps; 1/12 of the frame rate is ample.
        ae.u8AERunInterval = 12;
        if (auto ok = check_status("CVI_ISP_SetExposureAttr", CVI_ISP_SetExposureAttr(pipe, &ae)); !ok) {
            return std::unexpected(std::move(ok).error());
        }
    }

    ISP_WB_ATTR_S wb{};
    if (auto ok = check_status("CVI_ISP_GetWBAttr", CVI_ISP_GetWBAttr(pipe, &wb)); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    wb.bByPass = CVI_FALSE;
    const bool lock_wb = exposure.wb_rgain != 0 && exposure.wb_bgain != 0 &&
                         (exposure.wb_rgain != 1024 || exposure.wb_bgain != 1024 || exposure.wb_ggain != 1024);
    wb.enOpType = lock_wb ? OP_TYPE_MANUAL : OP_TYPE_AUTO;
    if (lock_wb) {
        wb.stManual.u16Rgain = exposure.wb_rgain;
        wb.stManual.u16Grgain = exposure.wb_ggain;
        wb.stManual.u16Gbgain = exposure.wb_ggain;
        wb.stManual.u16Bgain = exposure.wb_bgain;
    }
    wb.u8AWBRunInterval = 12;
    if (auto ok = check_status("CVI_ISP_SetWBAttr", CVI_ISP_SetWBAttr(pipe, &wb)); !ok) {
        return std::unexpected(std::move(ok).error());
    }

    // The SC035HGS is fixed-focus: drop AF statistics entirely, and slow AE/AWB
    // statistics down to what a locked exposure needs.
    ISP_CTRL_PARAM_S ctrl{};
    if (CVI_ISP_GetCtrlParam(pipe, &ctrl) == CVI_SUCCESS) {
        ctrl.u32AEStatIntvl = 12;
        ctrl.u32AWBStatIntvl = 24;
        ctrl.u32AFStatIntvl = 0;
        if (auto ok = check_status("CVI_ISP_SetCtrlParam", CVI_ISP_SetCtrlParam(pipe, &ctrl)); !ok) {
            return std::unexpected(std::move(ok).error());
        }
    }
    return {};
}

} // namespace

struct Vi::State {
    State(const Sys& sys_in, const VbPools& pools_in, const SAMPLE_VI_CONFIG_S& config_in, SIZE_S size_in,
          VI_PIPE pipe_in, VI_CHN chn_in, PIXEL_FORMAT_E format_in, std::int32_t fps_in)
        : sys{sys_in},
          pools{pools_in},
          config{config_in},
          size{size_in},
          pipe{pipe_in},
          chn{chn_in},
          format{format_in},
          fps{fps_in} {}

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    ~State() {
        // `SAMPLE_PLAT_VI_INIT` tears itself down half way when it fails, and a
        // `State` only exists after it succeeded, so both calls are unconditional.
        SAMPLE_COMM_VI_DestroyIsp(&config);
        SAMPLE_COMM_VI_DestroyVi(&config);
    }

    Sys sys;      // SYS outlives the stack
    VbPools pools; // and so does the floorplan the frames come from
    SAMPLE_VI_CONFIG_S config;
    SIZE_S size;
    VI_PIPE pipe;
    VI_CHN chn;
    PIXEL_FORMAT_E format;
    std::int32_t fps;
};

std::expected<SensorMode, std::string> probe(const Config& config) {
    auto setup = parse(config);
    if (!setup) {
        return std::unexpected(std::move(setup).error());
    }
    return SensorMode{
        .width = setup->size.u32Width,
        .height = setup->size.u32Height,
        .format = format_of(setup->format),
    };
}

std::expected<Vi, std::string> Vi::open(const Sys& sys, const VbPools& pools, const Config& config) {
    auto setup = parse(config);
    if (!setup) {
        return std::unexpected(std::move(setup).error());
    }

    ISP_BIN_BYPASS_U bypass{};
    bypass.bitBypassFrameRate = CVI_TRUE;
    // Without the frame-rate bypass the VI channel delivers nothing at all on
    // this board (measured: zero frames, zero timeouts), so it is not optional.
    if (auto ok = check_status("CVI_ISP_BIN_SetBypassParams", CVI_ISP_BIN_SetBypassParams(CVI_BIN_ID_ISP0, &bypass));
        !ok) {
        return std::unexpected(std::move(ok).error());
    }

    if (auto ok = check_status("SAMPLE_PLAT_VI_INIT", SAMPLE_PLAT_VI_INIT(&setup->config)); !ok) {
        return std::unexpected(std::move(ok).error());
    }

    SIZE_S size = setup->size;
    std::int32_t fps = 30;
    if (ISP_PUB_ATTR_S published{}; CVI_ISP_GetPubAttr(setup->pipe, &published) == CVI_SUCCESS) {
        // The picture-size table only knows the full sensor, so a cropped mode
        // (640x312, 640x256) is reported as the full size there. Everything
        // downstream -- the VPSS crop in particular -- would then cut a region the
        // sensor never produced and leave the bottom of every frame unwritten.
        if (published.stWndRect.u32Width > 0 && published.stWndRect.u32Height > 0) {
            size.u32Width = published.stWndRect.u32Width;
            size.u32Height = published.stWndRect.u32Height;
        } else if (published.stSnsSize.u32Width > 0 && published.stSnsSize.u32Height > 0) {
            size.u32Width = published.stSnsSize.u32Width;
            size.u32Height = published.stSnsSize.u32Height;
        }
        if (published.f32FrameRate >= 1.0F && published.f32FrameRate <= 1000.0F) {
            fps = static_cast<std::int32_t>(published.f32FrameRate + 0.5F);
        }
    }

    return Vi{std::make_shared<const State>(sys, pools, setup->config, size, setup->pipe, setup->chn, setup->format,
                                            fps)};
}

Vi::Vi(std::shared_ptr<const State> state) noexcept : state_{std::move(state)} {}

Endpoint Vi::endpoint() const noexcept {
    return Endpoint{
        .module = Module::vi,
        .device = state_ != nullptr ? state_->pipe : -1,
        .channel = state_ != nullptr ? state_->chn : -1,
        .keep = state_,
    };
}

std::uint32_t Vi::width() const noexcept { return state_ != nullptr ? state_->size.u32Width : 0; }

std::uint32_t Vi::height() const noexcept { return state_ != nullptr ? state_->size.u32Height : 0; }

PixelFormat Vi::format() const noexcept {
    return state_ != nullptr ? format_of(state_->format) : PixelFormat::nv21;
}

std::int32_t Vi::fps() const noexcept { return state_ != nullptr ? state_->fps : 0; }

std::expected<Exposure, std::string> Vi::exposure() const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"CVI_ISP_GetExposureAttr: no pipeline"});
    }

    Exposure out{};
    ISP_EXPOSURE_ATTR_S ae{};
    if (auto ok = check_status("CVI_ISP_GetExposureAttr", CVI_ISP_GetExposureAttr(state_->pipe, &ae)); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    if (ae.enOpType == OP_TYPE_MANUAL) {
        out.exposure_us = ae.stManual.u32ExpTime;
        out.again = ae.stManual.u32AGain;
        out.dgain = ae.stManual.u32DGain;
        out.isp_dgain = ae.stManual.u32ISPDGain;
    } else {
        // Automatic: the vendor loop picks the exposure, so there is no number to
        // report. 0 is the same value `set_exposure` reads as "give AE back".
        out.exposure_us = 0;
    }

    ISP_WB_ATTR_S wb{};
    if (auto ok = check_status("CVI_ISP_GetWBAttr", CVI_ISP_GetWBAttr(state_->pipe, &wb)); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    if (wb.enOpType == OP_TYPE_MANUAL) {
        out.wb_rgain = wb.stManual.u16Rgain;
        out.wb_ggain = wb.stManual.u16Grgain;
        out.wb_bgain = wb.stManual.u16Bgain;
    }
    return out;
}

std::expected<void, std::string> Vi::set_exposure(const Exposure& exposure) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"CVI_ISP_SetExposureAttr: no pipeline"});
    }
    return apply_exposure(state_->pipe, exposure);
}

} // namespace cvi::vi
