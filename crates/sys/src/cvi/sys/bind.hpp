#pragma once

#include <cvi/sys/module.hpp>
#include <cvi/sys/sys.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace cvi {

/// One module channel as a bind endpoint (`MMF_CHN_S`).
///
/// `keep` is what makes a `Link` safe without anyone remembering an order: the
/// binding holds a reference to both ends, so neither can be destroyed while the
/// link exists. Without it, "unbind before destroying the channel" would be a
/// convention, and violating it fails inside the SDK instead of at compile time.
///
/// Identity is `(module, device, channel)`; the keepalive is not part of it.
struct Endpoint {
    Module module;
    std::int32_t device = 0;
    std::int32_t channel = 0;
    std::shared_ptr<const void> keep;

    friend bool operator==(const Endpoint& a, const Endpoint& b) noexcept {
        return a.module == b.module && a.device == b.device && a.channel == b.channel;
    }
};

namespace detail {
struct Binding;
} // namespace detail

/// A data-flow binding `source -> sink` (`CVI_SYS_Bind` / `CVI_SYS_UnBind`).
///
/// A shared handle: the binding exists while any copy does. The SDK treats a
/// repeated bind of the same pair as success and a single unbind removes it,
/// so two independent owners of one binding would tear it down under each
/// other. `create` therefore returns the live handle when this process already
/// holds that binding.
class Link {
public:
    [[nodiscard]] static std::expected<Link, std::string>
        create(const Sys& sys, Endpoint source, Endpoint sink);

    Link(const Link&) = default;
    Link& operator=(const Link&) = default;
    ~Link() = default;

    [[nodiscard]] Endpoint source() const noexcept;
    [[nodiscard]] Endpoint sink() const noexcept;

    [[nodiscard]] bool same_binding(const Link& other) const noexcept {
        return binding_ == other.binding_;
    }

private:
    explicit Link(std::shared_ptr<const detail::Binding> binding) noexcept;

    std::shared_ptr<const detail::Binding> binding_;
};

} // namespace cvi
