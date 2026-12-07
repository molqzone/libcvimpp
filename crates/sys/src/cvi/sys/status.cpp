#include <cvi/sys/module.hpp>
#include <cvi/sys/status.hpp>

#include <cstdio>
#include <format>
#include <utility>
#include <string>

namespace cvi {

namespace {

// `CVI_DEF_ERR` lays the word out as
//   31..30 tag | 29..16 app (0 on this release) | 15..8 module | 7..5 level | 12..0 errno
constexpr std::uint32_t k_def_err_tag = 0xC0000000U;

[[nodiscard]] std::string_view errno_name(std::uint16_t id) noexcept {
    switch (static_cast<Errno>(id)) {
    case Errno::invalid_devid: return "EN_ERR_INVALID_DEVID";
    case Errno::invalid_chnid: return "EN_ERR_INVALID_CHNID";
    case Errno::illegal_param: return "EN_ERR_ILLEGAL_PARAM";
    case Errno::exist: return "EN_ERR_EXIST";
    case Errno::unexist: return "EN_ERR_UNEXIST";
    case Errno::null_ptr: return "EN_ERR_NULL_PTR";
    case Errno::not_config: return "EN_ERR_NOT_CONFIG";
    case Errno::not_support: return "EN_ERR_NOT_SUPPORT";
    case Errno::not_perm: return "EN_ERR_NOT_PERM";
    case Errno::invalid_pipeid: return "EN_ERR_INVALID_PIPEID";
    case Errno::invalid_grpid: return "EN_ERR_INVALID_GRPID";
    case Errno::nomem: return "EN_ERR_NOMEM";
    case Errno::nobuf: return "EN_ERR_NOBUF";
    case Errno::buf_empty: return "EN_ERR_BUF_EMPTY";
    case Errno::buf_full: return "EN_ERR_BUF_FULL";
    case Errno::sys_notready: return "EN_ERR_SYS_NOTREADY";
    case Errno::badaddr: return "EN_ERR_BADADDR";
    case Errno::busy: return "EN_ERR_BUSY";
    case Errno::size_not_enough: return "EN_ERR_SIZE_NOT_ENOUGH";
    case Errno::invalid_vb: return "EN_ERR_INVALID_VB";
    case Errno::module_private: break;
    }
    return "module-private error";
}

} // namespace

StatusCode decode_status(std::int32_t status) noexcept {
    const auto word = static_cast<std::uint32_t>(status);
    return StatusCode{
        .word = word,
        .module = static_cast<std::uint8_t>((word >> 16U) & 0xFFU),
        .level = static_cast<std::uint8_t>((word >> 13U) & 0x7U),
        .errno_ = static_cast<std::uint16_t>(word & 0x1FFFU),
    };
}

std::string describe_status(std::int32_t status) {
    const StatusCode code = decode_status(status);
    // A packed word has the tag, a module this build names, and a nonzero errno.
    // Everything else is a bare value. The tag alone is not enough: VENC answers
    // an unknown channel with `-1`, whose word is 0xFFFFFFFF -- tag bits set, and
    // decode into "module 255, level 7, errno 8191" if the other fields are not
    // checked (measured on the board).
    const bool packed = (code.word & k_def_err_tag) == k_def_err_tag &&
                        code.module <= std::to_underlying(Module::butt) && code.errno_ != 0;
    if (!packed) {
        return status == 0 ? std::string{"success"} : std::format("bare status {}", status);
    }

    const auto module = module_from_sdk(code.module);
    return std::format("{}/0x{:02X} {} (0x{:08X})", module ? to_string(*module) : std::string_view{"CVI_ID_?"},
                       code.level, errno_name(code.errno_), code.word);
}

std::string call_failed(std::string_view call, std::int32_t status) {
    return std::format("{}: {}", call, describe_status(status));
}

std::expected<void, std::string> check_status(std::string_view call, std::int32_t status) {
    if (status != 0) {
        return std::unexpected(call_failed(call, status));
    }
    return {};
}

void report_teardown_failure(std::string_view call, std::int32_t status) noexcept {
    const std::string message = call_failed(call, status);
    std::fprintf(stderr, "[cvi] %s\n", message.c_str());
}

bool is_errno(std::int32_t status, std::uint8_t module, Errno errno_) noexcept {
    const StatusCode code = decode_status(status);
    return code.module == module && code.errno_ == static_cast<std::uint16_t>(errno_);
}

} // namespace cvi
