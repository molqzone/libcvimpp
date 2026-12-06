#include <cvi/camera/capture.hpp>

#include <cvi/sys/bind.hpp>
#include <cvi/sys/pipeline.hpp>
#include <cvi/sys/status.hpp>
#include <cvi/sys/vb.hpp>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <cvi_ae.h>
#include <cvi_awb.h>
#include <cvi_isp.h>
#include <cvi_sys.h>
#include <cvi_vi.h>

#include "sample_comm.h"

namespace cvi::camera {

namespace {

/// Parsed sensor configuration: what the ini says and what the driver accepted,
/// before anything is switched on.
struct SensorSetup {
    SAMPLE_VI_CONFIG_S config{};
    SIZE_S size{};
    VI_PIPE pipe{0};
    VI_CHN chn{0};
    PIXEL_FORMAT_E format{PIXEL_FORMAT_NV21};
    SAMPLE_SNS_TYPE_E sensor{};
    PIC_SIZE_E picture{};
};

/// The live VI/ISP stack. Teardown is the reverse of `SAMPLE_PLAT_VI_INIT`, and
/// it runs before the VPSS group is destroyed only because `Capture::State`
/// declares its members in that order.
struct ViStack {
    ViStack() = default;

    ViStack(const ViStack&) = delete;
    ViStack& operator=(const ViStack&) = delete;

    ViStack(ViStack&& other) noexcept { *this = std::move(other); }

    ViStack& operator=(ViStack&& other) noexcept {
        if (this != &other) {
            reset();
            config = other.config;
            pipe = other.pipe;
            chn = other.chn;
            format = other.format;
            size = other.size;
            fps = other.fps;
            started = other.started;
            other.started = false;
        }
        return *this;
    }

    ~ViStack() { reset(); }

    void reset() noexcept {
        if (!started) {
            return;
        }
        // `SAMPLE_PLAT_VI_INIT` tears itself down half way when it fails, and
        // sets `started` only on success, so both calls are safe here.
        SAMPLE_COMM_VI_DestroyIsp(&config);
        SAMPLE_COMM_VI_DestroyVi(&config);
        started = false;
    }

