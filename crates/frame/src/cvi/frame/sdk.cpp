#include <cvi/frame/sdk.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <utility>

#include <linux/cvi_comm_video.h>

namespace cvi::sdk {

namespace {

constexpr std::size_t k_max_planes = 3;

[[nodiscard]] std::string rejected(std::string_view detail) {
    return std::format("VIDEO_FRAME_S: {}", detail);
}

} // namespace

std::expected<Frame, std::string> FrameAccess::adopt(const Sys& sys, const VIDEO_FRAME_INFO_S& info,
                                                     std::shared_ptr<const void> owner,
                                                     std::shared_ptr<const MappingCache> mappings) {
    const VIDEO_FRAME_S& frame = info.stVFrame;

    const auto format = format_from_sdk(static_cast<std::uint32_t>(frame.enPixelFormat));
    if (!format) {
        return std::unexpected(rejected("pixel format this build does not name"));
    }
    const auto specs = planes_of(*format);
    if (!specs || specs->empty()) {
        return std::unexpected(rejected(std::format("no layout for {}", to_string(*format))));
    }
    if (specs->size() > k_max_planes) {
        return std::unexpected(rejected("more planes than the SDK struct carries"));
    }
    if (frame.u32Width == 0 || frame.u32Height == 0) {
        return std::unexpected(rejected("zero picture size"));
    }

    Frame result{sys, std::move(owner), std::move(mappings)};
    result.format_ = *format;
    result.width_ = frame.u32Width;
    result.height_ = frame.u32Height;
    result.plane_count_ = static_cast<std::uint8_t>(specs->size());

    for (std::size_t index = 0; index < specs->size(); ++index) {
        const PlaneSpec& spec = (*specs)[index];
        const std::uint64_t phys = frame.u64PhyAddr[index];
        const std::uint32_t stride = frame.u32Stride[index];
        const std::uint32_t bytes = frame.u32Length[index];
        if (phys == 0 || stride == 0 || bytes == 0) {
            // A plane the struct claims without memory behind it: the frame is
            // not describable, and returning a half-filled one would push the
            // problem into every consumer.
            return std::unexpected(rejected(std::format("plane {} has no memory", index)));
        }
        result.planes_[index] = Plane{
            .phys = PhysAddr{phys},
            .stride_bytes = stride,
            .rows = (frame.u32Height + spec.row_subsample - 1U) / spec.row_subsample,
            .bytes = bytes,
        };
    }

    result.meta_.pts_us = frame.u64PTS;
    result.meta_.time_ref = frame.u32TimeRef;

    result.sdk_.bayer_format = static_cast<std::uint32_t>(frame.enBayerFormat);
    result.sdk_.video_format = static_cast<std::uint32_t>(frame.enVideoFormat);
    result.sdk_.compress_mode = static_cast<std::uint32_t>(frame.enCompressMode);
    result.sdk_.dynamic_range = static_cast<std::uint32_t>(frame.enDynamicRange);
    result.sdk_.color_gamut = static_cast<std::uint32_t>(frame.enColorGamut);
    result.sdk_.frame_flag = frame.u32FrameFlag;
    result.sdk_.private_data = reinterpret_cast<std::uintptr_t>(frame.pPrivateData);

    return result;
}

VIDEO_FRAME_INFO_S FrameAccess::to_sdk_info(const Frame& frame) noexcept {
    VIDEO_FRAME_INFO_S info{};
    VIDEO_FRAME_S& out = info.stVFrame;

    out.u32Width = frame.width();
    out.u32Height = frame.height();
    out.enPixelFormat = static_cast<PIXEL_FORMAT_E>(std::to_underlying(frame.format()));
    out.enBayerFormat = static_cast<BAYER_FORMAT_E>(frame.sdk_.bayer_format);
    out.enVideoFormat = static_cast<VIDEO_FORMAT_E>(frame.sdk_.video_format);
    out.enCompressMode = static_cast<COMPRESS_MODE_E>(frame.sdk_.compress_mode);
    out.enDynamicRange = static_cast<DYNAMIC_RANGE_E>(frame.sdk_.dynamic_range);
    out.enColorGamut = static_cast<COLOR_GAMUT_E>(frame.sdk_.color_gamut);

    for (std::size_t index = 0; index < frame.planes().size(); ++index) {
        const Plane& plane = frame.planes()[index];
        out.u64PhyAddr[index] = std::to_underlying(plane.phys);
        out.u32Stride[index] = plane.stride_bytes;
        out.u32Length[index] = plane.bytes;
    }

    out.u64PTS = frame.meta().pts_us;
    out.u32TimeRef = frame.meta().time_ref;
    out.u32FrameFlag = frame.sdk_.frame_flag;
    out.pPrivateData = reinterpret_cast<void*>(static_cast<std::uintptr_t>(frame.sdk_.private_data));
    return info;
}

VIDEO_FRAME_INFO_S to_sdk_info(const Frame& frame) noexcept { return FrameAccess::to_sdk_info(frame); }

std::expected<Frame, std::string> adopt(const Sys& sys, const VIDEO_FRAME_INFO_S& info,
                                        std::shared_ptr<const void> owner,
                                        std::shared_ptr<const MappingCache> mappings) {
    return FrameAccess::adopt(sys, info, std::move(owner), std::move(mappings));
}

} // namespace cvi::sdk
