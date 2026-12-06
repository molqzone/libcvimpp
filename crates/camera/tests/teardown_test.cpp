// A Capture owns the whole graph. Building and destroying it repeatedly is the
// cheapest way to prove the teardown is complete: any leak of a group, a link,
// a floorplan or the ISP shows up as the next open failing.

#include <cvi/camera/capture.hpp>
#include <cvi/frame/format.hpp>

#include <cstdint>
#include <string>

#include <gtest/gtest.h>

namespace {

const cvi::camera::Config k_config{
    .output = {.width = 320,
               .height = 240,
               .format = cvi::PixelFormat::nv21,
               .rate = {.source = 30, .target = 30},
               .fit = cvi::vpss::Fit::crop,
               .depth = 2},
};

} // namespace

TEST(Camera, OpensAndClosesRepeatedly) {
    std::uint32_t width = 0;
    std::int32_t fps = 0;

    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto capture = cvi::camera::Capture::open(k_config);
        ASSERT_TRUE(capture) << "attempt " << attempt << ": " << capture.error();
        EXPECT_GT(capture->width(), 0U);
        EXPECT_GT(capture->height(), 0U);
        EXPECT_GT(capture->sensor_fps(), 0);
        EXPECT_EQ(capture->format(), cvi::PixelFormat::nv21);

        if (attempt == 0) {
            width = capture->width();
            fps = capture->sensor_fps();
        } else {
            EXPECT_EQ(capture->width(), width) << "the second bring-up reported a different mode";
            EXPECT_EQ(capture->sensor_fps(), fps);
        }
    }
}

TEST(Camera, EncodeRefusesAGeometryItDoesNotProduce) {
    const auto capture = cvi::camera::Capture::open(k_config);
    ASSERT_TRUE(capture) << capture.error();

    const auto wrong = capture->encode({
        .payload = cvi::venc::Payload::h264,
        .size = {.width = 1280, .height = 720},
        .format = cvi::PixelFormat::nv21,
    });
    ASSERT_FALSE(wrong) << "a channel fed by a 320x240 group cannot encode 1280x720";

    // The runtime control path a caller would build on: read what the device
    // holds, change one field, write it back.
    const auto current = capture->exposure();
    ASSERT_TRUE(current) << current.error();
    auto changed = *current;
    changed.exposure_us = 4000;
    EXPECT_TRUE(capture->set_exposure(changed)) << "applying a patched exposure";
    EXPECT_NE(wrong.error().find("1280x720"), std::string::npos) << wrong.error();
}
