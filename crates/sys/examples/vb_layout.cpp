// The VB floorplan this board needs, as a value rather than as a function body.
//
// The two pools are not a choice: the vendor ION heap is below 40 MiB, and this
// is the layout the vendor sample builds. Sizes are parameters because they
// follow the sensor mode and the encoder output, which the caller knows.
//
// usage: vb_layout <sensor-width> <sensor-height> <encode-width> <encode-height> [blocks]

#include <cvi/sys/vb.hpp>

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 5) {
        std::cerr << "usage: vb_layout <sw> <sh> <ew> <eh> [blocks]\n";
        return EXIT_FAILURE;
    }

    const auto arg = [argv](int index) { return static_cast<std::uint32_t>(std::strtoul(argv[index], nullptr, 10)); };
    const std::uint32_t sensor_width = arg(1);
    const std::uint32_t sensor_height = arg(2);
    const std::uint32_t encode_width = arg(3);
    const std::uint32_t encode_height = arg(4);
    const std::uint32_t blocks = argc > 5 ? arg(5) : 6;

    // NV21: one Y plane plus one interleaved VU plane, one byte per pixel each
    // over two rows; the encoder pool is the same layout at its own size.
    const std::uint32_t sensor_block = sensor_width * sensor_height * 3U / 2U;
    const std::uint32_t encode_block = encode_width * encode_height * 3U / 2U;

    const cvi::VbPool floorplan[] = {
        {.block_size = sensor_block, .block_count = blocks, .caching = cvi::Caching::cached},
        {.block_size = encode_block, .block_count = 4, .caching = cvi::Caching::cached},
    };

    for (const cvi::VbPool& pool : floorplan) {
        std::cout << "pool: " << pool.block_size << " bytes x " << pool.block_count
                  << (pool.caching == cvi::Caching::cached ? " (cached)" : " (uncached)") << '\n';
    }

    const auto sys = cvi::Sys::acquire();
    if (!sys) {
        std::cerr << sys.error() << '\n';
        return EXIT_FAILURE;
    }

    const auto pools = cvi::VbPools::create(*sys, floorplan);
    if (!pools) {
        // The error already names the call that failed; there is nothing to add.
        std::cerr << pools.error() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "floorplan of " << pools->pools().size() << " pools is live\n";
    return EXIT_SUCCESS;
}
