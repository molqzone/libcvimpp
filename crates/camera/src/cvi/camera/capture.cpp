#include <cvi/camera/capture.hpp>

#include <cvi/sys/bind.hpp>
#include <cvi/sys/pipeline.hpp>
#include <cvi/sys/status.hpp>
#include <cvi/sys/vb.hpp>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <cvi_buffer.h>
#include <cvi_sys.h>

namespace cvi::camera {

namespace {

/// The board's VB floorplan: one pool for the sensor frame, one for the encoder.
///
/// Two and not more because the vendor ION heap is small and this is the layout
/// the vendor sample fits into; a third pool fails with ENOMEM at 180 fps
/// (measured).
[[nodiscard]] std::expected<VbPools, std::string> make_pools(const Sys& sys, const vi::SensorMode& mode,
                                                             const Config& config) {
    VB_CAL_CONFIG_S calculated{};
    COMMON_GetPicBufferConfig(mode.width, mode.height, static_cast<PIXEL_FORMAT_E>(std::to_underlying(mode.format)),
                              DATA_BITWIDTH_8, COMPRESS_MODE_NONE, DEFAULT_ALIGN, &calculated);
    if (calculated.u32VBSize == 0) {
        return std::unexpected(std::string{"COMMON_GetPicBufferConfig: the sensor frame has no size"});
    }

    const std::uint32_t sensor_pool = std::max(config.vi_pool_size, calculated.u32VBSize);
    const std::uint32_t encode_pool = config.output.width * config.output.height * 3U / 2U;
    const VbPool floorplan[] = {
        {.block_size = sensor_pool, .block_count = config.vi_pool_count, .caching = Caching::cached},
        {.block_size = encode_pool, .block_count = 4, .caching = Caching::cached},
    };
    return VbPools::create(sys, floorplan);
}

} // namespace

struct Capture::State {
    State(Sys sys_in, VbPools vb_in, vi::Vi vi_in, vpss::Group group_in, Link link_in, vpss::Output output_in)
        : sys{std::move(sys_in)},
          vb{std::move(vb_in)},
          vi{std::move(vi_in)},
          group{std::move(group_in)},
          link{std::move(link_in)},
          output{output_in} {}

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    ~State() { detail::mark_pipeline_up(false); }

    Sys sys;
    VbPools vb;
    vi::Vi vi;
    vpss::Group group;
    Link link;
    vpss::Output output; // what the channel produces, for the encoder's check
};

Capture::Capture(std::shared_ptr<const State> state) noexcept : state_{std::move(state)} {}

std::expected<Capture, std::string> Capture::open(const Config& config) {
    if (config.output.width == 0 || config.output.height == 0) {
        return std::unexpected(std::string{"Capture::open: zero output size"});
    }

    auto sys = Sys::acquire();
    if (!sys) {
        return std::unexpected(std::move(sys).error());
    }

    const auto mode = vi::probe(config.sensor);
    if (!mode) {
        return std::unexpected(std::move(mode).error());
    }

    auto vb = make_pools(*sys, *mode, config);
    if (!vb) {
        return std::unexpected(std::move(vb).error());
    }

    // `Vi` keeps the floorplan alive from here on, so no declaration order in
    // `State` has to encode that.
    auto vi = vi::Vi::open(*sys, *vb, config.sensor);
    if (!vi) {
        return std::unexpected(std::move(vi).error());
    }

    const vpss::GroupConfig group_config{
        .max_width = vi->width(),
        .max_height = vi->height(),
        .input_format = vi->format(),
        .channels = {config.output},
    };
    auto group = vpss::Group::create(*sys, group_config);
    if (!group) {
        return std::unexpected(std::move(group).error());
    }

    auto link = Link::create(*sys, vi->endpoint(), group->endpoint(0));
    if (!link) {
        return std::unexpected(std::move(link).error());
    }

    if (auto ok = vi->set_exposure(config.exposure); !ok) {
        return std::unexpected(std::move(ok).error());
    }

    detail::mark_pipeline_up(true);
    return Capture{std::make_shared<const State>(*sys, std::move(*vb), std::move(*vi), std::move(*group),
                                                 std::move(*link), config.output)};
}

std::expected<std::optional<Frame>, std::string> Capture::receive(Timeout timeout) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"Capture::receive: no pipeline"});
    }
    const auto channel = state_->group.channel(0);
    if (!channel) {
        return std::unexpected(std::string{"Capture::receive: no channel"});
    }
    return channel->receive(timeout);
}

std::expected<void, std::string> Capture::set_exposure(const vi::Exposure& exposure) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"Capture::set_exposure: no pipeline"});
    }
    return state_->vi.set_exposure(exposure);
}

std::expected<vi::Exposure, std::string> Capture::exposure() const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"Capture::exposure: no pipeline"});
    }
    return state_->vi.exposure();
}

std::expected<Encoder, std::string> Capture::encode(const venc::VideoConfig& config) const {
    if (state_ == nullptr) {
        return std::unexpected(std::string{"Capture::encode: no pipeline"});
    }
    // The encoder is fed from the channel, so its size has to match the channel,
    // not the sensor: with a 320x240 output off a 640x480 sensor, comparing
    // against width() rejected every encoder the pipeline could actually feed.
    if (config.size.width != output_width() || config.size.height != output_height()) {
        return std::unexpected(std::format("Capture::encode: {}x{} asked for a {}x{} channel (sensor {}x{})",
                                           config.size.width, config.size.height, output_width(), output_height(),
                                           width(), height()));
    }

    auto channel = venc::VideoChannel::create(state_->sys, config);
    if (!channel) {
        return std::unexpected(std::move(channel).error());
    }
    auto encoding = channel->start();
    if (!encoding) {
        return std::unexpected(std::move(encoding).error());
    }
    return Encoder{.channel = std::move(*channel), .encoding = std::move(*encoding)};
}

PixelFormat Capture::format() const noexcept { return state_ != nullptr ? state_->vi.format() : PixelFormat::nv21; }

std::uint32_t Capture::width() const noexcept { return state_ != nullptr ? state_->vi.width() : 0; }

std::uint32_t Capture::height() const noexcept { return state_ != nullptr ? state_->vi.height() : 0; }

std::int32_t Capture::sensor_fps() const noexcept { return state_ != nullptr ? state_->vi.fps() : 0; }

std::uint32_t Capture::output_width() const noexcept {
    return state_ != nullptr ? state_->output.width : 0;
}

std::uint32_t Capture::output_height() const noexcept {
    return state_ != nullptr ? state_->output.height : 0;
}

} // namespace cvi::camera
