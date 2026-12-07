#pragma once

#include <cvi/sys/ion.hpp>
#include <cvi/sys/sys.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace cvi {

/// Reuses one CPU mapping per physical buffer.
///
/// VPSS output blocks come from the common VB pool and are recycled, so a
/// channel that maps per frame does an `mmap`/`munmap` pair per frame -- at
/// 180 fps that is the most expensive thing in the capture path. This keeps the
/// mapping and, on a hit, only invalidates the cache range for the block the
/// frame landed in.
///
/// A hit is only returned after `CVI_SYS_IonInvalidateCache` succeeds: the CPU
/// must not read lines the device has since overwritten. Dropping an entry (or
/// the cache itself) does not unmap a buffer that a live `IonBuffer` still
/// refers to -- the mapping is shared, not owned here.
class MappingCache {
public:
    /// 16 entries: a VPSS channel's depth plus the encoder's pool, with room to
    /// spare. An evicted entry is only dropped, never waited on.
    static constexpr std::size_t default_capacity = 16;

    [[nodiscard]] static std::shared_ptr<MappingCache> create(std::size_t capacity = default_capacity);

    /// A cached mapping of `[phys, phys + size)`, reusing an existing one.
    /// `owner` keeps this frame's memory alive and is not shared between
    /// frames, so a held frame never blocks the next one's block.
    [[nodiscard]] std::expected<CachedIon, std::string>
        cached(const Sys& sys, PhysAddr phys, std::uint32_t size, std::shared_ptr<const void> owner) const;

    /// Entries currently held.
    [[nodiscard]] std::size_t size() const noexcept;

private:
    struct State;

    explicit MappingCache(std::shared_ptr<State> state) noexcept;

    std::shared_ptr<State> state_;
};

} // namespace cvi
