#include "harness.hpp"

#include <charconv>
#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace cqe::bench {
namespace {

constexpr std::string_view columns[] = {
    "experiment", "rows", "capacity", "ordering", "distribution", "seed", "predicate", "lo", "hi",
    "device", "target_selectivity", "actual_selectivity", "layout", "strategy", "mode", "kernels",
    "threads", "auto_strategy", "auto_threads", "blocks_total", "blocks_scanned", "rows_examined",
    "rows_matched", "first_set", "repetition_set", "sample", "repetitions", "elapsed_ns",
    "ns_per_query", "checksum", "query_id", "max_threads", "result_count", "result_sum",
    "build_stage"};

void describe(const Fields& config) {
  for (const auto key : {"experiment", "rows", "capacity", "ordering", "distribution", "seed",
                         "query_id", "layout", "strategy", "mode", "kernels", "threads",
                         "max_threads", "first_set"}) {
    const auto it = config.find(key);
    if (it != config.end()) {
      std::cerr << ' ' << key << '=' << it->second;
    }
  }
}

}  // namespace

RangeSelection range_for_selectivity(std::span<const std::int64_t> times, double target,
                                     std::optional<std::size_t> start) {
  if (!(target >= 0 && target <= 1)) {
    throw std::invalid_argument("selectivity outside [0,1]");
  }
  const auto count = static_cast<std::size_t>(
      std::round(static_cast<long double>(target) * times.size()));
  if (times.empty() || count == 0) {
    if (times.empty() || times.front() == std::numeric_limits<std::int64_t>::min()) {
      return {{0, -1}, 0};  // No representable endpoint below INT64_MIN.
    }
    return {{times.front() - 1, times.front() - 1}, 0};
  }
  const auto room = times.size() - count;
  std::size_t first;
  if (start) {
    first = std::min(*start, room);
  } else {
    const auto middle = std::midpoint(times.front(), times.back());
    const auto pivot = static_cast<std::size_t>(
        std::lower_bound(times.begin(), times.end(), middle) - times.begin());
    first = std::min(room, pivot - std::min(pivot, count / 2));
  }
  const TimestampRange range{times[first], times[first + count - 1]};
  const auto begin = std::lower_bound(times.begin(), times.end(), range.lo);
  const auto end = std::upper_bound(begin, times.end(), range.hi);
  return {range, static_cast<std::size_t>(end - begin)};
}

std::array<std::int32_t, 4> devices_by_frequency(std::span<const Event> rows,
                                                 std::int32_t device_count) {
  if (rows.empty() || device_count <= 0) {
    throw std::invalid_argument("device frequencies need a nonempty population");
  }
  std::vector<std::size_t> counts(static_cast<std::size_t>(device_count));
  for (const auto& row : rows) {
    if (row.device_id < 0 || row.device_id >= device_count) {
      throw std::invalid_argument("device outside configured population");
    }
    ++counts[static_cast<std::size_t>(row.device_id)];
  }
  auto sorted = counts;
  std::erase(sorted, 0U);
  std::sort(sorted.begin(), sorted.end());
  const auto first_id = [&](std::size_t frequency) {
    return static_cast<std::int32_t>(std::find(counts.begin(), counts.end(), frequency)
                                     - counts.begin());
  };
  return {first_id(sorted.back()), first_id(sorted[sorted.size() / 2]), first_id(sorted.front()),
          device_count};
}

bool repetition_flag(const Times& base, Times doubled) {
  std::sort(doubled.begin(), doubled.end());
  const auto [low, high] = std::minmax_element(base.begin(), base.end());
  const double median = doubled[doubled.size() / 2];
  return median < *low || median > *high;
}

std::string decimal(double value) {
  char buffer[64];
  const auto result = std::to_chars(std::begin(buffer), std::end(buffer), value);
  if (result.ec != std::errc{}) {
    throw std::runtime_error("cannot format numeric field");
  }
  return {buffer, result.ptr};
}

void write_header(std::ostream& out) {
  for (const auto key : columns) {
    out << (key == columns[0] ? "" : ",") << key;
  }
  out << '\n';
}

void write_row(std::ostream& out, const Fields& fields) {
  for (const auto& [key, value] : fields) {
    if (std::find(std::begin(columns), std::end(columns), key) == std::end(columns) ||
        value.find_first_of(",\r\n\"") != std::string::npos) {
      throw std::invalid_argument("invalid CSV field: " + key);
    }
  }
  for (const auto key : columns) {
    if (key != columns[0]) {
      out << ',';
    }
    const auto it = fields.find(key);
    if (it != fields.end()) {
      out << it->second;
    }
  }
  out << '\n';
}

void report_flag(const Fields& config, bool flagged) {
  std::cerr << "verified=yes repetition_flag=" << (flagged ? "yes" : "no");
  describe(config);
  std::cerr << '\n';
}

bool verify_result(const Fields& config, QueryResult actual, QueryResult expected) {
  if (actual == expected) {
    return true;
  }
  std::cerr << "reference mismatch";
  describe(config);
  std::cerr << " actual=(" << actual.count << ',' << actual.sum << ") expected=("
            << expected.count << ',' << expected.sum << ")\n";
  return false;
}

}  // namespace cqe::bench
