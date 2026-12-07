// An H.264 channel fed and drained from one thread.
//
// `send` queues a frame, `receive` returns the packet it encoded; the returned
// `Stream` owns the channel's buffer until the last copy is gone, which is why
// there is no callback here. Without a producer (a VPSS channel bound to VI) the
// receive simply times out, which is what this program reports on a bare board.

#include <cvi/frame/format.hpp>
#include <cvi/sys/timeout.hpp>
#include <cvi/sys/vb.hpp>
#include <cvi/venc/venc.hpp>

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <optional>

namespace {

constexpr std::uint32_t kWidth = 640;
constexpr std::uint32_t kHeight = 480;

} // namespace

int main() {
    const auto sys = cvi::Sys::acquire();
    if (!sys) {
        std::cerr << sys.error() << '\n';
        return EXIT_FAILURE;
    }

    // VENC draws its stream buffer from the VB floorplan. The other precondition
    // is the VI/ISP pipeline: with the application stopped, creating a channel
    // blocks instead of failing (measured), so this program needs the camera
    // stack up to get past `create`.
    const cvi::VbPool floorplan[] = {
        {.block_size = kWidth * kHeight * 3U / 2U, .block_count = 6},
        {.block_size = kWidth * kHeight * 3U / 2U, .block_count = 4},
    };
    const auto pools = cvi::VbPools::create(*sys, floorplan);
    if (!pools) {
        std::cerr << pools.error() << '\n';
        return EXIT_FAILURE;
    }

    const cvi::venc::VideoConfig config{
        .payload = cvi::venc::Payload::h264,
        .size = {.width = kWidth, .height = kHeight},
        .format = cvi::PixelFormat::nv21,
        .rate = {.bitrate_kbps = 512, .gop = 15, .stat_time = 2, .rate = {.source = 30, .target = 30}},
    };

    const auto channel = cvi::venc::VideoChannel::create(*sys, config);
    if (!channel) {
        std::cerr << channel.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "channel " << channel->sdk_id() << ", " << kWidth << 'x' << kHeight << ", "
              << config.rate.bitrate_kbps << " kbit/s, GOP " << config.rate.gop << '\n';

    const auto encoding = channel->start();
    if (!encoding) {
        std::cerr << encoding.error() << '\n';
        return EXIT_FAILURE;
    }

    // In the board application this loop sends the frame a VPSS channel just
    // produced and publishes the packets; here it only drains what is queued, so
    // each iteration reports the timeout.
    const auto timeout = cvi::Timeout::after(std::chrono::milliseconds{100});
    if (!timeout) {
        return EXIT_FAILURE;
    }
    for (int index = 0; index < 3; ++index) {
        const auto stream = channel->receive(*timeout);
        if (!stream) {
            std::cerr << stream.error() << '\n';
            return EXIT_FAILURE;
        }
        if (!*stream) {
            std::cout << "no stream within 100 ms\n";
            continue;
        }
        std::cout << "stream: " << (*stream)->pack_count() << " pack(s), pts " << (*stream)->pts_us() << " us\n";
        for (std::size_t pack = 0; pack < (*stream)->pack_count(); ++pack) {
            const auto view = (*stream)->pack(pack);
            std::cout << "  pack " << pack << ": " << (view ? view->bytes.size() : 0U) << " bytes\n";
        }
    }
    return EXIT_SUCCESS;
}
