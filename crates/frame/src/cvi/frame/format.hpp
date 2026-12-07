#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace cvi {

/// Image formats (`PIXEL_FORMAT_E`). Enumerator values are the SDK's codes, so
/// a typed format converts to the vendor one without a lookup table.
enum class PixelFormat : std::uint32_t {
    rgb888 = 0,
    bgr888 = 1,
    rgb888_planar = 2,
    bgr888_planar = 3,
    argb1555 = 4,
    argb4444 = 5,
    argb8888 = 6,
    bayer8 = 7,
    bayer10 = 8,
    bayer12 = 9,
    bayer14 = 10,
    bayer16 = 11,
    yuv422_planar = 12,
    yuv420_planar = 13,
    yuv444_planar = 14,
    yuv400 = 15,
    nv12 = 18,
    nv21 = 19,
    nv16 = 20,
    nv61 = 21,
    yuyv = 22,
    uyvy = 23,
};

[[nodiscard]] std::string_view to_string(PixelFormat format) noexcept;

/// One plane's packing: bits per pixel of a plane row, and how many picture
/// rows one plane row covers (1, or 2 for a subsampled chroma plane).
struct PlaneSpec {
    std::uint32_t bits_per_pixel;
    std::uint32_t row_subsample;
};

/// The planes `format` has in memory, in the order `u64PhyAddr[]` carries them.
/// `nullopt` for a format whose layout this build does not describe, so a frame
/// is never laid out from a guess.
[[nodiscard]] std::optional<std::span<const PlaneSpec>> planes_of(PixelFormat format) noexcept;

/// Parse an SDK format code. `nullopt` for a code this build does not name.
[[nodiscard]] std::optional<PixelFormat> format_from_sdk(std::uint32_t code) noexcept;

} // namespace cvi
