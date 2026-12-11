// OMPT tool for untimed team-size checks in validate_scans.cpp.
#include <atomic>

#include <omp-tools.h>

namespace {
std::atomic<unsigned> observed_team = 0;

void implicit_task(ompt_scope_endpoint_t endpoint, ompt_data_t*, ompt_data_t*,
                   unsigned team, unsigned, int) {
  if (endpoint == ompt_scope_begin && team > 1) {
    observed_team.store(team, std::memory_order_relaxed);
  }
}

int initialize(ompt_function_lookup_t lookup, int, ompt_data_t*) {
  const auto set_callback = reinterpret_cast<ompt_set_callback_t>(lookup("ompt_set_callback"));
  return set_callback && set_callback(ompt_callback_implicit_task,
      reinterpret_cast<ompt_callback_t>(implicit_task)) >= ompt_set_sometimes;
}
}  // namespace

extern "C" ompt_start_tool_result_t* ompt_start_tool(unsigned, const char*) {
  static ompt_start_tool_result_t tool{initialize, nullptr, {0}};
  return &tool;
}

extern "C" void reset_observed_team() noexcept {
  observed_team.store(0, std::memory_order_relaxed);
}

extern "C" unsigned read_observed_team() noexcept {
  return observed_team.load(std::memory_order_relaxed);
}
