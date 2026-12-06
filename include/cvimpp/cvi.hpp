#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>

namespace cvimpp
{

class Status
{
 public:
  constexpr Status() = default;
  constexpr explicit Status(int code) : code_(code) {}

  [[nodiscard]] constexpr bool Ok() const { return code_ == 0; }
  [[nodiscard]] constexpr int Code() const { return code_; }
  [[nodiscard]] bool IsFrameDropped() const;
  [[nodiscard]] constexpr explicit operator bool() const { return Ok(); }

 private:
  int code_{};
};

// Status carries the failures the middleware reports, both from `Create()` and from
// the per-frame calls that can fail at run time.  Allocation failure is not one of
// them: construction allocates, so it throws std::bad_alloc like any other type that
// uses the standard library.
inline constexpr int INVALID_ARGUMENT = -1;
inline constexpr int NOT_READY = -2;

struct ManualIspConfig
{
  // Zero keeps the vendor automatic 3A loop.  A non-zero exposure time locks
  // AE to that exposure (microseconds) with fixed gains, and locks AWB to the
  // manual gains below.  Beacon detectors run in a dark scene and want the
  // background suppressed instead of the AE lifting it to mid-grey.
  std::uint32_t exposure_us{};
  std::uint32_t again{1024};
  std::uint32_t dgain{1024};
  std::uint32_t isp_dgain{1024};
  std::uint16_t wb_rgain{1024};
  std::uint16_t wb_ggain{1024};
  std::uint16_t wb_bgain{1024};
};

struct ContextConfig
{
  // The common pool must be large enough for the sensor frame and the VPSS
  // outputs used by the application.  The implementation raises this value
  // to the sensor's calculated minimum when necessary.
  std::uint32_t vi_pool_size{};
  std::uint32_t vi_pool_count{};

  // Null selects the middleware default (/mnt/data/sensor_cfg.ini).
  const char* sensor_ini_path{};

  // Optional manual AE/AWB lock; the default leaves 3A automatic.
  ManualIspConfig manual_isp{};
};

class Capture;
class Encoder;

class Context final
{
 public:
  // 构造只有两种结果：可用的对象，或一个错误。失败不会留下"半成品"对象，所以调用方
  // 只需要处理 `expected`，不必在每次使用时再问一次"我当初建成没有"。
  // Construction has two outcomes, a usable object or an error.  A failed build
  // leaves no half-built object behind, so callers handle `expected` once instead of
  // re-checking `Ok()` at every use.
  [[nodiscard]] static std::expected<Context, Status> Create(ContextConfig config);

  /// Apply a new manual ISP configuration after the pipeline is running.
  /// `exposure_us == 0` switches AE/AWB back to the vendor automatic loop.
  [[nodiscard]] Status SetManualIsp(const ManualIspConfig& manual);

  /// What the device currently holds, in the same convention as
  /// `SetManualIsp`: `exposure_us == 0` means AE is automatic, and white
  /// balance reads back as unity gains when it is.  A caller that applies a
  /// partial update has to start from here rather than from its own copy.
  [[nodiscard]] std::expected<ManualIspConfig, Status> GetManualIsp() const;

  ~Context();

  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;
  // 默认实现在 .cpp 里给出：`Impl` 在头文件中不完整，移动构造/赋值要在那里实例化。
  // Defaulted where `Impl` is complete (the .cpp): moving needs the definition there.
  Context(Context&&) noexcept;
  Context& operator=(Context&&) noexcept;

 private:
  friend class Capture;
  friend class Encoder;

  Context(ContextConfig config, Status* error);

  struct Impl;
  std::unique_ptr<Impl> impl_{};
};

enum class PixelFormat : std::uint8_t
{
  UNKNOWN,
  NV21,
  RGB888,
};

enum class FitMode : std::uint8_t
{
  STRETCH = 0,
  LETTERBOX = 1,
  CROP = 2,
};

struct CaptureConfig
{
  int width{640};
  int height{480};
  int fps{30};
  PixelFormat format{PixelFormat::NV21};
  // VPSS channel depth, and therefore the number of frames that may be held at
  // once.  Capture rejects anything above 8.
  int depth{2};
  FitMode fit{FitMode::CROP};
};

class Frame final
{
 public:
  Frame();
  ~Frame();

