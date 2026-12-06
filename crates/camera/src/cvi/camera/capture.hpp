#pragma once

#include <cvi/frame/frame.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/timeout.hpp>
#include <cvi/venc/venc.hpp>
#include <cvi/vpss/group.hpp>
#include <cvi/vpss/vpss.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

namespace cvi::camera {

/// Manual exposure and white balance. `exposure_us == 0` keeps the vendor's
/// automatic 3A loop; a non-zero value locks AE to that exposure with the gains
/// below, and locks AWB only when the gains actually correct something (unity
/// gains are "no correction", which under an LED leaves a green cast strong
/// enough to classify a neutral lamp as a green beacon).
struct Exposure {
    std::uint32_t exposure_us = 0;
    std::uint32_t again = 1024;
    std::uint32_t dgain = 1024;
    std::uint32_t isp_dgain = 1024;
    std::uint16_t wb_rgain = 1024;
    std::uint16_t wb_ggain = 1024;
    std::uint16_t wb_bgain = 1024;
};

struct Config {
    /// Null selects the middleware default (`/mnt/data/sensor_cfg.ini`).
    const char* sensor_ini_path = nullptr;
    /// Common-pool block size in bytes; 0 asks for the sensor's calculated
    /// minimum. The floorplan is two pools because that is what this board's ION
    /// heap admits (see `VbPools`).
    std::uint32_t vi_pool_size = 0;
    std::uint32_t vi_pool_count = 6;
    /// The channel the pipeline hands out.
    vpss::Output output{};
    Exposure exposure{};
};

/// A channel plus the token that turns it on. Returned by `Capture::encode`, so
/// the channel and the "receiving" state have one owner.
struct Encoder {
    venc::VideoChannel channel;
    venc::Encoding encoding;
};

/// The whole capture path: SYS, the VB floorplan, VI, ISP, a VPSS group and the
/// link between VI and that group -- in one construction, torn down in reverse.
///
/// This is the capability the rest of the library is missing a token for. The
/// vendor gives VPSS and VENC no `Init`, so there is nothing to hang a
/// "pipeline is up" proof on; a `Capture` is that proof, and `encode` exists only
/// on it. Holding one means the bring-up succeeded, and that is the only way to
/// obtain a VENC channel that this library offers.
class Capture {
public:
    [[nodiscard]] static std::expected<Capture, std::string> open(const Config& config);

    Capture(const Capture&) = default;
    Capture& operator=(const Capture&) = default;
    ~Capture() = default;

    /// A frame from the group's channel; `nullopt` on timeout.
    [[nodiscard]] std::expected<std::optional<Frame>, std::string> receive(Timeout timeout) const;

    /// Lock or release AE/AWB after the pipeline is running.
    [[nodiscard]] std::expected<void, std::string> set_exposure(const Exposure& exposure) const;

    /// A VENC channel fed by this pipeline. `config.size` must match `width()` by
    /// `height()`: the channel is fed from this group and cannot encode more than
    /// the group produces.
    [[nodiscard]] std::expected<Encoder, std::string> encode(const venc::VideoConfig& config) const;

    [[nodiscard]] PixelFormat format() const noexcept;
    [[nodiscard]] std::uint32_t width() const noexcept;
    [[nodiscard]] std::uint32_t height() const noexcept;
    [[nodiscard]] std::int32_t sensor_fps() const noexcept;

private:
    struct State;

    explicit Capture(std::shared_ptr<const State> state) noexcept;

    std::shared_ptr<const State> state_;
};

} // namespace cvi::camera
