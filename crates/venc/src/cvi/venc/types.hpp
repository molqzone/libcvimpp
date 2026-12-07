#pragma once

#include <cvi/frame/format.hpp>

#include <cstdint>

namespace cvi::venc {

/// What a channel encodes (`PAYLOAD_TYPE_E`, the subset this library offers).
/// Enumerator values are the SDK's codes.
enum class Payload : std::uint16_t {
    jpeg = 26,
    h264 = 96,
    h265 = 265,
};

[[nodiscard]] constexpr bool is_video(Payload payload) noexcept {
    return payload == Payload::h264 || payload == Payload::h265;
}

struct Size {
    std::uint32_t width;
    std::uint32_t height;

    friend constexpr bool operator==(Size, Size) = default;
};

/// Frame-rate control the encoder applies (`FRAME_RATE_CTRL_S`), frames per
/// second. The source rate is what arrives, the target is what is encoded.
struct FrameRate {
    std::uint32_t source = 30;
    std::uint32_t target = 30;

    friend constexpr bool operator==(FrameRate, FrameRate) = default;
};

/// Constant bitrate (`VENC_H264_CBR_S` / `VENC_H265_CBR_S`).
///
/// Only CBR is offered. The BSP publishes at a fixed rate over a link with a
/// fixed budget, and the other modes are untested here; a caller that needs one
/// has to say so rather than get an untested configuration by accident.
struct Cbr {
    std::uint32_t bitrate_kbps = 512;
    /// Distance between I frames, in frames.
    std::uint32_t gop = 15;
    /// Seconds the rate is averaged over (`u32StatTime`).
    std::uint32_t stat_time = 2;
    FrameRate rate{};
};

/// Settings of an H.264/H.265 channel.
struct VideoConfig {
    Payload payload = Payload::h264;
    Size size{};
    /// Format of the frames sent to it. VENC takes YUV; an RGB source is not
    /// converted here (the previous wrapper ran a private VPSS group for it,
    /// which no caller used).
    PixelFormat format = PixelFormat::nv21;
    Cbr rate{};
};

/// Settings of a JPEG channel (`VENC_JPEG_PARAM_S`).
struct JpegConfig {
    Size size{};
    PixelFormat format = PixelFormat::nv21;
    /// `u32Qfactor`, the SDK's 51..99 quality scale (`create` clamps).
    std::uint8_t quality = 80;
};

} // namespace cvi::venc
