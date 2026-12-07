#pragma once

namespace cvi::detail {

/// Process-local evidence that the VI/ISP stack was brought up through this
/// library (by `camera::Capture::open`).
///
/// It exists for the debug guards of the calls whose vendor implementation
/// *blocks* -- rather than returning an error -- when the pipeline is missing.
/// `CVI_VENC_CreateChn` is the one measured case: with no pipeline it did not
/// return within 75 s on the board. A token would be better, but the pipeline is
/// not always in this process (another program may hold the camera), so this is
/// an assertion, not a guarantee: it can only ever turn a hang into a message.
void mark_pipeline_up(bool up) noexcept;

[[nodiscard]] bool pipeline_up() noexcept;

} // namespace cvi::detail
