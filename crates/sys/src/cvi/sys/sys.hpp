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

/// 进程即将退出时强制归还 SYS/VB。
///
/// 正常路径下 `CVI_SYS_Exit`/`CVI_VB_Exit` 由最后一个句柄的析构触发。但进程若用
/// `std::_Exit()` 退出（为了不跑静态析构、避免和其它线程抢堆），那些析构不会执行，
/// 内核里的 VB 缓冲池就一直没被归还；下一次启动走到 `isp_mgr_buf_init` 会直接段错误
/// （实测 `isp_mgr_buf.c:139`），而且只有重启板子才恢复。
/// 这里提供一次显式归还：只在退出路径上调用，忽略返回值——此时已经没人再能处理错误。
/// Force the SYS/VB teardown on process exit.
///
/// On the normal path `CVI_SYS_Exit`/`CVI_VB_Exit` run from the last handle's
/// destructor.  A process that leaves through `std::_Exit()` (so the static destructors
/// do not race the other threads over the heap) skips them, the kernel keeps the VB
/// pool, and the next start segfaults inside `isp_mgr_buf_init` (measured,
/// `isp_mgr_buf.c:139`) until the board is power-cycled.  This releases it explicitly;
/// call it only on the exit path, and ignore the status -- nothing is left to handle it.
void force_shutdown() noexcept;

} // namespace cvi
