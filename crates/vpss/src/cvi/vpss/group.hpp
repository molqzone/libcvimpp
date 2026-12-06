#pragma once

#include <cvi/vpss/vpss.hpp>

#include <cvi/frame/frame.hpp>
#include <cvi/sys/bind.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/timeout.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

namespace cvi::vpss {

namespace detail {
struct GroupState;
} // namespace detail

class Channel;

/// A running VPSS group (`CVI_VPSS_CreateGrp` + per-channel attributes and
/// enable + `CVI_VPSS_StartGrp`, in one step; torn down in reverse on failure).
///
/// There is no `Vpss` module handle: this release has no `CVI_VPSS_Init`, so a
/// group is created straight from a `Sys`. That is why this crate takes `Sys`
/// where the others take a module lease.
///
/// A shared handle; the group is destroyed with the last copy and every channel
/// it handed out.
class Group {
public:
    /// `VPSS_CHN0`..`VPSS_CHN3`.
    static constexpr std::size_t max_channels = 4;

    [[nodiscard]] static std::expected<Group, std::string> create(const Sys& sys, const GroupConfig& config);

    Group(const Group&) = default;
    Group& operator=(const Group&) = default;
    ~Group() = default;

    [[nodiscard]] std::int32_t sdk_id() const noexcept;
    [[nodiscard]] std::size_t channel_count() const noexcept;
    [[nodiscard]] std::optional<Channel> channel(std::size_t index) const noexcept;

    /// The channel as a bind source (`CVI_SYS_Bind` endpoint). The endpoint
    /// keeps this group alive, so a `Link` cannot outlive what it binds.
    [[nodiscard]] Endpoint endpoint(std::size_t index) const noexcept;

private:
    explicit Group(std::shared_ptr<const detail::GroupState> state) noexcept;

    std::shared_ptr<const detail::GroupState> state_;
};

/// One enabled output channel of a running group.
class Channel {
public:
    /// `CVI_VPSS_GetChnFrame`; `nullopt` on timeout. The returned frame holds
    /// its VB block until the last copy is gone, so the channel's depth bounds
    /// how many frames can be alive at once.
    [[nodiscard]] std::expected<std::optional<Frame>, std::string> receive(Timeout timeout) const;

    [[nodiscard]] std::size_t index() const noexcept { return index_; }
    [[nodiscard]] Endpoint endpoint() const noexcept;

private:
    friend class Group;

    Channel(std::shared_ptr<const detail::GroupState> group, std::size_t index) noexcept;

    std::shared_ptr<const detail::GroupState> group_;
    std::size_t index_;
};

} // namespace cvi::vpss
