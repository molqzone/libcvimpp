#pragma once

#include <cvi/sys/module.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace cvi {

/// Bus address inside CMM. A newtype, not a validated type: it only keeps
/// physical addresses from being mixed up with sizes or offsets.
enum class PhysAddr : std::uint64_t {};

/// Whether a CPU mapping goes through the data cache. Only cached mappings
/// need (and have) explicit flush/invalidate.
enum class Caching : std::uint8_t { uncached, cached };

/// Proof that `CVI_SYS_Init` has succeeded and SYS stays initialized.
///
/// Every other facility of this library takes a `Sys`, so "module used before
/// SYS init" cannot be written. SYS is deinitialized when the last `Sys` is
/// gone; acquisition and release are serialized, so a release racing a fresh
/// `acquire()` cannot deinit a SYS that was just handed out.
///
/// A shared handle: copies share one lifetime. There is no move constructor
/// (moves copy), so no `Sys` is ever empty.
class Sys {
public:
    [[nodiscard]] static std::expected<Sys, std::string> acquire();

    Sys(const Sys&) = default;
    Sys& operator=(const Sys&) = default;
    ~Sys() = default;

private:
    struct Lifetime;

    explicit Sys(std::shared_ptr<const Lifetime> lifetime) noexcept;

    std::shared_ptr<const Lifetime> lifetime_;
};

} // namespace cvi
