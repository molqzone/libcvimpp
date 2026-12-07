# libcvimpp, libaxera style

A refactor branch: the same CVI MPI on the SG200x, wrapped the way
[libaxera](https://github.com/Blackjack200/libaxera) wraps the AX650 MSP SDK.

The old tree (`src/`, `include/`) is gone from this branch; it is still on
`main`. `git diff main` is the whole comparison.

## Layout

```
crates/
  sys/    cvi_sys     CVI_SYS_Init/Exit, VB floorplan, Ion mapping, Bind, MappingCache
    src/cvi/sys/{module,status,timeout,sys,vb,ion,mapping_cache,bind}.hpp
  frame/  cvi_frame   PIXEL_FORMAT_E, VIDEO_FRAME_S as a value
    src/cvi/frame/{format,frame,sdk}.hpp
  vi/     cvi_vi      VI + ISP bring-up (the vendor couples them), exposure lock
    src/cvi/vi/vi.hpp
  vpss/   cvi_vpss    VPSS group + channels, aspect/crop fit, frame hand-out
    src/cvi/vpss/{vpss,group}.hpp
  venc/   cvi_venc    VENC channels, `Encoding` token, `Stream` handle
    src/cvi/venc/{types,venc}.hpp
  camera/ cvi_camera  the composition: SYS, VB, Vi, Group, Link -- and the
                      capability that `encode` requires
    src/cvi/camera/capture.hpp
cmake/
  cvi.cmake                          the vendor middleware as one `cvi::mpi` target
  crate-utils.cmake                  `crate(NAME .. TYPE ..)` + src/tests/examples discovery
  toolchains/riscv64-clang.cmake     clang targeting the board rootfs
```

Headers are public by convention: `crates/<c>/src/**` is the crate body, and a
consumer writes `#include <cvi/sys/vb.hpp>`. Vendor headers appear only in
`sdk.hpp` (interop) and in `.cpp` files.

## Building

```
export CVIMPP_TARGET_SYSROOT=<image>/rootfs            # the board's Debian rootfs
export CVIMPP_MIDDLEWARE_DIR=<image>/middleware        # boards/<board>-sd/middleware

cmake --preset board
cmake --build --preset board
```

Tests are cross-compiled with GTest pulled by FetchContent, deployed and run on
the board (they need `/dev/cvi-*` and the camera application stopped):

```
cmake --preset board-test && cmake --build --preset board-test
CVIMPP_TEST_TARGET=debian@10.42.0.1 scripts/run-tests.sh
```

The host compile check (GCC, no vendor libraries) is the second preset:

```
cmake --preset host-check && cmake --build --preset host-check
```

Running the result without the board needs `qemu-riscv64-static -L $CVIMPP_TARGET_SYSROOT`.

## Why clang, and why the rootfs

A GCC binary's target is fixed when it is configured (`gcc -v` says
`Target: x86_64-redhat-linux`), so the host's GCC 16 cannot emit riscv64 code at
all. Clang is a native cross compiler: `--target=riscv64-linux-gnu` is a driver
flag.

The sysroot is the board's own Debian rootfs rather than the Buildroot staging
directory, for two reasons:

- it is what the board actually runs, so the libstdc++ ABI is the real one;
- it carries **libstdc++ 16**, so `std::format` and `<expected>` are both
  available. Buildroot's 12.2 staging sysroot has `<expected>` but no `<format>`,
  which is why this tree uses `std::format` for its error strings and will not
  build with that toolchain any more.

## The six rules this follows

1. **Lifetimes are references, not declaration order.** `Endpoint` carries a
   keepalive, so a `Link` cannot outlive either end of what it binds; `vi::Vi`
   holds the VB floorplan, `Group` holds `Sys`. Destroying a `Capture` releases
   the same graph whatever order its members are written in.
7. **State is a shared handle, not a pimpl.** `Sys`, `VbPools`, `IonBuffer`,
   `Link`, `Frame` are `shared_ptr<const State>`-backed, copyable, and there is
   no move constructor, so no handle is ever empty.
2. **A factory is `std::expected<T, std::string>`.** `Sys::acquire`,
   `VbPools::create`, `Link::create` either produce a working object or an
   error. Nothing is half-built.
3. **Errors carry the call.** `check_status("CVI_VB_Init", rc)` renders
   `CVI_VB_Init: CVI_ID_SYS/0x04 EN_ERR_SYS_NOTREADY (0xC0028010)` -- the packed
   `CVI_DEF_ERR` word decoded in exactly one place (`status.cpp`).
4. **Invalid states cannot be built.** `Timeout` only exists as
   `forever()`/`poll()`/`after()`, `PixelFormat` is parsed through
   `format_from_sdk`, and a `Frame` can only come from `sdk::adopt`.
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
| `Capture::Pop(Frame&)` | `vpss::Channel::receive(Timeout)` -> `expected<optional<Frame>>` |
| `Context::Create`（VI+ISP+VB） | `camera::Capture::open`（SYS+VB+VI+ISP+VPSS+Link） |
| `Encoder::Create(Context&)` | `Capture::encode(...)` -- the pipeline is the argument |
| `Encoder::Create` + `Push` + `Consume(cb)` | `venc::VideoChannel::create` + `Encoding::send` + `Channel::receive` -> `Stream` |
| `EncodedAccessUnitView` (borrowed, callback only) | `Stream` (a handle; the buffer lives while any copy does) |
| `Encoder::Channel()` | `Channel::sdk_id()` |
| `Frame` (move-only, borrow slot) | `Frame` (shared handle, per-plane phys/stride/length) |
| `Frame::Data()` + `Length()` | `Frame::planes()`; `Length()` no longer implies contiguity |
| nothing | `FrameMeta::pts_us` (`u64PTS`), `time_ref`, and `SdkExtras` for the fields the SDK round-trips |
| `CVIMPP_LOG_LEVEL` macros | `status.cpp` only; a library with no sink |
| `CVI_SYS_Bind` + a `vi_bound` bool | `Link` handle with a process registry |

