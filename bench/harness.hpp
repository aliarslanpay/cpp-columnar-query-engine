#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "cqe/types.hpp"

namespace cqe::bench {

struct RangeSelection {
  TimestampRange range;
  std::size_t matches;
};

// Input is sorted. Start is a row position, clamped so the requested window fits.
// Without a start the window is centered. Equal timestamps at either end are included.
RangeSelection range_for_selectivity(std::span<const std::int64_t> times, double target,
                                     std::optional<std::size_t> start = {});

// Most, upper median and least frequent present devices (smallest id at each frequency),
// followed by an absent id. Input is nonempty and ids are in [0, device_count).
std::array<std::int32_t, 4> devices_by_frequency(std::span<const Event> rows,
                                                 std::int32_t device_count);

using Times = std::array<double, 5>;
// True when the median 2r time lies outside the closed range of the r times.
bool repetition_flag(const Times& base, Times doubled);

// The CSV header names the fields in output order. query_id distinguishes repeated predicates
// with different roles; max_threads groups selector comparisons. result_count and result_sum
// are the verified aggregates (micro kernels return only a count). build_stage names the
// construction step. first_set records which repetition set starts each pair. sample is
// the pair number (1 through 5). Build records leave query and sampling fields empty.
using Fields = std::map<std::string, std::string, std::less<>>;
void write_header(std::ostream& out);
void write_row(std::ostream& out, const Fields& fields);
std::string decimal(double value);
void report_flag(const Fields& config, bool flagged);
bool verify_result(const Fields& config, QueryResult actual, QueryResult expected);

using Clock = std::chrono::steady_clock;
using Pointers = std::array<const void*, 3>;

// Expose the operation's data pointers to the compiler and clobber memory before each call
// so that repeated calls cannot be hoisted or merged.
inline void escape(const Pointers& data) {
  __asm__ __volatile__("" : : "g"(data[0]), "g"(data[1]), "g"(data[2]) : "memory");
}

struct Batch {
  std::int64_t elapsed_ns;
  std::uint64_t checksum;
};

// Time exactly reps calls with a steady clock. Consume each result through a compiler sink
// and add its unsigned value to the returned checksum (wrapping modulo 2^64).
template <class Operation>
Batch timed_batch(const Pointers& data, std::uint64_t reps, const Operation& operation) {
  std::uint64_t checksum = 0;
  const auto start = Clock::now();
  for (std::uint64_t i = 0; i < reps; ++i) {
    escape(data);
    const std::uint64_t value = operation();
    __asm__ __volatile__("" : : "g"(value));
    checksum += value;
  }
  const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
  return {elapsed.count(), checksum};
}

// The caller has already warmed up and verified the configuration. Calibrate r by doubling
// until one batch reaches 5 ms. Time and write five r/2r pairs in the requested order,
// including per-call times and checksums. Report the flag after both sets are complete.
template <class Operation>
void measure(std::ostream& out, Fields config, const Pointers& data, bool reverse_samples,
             const Operation& operation) {
  std::uint64_t reps = 1;
  while (timed_batch(data, reps, operation).elapsed_ns < 5'000'000) {
    reps *= 2;
  }
  Times base{}, doubled{};
  config["first_set"] = reverse_samples ? "2r" : "r";
  for (std::size_t i = 0; i < base.size(); ++i) {
    config["sample"] = std::to_string(i + 1);
    for (const bool twice : {reverse_samples, !reverse_samples}) {
      const auto count = twice ? 2 * reps : reps;
      auto& times = twice ? doubled : base;
      const Batch batch = timed_batch(data, count, operation);
      times[i] = static_cast<double>(batch.elapsed_ns) / static_cast<double>(count);
      config["repetition_set"] = twice ? "2r" : "r";
      config["repetitions"] = std::to_string(count);
      config["elapsed_ns"] = std::to_string(batch.elapsed_ns);
      config["ns_per_query"] = decimal(times[i]);
      config["checksum"] = std::to_string(batch.checksum);
      write_row(out, config);
    }
  }
  report_flag(config, repetition_flag(base, doubled));
}

}  // namespace cqe::bench
