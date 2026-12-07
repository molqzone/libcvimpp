// Does `CVI_VENC_CreateChn` return at all, and what does it need?
//
// A diagnostic, not an example: it prints one checkpoint per step (flushed, so a
// hang still shows how far it got) and creates at most one channel, which it
// destroys on the way out.
//
// usage: venc_try [vb] [chn]
//   vb   also build a VB floorplan first
//   chn  channel id to try (default 0)

#include <cvi/sys/status.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/vb.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <cvi_sys.h>
#include <cvi_venc.h>

namespace {

constexpr std::uint32_t kWidth = 640;
constexpr std::uint32_t kHeight = 480;

void step(const char* what) {
    std::fprintf(stderr, "[step] %s\n", what);
    std::fflush(stderr);
}

} // namespace

int main(int argc, char** argv) {
    bool with_vb = false;
    std::int32_t channel = 0;
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "vb") == 0) {
            with_vb = true;
        } else {
            channel = static_cast<std::int32_t>(std::atoi(argv[index]));
        }
    }

    step("CVI_SYS_Init");
    const auto sys = cvi::Sys::acquire();
    if (!sys) {
        std::fprintf(stderr, "  %s\n", sys.error().c_str());
        return EXIT_FAILURE;
    }

    if (with_vb) {
        step("CVI_VB_SetConfig + CVI_VB_Init");
        const cvi::VbPool floorplan[] = {
            {.block_size = kWidth * kHeight * 3U / 2U, .block_count = 6},
            {.block_size = kWidth * kHeight * 3U / 2U, .block_count = 4},
        };
        const auto pools = cvi::VbPools::create(*sys, floorplan);
        if (!pools) {
            std::fprintf(stderr, "  %s\n", pools.error().c_str());
            return EXIT_FAILURE;
        }
    }

    VENC_CHN_ATTR_S attr{};
    attr.stVencAttr.enType = PT_H264;
    attr.stVencAttr.u32MaxPicWidth = kWidth;
    attr.stVencAttr.u32MaxPicHeight = kHeight;
    attr.stVencAttr.u32BufSize = kWidth * kHeight * 3U / 2U;
    attr.stVencAttr.bByFrame = CVI_TRUE;
    attr.stVencAttr.u32PicWidth = kWidth;
    attr.stVencAttr.u32PicHeight = kHeight;

    std::fprintf(stderr, "[step] CVI_VENC_CreateChn(%d)\n", channel);
    std::fflush(stderr);
    const CVI_S32 created = CVI_VENC_CreateChn(static_cast<VENC_CHN>(channel), &attr);
    std::fprintf(stderr, "  -> %s\n", cvi::describe_status(created).c_str());
    if (created != CVI_SUCCESS) {
        return EXIT_FAILURE;
    }

    step("CVI_VENC_DestroyChn");
    std::fprintf(stderr, "  -> %s\n", cvi::describe_status(CVI_VENC_DestroyChn(channel)).c_str());
    return EXIT_SUCCESS;
}
