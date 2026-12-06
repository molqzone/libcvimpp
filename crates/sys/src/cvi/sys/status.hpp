#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace cvi {

/// The MPI's common error numbers (`EN_ERR_CODE_E`). A module may define its
/// own from 64 up; those decode as `module_private`.
enum class Errno : std::uint16_t {
    invalid_devid = 1,
    invalid_chnid = 2,
    illegal_param = 3,
    exist = 4,
    unexist = 5,
    null_ptr = 6,
    not_config = 7,
    not_support = 8,
    not_perm = 9,
    invalid_pipeid = 10,
    invalid_grpid = 11,
    nomem = 12,
    nobuf = 13,
    buf_empty = 14,
    buf_full = 15,
    sys_notready = 16,
    badaddr = 17,
    busy = 18,
    size_not_enough = 19,
    invalid_vb = 20,
    module_private = 63,
};

/// `CVI_DEF_ERR` packs `0xC0000000 | app(6) | module(8) | level(3) | errno(13)`.
/// The top two bits are always set, which is what tells a status word apart
/// from a plain `-1`.
struct StatusCode {
    std::uint32_t word;
    std::uint8_t module;  // MOD_ID_E
    std::uint8_t level;   // ERR_LEVEL_E
    std::uint16_t errno_; // EN_ERR_CODE_E, or a module-private number

    friend constexpr bool operator==(StatusCode, StatusCode) = default;
};

[[nodiscard]] StatusCode decode_status(std::int32_t status) noexcept;

/// `CVI_ID_VPSS/0x04 EN_ERR_BUF_EMPTY (0xC006200E)`.
[[nodiscard]] std::string describe_status(std::int32_t status);

/// `"<call>: <describe_status(status)>"`, the context line every failing MPI
/// call is reported with.
[[nodiscard]] std::string call_failed(std::string_view call, std::int32_t status);

/// `{}` for `CVI_SUCCESS`, otherwise `unexpected(call_failed(call, status))`.
[[nodiscard]] std::expected<void, std::string> check_status(std::string_view call, std::int32_t status);

/// Report a failed release call from a destructor, where there is no caller to
/// return it to. Written to stderr; the host process decides where that goes.
void report_teardown_failure(std::string_view call, std::int32_t status) noexcept;

/// True when `status` is a status word carrying `errno_` in `module`.
[[nodiscard]] bool is_errno(std::int32_t status, std::uint8_t module, Errno errno_) noexcept;

} // namespace cvi
