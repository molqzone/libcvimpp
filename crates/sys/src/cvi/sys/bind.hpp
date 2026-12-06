#pragma once

#include <cvi/sys/module.hpp>
#include <cvi/sys/sys.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace cvi {

/// One module channel as a bind endpoint (`MMF_CHN_S`). A plain address, not
/// evidence that the channel exists.
struct Endpoint {
    Module module;
    std::int32_t device = 0;
    std::int32_t channel = 0;

    friend constexpr bool operator==(Endpoint, Endpoint) = default;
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
