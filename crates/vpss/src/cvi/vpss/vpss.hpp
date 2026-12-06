#pragma once

#include <cvi/frame/format.hpp>
#include <cvi/sys/bind.hpp>
#include <cvi/sys/sys.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace cvi::vpss {

/// Frame-rate control (`FRAME_RATE_CTRL_S`), frames per second. -1 on either
/// side means "follow the other side", which is what the SDK expects for a
/// pass-through channel.
struct FrameRate {
    std::int32_t source = -1;
    std::int32_t target = -1;

    friend constexpr bool operator==(FrameRate, FrameRate) = default;
};

/// How the source image is fitted into a channel's output.
enum class Fit : std::uint8_t {
    /// Scale each axis independently to fill the output.
    stretch,
    /// Keep the aspect ratio, letterbox the remainder with black.
    letterbox,
    /// Keep the aspect ratio, centre-crop the source, then scale.
    crop,
};

/// One output channel (`VPSS_CHN_ATTR_S`).
struct Output {
    std::uint32_t width;
    std::uint32_t height;
    PixelFormat format;
    FrameRate rate;
    Fit fit = Fit::crop;
    /// Frames the channel keeps for `Channel::receive` (`u32Depth`). 0 means the
    /// channel is receive-free: it only feeds a `Link`.
    std::uint8_t depth = 2;

    friend constexpr bool operator==(const Output&, const Output&) = default;
};

/// One group. `max_width` / `max_height` describe the envelope the input can
/// be, not the current frame size: the SDK allocates the group's internal
/// buffers from it at creation.
struct GroupConfig {
    std::uint32_t max_width;
    std::uint32_t max_height;
    PixelFormat input_format;
    /// 1..`max_channels`, in channel order (index 0 is `VPSS_CHN0`).
    std::vector<Output> channels;
};

} // namespace cvi::vpss
