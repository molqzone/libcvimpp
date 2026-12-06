// Group creation is the one transactional sequence in this library: create,
// reset, per-channel attributes, enable, start, with an undo path for each step.
// These tests pin the parts a caller can observe.

#include <cvi/frame/format.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/timeout.hpp>
#include <cvi/sys/vb.hpp>
#include <cvi/vpss/group.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace {

constexpr cvi::VbPool k_floorplan[] = {
    {.block_size = 640U * 480U * 3U / 2U, .block_count = 4, .caching = cvi::Caching::cached},
    {.block_size = 320U * 240U * 3U / 2U, .block_count = 2, .caching = cvi::Caching::cached},
};

const cvi::vpss::GroupConfig k_config{
    .max_width = 640,
    .max_height = 480,
    .input_format = cvi::PixelFormat::nv21,
    .channels = {{.width = 320,
                  .height = 240,
                  .format = cvi::PixelFormat::nv21,
                  .rate = {.source = 30, .target = 30},
                  .fit = cvi::vpss::Fit::crop,
                  .depth = 2}},
};

struct Vpss : ::testing::Test {
    void SetUp() override {
        auto acquired = cvi::Sys::acquire();
        ASSERT_TRUE(acquired) << acquired.error();
        sys = std::move(*acquired);

        auto created = cvi::VbPools::create(*sys, k_floorplan);
        ASSERT_TRUE(created) << created.error();
        pools = std::move(*created);
    }

    std::optional<cvi::Sys> sys;
    std::optional<cvi::VbPools> pools;
};

} // namespace

TEST_F(Vpss, RejectsAnEmptyChannelList) {
    auto config = k_config;
    config.channels.clear();
    const auto group = cvi::vpss::Group::create(*sys, config);
    ASSERT_FALSE(group) << "a group with no channels cannot hand out anything";
    EXPECT_NE(group.error().find("no output channels"), std::string::npos) << group.error();
}

TEST_F(Vpss, RejectsAZeroEnvelope) {
    auto config = k_config;
    config.max_width = 0;
    EXPECT_FALSE(cvi::vpss::Group::create(*sys, config).has_value());
}

TEST_F(Vpss, GroupIdIsReusedAfterDestroy) {
    std::int32_t first = -1;
    {
        const auto group = cvi::vpss::Group::create(*sys, k_config);
        ASSERT_TRUE(group) << group.error();
        first = group->sdk_id();
        EXPECT_GE(first, 0);
        EXPECT_EQ(group->channel_count(), 1U);
        EXPECT_TRUE(group->channel(0).has_value());
        EXPECT_FALSE(group->channel(1).has_value());
    }
    // The destroyed group has to hand its id back, which is the observable part
    // of the whole teardown chain (disable, stop, destroy).
    const auto second = cvi::vpss::Group::create(*sys, k_config);
    ASSERT_TRUE(second) << second.error();
    EXPECT_EQ(second->sdk_id(), first);
}

TEST_F(Vpss, ReceiveWithoutAnInputTimesOut) {
    const auto group = cvi::vpss::Group::create(*sys, k_config);
    ASSERT_TRUE(group) << group.error();
    const auto channel = group->channel(0);
    ASSERT_TRUE(channel.has_value());

    const auto timeout = cvi::Timeout::after(std::chrono::milliseconds{50});
    ASSERT_TRUE(timeout.has_value());

    // Nothing is bound to the group, so the queue stays empty: that is `nullopt`,
    // not an error -- the distinction the old wrapper flattened into one code.
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto frame = channel->receive(*timeout);
        ASSERT_TRUE(frame) << frame.error();
        EXPECT_FALSE(frame->has_value());
    }
}
