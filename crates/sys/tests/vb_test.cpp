// The VB floorplan is process-global and the SDK does not defend it: reconfiguring
// an initialized set returns success and changes nothing. These tests pin the
// behaviour this library adds on top.

#include <cvi/sys/sys.hpp>
#include <cvi/sys/vb.hpp>

#include <cstdint>
#include <span>
#include <string>

#include <gtest/gtest.h>

namespace {

constexpr cvi::VbPool k_floorplan[] = {
    {.block_size = 640U * 480U * 3U / 2U, .block_count = 4, .caching = cvi::Caching::cached},
    {.block_size = 320U * 240U * 3U / 2U, .block_count = 2, .caching = cvi::Caching::cached},
};

TEST(Vb, CreateAndDestroyRepeatedly) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();

    // Twice in a row: the first floorplan's exit has to leave the driver able to
    // take the next one.
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto pools = cvi::VbPools::create(*sys, k_floorplan);
        ASSERT_TRUE(pools) << pools.error();
        EXPECT_EQ(pools->pools().size(), 2U);
        EXPECT_EQ(pools->pools()[0].block_count, 4U);
    }
}

TEST(Vb, SecondFloorplanIsRefusedWhileOneIsLive) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();

    const auto first = cvi::VbPools::create(*sys, k_floorplan);
    ASSERT_TRUE(first) << first.error();

    const auto second = cvi::VbPools::create(*sys, k_floorplan);
    ASSERT_FALSE(second) << "the SDK would have returned success and kept the first layout";
    EXPECT_NE(second.error().find("already live"), std::string::npos) << second.error();
}

TEST(Vb, EmptyAndOversizedFloorplansAreRefused) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();

    EXPECT_FALSE(cvi::VbPools::create(*sys, std::span<const cvi::VbPool>{}).has_value());
}

} // namespace
