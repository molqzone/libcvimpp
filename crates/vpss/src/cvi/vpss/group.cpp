#include <cvi/vpss/group.hpp>

#include <cvi/frame/sdk.hpp>
#include <cvi/sys/mapping_cache.hpp>
#include <cvi/sys/status.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <cvi_vpss.h>
#include <linux/cvi_comm_vpss.h>

namespace cvi::vpss {

namespace {

/// The aspect-ratio and crop that make `output` come out of a `src`-sized
/// input the way `fit` asks.
///
/// A `stretch` output is a manual video rectangle covering the whole channel; a
/// `letterbox` output is automatic with a black background; a `crop` output adds
/// the centre crop that makes the source match the channel's aspect ratio.
/// NV21 keeps chroma sited on even coordinates, so the crop and its origin are
/// rounded down to even pixels -- an odd crop here shifts the colour of every
/// row.
void apply_fit(VPSS_CHN_ATTR_S& attr, VPSS_CROP_INFO_S& crop, const Output& output, std::uint32_t src_width,
               std::uint32_t src_height) noexcept {
    attr.stNormalize.bEnable = CVI_FALSE;
    // The letterbox bars: 24-bit RGB, black. `COLOR_RGB_BLACK` is a macro of the
    // vendor *sample* header, not of the MPI, so it is spelled out here.
    attr.stAspectRatio.bEnableBgColor = CVI_TRUE;
    attr.stAspectRatio.u32BgColor = 0U;

    if (output.fit == Fit::stretch) {
        attr.stAspectRatio.enMode = ASPECT_RATIO_MANUAL;
        attr.stAspectRatio.stVideoRect.s32X = 0;
        attr.stAspectRatio.stVideoRect.s32Y = 0;
        attr.stAspectRatio.stVideoRect.u32Width = output.width;
        attr.stAspectRatio.stVideoRect.u32Height = output.height;
        return;
    }

    attr.stAspectRatio.enMode = ASPECT_RATIO_AUTO;
    if (output.fit != Fit::crop) {
        return;
    }

    const std::uint64_t src_w = src_width;
    const std::uint64_t src_h = src_height;
    const std::uint64_t dst_w = output.width;
    const std::uint64_t dst_h = output.height;

    std::uint64_t crop_w = src_w;
    std::uint64_t crop_h = src_h;
    if (src_w * dst_h > src_h * dst_w) {
        crop_w = src_h * dst_w / dst_h;
    } else {
        crop_h = src_w * dst_h / dst_w;
    }

    std::uint64_t x = (src_w - crop_w) / 2U;
    std::uint64_t y = (src_h - crop_h) / 2U;
    if (output.format == PixelFormat::nv21 || output.format == PixelFormat::nv12) {
        crop_w &= ~std::uint64_t{1};
        crop_h &= ~std::uint64_t{1};
        x &= ~std::uint64_t{1};
        y &= ~std::uint64_t{1};
    }

    crop.bEnable = CVI_TRUE;
    crop.enCropCoordinate = VPSS_CROP_ABS_COOR;
    crop.stCropRect.s32X = static_cast<CVI_S32>(x);
    crop.stCropRect.s32Y = static_cast<CVI_S32>(y);
    crop.stCropRect.u32Width = static_cast<CVI_U32>(crop_w);
    crop.stCropRect.u32Height = static_cast<CVI_U32>(crop_h);
}

/// Returns one frame to its channel (`CVI_VPSS_ReleaseChnFrame`) with the last
/// copy of the handle.
struct FrameLease {
    FrameLease(const Sys& sys_in, VPSS_GRP group_in, VPSS_CHN chn_in, const VIDEO_FRAME_INFO_S& info_in)
        : sys{sys_in}, group{group_in}, chn{chn_in}, info{info_in} {}

    FrameLease(const FrameLease&) = delete;
    FrameLease& operator=(const FrameLease&) = delete;

    ~FrameLease() {
        if (const CVI_S32 status = CVI_VPSS_ReleaseChnFrame(group, chn, &info); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VPSS_ReleaseChnFrame", status);
        }
    }

