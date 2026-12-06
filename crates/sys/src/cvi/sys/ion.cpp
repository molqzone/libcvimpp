#include <cvi/sys/ion.hpp>
#include <cvi/sys/status.hpp>

#include <array>
#include <cstdio>
#include <string>
#include <utility>

#include <cvi_sys.h>

namespace cvi::detail {

struct Mapping {
    Mapping(PhysAddr phys_in, void* base_in, std::uint32_t size_in, const Sys& sys_in,
            std::shared_ptr<const void> owner_in)
        : phys{phys_in}, base{base_in}, size{size_in}, sys{sys_in}, owner{std::move(owner_in)} {}

    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;

    ~Mapping() {
        if (const CVI_S32 status = CVI_SYS_Munmap(base, size); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_SYS_Munmap", status);
        }
    }

    PhysAddr phys;
    void* base;
    std::uint32_t size;
    Sys sys;                            // SYS outlives the mapping
    std::shared_ptr<const void> owner;  // keeps the physical memory allocated
};

namespace {

[[nodiscard]] std::string describe_range(PhysAddr phys, std::uint32_t size) {
    std::array<char, 48> buffer{};
    const int written = std::snprintf(buffer.data(), buffer.size(), "0x%llX+0x%X",
                                      static_cast<unsigned long long>(std::to_underlying(phys)), size);
    return std::string{buffer.data(), written > 0 ? static_cast<std::size_t>(written) : 0U};
}

[[nodiscard]] std::string mmap_failed(PhysAddr phys, std::uint32_t size) {
    return "CVI_SYS_Mmap: NULL for " + describe_range(phys, size);
}

} // namespace

std::expected<std::shared_ptr<const Mapping>, std::string> map_physical(const Sys& sys, PhysAddr phys,
                                                                        std::uint32_t size, Caching caching,
                                                                        std::shared_ptr<const void> owner) {
    if (size == 0) {
        return std::unexpected(mmap_failed(phys, size));
    }
    void* const base = caching == Caching::cached ? CVI_SYS_MmapCache(std::to_underlying(phys), size)
                                                  : CVI_SYS_Mmap(std::to_underlying(phys), size);
    if (base == nullptr) {
        return std::unexpected(mmap_failed(phys, size));
    }
    return std::make_shared<const Mapping>(phys, base, size, sys, std::move(owner));
}

std::uint64_t mapping_phys(const Mapping& mapping) noexcept { return std::to_underlying(mapping.phys); }

std::span<std::byte> mapping_bytes(const Mapping& mapping) noexcept {
    return {static_cast<std::byte*>(mapping.base), mapping.size};
}

std::expected<void, std::string> invalidate_cache(const Mapping& mapping, std::size_t offset, std::size_t length) {
    auto* const base = static_cast<std::byte*>(mapping.base) + offset;
    return check_status("CVI_SYS_IonInvalidateCache",
                        CVI_SYS_IonInvalidateCache(mapping_phys(mapping) + offset, base,
                                                   static_cast<CVI_U32>(length)));
}

std::expected<void, std::string> flush_cache(const Mapping& mapping, std::size_t offset, std::size_t length) {
    auto* const base = static_cast<std::byte*>(mapping.base) + offset;
    return check_status("CVI_SYS_IonFlushCache",
                        CVI_SYS_IonFlushCache(mapping_phys(mapping) + offset, base, static_cast<CVI_U32>(length)));
}

} // namespace cvi::detail
