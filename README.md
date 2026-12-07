# libcvimpp

C++23 wrappers for the CVI MPI (VI / VPSS / VENC / VB / SYS) on SG200x SoCs.

The vendor SDK is a C API with global state and packed status words. This library
gives each subsystem a small RAII type that can be used on its own, keeps the
vendor headers out of its own public headers, and reports failures as values
instead of return codes.

## Features

- **Six crates, usable independently.** `sys`, `frame`, `vi`, `vpss`, `venc`, and
  a `camera` crate that composes them.
- **Failures are values.** Factories return `std::expected<T, std::string>`; the
  error string names the vendor call and decodes its status word.
- **Handles are copyable, never empty.** A `Sys`, `Frame`, `Link`, or channel is
  a shared handle; there is no moved-from state to check.
- **Invalid states do not compile.** Caching policy is a template argument, and a
  `Timeout` can only be built from `forever()`, `poll()`, or `after()`.
- **Ordering is a type.** An encoder can only be obtained from a live
  `camera::Capture`; there is no way to create one for a pipeline that is not
  running.

## Requirements

- GCC 15 or newer (or Clang 17+): the headers use `<format>` and `<expected>`.
- The CVI middleware for the target board.
- A riscv64 sysroot: the board's own rootfs.
- Linux on the target; the tests need `/dev/cvi-*`.

## Build

```sh
export CVIMPP_TARGET_SYSROOT=/path/to/board/rootfs
export CVIMPP_MIDDLEWARE_DIR=/path/to/board/middleware
export GUIDANCE_CROSS_PREFIX=/path/to/riscv64-gcc15/bin/riscv64-linux-gnu-

cmake --preset board
cmake --build --preset board
```

`cmake/toolchains/riscv64-gcc15.cmake` cross-compiles against the board rootfs.
A host compile check (no vendor libraries, headers only) is available as
`--preset host-check`.

## Usage

```cpp
#include <cvi/camera/capture.hpp>
#include <cvi/venc/venc.hpp>

const cvi::camera::Config config{
    .output = {.width = 640, .height = 480, .format = cvi::PixelFormat::nv21},
};

auto capture = cvi::camera::Capture::open(config);
if (!capture) {
    std::fprintf(stderr, "%s\n", capture.error().c_str());
    return 1;
}

auto encoder = capture->encode({
    .payload = cvi::venc::Payload::h264,
    .size = {.width = 640, .height = 480},
});

const auto timeout = *cvi::Timeout::after(std::chrono::milliseconds{500});
while (true) {
    auto frame = capture->receive(timeout);
    if (!frame || !*frame) continue;
    if (auto sent = encoder->encoding.send(**frame, timeout); sent && *sent == cvi::Delivery::accepted) {
        if (auto stream = encoder->channel.receive(timeout); stream && *stream) {
            // (*stream)->pack(i).bytes
        }
    }
}
```

The crates' `examples/` directories hold complete programs, including
`crates/camera/examples/capture_frames.cpp` which builds and runs the pipeline
above.

## Crates

| Crate | Headers | Covers |
| --- | --- | --- |
| `sys` | `<cvi/sys/...>` | `CVI_SYS_*`, VB floorplan, ION mapping, `CVI_SYS_Bind`, status decoding |
| `frame` | `<cvi/frame/...>` | pixel formats, plane layout, `VIDEO_FRAME_S` as a value |
| `vi` | `<cvi/vi/vi.hpp>` | VI + ISP bring-up, exposure lock and read-back |
| `vpss` | `<cvi/vpss/...>` | groups, channels, aspect/crop fitting, frame hand-out |
| `venc` | `<cvi/venc/...>` | encoder channels, `Encoding` token, `Stream` handle |
| `camera` | `<cvi/camera/capture.hpp>` | the composed pipeline and the encoder capability |

## Tests

The tests need the hardware, so they are cross-compiled and run on the board with
the camera application stopped:

```sh
cmake --preset board-test
cmake --build --preset board-test
CVIMPP_TEST_TARGET=user@board scripts/run-tests.sh
```

## Documentation

- [`docs/design.md`](docs/design.md): the rules this library follows and the
  measurements behind them.
- [`docs/tuning.md`](docs/tuning.md): which parameter belongs to which layer.

## License

Apache 2.0. See [`LICENSE`](LICENSE).
