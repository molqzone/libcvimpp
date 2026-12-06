#pragma once

#include <cvi/frame/format.hpp>
#include <cvi/sys/bind.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/vb.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace cvi::vi {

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
};

/// What the ini and the picture-size tables say, before any hardware is touched.
/// `camera::Capture` needs it to size the VB floorplan, which has to exist before
/// anything is switched on.
struct SensorMode {
    std::uint32_t width;
    std::uint32_t height;
    PixelFormat format;
};

[[nodiscard]] std::expected<SensorMode, std::string> probe(const Config& config);

/// The video input: one device, one pipe, one channel, and the ISP that goes with
/// it, brought up by the vendor's `SAMPLE_PLAT_VI_INIT`.
///
/// The vendor couples VI and ISP in that one call -- it parses the ini, powers
/// the MIPI receiver, probes the sensor, creates and opens the ISP, registers
/// AE/AWB and picks up the mode the sensor actually streams. This type is named
/// after the half of that work a caller recognises, and its doc says so rather
/// than pretending the two can be separated without rewriting the sample.
///
/// A shared handle; the stack is torn down with the last copy.
class Vi {
public:
    /// `pools` is not optional: the VI channel allocates its frames from the VB
    /// floorplan, and with none configured the vendor bring-up does not fail
    /// cleanly -- `vi_sdk_enable_chn` reports ENOMEM and the sample then faults
    /// (measured: SIGSEGV). Taking the floorplan as an argument is the only way
    /// to make that state unreachable.
    [[nodiscard]] static std::expected<Vi, std::string> open(const Sys& sys, const VbPools& pools,
                                                             const Config& config);

    Vi(const Vi&) = default;
    Vi& operator=(const Vi&) = default;
    ~Vi() = default;

    /// The channel as a bind source. The endpoint keeps this stack alive, so a
    /// `Link` cannot outlive the VI it binds.
    [[nodiscard]] Endpoint endpoint() const noexcept;

    /// The geometry the sensor actually streams, not what the ini asked for: the
    /// picture-size table only knows the full sensor, so a cropped mode comes
    /// back as the full size there.
    [[nodiscard]] std::uint32_t width() const noexcept;
    [[nodiscard]] std::uint32_t height() const noexcept;
    [[nodiscard]] PixelFormat format() const noexcept;
    [[nodiscard]] std::int32_t fps() const noexcept;

    /// Lock or release AE/AWB after the stack is up.
    [[nodiscard]] std::expected<void, std::string> set_exposure(const Exposure& exposure) const;

    /// What the device currently holds.
    ///
    /// A partial update needs this: a caller that wants to change only the gain
    /// has to start from the values in the device, not from a copy it has been
    /// keeping in step by hand. `exposure_us == 0` means AE is automatic -- the
    /// vendor loop owns the exposure, and the gains in that case are not
    /// meaningful. White balance follows the same convention: manual gains are
    /// reported as held, automatic as 1024.
    [[nodiscard]] std::expected<Exposure, std::string> exposure() const;

private:
    struct State;

    explicit Vi(std::shared_ptr<const State> state) noexcept;

    std::shared_ptr<const State> state_;
};

} // namespace cvi::vi
