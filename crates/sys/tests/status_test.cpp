// The status decoder is the one place that unpacks the vendor's word, so it is
// the one place whose behaviour is pinned by strings.

#include <cvi/sys/module.hpp>
#include <cvi/sys/status.hpp>

#include <cstdint>
#include <string>

#include <gtest/gtest.h>

namespace {

/// `CVI_DEF_ERR`: tag | app | module(8) | level(3) | errno(13).
constexpr std::int32_t packed(std::uint8_t module, std::uint8_t level, std::uint16_t errno_) noexcept {
    return static_cast<std::int32_t>(0xC0000000U | (static_cast<std::uint32_t>(module) << 16U) |
                                     (static_cast<std::uint32_t>(level) << 13U) | errno_);
}

} // namespace

TEST(Status, DecodesThePackedWord) {
    const auto code = cvi::decode_status(packed(6, 4, 3));
    EXPECT_EQ(code.module, 6);
    EXPECT_EQ(code.level, 4U);
    EXPECT_EQ(code.errno_, 3U);
    EXPECT_EQ(code.word, 0xC0068003U);
}

TEST(Status, NamesTheModuleAndTheError) {
    EXPECT_EQ(cvi::describe_status(packed(6, 4, 3)), "CVI_ID_VPSS/0x04 EN_ERR_ILLEGAL_PARAM (0xC0068003)");
}

// Measured on the board: `CVI_VENC_GetChnAttr` answers an unknown channel with
// -1, whose word is 0xFFFFFFFF -- the tag bits are set, so a decoder that checks
// only those decodes it into "module 255, level 7, errno 8191".
TEST(Status, BareMinusOneIsNotAStatusWord) { EXPECT_EQ(cvi::describe_status(-1), "bare status -1"); }

TEST(Status, ModulePastTheTableStaysBare) {
    const std::string text = cvi::describe_status(packed(200, 4, 3));
    EXPECT_EQ(text.rfind("bare status", 0), 0U) << text;
}

TEST(Status, SuccessIsNamed) { EXPECT_EQ(cvi::describe_status(0), "success"); }

TEST(Status, IsErrnoMatchesOnlyThatPair) {
    EXPECT_TRUE(cvi::is_errno(packed(6, 4, 14), 6, cvi::Errno::buf_empty));
    EXPECT_FALSE(cvi::is_errno(packed(6, 4, 14), 7, cvi::Errno::buf_empty));
    EXPECT_FALSE(cvi::is_errno(packed(6, 4, 14), 6, cvi::Errno::buf_full));
}

TEST(Status, CallFailedCarriesTheCall) {
    EXPECT_EQ(cvi::call_failed("CVI_VPSS_GetChnFrame", packed(6, 4, 14)),
              "CVI_VPSS_GetChnFrame: CVI_ID_VPSS/0x04 EN_ERR_BUF_EMPTY (0xC006800E)");
}

TEST(Status, CheckStatusPassesOnlyZero) {
    EXPECT_TRUE(cvi::check_status("call", 0).has_value());
    const auto failed = cvi::check_status("call", packed(2, 4, 16));
    ASSERT_FALSE(failed.has_value());
    EXPECT_EQ(failed.error(), "call: CVI_ID_SYS/0x04 EN_ERR_SYS_NOTREADY (0xC0028010)");
}

TEST(Status, ModuleTableCoversTheVendorIds) {
    EXPECT_STREQ(cvi::to_string(cvi::Module::vpss).data(), "CVI_ID_VPSS");
    EXPECT_STREQ(cvi::to_string(cvi::Module::venc).data(), "CVI_ID_VENC");
    EXPECT_EQ(cvi::module_from_sdk(6), cvi::Module::vpss);
    EXPECT_FALSE(cvi::module_from_sdk(200).has_value());
}
