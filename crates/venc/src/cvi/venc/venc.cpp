#include <cvi/venc/venc.hpp>

#include <cvi/frame/sdk.hpp>
#include <cvi/sys/pipeline.hpp>
#include <cvi/sys/status.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <cvi_venc.h>
#include <linux/cvi_comm_venc.h>

namespace cvi::venc {

namespace {

// The payload enumerators are the SDK's codes, so no mapping table is needed.
static_assert(static_cast<std::uint16_t>(Payload::jpeg) == PT_JPEG);
static_assert(static_cast<std::uint16_t>(Payload::h264) == PT_H264);
static_assert(static_cast<std::uint16_t>(Payload::h265) == PT_H265);

constexpr std::size_t k_max_packs = 8;

[[nodiscard]] PAYLOAD_TYPE_E to_sdk(Payload payload) noexcept {
    return static_cast<PAYLOAD_TYPE_E>(std::to_underlying(payload));
}

[[nodiscard]] bool no_stream(CVI_S32 status) noexcept {
    return is_errno(status, std::to_underlying(Module::venc), Errno::buf_empty);
}

[[nodiscard]] bool queue_full(CVI_S32 status) noexcept {
    return is_errno(status, std::to_underlying(Module::venc), Errno::buf_full);
}

/// The encoder's frame-rate control rejected this frame.
///
/// A 180 fps source feeding a 30 fps channel is not an error: the FRC is what
/// turns one into the other, and the SDK reports it as a status word rather than
/// by accepting and dropping. The previous wrapper had this as `IsFrameDropped()`.
[[nodiscard]] bool rate_limited(CVI_S32 status) noexcept {
    return status == static_cast<CVI_S32>(CVI_ERR_VENC_FRC_NO_ENC);
}

} // namespace

namespace detail {

struct ChannelState {
    ChannelState(const Sys& sys_in, VENC_CHN chn_in, Payload payload_in)
        : sys{sys_in}, chn{chn_in}, payload{payload_in} {}

    ChannelState(const ChannelState&) = delete;
    ChannelState& operator=(const ChannelState&) = delete;

    ~ChannelState() {
        if (receiving.load(std::memory_order_acquire)) {
            if (const CVI_S32 status = CVI_VENC_StopRecvFrame(chn); status != CVI_SUCCESS) {
                report_teardown_failure("CVI_VENC_StopRecvFrame", status);
            }
        }
        // Reset before destroy: a channel with queued frames would otherwise
        // keep the pool blocks those frames hold.
        if (const CVI_S32 status = CVI_VENC_ResetChn(chn); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VENC_ResetChn", status);
        }
        if (const CVI_S32 status = CVI_VENC_DestroyChn(chn); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VENC_DestroyChn", status);
        }
    }

    Sys sys;
    VENC_CHN chn;
    Payload payload;
    mutable std::atomic<bool> receiving{false};
};

} // namespace detail

struct Stream::Lease {
    explicit Lease(VENC_CHN chn_in) : chn{chn_in} { stream.pstPack = storage.data(); }

    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;

    ~Lease() {
        if (const CVI_S32 status = CVI_VENC_ReleaseStream(chn, &stream); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VENC_ReleaseStream", status);
        }
    }

    VENC_CHN chn;
    VENC_STREAM_S stream{};
    std::array<VENC_PACK_S, k_max_packs> storage{};
};

struct Encoding::State {
    explicit State(std::shared_ptr<const detail::ChannelState> channel_in) : channel{std::move(channel_in)} {}

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    ~State() {
        if (const CVI_S32 status = CVI_VENC_StopRecvFrame(channel->chn); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VENC_StopRecvFrame", status);
        }
        channel->receiving.store(false, std::memory_order_release);
    }

    std::shared_ptr<const detail::ChannelState> channel;
};

Channel::Channel(std::shared_ptr<const detail::ChannelState> state) noexcept : state_{std::move(state)} {}

std::int32_t Channel::sdk_id() const noexcept { return state_ != nullptr ? state_->chn : -1; }

Payload Channel::payload() const noexcept { return state_ != nullptr ? state_->payload : Payload::jpeg; }

Endpoint Channel::endpoint() const noexcept {
    return Endpoint{
        .module = Module::venc,
        .device = 0,
        .channel = sdk_id(),
        .keep = {},
    };
}

std::expected<Encoding, std::string> Channel::start() const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"CVI_VENC_StartRecvFrame: no channel"});
    }
    if (state_->receiving.exchange(true, std::memory_order_acq_rel)) {
        return std::unexpected(std::string{"CVI_VENC_StartRecvFrame: already receiving"});
    }

    VENC_RECV_PIC_PARAM_S receive{};
    receive.s32RecvPicNum = -1; // until stopped
    if (auto ok = check_status("CVI_VENC_StartRecvFrame", CVI_VENC_StartRecvFrame(state_->chn, &receive)); !ok) {
        state_->receiving.store(false, std::memory_order_release);
        return std::unexpected(std::move(ok).error());
    }
    return Encoding{std::make_shared<const Encoding::State>(state_)};
}

