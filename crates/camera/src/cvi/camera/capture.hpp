#pragma once

#include <cvi/frame/frame.hpp>
#include <cvi/sys/sys.hpp>
#include <cvi/sys/timeout.hpp>
#include <cvi/venc/venc.hpp>
#include <cvi/vi/vi.hpp>
#include <cvi/vpss/group.hpp>
#include <cvi/vpss/vpss.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

namespace cvi::camera {

struct Config {
    /// Where the sensor ini is and what keeps its floorplan alive.
    vi::Config sensor{};
    /// Common-pool block size in bytes; 0 asks for the sensor's calculated
    /// minimum. The floorplan is two pools because that is what this board's ION
    /// heap admits (see `VbPools`).
    std::uint32_t vi_pool_size = 0;
    std::uint32_t vi_pool_count = 6;
    /// The channel the pipeline hands out.
    vpss::Output output{};
    /// Applied once the stack is up; `exposure_us == 0` leaves 3A automatic.
    vi::Exposure exposure{};
};

/// A channel plus the token that turns it on. Returned by `Capture::encode`, so
/// the channel and the "receiving" state have one owner.
struct Encoder {
    venc::VideoChannel channel;
    venc::Encoding encoding;
};

/// The composition, and the only thing that knows the order: SYS, the VB
/// floorplan, VI/ISP, a VPSS group, the link between them -- and `encode`, which
/// needs all of it but can only be reached through here.
///
/// It is deliberately thin. The bring-up lives in `vi::Vi`, the channel in
/// `vpss::Group`, and every piece is usable on its own; what this type adds is
/// the order plus the fact that a `Capture` exists only if all of it worked.
///
/// Nothing here depends on member declaration order for correctness: the `Link`
/// holds both endpoints, each endpoint holds its owner, and `vi::Vi` holds the
/// floorplan. Destroying the members in any order releases the same graph.
class Capture {
public:
    [[nodiscard]] static std::expected<Capture, std::string> open(const Config& config);

    Capture(const Capture&) = default;
    Capture& operator=(const Capture&) = default;
    ~Capture() = default;

    /// A frame from the group's channel; `nullopt` on timeout.
    [[nodiscard]] std::expected<std::optional<Frame>, std::string> receive(Timeout timeout) const;

    /// Lock or release AE/AWB after the pipeline is running.
    [[nodiscard]] std::expected<void, std::string> set_exposure(const vi::Exposure& exposure) const;

    /// What the device currently holds; see `Vi::exposure`.
    [[nodiscard]] std::expected<vi::Exposure, std::string> exposure() const;

    /// A VENC channel fed by this pipeline. `config.size` must match `width()` by
    /// `height()`: the channel is fed from this group and cannot encode more than
    /// the group produces.
    [[nodiscard]] std::expected<Encoder, std::string> encode(const venc::VideoConfig& config) const;

    [[nodiscard]] PixelFormat format() const noexcept;
    /// Sensor geometry: what the VI channel streams, before the VPSS channel
    /// crops or scales it.
    [[nodiscard]] std::uint32_t width() const noexcept;
    [[nodiscard]] std::uint32_t height() const noexcept;
    /// Geometry of the channel this pipeline hands out -- what an encoder fed by
    /// it must be configured for. `width()` is the sensor, so the two differ
    /// whenever the output scales.
    [[nodiscard]] std::uint32_t output_width() const noexcept;
    [[nodiscard]] std::uint32_t output_height() const noexcept;
    [[nodiscard]] std::int32_t sensor_fps() const noexcept;

private:
    struct State;

    explicit Capture(std::shared_ptr<const State> state) noexcept;

    std::shared_ptr<const State> state_;
};

} // namespace cvi::camera
