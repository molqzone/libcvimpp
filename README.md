# libcvimpp, libaxera style

A refactor branch: the same CVI MPI on the SG200x, wrapped the way
[libaxera](https://github.com/Blackjack200/libaxera) wraps the AX650 MSP SDK.

The old tree (`src/`, `include/`) is gone from this branch; it is still on
`main` in [`libcvimpp`](https://github.com/). `git diff main` is the whole
comparison.

## Layout

```
crates/
  sys/    cvi_sys     CVI_SYS_Init/Exit, VB floorplan, Ion mapping, Bind
    src/cvi/sys/{module,status,timeout,sys,vb,ion,bind}.hpp
  frame/  cvi_frame   PIXEL_FORMAT_E, VIDEO_FRAME_S as a value
    src/cvi/frame/{format,frame,sdk}.hpp
cmake/
  cvi.cmake         the vendor middleware as one `cvi::mpi` target
  crate-utils.cmake `crate(NAME .. TYPE ..)` with src/tests/examples discovery
```

Headers are public by convention: `crates/<c>/src/**` is the crate body, and a
consumer writes `#include <cvi/sys/vb.hpp>`. Vendor headers appear only in
`sdk.hpp` (interop) and in `.cpp` files.

## The six rules this follows

1. **State is a shared handle, not a pimpl.** `Sys`, `VbPools`, `IonBuffer`,
   `Link`, `Frame` are `shared_ptr<const State>`-backed, copyable, and there is
   no move constructor, so no handle is ever empty.
2. **A factory is `std::expected<T, std::string>`.** `Sys::acquire`,
   `VbPools::create`, `Link::create` either produce a working object or an
   error. Nothing is half-built.
3. **Errors carry the call.** `check_status("CVI_VB_Init", rc)` renders
   `CVI_VB_Init: CVI_ID_SYS/0x04 EN_ERR_SYS_NOTREADY (0xC0028010)` -- the packed
   `CVI_DEF_ERR` word decoded in exactly one place (`status.cpp`).
4. **Invalid states cannot be built.** `Partition` has no analogue yet, but
   `Timeout` only exists as `forever()`/`poll()`/`after()`, `PixelFormat` is
   parsed through `format_from_sdk`, and `Frame` can only come from `sdk::adopt`.
5. **Caching is part of the type.** `IonBuffer<Caching::cached>` has
   `flush()`/`invalidate()`; `IonBuffer<Caching::uncached>` does not compile if
   you call them.
6. **Doc comments carry the hardware.** The VB floorplan's two-pool constraint,
   why `CVI_VB_GetBlock` is not wrapped, why `Frame` keeps `u64PTS`.

## Old API -> new API

| old | new |
| --- | --- |
| `Context::Create(ContextConfig)` | `Sys::acquire()` + `VbPools::create()` (VI/ISP move to their own crates) |
| `Status{int}` + `IsFrameDropped()` | `std::string` with the call name; a dropped frame is `nullopt` |
| `Capture::Pop(Frame&)` | `vpss::Channel::receive(Timeout)` -> `expected<optional<Frame>>` (next crate) |
| `Frame` (move-only, borrow slot) | `Frame` (shared handle, per-plane phys/stride/length) |
| `Frame::Data()` + `Length()` | `Frame::planes()`; `Length()` no longer implies contiguity |
| nothing | `FrameMeta::pts_us` (`u64PTS`), `time_ref`, and `SdkExtras` for the fields the SDK round-trips |
| `CVIMPP_LOG_LEVEL` macros | `status.cpp` only; a library with no sink |
| `CVI_SYS_Bind` + a `vi_bound` bool | `Link` handle with a process registry |

## Status

Verified on this machine:

- host compile check, GCC 16.2.1: `-DCVIMPP_HEADERS_ONLY=ON -DCVIMPP_BUILD_EXAMPLES=OFF`
  builds both libraries clean under `-Wall -Wextra -Wpedantic`;
- board cross build, `riscv64-linux-gnu-g++` 12.2.0 from the Buildroot
  toolchain: both `.so`s and both examples link against the vendor archives,
  with no vendor `.so` in `DT_NEEDED`;
- `cvi_frame_frame_layout` runs under `qemu-riscv64-static` and prints the
  per-plane layout;
- `cvi_sys_vb_layout` reaches `CVI_SYS_Init` and reports the missing
  `/dev/cvi-base` as `CVI_SYS_Init: CVI_ID_SYS/0x04 EN_ERR_SYS_NOTREADY (0xC0028010)`,
  which is the decoder checked against a real vendor status word.

Not done yet: `vpss`, `venc`, `camera`, `vi`, `isp`, `sensor`; `tests/` needs a
cross-built GTest (the hook in `crate-utils.cmake` fires when it appears).

## One toolchain constraint worth knowing

The board toolchain is GCC 12.2, and its libstdc++ ships `<expected>` but **not**
`<format>`. libaxera's error strings use `std::format` everywhere; this tree
therefore builds them by concatenation, which compiles on both 12.2 and the host
GCC 16. Dropping that constraint means upgrading the cross toolchain first.
