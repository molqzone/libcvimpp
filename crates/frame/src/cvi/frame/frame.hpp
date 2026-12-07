#pragma once

#include <cvi/frame/format.hpp>
#include <cvi/sys/ion.hpp>
#include <cvi/sys/mapping_cache.hpp>
#include <cvi/sys/sys.hpp>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cvi {

/// One plane as it sits in physical memory.
struct Plane {
    PhysAddr phys;
    std::uint32_t stride_bytes;
    std::uint32_t rows;
    std::uint32_t bytes;

    friend constexpr bool operator==(const Plane&, const Plane&) = default;
};

/// Per-frame annotations that travel with the pixels (`VIDEO_FRAME_S`).
///
/// `pts_us` is the vendor's own frame timestamp. It used to be dropped here,
/// which left callers stamping frames from their own clock: a different source
/// with no relation to when the sensor actually exposed. It is carried now.
struct FrameMeta {
    std::uint64_t pts_us = 0;   // `u64PTS`, microseconds
    std::uint32_t time_ref = 0; // `u32TimeRef`, the producer's frame counter
    std::uint64_t sequence = 0; // assigned by this library, per producer

    friend bool operator==(const FrameMeta&, const FrameMeta&) = default;
};

namespace sdk {
class FrameAccess;
} // namespace sdk

/// An image in physical memory, as modules consume and produce them
/// (`VIDEO_FRAME_S`).
///
/// A shared handle: copies alias the same pixels, which stay mapped (and, for
/// frames lent by a module, un-returned) while any copy does. The planes are
/// described one by one -- each with its own physical address, stride and
/// length -- so a frame is never assumed to be one contiguous run.
class Frame {
public:
    Frame(const Frame&) = default;
    Frame& operator=(const Frame&) = default;
    ~Frame() = default;

    [[nodiscard]] PixelFormat format() const noexcept { return format_; }
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] std::span<const Plane> planes() const noexcept { return std::span{planes_}.first(plane_count_); }
    [[nodiscard]] const FrameMeta& meta() const noexcept { return meta_; }

    /// The same pixels with different annotations.
    [[nodiscard]] Frame with_meta(const FrameMeta& meta) const {
        Frame copy = *this;
        copy.meta_ = meta;
        return copy;
    }

    /// CPU views of the planes, one per plane.
    ///
    /// A cached view goes through the producing channel's `MappingCache` when
    /// the frame has one, so a recycled block is mapped once and only its cache
    /// range is invalidated per frame.
    template <Caching V>
    [[nodiscard]] std::expected<std::vector<IonBuffer<V>>, std::string> map_planes() const {
        std::vector<IonBuffer<V>> views;
        views.reserve(plane_count_);
        for (const Plane& plane : planes()) {
            if constexpr (V == Caching::cached) {
                if (mappings_ != nullptr) {
                    auto mapped = mappings_->cached(sys_, plane.phys, plane.bytes, owner_);
                    if (!mapped) {
                        return std::unexpected(std::move(mapped).error());
                    }
                    views.push_back(std::move(*mapped));
                    continue;
                }
            }
            auto mapped = IonBuffer<V>::map(sys_, plane.phys, plane.bytes, owner_);
            if (!mapped) {
                return std::unexpected(std::move(mapped).error());
            }
            views.push_back(std::move(*mapped));
        }
        return views;
    }

private:
    friend class sdk::FrameAccess;

    /// Fields `VIDEO_FRAME_S` round-trips but user code has no business with;
    /// `sdk::to_sdk_info` restores them verbatim, because a module that gets a
    /// frame back with one of these zeroed behaves differently from one that
    /// gets the frame it handed out.
    struct SdkExtras {
        std::uint32_t bayer_format = 0;
        std::uint32_t video_format = 0;
        std::uint32_t compress_mode = 0;
        std::uint32_t dynamic_range = 0;
        std::uint32_t color_gamut = 0;
        std::uint32_t frame_flag = 0;
        std::uint64_t private_data = 0;
    };

    Frame(Sys sys, std::shared_ptr<const void> owner, std::shared_ptr<const MappingCache> mappings)
        : sys_{std::move(sys)}, owner_{std::move(owner)}, mappings_{std::move(mappings)} {}

    Sys sys_; // keeps SYS up for `map_planes`
    PixelFormat format_ = PixelFormat::rgb888;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::array<Plane, 3> planes_{};
    std::uint8_t plane_count_ = 0;
    FrameMeta meta_;
    SdkExtras sdk_;
    std::shared_ptr<const void> owner_;             // returns a lent frame to its module
    std::shared_ptr<const MappingCache> mappings_; // reusable mappings of the producer
};

} // namespace cvi
