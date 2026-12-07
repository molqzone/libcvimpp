// The VI stack on its own: no VPSS, no encoder.
//
// This is what the split buys. `vi::Vi` brings the sensor and the ISP up and
// reports what they actually run at; a caller that wants to put frames somewhere
// else (a DMA sink, a raw dump, another process's shared page) can take the
// endpoint instead of going through `camera::Capture`.

#include <cvi/frame/format.hpp>
#include <cvi/sys/vb.hpp>
#include <cvi/vi/vi.hpp>

#include <cstdlib>
#include <iostream>

int main() {
    const auto sys = cvi::Sys::acquire();
    if (!sys) {
        std::cerr << sys.error() << '\n';
        return EXIT_FAILURE;
    }

    const auto mode = cvi::vi::probe({});
    if (!mode) {
        std::cerr << mode.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "ini says " << mode->width << 'x' << mode->height << ' ' << cvi::to_string(mode->format) << '\n';

    // VI draws its frames from the VB floorplan, so the floorplan comes first --
    // and `Vi::open` will not accept the call without one.
    const cvi::VbPool floorplan[] = {
        {.block_size = mode->width * mode->height * 3U / 2U, .block_count = 6},
        {.block_size = mode->width * mode->height * 3U / 2U, .block_count = 4},
    };
    const auto pools = cvi::VbPools::create(*sys, floorplan);
    if (!pools) {
        std::cerr << pools.error() << '\n';
        return EXIT_FAILURE;
    }

    const auto vi = cvi::vi::Vi::open(*sys, *pools, {});
    if (!vi) {
        std::cerr << vi.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "streaming " << vi->width() << 'x' << vi->height() << ' ' << cvi::to_string(vi->format()) << " at "
              << vi->fps() << " fps, endpoint dev " << vi->endpoint().device << " chn " << vi->endpoint().channel
              << '\n';

    // A fixed exposure, the way the detector wants it: dark background kept dark
    // instead of AE lifting it to mid-grey.
    if (const auto locked = vi->set_exposure({.exposure_us = 5000}); !locked) {
        std::cerr << locked.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "exposure locked\n";
    return EXIT_SUCCESS;
}
