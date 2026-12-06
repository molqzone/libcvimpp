#pragma once

#include <cvi/sys/status.hpp>
#include <cvi/sys/sys.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace cvi {

namespace detail {

/// One physical range mapped into this process. Opaque: the layout is an
/// implementation detail of the mapping, not something a frame or a caller
/// indexes into.
struct Mapping;

[[nodiscard]] std::expected<std::shared_ptr<const Mapping>, std::string> map_physical(
    const Sys& sys, PhysAddr phys, std::uint32_t size, Caching caching, std::shared_ptr<const void> owner);

[[nodiscard]] std::uint64_t mapping_phys(const Mapping& mapping) noexcept;
[[nodiscard]] std::span<std::byte> mapping_bytes(const Mapping& mapping) noexcept;

[[nodiscard]] std::expected<void, std::string> invalidate_cache(const Mapping& mapping, std::size_t offset,
                                                                std::size_t length);
[[nodiscard]] std::expected<void, std::string> flush_cache(const Mapping& mapping, std::size_t offset,
                                                           std::size_t length);

} // namespace detail

/// A CPU mapping of one physical range: a VB block, or the memory behind a
/// frame a module lent out (`CVI_SYS_Mmap` / `CVI_SYS_MmapCache`).
///
/// A shared handle: copies alias the same mapping, and the memory behind it
/// (plus SYS, plus whatever `owner` keeps alive) stays alive while any copy or
/// any `slice()` does. Mapping is kept by the caller that owns the physical
/// memory -- a VPSS channel reuses one mapping per recycled block instead of
/// mapping each frame.
///
/// The caching mode is part of the type: `flush()` / `invalidate()` exist only
/// on cached mappings, and the SDK's cache calls take the physical address and
/// the virtual address as two unrelated arguments -- here a mismatch cannot be
/// formed.
template <Caching C>
class IonBuffer {
public:
    [[nodiscard]] static std::expected<IonBuffer, std::string> map(const Sys& sys, PhysAddr phys, std::uint32_t size,
                                                                   std::shared_ptr<const void> owner = nullptr) {
        auto mapping = detail::map_physical(sys, phys, size, C, std::move(owner));
        if (!mapping) {
            return std::unexpected(std::move(mapping).error());
        }
        return IonBuffer{std::move(*mapping), 0, size};
    }

    IonBuffer(const IonBuffer&) = default;
    IonBuffer& operator=(const IonBuffer&) = default;
    ~IonBuffer() = default;

    [[nodiscard]] PhysAddr phys() const noexcept {
        return PhysAddr{detail::mapping_phys(*mapping_) + offset_};
    }

    [[nodiscard]] std::size_t size() const noexcept { return length_; }

    [[nodiscard]] std::span<std::byte> bytes() noexcept {
        return detail::mapping_bytes(*mapping_).subspan(offset_, length_);
    }
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept {
        return detail::mapping_bytes(*mapping_).subspan(offset_, length_);
    }

    /// The sub-range `[offset, offset + length)`, sharing this mapping's
    /// lifetime. `nullopt` when empty or out of range. Cache maintenance on a
    /// slice covers exactly that range.
    [[nodiscard]] std::optional<IonBuffer> slice(std::size_t offset, std::size_t length) const {
        if (length == 0 || offset > length_ || length > length_ - offset) {
            return std::nullopt;
        }
        return IonBuffer{mapping_, offset_ + offset, length};
    }

    /// Drop CPU-side cache lines, after a device wrote the memory.
    [[nodiscard]] std::expected<void, std::string> invalidate() const
        requires(C == Caching::cached) {
        return detail::invalidate_cache(*mapping_, offset_, length_);
    }

    /// Write CPU-side cache lines back, before a device reads the memory.
    [[nodiscard]] std::expected<void, std::string> flush() const
        requires(C == Caching::cached) {
        return detail::flush_cache(*mapping_, offset_, length_);
    }

private:
    IonBuffer(std::shared_ptr<const detail::Mapping> mapping, std::size_t offset, std::size_t length) noexcept
        : mapping_{std::move(mapping)}, offset_{offset}, length_{length} {}

    std::shared_ptr<const detail::Mapping> mapping_;
    std::size_t offset_{};
    std::size_t length_{};
};

using UncachedIon = IonBuffer<Caching::uncached>;
using CachedIon = IonBuffer<Caching::cached>;

} // namespace cvi
