// Read-only probes against a live MPI.
//
// Safe to run while another process owns the pipeline: every call here either
// queries state or asks for data from an id that cannot exist, so nothing is
// created, configured or torn down. In particular it never calls `CVI_SYS_Init`
// (which would be counted separately and could deinit SYS under the running
// application) and never touches the VB floorplan.
//
// It exists to check the decoder against error words the vendor code actually
// produces, which no amount of host-side reasoning can substitute for.

#include <cvi/sys/module.hpp>
#include <cvi/sys/status.hpp>

#include <array>
#include <cstdint>
#include <cstdio>

#include <cvi_sys.h>
#include <cvi_vb.h>
#include <cvi_venc.h>
#include <cvi_vpss.h>

namespace {

constexpr VPSS_GRP k_no_group = 255;
constexpr VENC_CHN k_no_channel = 255;

void report(const char* call, std::int32_t status) {
    const cvi::StatusCode code = cvi::decode_status(status);
    std::printf("%-34s -> %-10d %s\n", call, status, cvi::describe_status(status).c_str());
    std::printf("%-34s    module=%u level=%u errno=%u\n", "", code.module, code.level, code.errno_);
}

} // namespace

int main() {
    std::printf("CVI_SYS_IsInited()                 = %d\n", CVI_SYS_IsInited());
    std::printf("CVI_VB_IsInited()                  = %d\n", CVI_VB_IsInited());
    std::printf("CVI_VPSS_GetAvailableGrp()         = %d\n", CVI_VPSS_GetAvailableGrp());

    VIDEO_FRAME_INFO_S frame{};
    report("CVI_VPSS_GetChnFrame(255, 0)", CVI_VPSS_GetChnFrame(k_no_group, 0, &frame, 0));

    VENC_CHN_ATTR_S attr{};
    report("CVI_VENC_GetChnAttr(255)", CVI_VENC_GetChnAttr(k_no_channel, &attr));

    std::array<VENC_PACK_S, 8> packs{};
    VENC_STREAM_S stream{};
    stream.pstPack = packs.data();
    report("CVI_VENC_GetStream(255)", CVI_VENC_GetStream(k_no_channel, &stream, 0));

    // For contrast: a word built here, not by the vendor code.
    const auto synthetic =
        static_cast<std::int32_t>(0xC0000000U | (static_cast<std::uint32_t>(cvi::Module::vpss) << 16U) | (4U << 13U) |
                                  static_cast<std::uint32_t>(cvi::Errno::buf_empty));
    report("synthetic VPSS BUF_EMPTY", synthetic);
    std::printf("%-34s    is_errno(vpss, buf_empty) = %d\n", "",
                static_cast<int>(cvi::is_errno(synthetic, static_cast<std::uint8_t>(cvi::Module::vpss),
                                               cvi::Errno::buf_empty)));
    return 0;
}
