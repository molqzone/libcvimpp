#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace cvi {

/// MPI module ids (`MOD_ID_E`, the `CVI_ID_*` enumerators). Values are the
/// SDK's; the static assertions in module.cpp keep them that way.
enum class Module : std::uint8_t {
    base = 0,
    vb = 1,
    sys = 2,
    rgn = 3,
    chnl = 4,
    vdec = 5,
    vpss = 6,
    venc = 7,
    h264e = 8,
    jpege = 9,
    mpeg4e = 10,
    h265e = 11,
    jpegd = 12,
    vo = 13,
    vi = 14,
    dis = 15,
    rc_ = 16,
    aio = 17,
    ai = 18,
    ao = 19,
    aenc = 20,
    adec = 21,
    aud = 22,
    vpu = 23,
    isp = 24,
    ive = 25,
    user = 26,
    proc = 27,
    log = 28,
    h264d = 29,
    gdc = 30,
    photo = 31,
    fb = 32,
    butt = 33,
};

/// `CVI_ID_VPSS`, or `CVI_ID_?` for a number this build does not name.
[[nodiscard]] std::string_view to_string(Module module) noexcept;

/// Parse a module id from a status word or an SDK struct. `nullopt` for a
/// number this build does not name, so a decoded module always means something.
[[nodiscard]] std::optional<Module> module_from_sdk(std::uint8_t id) noexcept;

} // namespace cvi
