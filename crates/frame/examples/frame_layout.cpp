// What the frame layout of a format actually is, plane by plane.
//
// The old wrapper exposed one pointer and the *sum* of the three plane lengths,
// which is only the same thing as "one contiguous image" when the stride equals
// the width. Then 640 pixels wide works and 1366 does not. Here every plane
// keeps its own address, stride and length, and this example prints the shape
// that follows from them.

#include <cvi/frame/format.hpp>

#include <array>
#include <cstdint>
#include <iostream>

int main() {
    constexpr std::uint32_t width = 640;
    constexpr std::uint32_t height = 480;

    constexpr std::array formats{
        cvi::PixelFormat::nv21,
        cvi::PixelFormat::nv12,
        cvi::PixelFormat::yuv420_planar,
        cvi::PixelFormat::rgb888,
        cvi::PixelFormat::yuv400,
    };

    for (const cvi::PixelFormat format : formats) {
        const auto specs = cvi::planes_of(format);
        std::cout << cvi::to_string(format) << " (code " << static_cast<std::uint32_t>(format) << "): ";
        if (!specs) {
            // A format we cannot lay out is reported as unknown rather than
            // assumed to be packed.
            std::cout << "no layout in this build\n";
            continue;
        }
        std::uint64_t total = 0;
        for (const cvi::PlaneSpec& spec : *specs) {
            const std::uint64_t stride = std::uint64_t{width} * spec.bits_per_pixel / 8U;
            const std::uint64_t rows = (height + spec.row_subsample - 1U) / spec.row_subsample;
            total += stride * rows;
            std::cout << "[" << stride << " B x " << rows << " rows] ";
        }
        std::cout << "= " << total << " bytes\n";
    }

    // The SDK code is the enumerator's value, so a polled format converts
    // without a table; an unknown code stays unknown instead of becoming RGB888.
    for (const std::uint32_t code : {0U, 15U, 19U, 255U}) {
        const auto parsed = cvi::format_from_sdk(code);
        std::cout << "format " << code << " -> " << (parsed ? std::string{cvi::to_string(*parsed)} : "unknown") << '\n';
    }
    return 0;
}
