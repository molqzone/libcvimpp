// The VI stack needs a VB floorplan and a real sensor, so these run on the board.
//
// What they pin is the part a caller would otherwise have to trust: that `probe`
// and `open` agree about the geometry, that the exposure lock reports honestly,
// and that tearing the stack down leaves the driver able to take the next one.

#include <cvi/frame/format.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/vb.hpp>
#include <cvi/vi/vi.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

#include <gtest/gtest.h>

namespace {

/// A floorplan sized from what the ini claims, which is what a caller has to do
/// before `Vi::open` can be called at all.
[[nodiscard]] std::expected<cvi::VbPools, std::string> pools_for(const cvi::Sys& sys,
                                                                 const cvi::vi::SensorMode& mode) {
    const std::uint32_t block = mode.width * mode.height * 3U / 2U;
    const cvi::VbPool floorplan[] = {
        {.block_size = block, .block_count = 4, .caching = cvi::Caching::cached},
        {.block_size = block, .block_count = 2, .caching = cvi::Caching::cached},
    };
    return cvi::VbPools::create(sys, floorplan);
}

TEST(Vi, ProbeReportsAGeometry) {
    const auto mode = cvi::vi::probe({});
    ASSERT_TRUE(mode) << mode.error();
    EXPECT_GT(mode->width, 0U);
    EXPECT_GT(mode->height, 0U);
    EXPECT_EQ(mode->format, cvi::PixelFormat::nv21);
}

TEST(Vi, OpenReportsTheStreamedGeometry) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();
    const auto mode = cvi::vi::probe({});
    ASSERT_TRUE(mode) << mode.error();
    const auto pools = pools_for(*sys, *mode);
    ASSERT_TRUE(pools) << pools.error();

    const auto vi = cvi::vi::Vi::open(*sys, *pools, {});
    ASSERT_TRUE(vi) << vi.error();

    // The published size is the mode the sensor actually streams; the table only
    // knows the full sensor, so it can never be larger.
    EXPECT_GT(vi->width(), 0U);
    EXPECT_GT(vi->height(), 0U);
    EXPECT_LE(vi->width(), mode->width);
    EXPECT_LE(vi->height(), mode->height);
    EXPECT_EQ(vi->format(), cvi::PixelFormat::nv21);
    EXPECT_GT(vi->fps(), 0);
    EXPECT_GE(vi->endpoint().device, 0);

    // The endpoint holds the stack alive, which is what lets a Link outlive the
    // local handle without unbinding a destroyed channel.
    EXPECT_NE(vi->endpoint().keep, nullptr);
}

TEST(Vi, ExposureCanBeLockedAndReleased) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();
    const auto mode = cvi::vi::probe({});
    ASSERT_TRUE(mode) << mode.error();
    const auto pools = pools_for(*sys, *mode);
    ASSERT_TRUE(pools) << pools.error();

    const auto vi = cvi::vi::Vi::open(*sys, *pools, {});
    ASSERT_TRUE(vi) << vi.error();

    EXPECT_TRUE(vi->set_exposure({.exposure_us = 5000, .again = 1024, .dgain = 1024, .isp_dgain = 1024}))
        << "locking AE at 5 ms";
    EXPECT_TRUE(vi->set_exposure({})) << "handing AE back to the vendor loop";
}

TEST(Vi, CanBeOpenedAgainAfterClose) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();
    const auto mode = cvi::vi::probe({});
    ASSERT_TRUE(mode) << mode.error();

    std::uint32_t width = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto pools = pools_for(*sys, *mode);
        ASSERT_TRUE(pools) << pools.error();
        const auto vi = cvi::vi::Vi::open(*sys, *pools, {});
        ASSERT_TRUE(vi) << "attempt " << attempt << ": " << vi.error();
        if (attempt == 0) {
            width = vi->width();
        } else {
            EXPECT_EQ(vi->width(), width) << "the second bring-up reported a different mode";
        }
    }
}

TEST(Vi, ExposureReadsBackWhatWasSet) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();
    const auto mode = cvi::vi::probe({});
    ASSERT_TRUE(mode) << mode.error();
    const auto pools = pools_for(*sys, *mode);
    ASSERT_TRUE(pools) << pools.error();

    const auto vi = cvi::vi::Vi::open(*sys, *pools, {});
    ASSERT_TRUE(vi) << vi.error();

    const auto locked = vi->set_exposure({.exposure_us = 5000, .again = 2048, .dgain = 2048, .isp_dgain = 1024});
    ASSERT_TRUE(locked) << locked.error();

    const auto read = vi->exposure();
    ASSERT_TRUE(read) << read.error();
    EXPECT_NE(read->exposure_us, 0U) << "a locked AE reports a number, not auto";
    // The driver quantises exposure to its line time, so a few percent of slack
    // is expected; the point of the check is that it is the value that was set,
    // not the one the caller last sent.
    EXPECT_NEAR(static_cast<double>(read->exposure_us), 5000.0, 250.0);
    EXPECT_EQ(read->again, 2048U);

    const auto released = vi->set_exposure({});
    ASSERT_TRUE(released) << released.error();
    const auto automatic = vi->exposure();
    ASSERT_TRUE(automatic) << automatic.error();
    EXPECT_EQ(automatic->exposure_us, 0U) << "auto is reported as 0, the same value set_exposure reads";
}

TEST(Vi, WhiteBalanceReadsBackManualGains) {
    const auto sys = cvi::Sys::acquire();
    ASSERT_TRUE(sys) << sys.error();
    const auto mode = cvi::vi::probe({});
    ASSERT_TRUE(mode) << mode.error();
    const auto pools = pools_for(*sys, *mode);
    ASSERT_TRUE(pools) << pools.error();

    const auto vi = cvi::vi::Vi::open(*sys, *pools, {});
    ASSERT_TRUE(vi) << vi.error();

    ASSERT_TRUE(vi->set_exposure({.wb_rgain = 1200, .wb_ggain = 1024, .wb_bgain = 1400}));
    const auto held = vi->exposure();
    ASSERT_TRUE(held) << held.error();
    EXPECT_EQ(held->wb_rgain, 1200);
    EXPECT_EQ(held->wb_bgain, 1400);

    // Back to automatic: unit gains, which is also what `set_exposure` reads as
    // "leave AWB alone".
    ASSERT_TRUE(vi->set_exposure({}));
    const auto automatic = vi->exposure();
    ASSERT_TRUE(automatic) << automatic.error();
    EXPECT_EQ(automatic->wb_rgain, 1024);
    EXPECT_EQ(automatic->wb_bgain, 1024);
}

} // namespace