std::expected<std::optional<Stream>, std::string> Channel::receive(Timeout timeout) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"CVI_VENC_GetStream: no channel"});
    }

    auto lease = std::make_shared<Stream::Lease>(state_->chn);
    const CVI_S32 status = CVI_VENC_GetStream(state_->chn, &lease->stream, timeout.sdk_milliseconds());
    if (status != CVI_SUCCESS) {
        if (no_stream(status)) {
            return std::optional<Stream>{};
        }
        return std::unexpected(call_failed("CVI_VENC_GetStream", status));
    }

    const std::uint32_t count = lease->stream.u32PackCount;
    if (count == 0 || count > k_max_packs) {
        return std::unexpected(std::format("CVI_VENC_GetStream: {} packs in one stream (allowed: 1..{})", count,
                                           k_max_packs));
    }

    std::vector<Pack> packs;
    packs.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        const VENC_PACK_S& raw = lease->stream.pstPack[index];
        if (raw.pu8Addr == nullptr || raw.u32Len <= raw.u32Offset) {
            return std::unexpected(std::format("CVI_VENC_GetStream: pack {} has no bytes", index));
        }
        packs.push_back(Pack{
            .bytes = std::span<const std::byte>{reinterpret_cast<const std::byte*>(raw.pu8Addr + raw.u32Offset),
                                                raw.u32Len - raw.u32Offset},
            .pts_us = raw.u64PTS,
            .frame_end = raw.bFrameEnd == CVI_TRUE,
        });
    }

    return std::optional<Stream>{Stream{std::move(lease), std::move(packs)}};
}

std::expected<void, std::string> Channel::reset() const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"CVI_VENC_ResetChn: no channel"});
    }
    return check_status("CVI_VENC_ResetChn", CVI_VENC_ResetChn(state_->chn));
}

Encoding::Encoding(std::shared_ptr<const State> state) noexcept : state_{std::move(state)} {}

std::expected<Delivery, std::string> Encoding::send(const Frame& frame, Timeout timeout) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"CVI_VENC_SendFrame: no encoding"});
    }

    const VIDEO_FRAME_INFO_S info = sdk::to_sdk_info(frame);
    const CVI_S32 status = CVI_VENC_SendFrame(state_->channel->chn, &info, timeout.sdk_milliseconds());
    if (status != CVI_SUCCESS) {
        if (queue_full(status)) {
            return Delivery::queue_full;
        }
        if (rate_limited(status)) {
            return Delivery::rate_limited;
        }
        return std::unexpected(call_failed("CVI_VENC_SendFrame", status));
    }
    return Delivery::accepted;
}

namespace {

[[nodiscard]] std::expected<VENC_CHN, std::string> create_channel(VENC_CHN_ATTR_S& attr) {
#if !defined(NDEBUG)
    // The one precondition a wrapper cannot check at run time is the one whose
    // violation does not return: with no VI/ISP pipeline in this process,
    // `CVI_VENC_CreateChn` blocked for as long as it was given (75 s, measured).
    // Debug builds turn that hang into a message; release builds cannot, because
    // the pipeline may equally well belong to another process.
    if (!cvi::detail::pipeline_up()) {
        return std::unexpected(std::string{
            "CVI_VENC_CreateChn: no VI/ISP pipeline in this process; the vendor call would block"});
    }
#endif
    CVI_S32 last = CVI_FAILURE;
    for (std::int32_t index = 0; index < VENC_MAX_CHN_NUM; ++index) {
        last = CVI_VENC_CreateChn(index, &attr);
        if (last == CVI_SUCCESS) {
            return index;
        }
    }
    return std::unexpected(call_failed("CVI_VENC_CreateChn", last));
}

} // namespace

