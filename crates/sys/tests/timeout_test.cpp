// `Timeout` is the type that keeps the SDK's -1/0 encoding out of call sites.

#include <cvi/sys/timeout.hpp>

#include <chrono>

#include <gtest/gtest.h>

namespace {

using namespace std::chrono_literals;

} // namespace

TEST(Timeout, EncodesTheSdkValues) {
    EXPECT_EQ(cvi::Timeout::forever().sdk_milliseconds(), -1);
    EXPECT_EQ(cvi::Timeout::poll().sdk_milliseconds(), 0);
}

TEST(Timeout, AfterRejectsNonPositiveAndOverflow) {
    EXPECT_FALSE(cvi::Timeout::after(0ms).has_value());
    EXPECT_FALSE(cvi::Timeout::after(-5ms).has_value());
    EXPECT_FALSE(cvi::Timeout::after(std::chrono::milliseconds{std::int32_t{INT32_MAX} + 1LL}).has_value());

    const auto fine = cvi::Timeout::after(1ms);
    ASSERT_TRUE(fine.has_value());
    EXPECT_EQ(fine->sdk_milliseconds(), 1);

    const auto max = cvi::Timeout::after(std::chrono::milliseconds{INT32_MAX});
    ASSERT_TRUE(max.has_value());
    EXPECT_EQ(max->sdk_milliseconds(), INT32_MAX);
}

TEST(Timeout, IsComparable) {
    EXPECT_EQ(cvi::Timeout::forever(), cvi::Timeout::forever());
    EXPECT_NE(cvi::Timeout::forever(), cvi::Timeout::poll());
}
