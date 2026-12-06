#pragma once

#include <cvi/frame/frame.hpp>
#include <cvi/sys/bind.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/timeout.hpp>
#include <cvi/venc/types.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace cvi::venc {

namespace detail {
struct ChannelState;
} // namespace detail

class Encoding;

/// One packet's view into the channel's stream buffer.
///
/// The SDK also reports a `VENC_DATA_TYPE_U`, a union whose meaning depends on
/// the channel's payload; the packet's first bytes carry the same information
/// (NAL header, JPEG marker) and are not ambiguous, so the union is not exposed.
struct Pack {
    std::span<const std::byte> bytes;
    std::uint64_t pts_us = 0;
    bool frame_end = false;
};

/// A stream a channel handed out (`CVI_VENC_GetStream`), returned to it
/// (`CVI_VENC_ReleaseStream`) with the last copy.
///
/// The bytes live in the channel's stream buffer and are valid while any copy
/// of this handle is alive, so a caller no longer has to finish inside a
/// callback. Holding one for long holds the buffer, which is the channel's
/// backpressure, not a leak.
class Stream {
public:
    Stream(const Stream&) = default;
    Stream& operator=(const Stream&) = default;
    ~Stream() = default;

    [[nodiscard]] std::size_t pack_count() const noexcept { return packs_.size(); }

    /// `nullopt` for an index past `pack_count()`.
    [[nodiscard]] std::optional<Pack> pack(std::size_t index) const noexcept {
        if (index >= packs_.size()) {
            return std::nullopt;
        }
        return packs_[index];
    }

    /// The presentation timestamp of the first packet, in microseconds.
    [[nodiscard]] std::uint64_t pts_us() const noexcept { return packs_.empty() ? 0U : packs_.front().pts_us; }

private:
    friend class Channel;

    /// Owns the `VENC_STREAM_S` the channel filled in, and returns it on
    /// destruction.
    struct Lease;

    Stream(std::shared_ptr<const Lease> lease, std::vector<Pack> packs) noexcept
        : lease_{std::move(lease)}, packs_{std::move(packs)} {}

    std::shared_ptr<const Lease> lease_;
    std::vector<Pack> packs_;
};

/// While alive, the channel accepts frames (`CVI_VENC_StartRecvFrame`); stopped
/// (`StopRecvFrame`) with the last copy. One at a time: `start` refuses a second
/// while one is alive.
class Encoding {
public:
    // Copyable on purpose (a caller may hold one per consumer), but movable as
    // well: declaring the copy operations and the destructor suppresses the
    // implicit move, so `std::move(encoding)` silently became a copy and paid an
    // atomic refcount bump per hand-off.
    Encoding(const Encoding&) = default;
    Encoding& operator=(const Encoding&) = default;
    Encoding(Encoding&&) noexcept = default;
    Encoding& operator=(Encoding&&) noexcept = default;
    ~Encoding() = default;

    /// Queue a frame (`CVI_VENC_SendFrame`); a full input queue after `timeout`
    /// is `Delivery::queue_full`.
    [[nodiscard]] std::expected<Delivery, std::string> send(const Frame& frame, Timeout timeout) const;

private:
    friend class Channel;

    struct State;

    explicit Encoding(std::shared_ptr<const State> state) noexcept;

    std::shared_ptr<const State> state_;
};

/// What every encoder channel can do. Obtained as a `VideoChannel` or a
/// `JpegChannel`.
class Channel {
public:
    Channel(const Channel&) = default;
    Channel& operator=(const Channel&) = default;
    ~Channel() = default;

    [[nodiscard]] std::int32_t sdk_id() const noexcept;
    [[nodiscard]] Payload payload() const noexcept;

    /// The channel as a bind sink (`CVI_SYS_Bind` endpoint).
    [[nodiscard]] Endpoint endpoint() const noexcept;

    [[nodiscard]] std::expected<Encoding, std::string> start() const;

    /// The next stream (`CVI_VENC_GetStream`); `nullopt` on timeout.
    [[nodiscard]] std::expected<std::optional<Stream>, std::string> receive(Timeout timeout) const;

    /// Drop queued frames and packets (`CVI_VENC_ResetChn`).
    [[nodiscard]] std::expected<void, std::string> reset() const;

protected:
    Channel(std::shared_ptr<const detail::ChannelState> state) noexcept;

    std::shared_ptr<const detail::ChannelState> state_;
};

/// An H.264 or H.265 channel (`CVI_VENC_CreateChn` / `DestroyChn`). A shared
/// handle.
///
/// There is no `Venc` module handle: this release exports no `CVI_VENC_Init`,
/// so a channel is created straight from a `Sys` -- the same shape as `vpss`.
///
/// Preconditions, measured on the board:
/// - a live VB floorplan (`VbPools`): the channel's stream buffer comes from it;
/// - the VI/ISP pipeline must already be initialised. With the application
///   stopped, `CVI_VENC_CreateChn(0)` did not return within 75 s -- it blocks
///   instead of failing, which is the worst failure mode this wrapper knows
///   about, and no wrapper can detect it from userspace. A channel id the driver
///   does not offer answers `EN_ERR_NOT_SUPPORT` immediately.
class VideoChannel : public Channel {
public:
    [[nodiscard]] static std::expected<VideoChannel, std::string> create(const Sys& sys, const VideoConfig& config);

private:
    explicit VideoChannel(std::shared_ptr<const detail::ChannelState> state) noexcept;
};

/// A JPEG channel (`CVI_VENC_CreateChn` / `DestroyChn`). A shared handle.
class JpegChannel : public Channel {
public:
    [[nodiscard]] static std::expected<JpegChannel, std::string> create(const Sys& sys, const JpegConfig& config);

private:
    explicit JpegChannel(std::shared_ptr<const detail::ChannelState> state) noexcept;
};

} // namespace cvi::venc
