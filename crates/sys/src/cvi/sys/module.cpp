#include <cvi/sys/module.hpp>

#include <optional>

#include <linux/cvi_common.h>

namespace cvi {

namespace {

// The enum above is only useful if its values are the SDK's: every conversion
// to `MMF_CHN_S::enModId` and every decoded status word depends on it.
#define CVIMPP_SAME_MODULE(ours, theirs) \
    static_assert(static_cast<int>(Module::ours) == static_cast<int>(theirs), #ours)

CVIMPP_SAME_MODULE(base, CVI_ID_BASE);
CVIMPP_SAME_MODULE(vb, CVI_ID_VB);
CVIMPP_SAME_MODULE(sys, CVI_ID_SYS);
CVIMPP_SAME_MODULE(vdec, CVI_ID_VDEC);
CVIMPP_SAME_MODULE(vpss, CVI_ID_VPSS);
CVIMPP_SAME_MODULE(venc, CVI_ID_VENC);
CVIMPP_SAME_MODULE(vb, CVI_ID_VB);
CVIMPP_SAME_MODULE(vo, CVI_ID_VO);
CVIMPP_SAME_MODULE(vi, CVI_ID_VI);
CVIMPP_SAME_MODULE(isp, CVI_ID_ISP);
CVIMPP_SAME_MODULE(ive, CVI_ID_IVE);
CVIMPP_SAME_MODULE(user, CVI_ID_USER);
CVIMPP_SAME_MODULE(log, CVI_ID_LOG);
CVIMPP_SAME_MODULE(gdc, CVI_ID_GDC);
CVIMPP_SAME_MODULE(butt, CVI_ID_BUTT);

#undef CVIMPP_SAME_MODULE

} // namespace

std::string_view to_string(Module module) noexcept {
    switch (module) {
    case Module::base: return "CVI_ID_BASE";
    case Module::vb: return "CVI_ID_VB";
    case Module::sys: return "CVI_ID_SYS";
    case Module::rgn: return "CVI_ID_RGN";
    case Module::chnl: return "CVI_ID_CHNL";
    case Module::vdec: return "CVI_ID_VDEC";
    case Module::vpss: return "CVI_ID_VPSS";
    case Module::venc: return "CVI_ID_VENC";
    case Module::h264e: return "CVI_ID_H264E";
    case Module::jpege: return "CVI_ID_JPEGE";
    case Module::mpeg4e: return "CVI_ID_MPEG4E";
    case Module::h265e: return "CVI_ID_H265E";
    case Module::jpegd: return "CVI_ID_JPEGD";
    case Module::vo: return "CVI_ID_VO";
    case Module::vi: return "CVI_ID_VI";
    case Module::dis: return "CVI_ID_DIS";
    case Module::rc_: return "CVI_ID_RC";
    case Module::aio: return "CVI_ID_AIO";
    case Module::ai: return "CVI_ID_AI";
    case Module::ao: return "CVI_ID_AO";
    case Module::aenc: return "CVI_ID_AENC";
    case Module::adec: return "CVI_ID_ADEC";
    case Module::aud: return "CVI_ID_AUD";
    case Module::vpu: return "CVI_ID_VPU";
    case Module::isp: return "CVI_ID_ISP";
    case Module::ive: return "CVI_ID_IVE";
    case Module::user: return "CVI_ID_USER";
    case Module::proc: return "CVI_ID_PROC";
    case Module::log: return "CVI_ID_LOG";
    case Module::h264d: return "CVI_ID_H264D";
    case Module::gdc: return "CVI_ID_GDC";
    case Module::photo: return "CVI_ID_PHOTO";
    case Module::fb: return "CVI_ID_FB";
    case Module::butt: return "CVI_ID_BUTT";
    }
    return "CVI_ID_?";
}

std::optional<Module> module_from_sdk(std::uint8_t id) noexcept {
    if (id > static_cast<std::uint8_t>(Module::butt)) {
        return std::nullopt;
    }
    return static_cast<Module>(id);
}

} // namespace cvi
