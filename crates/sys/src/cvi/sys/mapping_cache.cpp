#include <cvi/sys/mapping_cache.hpp>
#include <cvi/sys/status.hpp>

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace cvi {

struct MappingCache::State {
    explicit State(std::size_t capacity_in) : capacity{capacity_in == 0 ? std::size_t{1} : capacity_in} {}

    std::mutex mutex;
    std::size_t capacity;
    std::vector<std::shared_ptr<const detail::Mapping>> entries;
    std::size_t cursor = 0;
};

MappingCache::MappingCache(std::shared_ptr<State> state) noexcept : state_{std::move(state)} {}

std::shared_ptr<MappingCache> MappingCache::create(std::size_t capacity) {
    return std::shared_ptr<MappingCache>{new MappingCache{std::make_shared<State>(capacity)}};
}

std::expected<CachedIon, std::string> MappingCache::cached(const Sys& sys, PhysAddr phys, std::uint32_t size,
                                                           std::shared_ptr<const void> owner) const {
    const std::scoped_lock lock{state_->mutex};

    for (const auto& entry : state_->entries) {
        if (entry != nullptr && detail::mapping_phys(*entry) == std::to_underlying(phys) &&
            detail::mapping_bytes(*entry).size() == size) {
            // The block was recycled: the device wrote it since we last looked.
            if (auto ok = detail::invalidate_cache(*entry, 0, size); !ok) {
                return std::unexpected(std::move(ok).error());
            }
            return CachedIon{entry, std::move(owner), 0, size};
        }
    }

    auto mapped = detail::map_physical(sys, phys, size, Caching::cached);
    if (!mapped) {
        return std::unexpected(std::move(mapped).error());
    }

    if (state_->entries.size() < state_->capacity) {
        state_->entries.push_back(*mapped);
    } else {
        state_->entries[state_->cursor] = *mapped;
        state_->cursor = (state_->cursor + 1U) % state_->capacity;
    }
    return CachedIon{std::move(*mapped), std::move(owner), 0, size};
}

std::size_t MappingCache::size() const noexcept {
    const std::scoped_lock lock{state_->mutex};
    return state_->entries.size();
}

} // namespace cvi