    Sys sys;
    VPSS_GRP group;
    VPSS_CHN chn;
    VIDEO_FRAME_INFO_S info;
};

} // namespace

namespace detail {

struct GroupState {
    GroupState(const Sys& sys_in, VPSS_GRP group_in, std::size_t channels_in)
        : sys{sys_in}, group{group_in}, channels{channels_in}, mappings{MappingCache::create()} {}

    GroupState(const GroupState&) = delete;
    GroupState& operator=(const GroupState&) = delete;

    ~GroupState() {
        // Reverse order of `Group::create`: channels, then the group.
        for (std::size_t index = 0; index < channels; ++index) {
            if (const CVI_S32 status = CVI_VPSS_DisableChn(group, static_cast<VPSS_CHN>(index));
                status != CVI_SUCCESS) {
                report_teardown_failure("CVI_VPSS_DisableChn", status);
            }
        }
        if (const CVI_S32 status = CVI_VPSS_StopGrp(group); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VPSS_StopGrp", status);
        }
        if (const CVI_S32 status = CVI_VPSS_DestroyGrp(group); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VPSS_DestroyGrp", status);
        }
    }

    Sys sys;
    VPSS_GRP group;
    std::size_t channels;
    std::shared_ptr<const MappingCache> mappings;
    mutable std::atomic<std::uint64_t> sequence{0};
};

} // namespace detail

Group::Group(std::shared_ptr<const detail::GroupState> state) noexcept : state_{std::move(state)} {}

std::expected<Group, std::string> Group::create(const Sys& sys, const GroupConfig& config) {
    if (config.channels.empty()) {
        return std::unexpected(std::string{"CVI_VPSS_CreateGrp: no output channels"});
    }
    if (config.channels.size() > max_channels) {
        return std::unexpected(std::format("CVI_VPSS_CreateGrp: {} channels (allowed: 1..{})",
                                           config.channels.size(), max_channels));
    }
    if (config.max_width == 0 || config.max_height == 0) {
        return std::unexpected(std::string{"CVI_VPSS_CreateGrp: zero input envelope"});
    }

    const VPSS_GRP group = CVI_VPSS_GetAvailableGrp();
    if (group < 0) {
        return std::unexpected(std::format("CVI_VPSS_GetAvailableGrp: {}", group));
    }

    VPSS_GRP_ATTR_S group_attr{};
    group_attr.u32MaxW = config.max_width;
    group_attr.u32MaxH = config.max_height;
    group_attr.enPixelFormat = static_cast<PIXEL_FORMAT_E>(std::to_underlying(config.input_format));
    group_attr.stFrameRate.s32SrcFrameRate = -1;
    group_attr.stFrameRate.s32DstFrameRate = -1;
    group_attr.u8VpssDev = 0;

    if (auto ok = check_status("CVI_VPSS_CreateGrp", CVI_VPSS_CreateGrp(group, &group_attr)); !ok) {
        return std::unexpected(std::move(ok).error());
    }

    // Undo exactly what has been done when a later step fails.
    std::size_t enabled = 0;
    const auto abandon = [&](std::string error) -> std::expected<Group, std::string> {
        for (std::size_t index = 0; index < enabled; ++index) {
            (void)CVI_VPSS_DisableChn(group, static_cast<VPSS_CHN>(index));
        }
        (void)CVI_VPSS_DestroyGrp(group);
        return std::unexpected(std::move(error));
    };

    // A fresh group starts holding whatever the previous owner left; the vendor
    // sample resets it before configuring, and the first frame is wrong without
    // that (measured on this board by the previous wrapper).
    if (auto ok = check_status("CVI_VPSS_ResetGrp", CVI_VPSS_ResetGrp(group)); !ok) {
        return abandon(std::move(ok).error());
    }

    for (std::size_t index = 0; index < config.channels.size(); ++index) {
        const Output& output = config.channels[index];
        const auto chn = static_cast<VPSS_CHN>(index);

        VPSS_CHN_ATTR_S channel_attr{};
        channel_attr.u32Width = output.width;
        channel_attr.u32Height = output.height;
        channel_attr.enVideoFormat = VIDEO_FORMAT_LINEAR;
        channel_attr.enPixelFormat = static_cast<PIXEL_FORMAT_E>(std::to_underlying(output.format));
        channel_attr.stFrameRate.s32SrcFrameRate = output.rate.source;
        channel_attr.stFrameRate.s32DstFrameRate = output.rate.target;
        channel_attr.u32Depth = output.depth;
        channel_attr.bMirror = CVI_FALSE;
        channel_attr.bFlip = CVI_FALSE;

        VPSS_CROP_INFO_S crop{};
        apply_fit(channel_attr, crop, output, config.max_width, config.max_height);

        if (auto ok = check_status("CVI_VPSS_SetChnAttr", CVI_VPSS_SetChnAttr(group, chn, &channel_attr)); !ok) {
            return abandon(std::format("channel {}: {}", index, ok.error()));
        }
        if (output.fit == Fit::crop) {
            if (auto ok = check_status("CVI_VPSS_SetChnCrop", CVI_VPSS_SetChnCrop(group, chn, &crop)); !ok) {
                return abandon(std::format("channel {}: {}", index, ok.error()));
            }
        }
        if (auto ok = check_status("CVI_VPSS_EnableChn", CVI_VPSS_EnableChn(group, chn)); !ok) {
            return abandon(std::format("channel {}: {}", index, ok.error()));
        }
        ++enabled;
    }

    if (auto ok = check_status("CVI_VPSS_StartGrp", CVI_VPSS_StartGrp(group)); !ok) {
        return abandon(std::move(ok).error());
    }

    return Group{std::make_shared<const detail::GroupState>(sys, group, config.channels.size())};
}

std::int32_t Group::sdk_id() const noexcept { return state_ != nullptr ? state_->group : -1; }

std::size_t Group::channel_count() const noexcept { return state_ != nullptr ? state_->channels : 0; }

std::optional<Channel> Group::channel(std::size_t index) const noexcept {
    if (state_ == nullptr || index >= state_->channels) {
        return std::nullopt;
    }
    return Channel{state_, index};
}

Endpoint Group::endpoint(std::size_t index) const noexcept {
    return Endpoint{
        .module = Module::vpss,
        .device = sdk_id(),
        .channel = static_cast<std::int32_t>(index),
        .keep = state_,
    };
}

Channel::Channel(std::shared_ptr<const detail::GroupState> group, std::size_t index) noexcept
    : group_{std::move(group)}, index_{index} {}

Endpoint Channel::endpoint() const noexcept {
    return Endpoint{
        .module = Module::vpss,
        .device = group_ != nullptr ? group_->group : -1,
        .channel = static_cast<std::int32_t>(index_),
        .keep = group_,
    };
}

std::expected<std::optional<Frame>, std::string> Channel::receive(Timeout timeout) const {
    if (group_ == nullptr) {
        return std::unexpected(std::string{"CVI_VPSS_GetChnFrame: no group"});
    }

    const auto chn = static_cast<VPSS_CHN>(index_);
    VIDEO_FRAME_INFO_S info{};
    const CVI_S32 status = CVI_VPSS_GetChnFrame(group_->group, chn, &info, timeout.sdk_milliseconds());
    if (status != CVI_SUCCESS) {
        // An empty queue after the timeout is a normal outcome, not an error.
        if (is_errno(status, std::to_underlying(Module::vpss), Errno::buf_empty)) {
            return std::optional<Frame>{};
        }
        return std::unexpected(call_failed("CVI_VPSS_GetChnFrame", status));
    }

    const auto lease = std::make_shared<const FrameLease>(group_->sys, group_->group, chn, info);
    auto frame = sdk::adopt(group_->sys, info, lease, group_->mappings);
    if (!frame) {
        // The lease still owns the block and returns it when it goes away.
        return std::unexpected(frame.error());
    }

    FrameMeta meta = frame->meta();
    meta.sequence = group_->sequence.fetch_add(1, std::memory_order_relaxed);
    return std::optional<Frame>{frame->with_meta(meta)};
}

} // namespace cvi::vpss
