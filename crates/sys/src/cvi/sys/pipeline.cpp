#include <cvi/sys/pipeline.hpp>

#include <atomic>

namespace cvi::detail {

namespace {

std::atomic<bool> g_pipeline_up{false};

} // namespace

void mark_pipeline_up(bool up) noexcept { g_pipeline_up.store(up, std::memory_order_release); }

bool pipeline_up() noexcept { return g_pipeline_up.load(std::memory_order_acquire); }

} // namespace cvi::detail
