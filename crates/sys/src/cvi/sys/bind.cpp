#include <cvi/sys/bind.hpp>
#include <cvi/sys/status.hpp>

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include <cvi_sys.h>

namespace cvi {

namespace {

[[nodiscard]] MMF_CHN_S to_sdk(Endpoint endpoint) noexcept {
    MMF_CHN_S chn{};
    chn.enModId = static_cast<MOD_ID_E>(std::to_underlying(endpoint.module));
    chn.s32DevId = endpoint.device;
    chn.s32ChnId = endpoint.channel;
    return chn;
}

// Bindings this process holds, so a second `create` for the same pair hands out
// the live handle instead of a second owner that would unbind under the first.
struct Registry {
    std::mutex mutex;
    std::vector<std::weak_ptr<const detail::Binding>> live;
};

[[nodiscard]] Registry& registry() noexcept {
    static Registry instance;
    return instance;
}

} // namespace

namespace detail {

struct Binding {
    Binding(const Sys& sys_in, Endpoint source_in, Endpoint sink_in)
        : sys{sys_in}, source_endpoint{source_in}, sink_endpoint{sink_in} {}

    Binding(const Binding&) = delete;
    Binding& operator=(const Binding&) = delete;

    ~Binding() {
        MMF_CHN_S source = to_sdk(source_endpoint);
        MMF_CHN_S sink = to_sdk(sink_endpoint);
        if (const CVI_S32 status = CVI_SYS_UnBind(&source, &sink); status != CVI_SUCCESS) {
            report_teardown_failure("CVI_SYS_UnBind", status);
        }
    }

    Sys sys; // SYS outlives every binding
    Endpoint source_endpoint;
    Endpoint sink_endpoint;
};

} // namespace detail

Link::Link(std::shared_ptr<const detail::Binding> binding) noexcept : binding_{std::move(binding)} {}

std::expected<Link, std::string> Link::create(const Sys& sys, Endpoint source, Endpoint sink) {
    Registry& state = registry();
    const std::scoped_lock lock{state.mutex};

    for (auto it = state.live.begin(); it != state.live.end();) {
        const std::shared_ptr<const detail::Binding> existing = it->lock();
        if (existing == nullptr) {
            it = state.live.erase(it);
            continue;
        }
        if (existing->source_endpoint == source && existing->sink_endpoint == sink) {
            return Link{existing};
        }
        ++it;
    }

    MMF_CHN_S source_chn = to_sdk(source);
    MMF_CHN_S sink_chn = to_sdk(sink);
    if (auto ok = check_status("CVI_SYS_Bind", CVI_SYS_Bind(&source_chn, &sink_chn)); !ok) {
        return std::unexpected(std::move(ok).error());
    }

    const auto binding = std::make_shared<const detail::Binding>(sys, source, sink);
    state.live.push_back(binding);
    return Link{binding};
}

Endpoint Link::source() const noexcept { return binding_ != nullptr ? binding_->source_endpoint : Endpoint{}; }

Endpoint Link::sink() const noexcept { return binding_ != nullptr ? binding_->sink_endpoint : Endpoint{}; }

} // namespace cvi
