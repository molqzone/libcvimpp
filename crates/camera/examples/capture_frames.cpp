// End to end: the pipeline brings itself up, hands out frames, and the encoder
// attached to it turns them into packets.
//
// This is what the board application does, minus the detector: `Capture::open`
// owns SYS, the VB floorplan, VI, ISP and the VPSS group, and `encode` can only
// be asked for after it succeeded -- the ordering that the vendor API expresses
// nowhere.
//
// usage: capture_frames [frames]

#include <cvi/camera/capture.hpp>
#include <cvi/frame/format.hpp>
#include <cvi/sys/timeout.hpp>
#include <cvi/venc/venc.hpp>

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <optional>

namespace {

constexpr std::uint32_t kWorkingWidth = 640;
constexpr std::uint32_t kWorkingHeight = 480;

} // namespace

int main(int argc, char** argv) {
    const int frames = argc > 1 ? std::atoi(argv[1]) : 5;

    const cvi::camera::Config config{
        .output = {.width = kWorkingWidth,
                   .height = kWorkingHeight,
                   .format = cvi::PixelFormat::nv21,
                   .rate = {.source = 30, .target = 30},
                   .fit = cvi::vpss::Fit::crop,
                   .depth = 3},
        // A fixed exposure: the detector wants the background suppressed instead
        // of AE lifting a dark scene to mid-grey. 0 keeps the vendor 3A loop.
        .exposure = {},
    };

    const auto capture = cvi::camera::Capture::open(config);
    if (!capture) {
        std::cerr << capture.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "pipeline up: " << capture->width() << 'x' << capture->height() << " sensor, "
              << kWorkingWidth << 'x' << kWorkingHeight << ' ' << cvi::to_string(capture->format()) << " at "
              << capture->sensor_fps() << " fps\n";

    const auto encoder = capture->encode({
        .payload = cvi::venc::Payload::h264,
        .size = {.width = kWorkingWidth, .height = kWorkingHeight},
        .format = cvi::PixelFormat::nv21,
        .rate = {.bitrate_kbps = 512, .gop = 15, .stat_time = 2, .rate = {.source = 30, .target = 30}},
    });
    if (!encoder) {
        std::cerr << encoder.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "encoder channel " << encoder->channel.sdk_id() << '\n';

    const auto timeout = cvi::Timeout::after(std::chrono::milliseconds{500});
    if (!timeout) {
        return EXIT_FAILURE;
    }

    int received = 0;
    for (int index = 0; index < frames * 2 && received < frames; ++index) {
        const auto frame = capture->receive(*timeout);
        if (!frame) {
            std::cerr << frame.error() << '\n';
            return EXIT_FAILURE;
        }
        if (!*frame) {
            std::cout << "no frame within 500 ms\n";
            continue;
        }
        ++received;
        std::cout << "frame " << (*frame)->meta().sequence << " pts " << (*frame)->meta().pts_us << " us, "
                  << (*frame)->planes().size() << " plane(s)\n";

        if (const auto queued = encoder->encoding.send(**frame, *timeout); !queued) {
            std::cerr << queued.error() << '\n';
            return EXIT_FAILURE;
        } else if (*queued == cvi::Delivery::queue_full) {
            std::cout << "  encoder queue full\n";
            continue;
        }

        const auto stream = encoder->channel.receive(*timeout);
        if (!stream) {
            std::cerr << stream.error() << '\n';
            return EXIT_FAILURE;
        }
        if (!*stream) {
            std::cout << "  no stream within 500 ms\n";
            continue;
        }
        std::size_t total = 0;
        for (std::size_t pack = 0; pack < (*stream)->pack_count(); ++pack) {
            const auto view = (*stream)->pack(pack);
            total += view ? view->bytes.size() : 0U;
        }
        std::cout << "  stream: " << (*stream)->pack_count() << " pack(s), " << total << " bytes, pts "
                  << (*stream)->pts_us() << " us\n";
    }
    return received == frames ? EXIT_SUCCESS : EXIT_FAILURE;
}
