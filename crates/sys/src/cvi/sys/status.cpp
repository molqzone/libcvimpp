#include <cvi/sys/module.hpp>
#include <cvi/sys/status.hpp>

#include <array>
#include <cstdio>
#include <string>

namespace cvi {

namespace {

// `CVI_DEF_ERR` lays the word out as
//   31..30 tag | 29..16 app (0 on this release) | 15..8 module | 7..5 level | 12..0 errno
constexpr std::uint32_t k_def_err_tag = 0xC0000000U;

[[nodiscard]] std::string hex8(std::uint32_t value) {
    std::array<char, 11> buffer{};
    const int written = std::snprintf(buffer.data(), buffer.size(), "0x%08X", value);
    return std::string{buffer.data(), written > 0 ? static_cast<std::size_t>(written) : 0U};
}

[[nodiscard]] std::string hex2(std::uint8_t value) {
    std::array<char, 5> buffer{};
    const int written = std::snprintf(buffer.data(), buffer.size(), "0x%02X", value);
    return std::string{buffer.data(), written > 0 ? static_cast<std::size_t>(written) : 0U};
}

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
    if ((code.word & k_def_err_tag) != k_def_err_tag) {
        // A bare `-1` from a driver ioctl, or a positive MPI value: there is no
        // module or errno to decode, so say exactly that instead of inventing one.
        return "bare status " + std::to_string(status);
    }

    std::string out;
    if (const auto module = module_from_sdk(code.module)) {
        out += to_string(*module);
    } else {
        out += "CVI_ID_?";
    }
    out += '/';
    out += hex2(code.level);
    out += ' ';
    out += errno_name(code.errno_);
    out += " (";
    out += hex8(code.word);
    out += ')';
    return out;
}

std::string call_failed(std::string_view call, std::int32_t status) {
    return std::string{call} + ": " + describe_status(status);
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
