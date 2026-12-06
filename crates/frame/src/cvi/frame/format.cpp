#include <cvi/frame/format.hpp>

#include <array>

namespace cvi {

namespace {

// The enumerators carry the SDK's codes; these keep them that way without
// pulling the vendor headers into every consumer of `format.hpp`.
constexpr std::array<std::pair<PixelFormat, std::uint32_t>, 4> k_format_codes{{
    {PixelFormat::rgb888, 0},
    {PixelFormat::yuv400, 15},
    {PixelFormat::nv12, 18},
    {PixelFormat::nv21, 19},
}};

// Plain arrays rather than `std::array`: the span conversion is the same and
// the initializer stays readable.
constexpr PlaneSpec k_rgb888[]{PlaneSpec{24, 1}};
constexpr PlaneSpec k_yuv400[]{PlaneSpec{8, 1}};
constexpr PlaneSpec k_nv21[]{PlaneSpec{8, 1}, PlaneSpec{8, 2}};
constexpr PlaneSpec k_nv12[]{PlaneSpec{8, 1}, PlaneSpec{8, 2}};
constexpr PlaneSpec k_yuv420_planar[]{PlaneSpec{8, 1}, PlaneSpec{8, 2}, PlaneSpec{8, 2}};
constexpr PlaneSpec k_yuyv[]{PlaneSpec{16, 1}};

} // namespace

std::string_view to_string(PixelFormat format) noexcept {
    switch (format) {
    case PixelFormat::rgb888: return "RGB888";
    case PixelFormat::bgr888: return "BGR888";
    case PixelFormat::rgb888_planar: return "RGB888_PLANAR";
    case PixelFormat::bgr888_planar: return "BGR888_PLANAR";
    case PixelFormat::argb1555: return "ARGB1555";
    case PixelFormat::argb4444: return "ARGB4444";
    case PixelFormat::argb8888: return "ARGB8888";
    case PixelFormat::bayer8: return "BAYER_8BPP";
    case PixelFormat::bayer10: return "BAYER_10BPP";
    case PixelFormat::bayer12: return "BAYER_12BPP";
    case PixelFormat::bayer14: return "BAYER_14BPP";
    case PixelFormat::bayer16: return "BAYER_16BPP";
    case PixelFormat::yuv422_planar: return "YUV422_PLANAR";
    case PixelFormat::yuv420_planar: return "YUV420_PLANAR";
    case PixelFormat::yuv444_planar: return "YUV444_PLANAR";
    case PixelFormat::yuv400: return "YUV400";
    case PixelFormat::nv12: return "NV12";
    case PixelFormat::nv21: return "NV21";
    case PixelFormat::nv16: return "NV16";
    case PixelFormat::nv61: return "NV61";
    case PixelFormat::yuyv: return "YUYV";
    case PixelFormat::uyvy: return "UYVY";
    }
    return "?";
}

std::optional<std::span<const PlaneSpec>> planes_of(PixelFormat format) noexcept {
    switch (format) {
    case PixelFormat::rgb888:
    case PixelFormat::bgr888: return std::span<const PlaneSpec>{k_rgb888};
    case PixelFormat::yuv400: return std::span<const PlaneSpec>{k_yuv400};
    case PixelFormat::nv21: return std::span<const PlaneSpec>{k_nv21};
    case PixelFormat::nv12: return std::span<const PlaneSpec>{k_nv12};
    case PixelFormat::yuv420_planar: return std::span<const PlaneSpec>{k_yuv420_planar};
    case PixelFormat::yuyv:
    case PixelFormat::uyvy: return std::span<const PlaneSpec>{k_yuyv};
    default: break;
    }
    // Anything else is a layout this build does not describe; a frame of that
    // format is reported as unknown rather than laid out by a guess.
    return std::nullopt;
}

std::optional<PixelFormat> format_from_sdk(std::uint32_t code) noexcept {
    for (const auto& [format, value] : k_format_codes) {
        if (value == code) {
            return format;
        }
    }
    return std::nullopt;
}

} // namespace cvi
