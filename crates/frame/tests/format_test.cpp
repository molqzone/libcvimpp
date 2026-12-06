// Pixel formats are the SDK's codes, and the plane layout is a table this build
// owns: a format it cannot describe must stay undescribed rather than be guessed.

#include <cvi/frame/format.hpp>

#include <cstdint>

#include <gtest/gtest.h>

TEST(Format, EnumeratorsAreTheSdkCodes) {
    EXPECT_EQ(static_cast<std::uint32_t>(cvi::PixelFormat::rgb888), 0U);
    EXPECT_EQ(static_cast<std::uint32_t>(cvi::PixelFormat::yuv400), 15U);
    EXPECT_EQ(static_cast<std::uint32_t>(cvi::PixelFormat::nv12), 18U);
    EXPECT_EQ(static_cast<std::uint32_t>(cvi::PixelFormat::nv21), 19U);
}

TEST(Format, PlaneLayouts) {
    const auto nv21 = cvi::planes_of(cvi::PixelFormat::nv21);
    ASSERT_TRUE(nv21.has_value());
    ASSERT_EQ(nv21->size(), 2U);
    EXPECT_EQ((*nv21)[0].bits_per_pixel, 8U);
    EXPECT_EQ((*nv21)[0].row_subsample, 1U);
    EXPECT_EQ((*nv21)[1].row_subsample, 2U);

    const auto yuv420 = cvi::planes_of(cvi::PixelFormat::yuv420_planar);
    ASSERT_TRUE(yuv420.has_value());
    EXPECT_EQ(yuv420->size(), 3U);

    const auto rgb = cvi::planes_of(cvi::PixelFormat::rgb888);
    ASSERT_TRUE(rgb.has_value());
    EXPECT_EQ(rgb->size(), 1U);
    EXPECT_EQ((*rgb)[0].bits_per_pixel, 24U);
}

TEST(Format, UndescribedFormatsAreNotGuessed) {
    // ARGB8888 has a name but no layout in this build: a frame of that format is
    // reported as unknown rather than laid out by assumption.
    EXPECT_FALSE(cvi::planes_of(cvi::PixelFormat::argb8888).has_value());
}

TEST(Format, ParsesOnlyKnownCodes) {
    const auto nv21 = cvi::format_from_sdk(19);
    ASSERT_TRUE(nv21.has_value());
    EXPECT_EQ(*nv21, cvi::PixelFormat::nv21);

    EXPECT_FALSE(cvi::format_from_sdk(255).has_value());
}

TEST(Format, RoundTripsThroughTheCode) {
    for (const cvi::PixelFormat format : {cvi::PixelFormat::nv21, cvi::PixelFormat::nv12, cvi::PixelFormat::rgb888,
                                          cvi::PixelFormat::yuv400}) {
        const auto parsed = cvi::format_from_sdk(static_cast<std::uint32_t>(format));
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(*parsed, format);
    }
}
