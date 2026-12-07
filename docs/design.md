# Design notes

Why the library looks the way it does. The API itself is in the headers; this is
the reasoning and the measurements that back it.

## The rules

1. **Lifetimes are references, not declaration order.** `Endpoint` carries a
   keepalive, so a `Link` cannot outlive either end of what it binds; `vi::Vi`
   holds the VB floorplan, `Group` holds `Sys`. Destroying a `Capture` releases
   the same graph whatever order its members are written in.
2. **State is a shared handle, not a pimpl.** `Sys`, `VbPools`, `IonBuffer`,
   `Link`, `Frame` are `shared_ptr<const State>`-backed and copyable, and have no
   move constructor, so no handle is ever empty.
3. **A factory is `std::expected<T, std::string>`.** `Sys::acquire`,
   `VbPools::create`, `Link::create` either produce a working object or an error.
   Nothing is half-built.
4. **Errors carry the call.** `check_status("CVI_VB_Init", rc)` renders
   `CVI_VB_Init: CVI_ID_SYS/0x04 EN_ERR_SYS_NOTREADY (0xC0028010)` — the packed
   `CVI_DEF_ERR` word is decoded in exactly one place (`status.cpp`).
5. **Invalid states cannot be built.** `Timeout` only exists as
   `forever()`/`poll()`/`after()`, `PixelFormat` is parsed through
   `format_from_sdk`, and a `Frame` can only come from `sdk::adopt`.
6. **Caching is part of the type.** `IonBuffer<Caching::cached>` has
   `flush()`/`invalidate()`; `IonBuffer<Caching::uncached>` does not compile if
   you call them.
7. **Doc comments carry the hardware.** The VB floorplan's two-pool constraint,
   why `CVI_VB_GetBlock` is not wrapped, why `Frame` keeps `u64PTS`.

Vendor headers appear only in `sdk.hpp` (interop) and in `.cpp` files. A consumer
writes `#include <cvi/sys/vb.hpp>` and never includes `cvi_sys.h`.

## Toolchain

The headers use `<format>` and `<expected>`, so the compiler has to be GCC 15+ or
Clang 17+. The Buildroot 12.2 staging sysroot this project used before has
`<expected>` but no `<format>`.

The sysroot is the board's own Debian rootfs: it is what the board actually runs,
so the libstdc++ ABI is the real one. `cmake/toolchains/riscv64-gcc15.cmake`
takes it from `CVIMPP_TARGET_SYSROOT`, and GCC 15 itself from
`GUIDANCE_CROSS_PREFIX`; neither has a default, because a path that only exists
on one machine fails as "gcc: not found" somewhere else.

## Old API to new API

| old | new |
| --- | --- |
| `Context::Create(ContextConfig)` | `Sys::acquire()` + `VbPools::create()` (VI/ISP move to their own crates) |
| `Status{int}` + `IsFrameDropped()` | `std::string` with the call name; a dropped frame is `nullopt` |
| `Capture::Pop(Frame&)` | `vpss::Channel::receive(Timeout)` → `expected<optional<Frame>>` |
| `Context::Create` (VI+ISP+VB) | `camera::Capture::open` (SYS+VB+VI+ISP+VPSS+Link) |
| `Encoder::Create(Context&)` | `Capture::encode(...)` — the pipeline is the argument |
| `Encoder::Create` + `Push` + `Consume(cb)` | `venc::VideoChannel::create` + `Encoding::send` + `Channel::receive` → `Stream` |
| `EncodedAccessUnitView` (borrowed, callback only) | `Stream` (a handle; the buffer lives while any copy does) |
| `Encoder::Channel()` | `Channel::sdk_id()` |
| `Frame` (move-only, borrow slot) | `Frame` (shared handle, per-plane phys/stride/length) |
| `Frame::Data()` + `Length()` | `Frame::planes()`; `Length()` no longer implies contiguity |
| nothing | `FrameMeta::pts_us` (`u64PTS`), `time_ref`, and `SdkExtras` for the fields the SDK round-trips |
| `CVIMPP_LOG_LEVEL` macros | `status.cpp` only; a library with no sink |
| `CVI_SYS_Bind` + a `vi_bound` bool | `Link` handle with a process registry |

## Measured on the board

2026-12-06, kernel `5.10.4-20241014-4+`, camera application stopped.

| step | result |
| --- | --- |
| `Sys::acquire()` + `VbPools::create(2 pools)` | accepted; `cvi_sys_vb_layout` exits 0 |
| `vpss::Group::create` (640x480 NV21, crop) | group 0 created; `receive` → `nullopt` on timeout |
| `venc::VideoChannel::create(chn 0)` | **blocks**, not even after 75 s |
| `vi::Vi::open` with no VB floorplan | `vi_sdk_enable_chn` ENOMEM, then SIGSEGV |
| `vi::Vi::open` with one | streams 640x480 NV21 at 180 fps, exit 0 |
| `CVI_VENC_CreateChn(chn 1)` | `CVI_ID_VENC/0x04 EN_ERR_NOT_SUPPORT (0xC0078008)` |
| `CVI_VENC_GetChnAttr(255)` | bare `-1` — this is what fixed the status decoder |
| `CVI_VENC_SendFrame` at 180 fps into a 30 fps channel | `0xC0078041`, `CVI_ERR_VENC_FRC_NO_ENC`: frame-rate control dropping a frame, not an error |
| `CVI_VB_SetConfig` on an initialized floorplan | returns success and changes nothing |

The blocking case is why `VideoChannel::create` documents the VI/ISP precondition
instead of guessing: the vendor call hangs rather than returning an error, and
nothing in userspace can tell.

`cvi_probe` is read-only on purpose: it is safe to run while the application owns
the pipeline. Anything that calls `Sys::acquire()`, `VbPools::create()` or
creates a group/channel is not — `CVI_VB_*` is a kernel-global floorplan, and
tearing it down stops every camera in the system.

## No module leases above `Sys`

`CVI_VPSS_Init` does not exist on this release, and `CVI_VENC_Init` is not
exported by `libvenc.a` at all (`nm` shows no such symbol). So there is no `Vpss`
or `Venc` module handle: groups and channels take a `Sys` directly. `Sys` is the
only module with an Init/Deinit pair here, and it is reference counted.