std::expected<VideoChannel, std::string> VideoChannel::create(const Sys& sys, const VideoConfig& config) {
    if (!is_video(config.payload)) {
        return std::unexpected(std::string{"CVI_VENC_CreateChn: payload is not a video codec"});
    }
    if (config.size.width == 0 || config.size.height == 0 || config.rate.bitrate_kbps == 0 || config.rate.gop == 0) {
        return std::unexpected(std::string{"CVI_VENC_CreateChn: zero size, bitrate or GOP"});
    }

    VENC_CHN_ATTR_S attr{};
    attr.stVencAttr.enType = to_sdk(config.payload);
    attr.stVencAttr.u32MaxPicWidth = config.size.width;
    attr.stVencAttr.u32MaxPicHeight = config.size.height;
    // The SDK wants a stream buffer it can write a whole picture into; 1.5
    // bytes per pixel is the vendor sample's figure, rounded up to 1 MiB.
    attr.stVencAttr.u32BufSize =
        std::max<CVI_U32>(1024U * 1024U, static_cast<CVI_U32>(config.size.width * config.size.height * 3U / 2U));
    attr.stVencAttr.bByFrame = CVI_TRUE;
    attr.stVencAttr.u32PicWidth = config.size.width;
    attr.stVencAttr.u32PicHeight = config.size.height;
    attr.stVencAttr.bEsBufQueueEn = CVI_TRUE;
    attr.stVencAttr.bIsoSendFrmEn = CVI_TRUE;

    attr.stGopAttr.enGopMode = VENC_GOPMODE_NORMALP;
    attr.stGopAttr.stNormalP.s32IPQpDelta = 2;

    if (config.payload == Payload::h264) {
        attr.stRcAttr.enRcMode = VENC_RC_MODE_H264CBR;
        attr.stRcAttr.stH264Cbr.u32Gop = config.rate.gop;
        attr.stRcAttr.stH264Cbr.u32StatTime = config.rate.stat_time;
        attr.stRcAttr.stH264Cbr.u32SrcFrameRate = config.rate.rate.source;
        attr.stRcAttr.stH264Cbr.fr32DstFrameRate = static_cast<CVI_FLOAT>(config.rate.rate.target);
        attr.stRcAttr.stH264Cbr.u32BitRate = config.rate.bitrate_kbps;
        attr.stRcAttr.stH264Cbr.bVariFpsEn = CVI_FALSE;
    } else {
        attr.stRcAttr.enRcMode = VENC_RC_MODE_H265CBR;
        attr.stRcAttr.stH265Cbr.u32Gop = config.rate.gop;
        attr.stRcAttr.stH265Cbr.u32StatTime = config.rate.stat_time;
        attr.stRcAttr.stH265Cbr.u32SrcFrameRate = config.rate.rate.source;
        attr.stRcAttr.stH265Cbr.fr32DstFrameRate = static_cast<CVI_FLOAT>(config.rate.rate.target);
        attr.stRcAttr.stH265Cbr.u32BitRate = config.rate.bitrate_kbps;
        attr.stRcAttr.stH265Cbr.bVariFpsEn = CVI_FALSE;
    }

    auto channel = create_channel(attr);
    if (!channel) {
        return std::unexpected(std::move(channel).error());
    }
    return VideoChannel{std::make_shared<const detail::ChannelState>(sys, *channel, config.payload)};
}

std::expected<JpegChannel, std::string> JpegChannel::create(const Sys& sys, const JpegConfig& config) {
    if (config.size.width == 0 || config.size.height == 0) {
        return std::unexpected(std::string{"CVI_VENC_CreateChn: zero size"});
    }

    VENC_CHN_ATTR_S attr{};
    attr.stVencAttr.enType = PT_JPEG;
    attr.stVencAttr.u32MaxPicWidth = config.size.width;
    attr.stVencAttr.u32MaxPicHeight = config.size.height;
    attr.stVencAttr.u32BufSize =
        std::max<CVI_U32>(1024U * 1024U, static_cast<CVI_U32>(config.size.width * config.size.height * 2U));
    attr.stVencAttr.bByFrame = CVI_TRUE;
    attr.stVencAttr.u32PicWidth = config.size.width;
    attr.stVencAttr.u32PicHeight = config.size.height;
    attr.stVencAttr.bEsBufQueueEn = CVI_FALSE;
    attr.stVencAttr.bIsoSendFrmEn = CVI_FALSE;
    attr.stVencAttr.stAttrJpege.enReceiveMode = VENC_PIC_RECEIVE_SINGLE;
    attr.stRcAttr.enRcMode = VENC_RC_MODE_MJPEGFIXQP;

    auto channel = create_channel(attr);
    if (!channel) {
        return std::unexpected(std::move(channel).error());
    }

    // Written at creation, not after `start`: the quality is a channel
    // property, and a caller should not have to encode one picture to set it.
    VENC_JPEG_PARAM_S jpeg{};
    if (auto ok = check_status("CVI_VENC_GetJpegParam", CVI_VENC_GetJpegParam(*channel, &jpeg)); !ok) {
        (void)CVI_VENC_DestroyChn(*channel);
        return std::unexpected(std::move(ok).error());
    }
    jpeg.u32Qfactor = std::clamp<std::uint32_t>(config.quality, 51, 99);
    if (auto ok = check_status("CVI_VENC_SetJpegParam", CVI_VENC_SetJpegParam(*channel, &jpeg)); !ok) {
        (void)CVI_VENC_DestroyChn(*channel);
        return std::unexpected(std::move(ok).error());
    }

    return JpegChannel{std::make_shared<const detail::ChannelState>(sys, *channel, Payload::jpeg)};
}

VideoChannel::VideoChannel(std::shared_ptr<const detail::ChannelState> state) noexcept : Channel{std::move(state)} {}

JpegChannel::JpegChannel(std::shared_ptr<const detail::ChannelState> state) noexcept : Channel{std::move(state)} {}

} // namespace cvi::venc