    SAMPLE_VI_CONFIG_S config{};
    SIZE_S size{};
    VI_PIPE pipe{0};
    VI_CHN chn{0};
    PIXEL_FORMAT_E format{PIXEL_FORMAT_NV21};
    std::int32_t fps{30};
    bool started{false};
};

[[nodiscard]] std::expected<SensorSetup, std::string> parse_sensor(const Config& config) {
    if (config.sensor_ini_path != nullptr && config.sensor_ini_path[0] != '\0') {
        if (auto ok = check_status("SAMPLE_COMM_VI_SetIniPath",
                                   SAMPLE_COMM_VI_SetIniPath(config.sensor_ini_path));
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
    setup.sensor = ini.enSnsType[0];
    if (auto ok = check_status("SAMPLE_COMM_VI_IniToViCfg", SAMPLE_COMM_VI_IniToViCfg(&ini, &setup.config));
        !ok) {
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

    if (auto ok = check_status("SAMPLE_COMM_VI_GetSizeBySensor",
                               SAMPLE_COMM_VI_GetSizeBySensor(setup.sensor, &setup.picture));
        !ok) {
        return std::unexpected(std::move(ok).error());
    }
    if (auto ok = check_status("SAMPLE_COMM_SYS_GetPicSize",
                               SAMPLE_COMM_SYS_GetPicSize(setup.picture, &setup.size));
        !ok) {
        return std::unexpected(std::move(ok).error());
    }
    if (setup.size.u32Width == 0 || setup.size.u32Height == 0) {
        return std::unexpected(std::string{"SAMPLE_COMM_SYS_GetPicSize: empty picture size"});
    }

    // The sample table asks the VI for a mono channel on this board even though
    // the SC035HGS is a colour sensor: a mono VI channel means the ISP never runs
    // the colour pipeline, every chroma sample is 128, and a colour beacon can
    // never be detected. This pipeline owns the choice, so it asks for NV21.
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
        // With 3A locked, the per-frame statistics work is the dominant
        // user-space cost at 180 fps; 1/12 of the frame rate is ample.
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
    // Unity gains are "no correction", not a white balance: under an LED they
    // leave a green cast strong enough that a neutral lamp reads as a green
    // beacon. Lock AWB only when the gains actually correct something.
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

/// Switch the parsed configuration on (`SAMPLE_PLAT_VI_INIT`), then adopt the
/// geometry the driver actually reports: the picture-size table only knows the
/// full sensor, so a cropped mode (640x312, 640x256) comes back as 640x480 there
/// and every downstream crop would cut a region the sensor never produced.
[[nodiscard]] std::expected<ViStack, std::string> activate(SensorSetup setup) {
    ISP_BIN_BYPASS_U bypass{};
    bypass.bitBypassFrameRate = CVI_TRUE;
    // Without the frame-rate bypass the VI channel delivers nothing at all on
    // this board (measured: zero frames, zero timeouts, before the previous
    // wrapper made this unconditionally on).
    if (auto ok = check_status("CVI_ISP_BIN_SetBypassParams",
                               CVI_ISP_BIN_SetBypassParams(CVI_BIN_ID_ISP0, &bypass));
        !ok) {
        return std::unexpected(std::move(ok).error());
    }

    if (auto ok = check_status("SAMPLE_PLAT_VI_INIT", SAMPLE_PLAT_VI_INIT(&setup.config)); !ok) {
        // `SAMPLE_PLAT_VI_INIT` undoes its own partial work when it fails; the
        // stack is not marked started, so nothing here tries to undo it again.
        return std::unexpected(std::move(ok).error());
    }

    ViStack stack{};
    stack.config = setup.config;
    stack.size = setup.size;
    stack.pipe = setup.pipe;
    stack.chn = setup.chn;
    stack.format = setup.format;
    stack.started = true;

    if (ISP_PUB_ATTR_S published{}; CVI_ISP_GetPubAttr(stack.pipe, &published) == CVI_SUCCESS) {
        SIZE_S size = stack.size;
        if (published.stWndRect.u32Width > 0 && published.stWndRect.u32Height > 0) {
            size.u32Width = published.stWndRect.u32Width;
            size.u32Height = published.stWndRect.u32Height;
        } else if (published.stSnsSize.u32Width > 0 && published.stSnsSize.u32Height > 0) {
            size.u32Width = published.stSnsSize.u32Width;
            size.u32Height = published.stSnsSize.u32Height;
        }
        stack.size = size;
        if (published.f32FrameRate >= 1.0F && published.f32FrameRate <= 1000.0F) {
            stack.fps = static_cast<std::int32_t>(published.f32FrameRate + 0.5F);
        }
    }
    return stack;
}

} // namespace

struct Capture::State {
    State(Sys sys_in, VbPools vb_in, ViStack vi_in, vpss::Group group_in, Link link_in)
        : sys{std::move(sys_in)},
          vb{std::move(vb_in)},
          vi{std::move(vi_in)},
          group{std::move(group_in)},
          link{std::move(link_in)} {}

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    ~State() { detail::mark_pipeline_up(false); }

    // Declaration order is teardown order, reversed: the link unbinds, the group
    // goes, then VI/ISP, then VB, then SYS. Getting this wrong would unbind a
    // channel that no longer exists.
    Sys sys;
    VbPools vb;
    ViStack vi;
    vpss::Group group;
    Link link;
};

Capture::Capture(std::shared_ptr<const State> state) noexcept : state_{std::move(state)} {}

std::expected<Capture, std::string> Capture::open(const Config& config) {
    if (config.output.width == 0 || config.output.height == 0) {
        return std::unexpected(std::string{"Capture::open: zero output size"});
    }

    auto sys = Sys::acquire();
    if (!sys) {
        return std::unexpected(std::move(sys).error());
    }

    auto setup = parse_sensor(config);
    if (!setup) {
        return std::unexpected(std::move(setup).error());
    }

    VB_CAL_CONFIG_S calculated{};
    COMMON_GetPicBufferConfig(setup->size.u32Width, setup->size.u32Height, setup->format, DATA_BITWIDTH_8,
                              COMPRESS_MODE_NONE, DEFAULT_ALIGN, &calculated);
    if (calculated.u32VBSize == 0) {
        return std::unexpected(std::string{"COMMON_GetPicBufferConfig: the sensor frame has no size"});
    }

    const std::uint32_t sensor_pool = std::max(config.vi_pool_size, calculated.u32VBSize);
    // Two pools, not more: this board's ION heap is small and the vendor sample's
    // layout -- one sensor-sized pool plus one for the encoder -- is what fits.
    const std::uint32_t encode_pool = config.output.width * config.output.height * 3U / 2U;
    const VbPool floorplan[] = {
        {.block_size = sensor_pool, .block_count = config.vi_pool_count, .caching = Caching::cached},
        {.block_size = encode_pool, .block_count = 4, .caching = Caching::cached},
    };
    auto vb = VbPools::create(*sys, floorplan);
    if (!vb) {
        return std::unexpected(std::move(vb).error());
    }

    auto vi = activate(std::move(*setup));
    if (!vi) {
        return std::unexpected(std::move(vi).error());
    }

    const vpss::GroupConfig group_config{
        .max_width = vi->size.u32Width,
        .max_height = vi->size.u32Height,
        .input_format = format_from_sdk(static_cast<std::uint32_t>(vi->format)).value_or(PixelFormat::nv21),
        .channels = {config.output},
    };
    auto group = vpss::Group::create(*sys, group_config);
    if (!group) {
        return std::unexpected(std::move(group).error());
    }

    auto link = Link::create(*sys,
                             Endpoint{.module = Module::vi, .device = vi->pipe, .channel = vi->chn},
                             group->endpoint(0));
    if (!link) {
        return std::unexpected(std::move(link).error());
    }

    if (auto ok = apply_exposure(vi->pipe, config.exposure); !ok) {
        return std::unexpected(std::move(ok).error());
    }

    detail::mark_pipeline_up(true);
    return Capture{std::make_shared<const State>(*sys, std::move(*vb), std::move(*vi), std::move(*group),
                                                 std::move(*link))};
}

std::expected<std::optional<Frame>, std::string> Capture::receive(Timeout timeout) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"Capture::receive: no pipeline"});
    }
    const auto channel = state_->group.channel(0);
    if (!channel) {
        return std::unexpected(std::string{"Capture::receive: no channel"});
    }
    return channel->receive(timeout);
}

std::expected<void, std::string> Capture::set_exposure(const Exposure& exposure) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"Capture::set_exposure: no pipeline"});
    }
    return apply_exposure(state_->vi.pipe, exposure);
}

