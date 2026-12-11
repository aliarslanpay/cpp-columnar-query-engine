#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <variant>

#include "cqe/dataset.hpp"
#include "cqe/executor.hpp"
#include "cqe/kernels.hpp"
#include "cqe/reference.hpp"
#include "test_util.hpp"
#include "zone_test_util.hpp"

namespace cqe {
namespace {

using test::device;
using test::range;
using test::stats;

constexpr std::array<Event, 10> kRows{{
    {0, 7, 5}, {1, 7, -9}, {2, 3, 20}, {3, 7, 10}, {4, 8, 4},
    {5, 8, 5}, {6, 4, 1}, {7, 7, -3}, {8, 9, 8}, {9, -1, -11},
}};

TEST(IndexScan, AppliesExactFilterForCommonAndRareDevices) {
  const IndexedTable table{ZoneMappedTable{kRows, 3}};
  for (const auto mode : {ScanMode::Fused, ScanMode::SelectionVector}) {
    for (const int threads : {1, 2, 4, 8}) {
      const ScanOptions options{mode, threads};
      const Execution common = index_scan(table, DeviceEquals{7}, options);
      const Execution rare = index_scan(table, DeviceEquals{-1}, options);
      EXPECT_EQ(common.result, reference_evaluate(kRows, device(7)));
      EXPECT_EQ(common.stats, stats(4, 3, 1, 9, 4));
      EXPECT_EQ(rare.result, reference_evaluate(kRows, device(-1)));
      EXPECT_EQ(rare.stats, stats(4, 1, 3, 1, 1));
    }
  }
}

TEST(IndexScan, EmptyTableAndAbsentDevice) {
  const IndexedTable empty{ZoneMappedTable{{}, 3}};
  const IndexedTable table{ZoneMappedTable{kRows, 3}};
  EXPECT_EQ(index_scan(empty, DeviceEquals{7}), Execution{});
  EXPECT_EQ(index_scan(table, DeviceEquals{6}), (Execution{{}, stats(4, 0, 4, 0, 0)}));
}

template <class Scan>
void expect_selection_modes_match(Scan scan, QueryResult reference) {
  const Execution baseline = scan(ScanOptions{ScanMode::Fused, 1});
  EXPECT_EQ(baseline.result, reference);
  const bool has_avx2 = avx2_supported();
  for (const int threads : {1, 2, 4, 8}) {
    for (const auto kernels : {KernelChoice::Scalar, KernelChoice::Avx2, KernelChoice::Auto}) {
      if (kernels == KernelChoice::Avx2 && !has_avx2) {
        continue;
      }
      const ScanOptions options{ScanMode::SelectionVector, threads, kernels};
      EXPECT_EQ(scan(options), baseline)
          << "threads=" << threads << " kernel choice=" << ::testing::PrintToString(kernels);
    }
  }
}

TEST(StrategyExecution, FullAndIndexScansMatchAcrossSeedsOrderingsAndDistributions) {
  GeneratorConfig config;
  config.row_count = 1'031;
  config.device_count = 11;
  for (const std::uint64_t seed : {1U, 2U, 7U}) {
    config.seed = seed;
    for (const auto distribution : {DeviceDistribution::Uniform, DeviceDistribution::Zipf}) {
      config.device_distribution = distribution;
      for (const auto ordering :
           {Ordering::TimeSorted, Ordering::Shuffled, Ordering::DeviceSorted}) {
        SCOPED_TRACE(::testing::Message() << "seed=" << seed << " " << to_string(distribution)
                                         << " " << to_string(ordering));
        const auto rows = generate_events(config, ordering);
        const IndexedTable table{ZoneMappedTable{rows, 128}};
        for (std::int32_t id = -1; id <= config.device_count; ++id) {
          SCOPED_TRACE(::testing::Message() << "device=" << id);
          const Query query = device(id);
          const QueryResult reference = reference_evaluate(rows, query);
          expect_selection_modes_match(
              [&](const ScanOptions& options) {
                return index_scan(table, DeviceEquals{id}, options);
              },
              reference);
          expect_selection_modes_match(
              [&](const ScanOptions& options) { return full_scan(table.table(), query, options); },
              reference);
        }
        const auto timestamp = rows.back().timestamp;
        const Query query = range(timestamp, timestamp);
        expect_selection_modes_match(
            [&](const ScanOptions& options) { return full_scan(table.table(), query, options); },
            reference_evaluate(rows, query));
      }
    }
  }
}

TEST(FullScanWithStats, ExaminesEveryRowAndBlockForBothPredicates) {
  const ZoneMappedTable table{kRows, 3};
  for (const Query query : {device(7), range(8, 9), range(9, 8)}) {
    const QueryResult expected = reference_evaluate(kRows, query);
    for (const auto mode : {ScanMode::Fused, ScanMode::SelectionVector}) {
      for (const int threads : {1, 4}) {
        const Execution execution = full_scan(table, query, ScanOptions{mode, threads});
        EXPECT_EQ(execution.result, expected);
        EXPECT_EQ(execution.stats, stats(4, 4, 0, 10, static_cast<std::uint64_t>(expected.count)));
      }
    }
  }
}

TEST(FullScanWithStats, EmptyTableHasZeroCounters) {
  const ZoneMappedTable table{{}, 3};
  EXPECT_EQ(full_scan(table, device(7)), Execution{});
  EXPECT_EQ(full_scan(table, device(7), ScanOptions{ScanMode::SelectionVector, 4}), Execution{});
}

TEST(StrategyExecution, RejectsInvalidOptionsEvenOnEmptyTables) {
  const IndexedTable table{ZoneMappedTable{{}, 3}};
  EXPECT_THROW((void)index_scan(table, DeviceEquals{7}, ScanOptions{ScanMode::Fused, 0}),
               std::invalid_argument);
  EXPECT_THROW((void)full_scan(table.table(), device(7), ScanOptions{ScanMode::Fused, 0}),
               std::invalid_argument);
  const ScanOptions invalid_mode{static_cast<ScanMode>(-1), 1};
  EXPECT_THROW((void)index_scan(table, DeviceEquals{7}, invalid_mode), std::invalid_argument);
  EXPECT_THROW((void)full_scan(table.table(), device(7), invalid_mode), std::invalid_argument);
  EXPECT_THROW((void)auto_scan(table, device(7), 0), std::invalid_argument);
}

void expect_kernel_request_rejected(KernelChoice kernels) {
  const IndexedTable table{ZoneMappedTable{{}, 3}};
  for (const auto mode : {ScanMode::Fused, ScanMode::SelectionVector}) {
    const ScanOptions options{mode, 1, kernels};
    EXPECT_THROW((void)zone_map_scan(table.table(), device(7), options), std::invalid_argument);
    EXPECT_THROW((void)full_scan(table.table(), device(7), options), std::invalid_argument);
    EXPECT_THROW((void)index_scan(table, DeviceEquals{7}, options), std::invalid_argument);
  }
}

TEST(StrategyExecution, RejectsUnknownKernelChoice) {
  expect_kernel_request_rejected(static_cast<KernelChoice>(-1));
}

TEST(StrategyExecution, RejectsAvx2WithoutSupport) {
  if (avx2_supported()) GTEST_SKIP() << "AVX2 is supported";
  expect_kernel_request_rejected(KernelChoice::Avx2);
}

TEST(AutoScan, UsesZoneMapForAnEmptyRange) {
  const IndexedTable table{ZoneMappedTable{kRows, 3}};
  const AutoExecution answer = auto_scan(table, range(9, 8), 4);
  EXPECT_EQ(answer.plan.strategy, ScanStrategy::ZoneMap);
  EXPECT_EQ(answer.plan.threads, 1);
  EXPECT_EQ(answer.execution, (Execution{{}, stats(4, 0, 4, 0, 0)}));
}

TEST(AutoScan, UsesIndexWhenAnAbsentDeviceIsInsideAZone) {
  const IndexedTable table{ZoneMappedTable{kRows, 3}};
  const Query query = device(6);
  ASSERT_GT(zone_map_scan(table.table(), query).stats.blocks_scanned, 0U);
  const AutoExecution answer = auto_scan(table, query, 4);
  EXPECT_EQ(answer.plan.strategy, ScanStrategy::Index);
  EXPECT_EQ(answer.plan.threads, 1);
  EXPECT_EQ(answer.execution, (Execution{{}, stats(4, 0, 4, 0, 0)}));
}

TEST(AutoScan, UsesExactPostingsForEqualityAcrossBaseAndLiveDelta) {
  std::array<Event, 64> rows{};
  rows[0] = {0, 7, 5};
  IndexedTable table{ZoneMappedTable{rows, 4}};
  const std::array<Event, 4> tail{{{1, 7, -2}, {2, 8, 6}, {3, 0, 0}, {4, 0, 0}}};
  table.append(tail);
  ASSERT_EQ(table.device_index().merge_count(), 0U);

  // The zone map and index have equally many candidates for these queries.
  for (const auto id : {7, 8, 9}) {
    const Query query = device(id);
    const Execution exact = index_scan(table, DeviceEquals{id});
    ASSERT_EQ(zone_map_scan(table.table(), query).stats.blocks_scanned, exact.stats.blocks_scanned);
    for (const auto budget : {1, 2, 4, 8}) {
      const auto answer = auto_scan(table, query, budget);
      EXPECT_EQ(answer.plan.strategy, ScanStrategy::Index);
      EXPECT_EQ(answer.execution, exact);
    }
  }
  EXPECT_EQ(auto_scan(table, device(7)).execution.result, (QueryResult{2, 3}));
  EXPECT_EQ(auto_scan(table, device(8)).execution.result, (QueryResult{1, 6}));
}

TEST(AutoScan, MatchesReferenceAndReportsTheChosenScanStatistics) {
  GeneratorConfig config;
  config.device_count = 11;
  for (const std::size_t row_count : std::array<std::size_t, 3>{0, 1, 4'099}) {
    config.row_count = row_count;
    const auto rows = generate_events(config, Ordering::DeviceSorted);
    const IndexedTable table{ZoneMappedTable{rows, 128}};
    const auto queries = test::random_queries(rows, config.device_count, 71, 30);
    for (const Query& query : queries) {
      for (const int budget : {1, 4}) {
        const AutoExecution answer = auto_scan(table, query, budget);
        ASSERT_EQ(answer.execution.result, reference_evaluate(rows, query))
            << ::testing::PrintToString(query);
        EXPECT_GE(answer.plan.threads, 1);
        EXPECT_LE(answer.plan.threads, budget);
        EXPECT_EQ(answer.execution.stats.blocks_total, table.table().zone_map().layout().block_count());
        const ScanOptions options{ScanMode::Fused, answer.plan.threads};
        switch (answer.plan.strategy) {
          case ScanStrategy::Full:
            EXPECT_EQ(answer.execution, full_scan(table.table(), query, options));
            break;
          case ScanStrategy::ZoneMap:
            EXPECT_EQ(answer.execution, zone_map_scan(table.table(), query, options));
            break;
          case ScanStrategy::Index:
            ASSERT_TRUE(std::holds_alternative<DeviceEquals>(query.predicate));
            EXPECT_EQ(answer.execution, index_scan(table, std::get<DeviceEquals>(query.predicate),
                                                   options));
            break;
        }
      }
    }
  }
}

}  // namespace
}  // namespace cqe
