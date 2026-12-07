#pragma once

#include <cvi/sys/sys.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>

namespace cvi {

/// One pool of the VB floorplan (`VB_POOL_CONFIG_S`).
struct VbPool {
    std::uint32_t block_size;
    std::uint32_t block_count;
    Caching caching = Caching::cached;

    friend constexpr bool operator==(VbPool, VbPool) = default;
};

/// The VB floorplan (`CVI_VB_SetConfig` + `CVI_VB_Init`, one step; `CVI_VB_Exit`
/// with the last handle). At most one floorplan per process: the SDK rejects
/// reconfiguring an initialized set.
///
/// What the floorplan has to look like is a property of the board, not of this
/// library: the vendor ION heap is small, and the layout the vendor sample
/// builds -- one sensor-sized pool plus one 1280x720 NV12 pool for the encoder
/// -- is what fits. A larger one fails inside `CVI_VB_Init` with ENOMEM, and
/// that failure is reported as it comes, with the call name attached.
///
/// No `acquire`: the modules draw blocks from this floorplan themselves. A
/// caller that hands blocks to a module would use `CVI_VB_GetBlock`, and
/// nothing in this library does. `CVI_VB_InquireUserCnt`, the only way to
/// diagnose exhaustion, is not wrapped either -- the failing `CVI_VB_Init`
/// return code is the whole diagnosis available.
class VbPools {
public:
    /// `VB_MAX_COMM_POOLS` on this release.
    static constexpr std::size_t max_pools = 16;

    [[nodiscard]] static std::expected<VbPools, std::string>
        create(const Sys& sys, std::span<const VbPool> pools);

    VbPools(const VbPools&) = default;
    VbPools& operator=(const VbPools&) = default;
    ~VbPools() = default;

    [[nodiscard]] std::span<const VbPool> pools() const noexcept;

private:
    struct State;

    explicit VbPools(std::shared_ptr<const State> state) noexcept;

    std::shared_ptr<const State> state_;
};

} // namespace cvi
