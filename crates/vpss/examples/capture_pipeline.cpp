// A VPSS group configured the way the board application needs it: one NV21
// channel at the detector's working size, centre-cropped from the sensor's
// envelope.
//
// The group has no input until something is bound to it (`CVI_SYS_Bind` from a
// VI channel, or `CVI_VPSS_SendFrame`), so on a board with no camera this prints
// a timeout per frame instead of frames. The shape is the point: the pipeline is
// built in one call and `receive` is the only per-frame step.
//
// usage: capture_pipeline [frames]

#include <cvi/frame/format.hpp>
#include <cvi/sys/timeout.hpp>
#include <cvi/sys/vb.hpp>
#include <cvi/vpss/group.hpp>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>

namespace {

constexpr std::uint32_t kSensorWidth = 1280;
constexpr std::uint32_t kSensorHeight = 720;
constexpr std::uint32_t kWorkingWidth = 640;
constexpr std::uint32_t kWorkingHeight = 480;

} // namespace

int main(int argc, char** argv) {
    const int frames = argc > 1 ? std::atoi(argv[1]) : 5;

    const auto sys = cvi::Sys::acquire();
    if (!sys) {
        std::cerr << sys.error() << '\n';
        return EXIT_FAILURE;
    }

    // One pool for the sensor frame, one for the VPSS output the encoder reads.
    const cvi::VbPool floorplan[] = {
        {.block_size = kSensorWidth * kSensorHeight * 3U / 2U, .block_count = 6},
        {.block_size = kWorkingWidth * kWorkingHeight * 3U / 2U, .block_count = 4},
    };
    const auto pools = cvi::VbPools::create(*sys, floorplan);
    if (!pools) {
        std::cerr << pools.error() << '\n';
        return EXIT_FAILURE;
    }

    const cvi::vpss::GroupConfig config{
        .max_width = kSensorWidth,
        .max_height = kSensorHeight,
        .input_format = cvi::PixelFormat::nv21,
        .channels = {{
            .width = kWorkingWidth,
            .height = kWorkingHeight,
            .format = cvi::PixelFormat::nv21,
            .rate = {.source = 30, .target = 30},
            .fit = cvi::vpss::Fit::crop,
            .depth = 3,
        }},
    };

    const auto group = cvi::vpss::Group::create(*sys, config);
    if (!group) {
        std::cerr << group.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "group " << group->sdk_id() << ", " << group->channel_count() << " channel(s)\n";

    const auto channel = group->channel(0);
    if (!channel) {
        return EXIT_FAILURE;
    }

    const auto timeout = cvi::Timeout::after(std::chrono::milliseconds{200});
    if (!timeout) {
        return EXIT_FAILURE;
    }

    for (int index = 0; index < frames; ++index) {
        const auto frame = channel->receive(*timeout);
        if (!frame) {
            std::cerr << frame.error() << '\n';
            return EXIT_FAILURE;
        }
        if (!*frame) {
            std::cout << "no frame within 200 ms\n";
            continue;
        }
        const auto& meta = (*frame)->meta();
        std::cout << "frame " << meta.sequence << " pts " << meta.pts_us << " us, " << (*frame)->width() << 'x'
                  << (*frame)->height() << ' ' << cvi::to_string((*frame)->format()) << ", "
                  << (*frame)->planes().size() << " plane(s)\n";
    }
    return EXIT_SUCCESS;
}