  Frame(const Frame&) = delete;
  Frame& operator=(const Frame&) = delete;
  Frame(Frame&& other) noexcept;
  Frame& operator=(Frame&& other) noexcept;

  // Borrow slot inside the VPSS resource that produced the frame.  Declared so
  // that Frame stays a value type that never allocates; only the implementation
  // defines it.
  struct Slot;

  [[nodiscard]] bool Valid() const { return slot_ != nullptr; }
  [[nodiscard]] void* Data() const { return data_; }
  [[nodiscard]] int Length() const { return static_cast<int>(size_); }
  [[nodiscard]] int Width() const { return width_; }
  [[nodiscard]] int Height() const { return height_; }
  [[nodiscard]] PixelFormat Format() const { return format_; }

  // Returns the vendor frame to the VPSS resource it came from.  Safe to call
  // repeatedly.  A frame must be released before the Capture or Encoder that
  // produced it is destroyed.
  void Release();

 private:
  friend class Capture;
  friend class Encoder;

  void Assign(Slot& slot, PixelFormat format) noexcept;
  void Reset() noexcept;

  Slot* slot_{};
  std::uint8_t* data_{};
  std::size_t size_{};
  int width_{};
  int height_{};
  PixelFormat format_{PixelFormat::UNKNOWN};
};

class Capture final
{
 public:
  [[nodiscard]] static std::expected<Capture, Status> Create(Context& context,
                                                             CaptureConfig config);
  ~Capture();

  Capture(const Capture&) = delete;
  Capture& operator=(const Capture&) = delete;
  Capture(Capture&&) noexcept;
  Capture& operator=(Capture&&) noexcept;

  /// @brief VPSS group this capture owns; a group is a pipeline, not a channel.
  [[nodiscard]] int Group() const;
  [[nodiscard]] PixelFormat Format() const;

  // The returned frame owns the mapped view until Release() or destruction.
  [[nodiscard]] Status Pop(Frame& frame);

 private:
  Capture(Context& context, CaptureConfig config, Status* error);

  struct Impl;
  std::unique_ptr<Impl> impl_{};
};

enum class Codec : std::uint8_t
{
  JPEG,
  H265,
  H264,
};

struct EncoderConfig
{
  Codec codec{Codec::H264};
  int width{640};
  int height{480};
  PixelFormat format{PixelFormat::NV21};
  int input_fps{30};
  int output_fps{30};
  int bitrate_kbps{512};
  int gop{15};
  int jpg_quality{0};
};

class EncodedAccessUnitView final
{
 public:
  [[nodiscard]] std::size_t PackCount() const { return count_; }
  // Out-of-range indices return an empty span instead of reading past `count_`.
  [[nodiscard]] std::span<const std::uint8_t> Pack(std::size_t index) const
  {
    return index < count_ ? packs_[index] : std::span<const std::uint8_t>{};
  }

 private:
  friend class Encoder;

  std::array<std::span<const std::uint8_t>, 8> packs_{};
  std::size_t count_{};
};

using AccessUnitCallback = void (*)(void* context,
                                    const EncodedAccessUnitView& access_unit);

class Encoder final
{
 public:
  [[nodiscard]] static std::expected<Encoder, Status> Create(Context& context,
                                                             EncoderConfig config);
  ~Encoder();

  Encoder(const Encoder&) = delete;
  Encoder& operator=(const Encoder&) = delete;
  Encoder(Encoder&&) noexcept;
  Encoder& operator=(Encoder&&) noexcept;

  [[nodiscard]] int Channel() const;

  [[nodiscard]] Status Push(const Frame& frame);

  // The view is borrowed and valid only until callback returns.
  [[nodiscard]] Status Consume(AccessUnitCallback callback, void* context);

 private:
  Encoder(Context& context, EncoderConfig config, Status* error);

  struct Impl;
  std::unique_ptr<Impl> impl_{};
};

}  // namespace cvimpp
