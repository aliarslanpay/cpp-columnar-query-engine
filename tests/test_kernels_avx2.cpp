#include "cqe/kernels.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

#include "test_util.hpp"

namespace cqe {
namespace {

using test::kInt32Max;
using test::kInt32Min;
using test::kInt64Max;
using test::kInt64Min;

template <class Scalar, class Avx2>
void expect_same_selection(std::size_t size, Scalar scalar, Avx2 avx2) {
  constexpr RowOffset sentinel = 0xDEADBEEF;
  constexpr std::size_t slack = 8;
  std::vector<RowOffset> expected(size);
  // Start one element into the buffer to exercise an unaligned output store.
  std::vector<RowOffset> buffer(1 + size + slack, sentinel);
  const auto out = std::span<RowOffset>(buffer).subspan(1);
  const std::size_t expected_count = scalar(expected);
  const std::size_t count = avx2(out);

  EXPECT_EQ(buffer.front(), sentinel);
  for (const RowOffset v : out.subspan(size)) {
    EXPECT_EQ(v, sentinel);
  }
  ASSERT_EQ(count, expected_count);
  ASSERT_LE(count, size);
  EXPECT_TRUE(std::ranges::equal(out.first(count), std::span(expected).first(expected_count)));
}

void expect_range(std::span<const std::int64_t> column, std::int64_t lo, std::int64_t hi) {
  expect_same_selection(
      column.size(), [&](std::span<RowOffset> out) { return select_range(column, lo, hi, out); },
      [&](std::span<RowOffset> out) { return select_range_avx2(column, lo, hi, out); });
}

void expect_equals(std::span<const std::int32_t> column, std::int32_t value) {
  expect_same_selection(
      column.size(), [&](std::span<RowOffset> out) { return select_equals(column, value, out); },
      [&](std::span<RowOffset> out) { return select_equals_avx2(column, value, out); });
}

template <class T, std::size_t Lanes, class Check>
void check_all_masks(Check check) {
  for (const std::size_t prefix : std::array<std::size_t, 3>{0, Lanes - 1, Lanes}) {
    for (unsigned mask = 0; mask < (1U << Lanes); ++mask) {
      SCOPED_TRACE(::testing::Message() << "prefix=" << prefix << " mask=" << mask);
      std::array<T, 2 * Lanes + 1> column{};
      for (std::size_t i = 0; i < prefix; ++i) {
        column[i] = 1;
      }
      for (std::size_t lane = 0; lane < Lanes; ++lane) {
        column[prefix + lane] = static_cast<T>((mask >> lane) & 1U);
      }
      check(std::span<const T>(column).first(prefix + Lanes + 1));
    }
  }
}

TEST(KernelAvailability, SupportedImpliesCompiled) {
  EXPECT_TRUE(!avx2_supported() || avx2_compiled());
}

TEST(Avx2Selection, ShortColumnsAndMisalignedSlices) {
  if (!avx2_supported()) GTEST_SKIP() << "AVX2 is unavailable";
  std::array<std::int64_t, 30> timestamps{};
  std::array<std::int32_t, 30> devices{};
  for (std::size_t i = 0; i < timestamps.size(); ++i) {
    timestamps[i] = static_cast<std::int64_t>(i % 5);
    devices[i] = static_cast<std::int32_t>(i % 3);
  }
  expect_range({}, 0, 0);
  expect_equals({}, 0);
  for (std::size_t offset = 0; offset <= 7; ++offset) {
    for (std::size_t size = 0; size <= 23; ++size) {
      SCOPED_TRACE(::testing::Message() << "offset=" << offset << " size=" << size);
      expect_range(std::span<const std::int64_t>(timestamps).subspan(offset, size), 2, 3);
      expect_equals(std::span<const std::int32_t>(devices).subspan(offset, size), 1);
    }
  }
}

TEST(Avx2Selection, AllRangeAndEqualityPatterns) {
  if (!avx2_supported()) GTEST_SKIP() << "AVX2 is unavailable";
  check_all_masks<std::int64_t, 4>([](auto column) { expect_range(column, 1, 1); });
  check_all_masks<std::int32_t, 8>([](auto column) { expect_equals(column, 1); });
}

TEST(Avx2Selection, RandomSelectionsAcrossMatchDensities) {
  if (!avx2_supported()) GTEST_SKIP() << "AVX2 is unavailable";
  for (std::uint64_t seed = 0; seed < 32; ++seed) {
    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<std::int64_t> timestamp(-1000, 1000);
    std::uniform_int_distribution<std::int32_t> other_device(1, kInt32Max);
    for (const int density : {0, 1, 50, 100}) {
      SCOPED_TRACE(::testing::Message() << "seed=" << seed << " density=" << density);
      std::vector<std::int64_t> timestamps(1024 + seed % 8);
      std::vector<std::int32_t> devices(timestamps.size());
      for (std::size_t i = 0; i < timestamps.size(); ++i) {
        const std::int64_t value = timestamp(rng);
        timestamps[i] = percent(rng) < density ? value : value + 3000;
        devices[i] = percent(rng) < density ? 0 : other_device(rng);
      }
      expect_range(timestamps, -1000, 1000);
      expect_equals(devices, 0);
    }
  }
}

TEST(Avx2Selection, SignedLimitsAndClosedBounds) {
  if (!avx2_supported()) GTEST_SKIP() << "AVX2 is unavailable";
  const std::array<std::int64_t, 11> timestamps{
      kInt64Min, kInt64Min + 1, -3, -2, 0, 2, 3, kInt64Max - 1, kInt64Max, kInt64Min, kInt64Max};
  expect_range(timestamps, kInt64Min, kInt64Max);
  expect_range(timestamps, kInt64Min, kInt64Min);
  expect_range(timestamps, kInt64Max, kInt64Max);
  expect_range(timestamps, kInt64Min + 1, kInt64Max - 1);
  expect_range(timestamps, -2, 2);
  expect_range(timestamps, 2, -2);
  expect_range(timestamps, kInt64Max, kInt64Min);

  const std::array<std::int32_t, 9> devices{kInt32Min, 2, 0, 0, 0, 0, 0, 0, kInt32Max};
  for (const auto target : {kInt32Min, kInt32Max, 3}) {
    expect_equals(devices, target);
  }
  expect_equals(std::vector<std::int32_t>(19, kInt32Max), kInt32Max);
}

TEST(Avx2Selection, DispatchMatchesDirectCalls) {
  if (!avx2_supported()) GTEST_SKIP() << "AVX2 is unavailable";
  const std::array<std::int64_t, 9> timestamps{-3, 2, -5, 1, 2, 9, 3, 8, 2};
  const std::array<std::int32_t, 9> devices{0, 1, 1, 0, 1, 0, 1, 1, 1};
  for (const KernelSet set : {KernelSet::Scalar, KernelSet::Avx2}) {
    expect_same_selection(
        timestamps.size(),
        [&](std::span<RowOffset> out) {
          return set == KernelSet::Scalar ? select_range(timestamps, 1, 3, out)
                                          : select_range_avx2(timestamps, 1, 3, out);
        },
        [&](std::span<RowOffset> out) { return select_range(set, timestamps, 1, 3, out); });
    expect_same_selection(
        devices.size(),
        [&](std::span<RowOffset> out) {
          return set == KernelSet::Scalar ? select_equals(devices, 1, out)
                                          : select_equals_avx2(devices, 1, out);
        },
        [&](std::span<RowOffset> out) { return select_equals(set, devices, 1, out); });
  }
}

}  // namespace
}  // namespace cqe
