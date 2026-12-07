#include <cvi/sys/status.hpp>
#include <cvi/sys/vb.hpp>

#include <format>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <cvi_vb.h>

namespace cvi {

namespace {

// VB is a kernel-global floorplan but `CVI_VB_SetConfig` on an initialized set
// only logs "has already inited, set_config cmd has no effect" and returns
// success, so a second `create` would silently keep the first layout. One
// process-local flag turns that into an error.
std::mutex g_mutex;
bool g_live = false;

[[nodiscard]] constexpr VB_REMAP_MODE_E to_sdk(Caching caching) noexcept {
    return caching == Caching::cached ? VB_REMAP_MODE_CACHED : VB_REMAP_MODE_NOCACHE;
}

} // namespace

struct VbPools::State {
    State(const Sys& sys_in, std::vector<VbPool> pools_in) : sys{sys_in}, pools{std::move(pools_in)} {}

    ~State() {
        if (const CVI_S32 status = CVI_VB_Exit(); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_VB_Exit", status);
        }
        const std::scoped_lock lock{g_mutex};
        g_live = false;
    }

    Sys sys; // SYS outlives VB
    std::vector<VbPool> pools;
};

VbPools::VbPools(std::shared_ptr<const State> state) noexcept : state_{std::move(state)} {}

std::expected<VbPools, std::string> VbPools::create(const Sys& sys, std::span<const VbPool> pools) {
    if (pools.empty()) {
        return std::unexpected(std::string{"CVI_VB_SetConfig: empty floorplan"});
    }
    if (pools.size() > max_pools) {
        return std::unexpected(std::format("CVI_VB_SetConfig: floorplan of {} pools (allowed: 1..{})",
                                          pools.size(), max_pools));
    }

    {
        const std::scoped_lock lock{g_mutex};
        if (g_live) {
            return std::unexpected(std::string{
                "CVI_VB_SetConfig: a floorplan is already live in this process"});
        }
    }

    VB_CONFIG_S config{};
    config.u32MaxPoolCnt = static_cast<CVI_U32>(pools.size());
    for (std::size_t index = 0; index < pools.size(); ++index) {
        config.astCommPool[index].u32BlkSize = pools[index].block_size;
        config.astCommPool[index].u32BlkCnt = pools[index].block_count;
        config.astCommPool[index].enRemapMode = to_sdk(pools[index].caching);
    }

    if (auto ok = check_status("CVI_VB_SetConfig", CVI_VB_SetConfig(&config)); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    // `CVI_VB_SetConfig` only records the floorplan; a failure here is the one
    // place where "the pools do not fit in the ION heap" surfaces, so it is
    // reported with the call name rather than as a bare code.
    if (auto ok = check_status("CVI_VB_Init", CVI_VB_Init()); !ok) {
        return std::unexpected(std::move(ok).error());
    }
    {
        const std::scoped_lock lock{g_mutex};
        g_live = true;
    }
    return VbPools{std::make_shared<const State>(sys, std::vector<VbPool>{pools.begin(), pools.end()})};
}

std::span<const VbPool> VbPools::pools() const noexcept {
    return state_ != nullptr ? std::span<const VbPool>{state_->pools} : std::span<const VbPool>{};
}

} // namespace cvi