## On the board

```
python3 - <<'SH'
tar cf - -C build/board lib bin/cvi_probe bin/cvi_frame_frame_layout | \
  ssh debian@10.42.0.1 'rm -rf /tmp/cvimpp && mkdir -p /tmp/cvimpp && tar xf - -C /tmp/cvimpp'
SH
ssh debian@10.42.0.1 'cd /tmp/cvimpp && sudo -n env LD_LIBRARY_PATH=/tmp/cvimpp/lib ./bin/cvi_probe'
```

`/dev/cvi-*` is `0600 root:root`, so everything above `CVI_SYS_IsInited()` needs
root even though the login user is in the `video` group.

End to end, on the board with the application stopped:

```
$ cvi_camera_capture_frames 3
pipeline up: 640x480 sensor, 640x480 NV21 at 180 fps
encoder channel 0
frame 0 pts 70138667 us, 2 plane(s)
  stream: 3 pack(s), 120 bytes, pts 70138667 us
frame 1 pts 70144231 us, 2 plane(s)
  stream: 1 pack(s), 19 bytes, pts 70144231 us
frame 2 pts 70149776 us, 2 plane(s)
  stream: 1 pack(s), 6588 bytes, pts 70149776 us
```

The frame timestamp and the packet timestamp are the same number: `u64PTS` now
survives VI -> VPSS -> VENC, which the previous wrapper dropped at the first step.

Measured on the board (2026-12-06, `5.10.4-20241014-4+`, application stopped):

| step | result |
| --- | --- |
| `Sys::acquire()` + `VbPools::create(2 pools)` | accepted; `cvi_sys_vb_layout` exits 0 |
| `vpss::Group::create` (640x480 NV21, crop) | group 0 created; `receive` -> `nullopt` on timeout |
| `venc::VideoChannel::create(chn 0)` | **blocks**, not even after 75 s |
| `vi::Vi::open` with no VB floorplan | `vi_sdk_enable_chn` ENOMEM, then SIGSEGV |
| `vi::Vi::open` with one | streams 640x480 NV21 at 180 fps, exit 0 |
| `CVI_VENC_CreateChn(chn 1)` | `CVI_ID_VENC/0x04 EN_ERR_NOT_SUPPORT (0xC0078008)` |
| `CVI_VENC_GetChnAttr(255)` | bare `-1` -- this is what fixed the status decoder |

The blocking case is the reason `VideoChannel::create` documents the VI/ISP
precondition instead of guessing: the vendor call hangs rather than returning an
error, and nothing in userspace can tell.

`cvi_probe` is read-only on purpose: it is safe to run while the application owns
the pipeline. Anything that calls `Sys::acquire()`, `VbPools::create()` or
creates a group/channel is not -- `CVI_VB_*` is a kernel-global floorplan, and
tearing it down stops every camera in the system.

## Status

Verified on this machine:

- `cmake --preset board` (clang 22, riscv64-linux-gnu, board rootfs): both
  `.so`s and both examples link against the vendor archives, with no vendor
  `.so` in `DT_NEEDED`;
- `cvi_frame_frame_layout` runs under `qemu-riscv64-static` against the same
  rootfs;
- `cvi_sys_vb_layout` reaches `CVI_SYS_Init` and reports the missing
  `/dev/cvi-base` as `CVI_SYS_Init: CVI_ID_SYS/0x04 EN_ERR_SYS_NOTREADY (0xC0028010)`,
  which is the decoder checked against a real vendor status word;
- `cmake --preset host-check` compiles every crate under GCC with
  `-Wall -Wextra -Wpedantic`.

32 tests across seven binaries pass on the board:

| binary | tests | what it pins |
| --- | ---: | --- |
| `cvi_sys_status_test` | 9 | the packed-word decoder, and that a bare `-1` is not one |
| `cvi_sys_timeout_test` | 3 | the SDK's -1/0 encoding staying out of call sites |
| `cvi_sys_vb_test` | 3 | repeated floorplans, and that a second live one is refused |
| `cvi_frame_format_test` | 5 | plane layouts, and that unknown formats stay unknown |
| `cvi_vi_vi_test` | 6 | probe/open agreement, exposure lock **and read-back**, reopen after close |
| `cvi_vpss_group_test` | 4 | rejected configs, id reuse after destroy, timeout is `nullopt` |
| `cvi_camera_teardown_test` | 2 | repeated open/close, and a refused encode geometry |

Not done yet: an IQ tuning surface (`CVI_ISP_IQ_*`); the policy for what belongs
to which layer, and why the runtime control channel is the application's job, is
in [`docs/tuning.md`](docs/tuning.md).

### No module leases above `Sys`

`CVI_VPSS_Init` does not exist on this release, and `CVI_VENC_Init` is not
exported by `libvenc.a` at all (`nm` shows no such symbol). So there is no
`Vpss` or `Venc` module handle: groups and channels take a `Sys` directly.
`Sys` is the only module with an Init/Deinit pair here, and it is reference
counted.
