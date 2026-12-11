#include <cvi/sys/status.hpp>
#include <cvi/sys/sys.hpp>

#include <cstddef>
#include <mutex>

#include <cvi_sys.h>
#include <cvi_vb.h>

namespace cvi {

namespace {

// One counter for the whole process. `CVI_SYS_Init`/`CVI_SYS_Exit` are not
// reference counted by the SDK, so they are counted here instead.
struct Registry {
    std::mutex mutex;
    std::size_t users = 0;
};

[[nodiscard]] Registry& registry() noexcept {
    static Registry instance;
    return instance;
}

} // namespace

struct Sys::Lifetime {
    Lifetime() = default;

    Lifetime(const Lifetime&) = delete;
    Lifetime& operator=(const Lifetime&) = delete;

    ~Lifetime() {
        Registry& state = registry();
        const std::scoped_lock lock{state.mutex};
        if (--state.users == 0) {
            if (const CVI_S32 status = CVI_SYS_Exit(); status != CVI_SUCCESS) {
                report_teardown_failure("CVI_SYS_Exit", status);
            }
        }
    }
};

Sys::Sys(std::shared_ptr<const Lifetime> lifetime) noexcept : lifetime_{std::move(lifetime)} {}

void force_shutdown() noexcept {
    // VB 先于 SYS：池子是从 SYS 的内存里划出来的。
    // VB before SYS: the pools are carved out of SYS's memory.
    (void)CVI_VB_Exit();
    (void)CVI_SYS_Exit();
    Registry& state = registry();
    const std::scoped_lock lock{state.mutex};
    state.users = 0;
}

std::expected<Sys, std::string> Sys::acquire() {
    Registry& state = registry();
    const std::scoped_lock lock{state.mutex};
    if (state.users == 0) {
        if (auto ok = check_status("CVI_SYS_Init", CVI_SYS_Init()); !ok) {
            return std::unexpected(std::move(ok).error());
        }
    }
    ++state.users;
    return Sys{std::make_shared<const Lifetime>()};
}

} // namespace cvi
