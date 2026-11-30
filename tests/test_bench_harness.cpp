#include "harness.hpp"

#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

namespace {
using namespace cqe;
using namespace cqe::bench;

TEST(BenchRange, EmptyZeroTinyAndFull) {
  const std::array<std::int64_t, 3> times{3, 5, 7};
  EXPECT_EQ(range_for_selectivity({}, 1).matches, 0U);
  for (double target : {0., 0.01}) {
    const auto s = range_for_selectivity(times, target);
    EXPECT_LT(s.range.hi, times.front());
    EXPECT_EQ(s.matches, 0U);
  }
  const auto all = range_for_selectivity(times, 1, 2);
  EXPECT_EQ(all.range.lo, 3);
  EXPECT_EQ(all.range.hi, 7);
  EXPECT_EQ(all.matches, 3U);
}

TEST(BenchRange, ExtremesAndTiedBoundaries) {
  using Limits = std::numeric_limits<std::int64_t>;
  const std::array times{Limits::min(), std::int64_t{3}, std::int64_t{3}, Limits::max()};
  const auto zero = range_for_selectivity(times, 0);
  EXPECT_GT(zero.range.lo, zero.range.hi);
  EXPECT_EQ(zero.matches, 0U);
  const auto mid = range_for_selectivity(times, 0.25);
  EXPECT_EQ(mid.range.lo, 3);
  EXPECT_EQ(mid.range.hi, 3);
  EXPECT_EQ(mid.matches, 2U);
  EXPECT_EQ(range_for_selectivity(times, 1).matches, 4U);
  EXPECT_EQ(range_for_selectivity(times, 0.25, 3).range.hi, Limits::max());
  const std::array<std::int64_t, 5> uneven{1, 2, 3, 50, 99};
  EXPECT_EQ(range_for_selectivity(uneven, 0.2).range.lo, 50);
}

TEST(BenchDevices, SmallestIdAtEachFrequency) {
  std::vector<Event> rows;
  for (const int id : {4, 4, 4, 1, 1, 1, 5, 5, 0, 2}) {
    rows.push_back({0, id, 0});
  }
  EXPECT_EQ(devices_by_frequency(rows, 7), (std::array{1, 5, 0, 7}));
  EXPECT_EQ(devices_by_frequency(std::span(rows).first(1), 7), (std::array{4, 4, 4, 7}));
}

TEST(BenchTiming, MedianOutsideClosedInterval) {
  const Times base{3, 1, 4, 2, 5};
  EXPECT_FALSE(repetition_flag(base, {7, 1, 2, 4, 0}));
  EXPECT_FALSE(repetition_flag(base, {5, 9, 7, 3, 2}));
  EXPECT_FALSE(repetition_flag(base, {1, 1, 1, 0, 8}));
  EXPECT_TRUE(repetition_flag(base, {0, 2, 7, 6, 8}));
  EXPECT_TRUE(repetition_flag(base, {0, 0, 0, 1, 9}));
}

TEST(BenchCsv, HeaderOrderAndEmptyFields) {
  std::ostringstream header, row;
  write_header(header);
  EXPECT_TRUE(header.str().starts_with("experiment,rows,capacity,ordering,"));
  EXPECT_TRUE(header.str().ends_with("result_count,result_sum,build_stage\n"));
  write_row(row, {{"experiment", "exp1"}, {"capacity", "1024"}});
  EXPECT_TRUE(row.str().starts_with("exp1,,1024,,"));
  const auto names = header.str(), values = row.str();
  EXPECT_EQ(std::count(names.begin(), names.end(), ','),
            std::count(values.begin(), values.end(), ','));
}

TEST(BenchCsv, RejectsInvalidFieldsBeforeWriting) {
  for (const Fields& fields : {Fields{{"unknown", "value"}}, Fields{{"experiment", "a,b"}},
                               Fields{{"experiment", "a\"b"}}, Fields{{"experiment", "a\nb"}},
                               Fields{{"experiment", "a\rb"}}}) {
    std::ostringstream out;
    EXPECT_THROW(write_row(out, fields), std::invalid_argument);
    EXPECT_TRUE(out.str().empty());
  }
}
}  // namespace
