#pragma once

// SDK interop for sibling crates that talk to modules in `VIDEO_FRAME_INFO_S`.
// Includes vendor headers; user code includes `frame.hpp` instead.

#include <cvi/frame/frame.hpp>
#include <cvi/sys/mapping_cache.hpp>
#include <cvi/sys/sys.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

#include <linux/cvi_comm_video.h>

namespace cvi::sdk {

/// Builds a `Frame` out of a vendor struct: the one place allowed to name both.
class FrameAccess {
public:
    [[nodiscard]] static std::expected<Frame, std::string>
        adopt(const Sys& sys, const VIDEO_FRAME_INFO_S& info, std::shared_ptr<const void> owner,
              std::shared_ptr<const MappingCache> mappings = nullptr);

    [[nodiscard]] static VIDEO_FRAME_INFO_S to_sdk_info(const Frame& frame) noexcept;
};

/// The SDK description of `frame`, as consumers take it.
[[nodiscard]] VIDEO_FRAME_INFO_S to_sdk_info(const Frame& frame) noexcept;

/// A frame a module handed out. `owner` returns it to the module (e.g.
/// `CVI_VPSS_ReleaseChnFrame`) when the last copy of the frame is gone.
[[nodiscard]] std::expected<Frame, std::string>
    adopt(const Sys& sys, const VIDEO_FRAME_INFO_S& info, std::shared_ptr<const void> owner,
          std::shared_ptr<const MappingCache> mappings = nullptr);

} // namespace cvi::sdk