std::expected<Encoder, std::string> Capture::encode(const venc::VideoConfig& config) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"Capture::encode: no pipeline"});
    }
    if (config.size.width != width() || config.size.height != height()) {
        return std::unexpected(std::format(
            "Capture::encode: {}x{} asked for a {}x{} pipeline", config.size.width, config.size.height, width(),
            height()));
    }

    auto channel = venc::VideoChannel::create(state_->sys, config);
    if (!channel) {
        return std::unexpected(std::move(channel).error());
    }
    auto encoding = channel->start();
    if (!encoding) {
        return std::unexpected(std::move(encoding).error());
    }
    return Encoder{.channel = std::move(*channel), .encoding = std::move(*encoding)};
}

PixelFormat Capture::format() const noexcept {
    if (state_ == nullptr) {
        return PixelFormat::nv21;
    }
    return format_from_sdk(static_cast<std::uint32_t>(state_->vi.format)).value_or(PixelFormat::nv21);
}

std::uint32_t Capture::width() const noexcept { return state_ != nullptr ? state_->vi.size.u32Width : 0; }

std::uint32_t Capture::height() const noexcept { return state_ != nullptr ? state_->vi.size.u32Height : 0; }

std::int32_t Capture::sensor_fps() const noexcept { return state_ != nullptr ? state_->vi.fps : 0; }

} // namespace cvi::camera
