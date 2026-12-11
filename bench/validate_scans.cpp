// Focused scan experiments. Build and invocation are documented in docs/MEASUREMENTS.md.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <numeric>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <omp.h>

#include "cqe/dataset.hpp"
#include "cqe/executor.hpp"
#include "cqe/kernels.hpp"
#include "cqe/parallel_scan.hpp"
#include "cqe/reference.hpp"

extern "C" void reset_observed_team() noexcept;
extern "C" unsigned read_observed_team() noexcept;

namespace {
using namespace cqe;
using Clock = std::chrono::steady_clock;
constexpr std::array kTeams{1, 2, 4, 8};
constexpr std::size_t kCapacity = 1024;

struct Probe {
  Execution execution;
  ExecutionPlan plan;
  std::uint64_t extra = 0;
};

struct Operation {
  std::string name;
  int budget;
  std::function<Probe()> run;
};

struct Group {
  std::string_view experiment, fixture;
  std::size_t rows, capacity, zone_count, index_count;
};

std::string_view name(ScanStrategy strategy) {
  switch (strategy) {
    case ScanStrategy::Full: return "full";
    case ScanStrategy::ZoneMap: return "zone_map";
    case ScanStrategy::Index: return "index";
  }
  throw std::logic_error("unknown strategy");
}

std::uint64_t checksum(const Probe& value) {
  return static_cast<std::uint64_t>(value.execution.result.count) ^
         static_cast<std::uint64_t>(value.execution.result.sum) ^
         value.execution.stats.rows_examined ^ value.extra;
}

void measure(const Group& group, const IndexedTable& indexed, const Query& query,
             std::span<const Event> rows, const std::vector<Operation>& operations, bool teams) {
  const auto expected = reference_evaluate(rows, query);
  const auto& store = indexed.table().store();
  const auto* timestamps = store.timestamps().data();
  const auto* devices = store.device_ids().data();
  const auto* amounts = store.amounts().data();
  auto batch = [&](const Operation& op, std::size_t repetitions) {
    std::uint64_t sum = 0;
    const auto start = Clock::now();
    for (std::size_t i = 0; i < repetitions; ++i) {
      asm volatile("" : : "g"(timestamps), "g"(devices), "g"(amounts) : "memory");
      const auto value = checksum(op.run());
      asm volatile("" : : "g"(value));
      sum += value;
    }
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
    return std::pair{ns.count(), sum};
  };

  struct Prepared {
    Probe probe;
    unsigned actual_team;
    std::size_t repetitions = 1;
  };
  std::vector<Prepared> prepared;
  for (const auto& op : operations) {
    reset_observed_team();
    auto value = op.run();
    if (value.execution.result != expected) {
      throw std::runtime_error("reference mismatch in " + op.name);
    }
    const unsigned observed = read_observed_team();
    const unsigned actual = teams ? (observed ? observed :
        static_cast<unsigned>(value.execution.stats.blocks_scanned != 0)) : 0;
    prepared.push_back({value, actual});
    if (!teams) {
      while (batch(op, prepared.back().repetitions).first < 1'000'000) {
        prepared.back().repetitions *= 2;
      }
    }
  }
  std::vector<std::size_t> order(operations.size());
  std::iota(order.begin(), order.end(), 0);
  std::mt19937 rng(373);
  for (int sample = 1; sample <= (teams ? 1 : 7); ++sample) {
    std::shuffle(order.begin(), order.end(), rng);
    for (const auto i : order) {
      const auto& op = operations[i];
      const auto& prep = prepared[i];
      const auto [ns, sum] = teams ? std::pair<std::int64_t, std::uint64_t>{0, 0} :
          batch(op, prep.repetitions);
      const auto& stats = prep.probe.execution.stats;
      std::cout << group.experiment << ',' << group.fixture << ',' << group.rows << ','
                << group.capacity << ',' << group.zone_count << ',' << group.index_count << ','
                << stats.blocks_scanned << ',' << stats.rows_examined << ',' << expected.count
                << ',' << op.name << ',' << op.budget << ',' << name(prep.probe.plan.strategy)
                << ',' << prep.probe.plan.threads << ',';
      if (teams) {
        std::cout << prep.actual_team;
      }
      std::cout << ',' << sample << ',' << prep.repetitions << ',' << ns << ',' << sum << '\n';
    }
  }
}

std::vector<Event> rows_of_size(std::size_t size) {
  std::vector<Event> rows;
  rows.reserve(size);
  for (std::size_t i = 0; i < size; ++i) {
    rows.push_back({static_cast<std::int64_t>(i), i % 2 == 0 ? 0 : 9,
                    static_cast<std::int64_t>(i % 17) - 8});
  }
  return rows;
}

void run_group(std::string_view experiment, std::string_view fixture, std::span<const Event> rows,
               std::size_t capacity, Query query, bool teams, bool all_teams = false,
               std::size_t appended = 0) {
  IndexedTable indexed{ZoneMappedTable{rows.first(rows.size() - appended), capacity}};
  if (appended != 0) {
    indexed.append(rows.last(appended));
    if (indexed.device_index().merge_count() != 0) {
      throw std::logic_error("expected a live delta");
    }
  }
  const auto& table = indexed.table();
  const auto* equality = std::get_if<DeviceEquals>(&query.predicate);
  const auto zones = table.zone_map().candidate_blocks(query.predicate).size();
  const auto postings = equality ? indexed.device_index().candidate_blocks(equality->value).size() : 0;
  // Discovery probes return the independently checked result so all timed calls share a sink.
  const auto expected = reference_evaluate(rows, query);
  std::vector<Operation> operations;
  auto add = [&](std::string name, ScanStrategy strategy, int budget, auto run) {
    operations.push_back({std::move(name), budget, [=] {
      return Probe{run(), {strategy, budget}};
    }});
  };
  const auto fused = [](int budget) { return ScanOptions{ScanMode::Fused, budget, KernelChoice::Scalar}; };
  operations.push_back({"discover_zone", 1, [&] {
    const auto ids = table.zone_map().candidate_blocks(query.predicate);
    return Probe{{expected, {}}, {ScanStrategy::ZoneMap, 1}, ids.size()};
  }});
  if (equality) {
    operations.push_back({"discover_index", 1, [&] {
      const auto ids = indexed.device_index().candidate_blocks(equality->value);
      return Probe{{expected, {}}, {ScanStrategy::Index, 1}, ids.size()};
    }});
  }
  for (const int budget : kTeams) {
    if (!all_teams && budget != 1) {
      continue;
    }
    add("full", ScanStrategy::Full, budget, [&, budget] { return full_scan(table, query, fused(budget)); });
    add("zone_map", ScanStrategy::ZoneMap, budget, [&, budget] { return zone_map_scan(table, query, fused(budget)); });
    if (equality) {
      add("index", ScanStrategy::Index, budget, [&, budget] { return index_scan(indexed, *equality, fused(budget)); });
    }
    operations.push_back({"auto", budget, [&, budget] {
      const auto result = auto_scan(indexed, query, budget);
      return Probe{result.execution, result.plan};
    }});
  }
  if (experiment == "parallel") {
    class MinimalScanner final : public BlockScanner {
     public:
      explicit MinimalScanner(std::size_t blocks) : blocks_(blocks) {}
      std::size_t block_count() const noexcept override { return blocks_; }
      std::size_t scratch_size() const noexcept override { return 0; }
      BlockPartial scan_block(std::size_t i, std::span<RowOffset>) const noexcept override {
        return {1, i + 1, 0, 0};
      }
     private:
      std::size_t blocks_;
    };
    for (const auto budget : kTeams) {
      operations.push_back({"minimal", budget, [&, budget] {
        const MinimalScanner scanner(zones);
        const auto result = scan_blocks_parallel(scanner, budget);
        return Probe{{expected, {zones, result.blocks, 0, 0, 0}},
                     {ScanStrategy::ZoneMap, budget}, result.rows_examined};
      }});
    }
  }
  if ((experiment == "parallel" || experiment == "serial") &&
      zones == table.zone_map().layout().block_count()) {
    add("staged_full", ScanStrategy::Full, 1, [&] {
      const auto ids = table.zone_map().candidate_blocks(query.predicate);
      const auto* data = ids.data();
      asm volatile("" : : "g"(data) : "memory");
      return full_scan(table, query, fused(1));
    });
  }
  if (experiment == "kernels") {
    for (const auto& choice : {std::pair{"selection_scalar", KernelChoice::Scalar},
                              std::pair{"selection_avx2", KernelChoice::Avx2}}) {
      const auto kernel = choice.second;
      if (kernel != KernelChoice::Avx2 || avx2_supported()) {
        add(choice.first, ScanStrategy::Full, 1, [&, kernel] {
          return full_scan(table, query, {ScanMode::SelectionVector, 1, kernel});
        });
      }
    }
  }
  measure({experiment, fixture, rows.size(), capacity, zones, postings}, indexed, query, rows,
          operations, teams);
}

void run(std::string_view suite, bool teams) {
  if (suite == "holdout-recheck") {
    GeneratorConfig config{1'048'576, 41};
    constexpr std::size_t capacity = 4096;
    const Query four_blocks{TimestampRange{1'700'001'355'594, 1'700'001'372'362}};
    {
      const auto rows = generate_events(config, Ordering::Shuffled);
      run_group("holdout_recheck", "uniform_shuffled_median", rows, capacity,
                {DeviceEquals{20}}, teams);
    }
    {
      const auto rows = generate_events(config, Ordering::TimeSorted);
      run_group("holdout_recheck", "uniform_time_range_9", rows, capacity, four_blocks, teams);
    }
    config.device_distribution = DeviceDistribution::Zipf;
    const auto rows = generate_events(config, Ordering::TimeSorted);
    run_group("holdout_recheck", "zipf_time_range_9", rows, capacity, four_blocks, teams);
    run_group("holdout_recheck", "zipf_time_range_2", rows, capacity,
              {TimestampRange{1'700'000'602'218, 1'700'000'604'504}}, teams, true);
    return;
  }
  if (suite == "serial") {
    auto rows = rows_of_size(128 * kCapacity);
    run_group("serial", "dense_range", rows, kCapacity,
              {TimestampRange{0, static_cast<std::int64_t>(rows.size()) - 1}}, teams);
    return;
  }
  if (suite == "priority" || suite == "all") {
    for (const std::size_t candidates : {1U, 8U, 32U, 64U, 128U}) {
      auto rows = rows_of_size(128 * kCapacity);
      for (std::size_t i = 0; i < 128; ++i) {
        auto& row = rows[(i % candidates) * kCapacity + 2 + i / candidates];
        row.device_id = 4;
        row.amount = 1;
      }
      run_group("density", "fixed_128_matches", rows, kCapacity, {DeviceEquals{4}}, teams, true);
    }
    auto edge = rows_of_size(128 * kCapacity);
    for (auto& row : edge) {
      row.device_id = 0;
    }
    for (std::size_t block = 0; block < 3; ++block) {
      edge[block * kCapacity + 1].device_id = 4;
    }
    edge[3 * kCapacity + 1].device_id = 9;
    run_group("team_edge", "three_postings_four_zones", edge, kCapacity, {DeviceEquals{4}}, teams, true);
    for (const std::size_t nblocks : {128U, 4096U}) {
      auto rows = rows_of_size(nblocks * kCapacity);
      rows[kCapacity + 1].device_id = 4;
      for (const auto device : {0, 4, 6, 11}) {
        run_group("equality", std::to_string(device), rows, kCapacity, {DeviceEquals{device}}, teams, true);
      }
      rows[rows.size() - 3].device_id = 4;
      rows[rows.size() - 4].device_id = 5;
      for (const auto device : {0, 4, 5, 6}) {
        run_group("live_delta", std::to_string(device), rows, kCapacity, {DeviceEquals{device}},
                  teams, true, 8 * kCapacity);
      }
      if (nblocks == 128) {
        for (const auto candidates : {1, 2, 3, 4, 8, 16, 19, 24, 64, 128}) {
          run_group("parallel", std::to_string(candidates), rows, kCapacity,
                    {TimestampRange{0, static_cast<std::int64_t>(candidates) * 1024 - 1}}, teams, true);
        }
      }
    }
  }
  if (suite == "controls" || suite == "all") {
    for (const std::size_t candidates : {64U, 2048U}) {
      constexpr std::size_t blocks = 4096;
      for (const auto& placement : {"contiguous", "stride", "random"}) {
        std::vector<std::size_t> ids(blocks);
        std::iota(ids.begin(), ids.end(), 0);
        std::mt19937 rng(73);
        const std::string_view kind(placement);
        if (kind == "random") {
          std::shuffle(ids.begin(), ids.end(), rng);
        }
        auto rows = rows_of_size(blocks * kCapacity);
        for (std::size_t i = 0; i < candidates; ++i) {
          const auto block = ids[kind == "stride" ? i * (blocks / candidates) : i];
          const auto start = block * kCapacity;
          for (std::size_t j = 0; j < kCapacity; ++j) {
            rows[start + j].amount = static_cast<std::int64_t>(j % 17) - 8;
            if (j % 8 == 3) {
              rows[start + j].device_id = 4;
            }
          }
        }
        run_group("locality", kind, rows, kCapacity, {DeviceEquals{4}}, teams, true);
      }
    }
    auto rows = rows_of_size(128 * kCapacity);
    for (const auto capacity : {256U, 1024U, 4096U}) {
      run_group("capacity", "narrow", rows, capacity, {TimestampRange{1, 16}}, teams, true);
      run_group("capacity", "aligned", rows, capacity, {TimestampRange{4096, 8191}}, teams, true);
    }
    for (const std::size_t matches : {0U, 1U, 10U, 128U, 512U, 1024U}) {
      for (const bool scattered : {false, true}) {
        for (std::size_t i = 0; i < rows.size(); ++i) {
          const auto j = i % kCapacity;
          const bool match = (scattered ? (j * 517) % kCapacity : j) < matches;
          rows[i].device_id = match ? 4 : 9;
          rows[i].amount = 1;
        }
        run_group("kernels", scattered ? "scattered" : "clustered", rows, kCapacity,
                  {DeviceEquals{4}}, teams);
      }
    }
  }
}
}  // namespace

int main(int argc, char** argv) {
  try {
    const std::string_view suite = argc > 1 ? argv[1] : "all";
    if (suite == "first-team" && argc == 3) {
      const auto budget = std::stoi(argv[2]);
      const auto rows = rows_of_size(128 * kCapacity);
      const ZoneMappedTable table{rows, kCapacity};
      const Query query{TimestampRange{0, 16383}};
      const auto expected = reference_evaluate(rows, query);
      const auto start = Clock::now();
      const auto execution = zone_map_scan(table, query, {ScanMode::Fused, budget});
      const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
      if (execution.result != expected) {
        throw std::runtime_error("reference mismatch in first-team scan");
      }
      std::cout << budget << ',' << elapsed.count() << '\n';
      return 0;
    }
    if (suite != "all" && suite != "priority" && suite != "controls" && suite != "serial" &&
        suite != "holdout-recheck") {
      throw std::invalid_argument(
          "expected all, priority, controls, serial, holdout-recheck or first-team <workers>");
    }
    const bool teams = argc > 2 && std::string_view(argv[2]) == "--teams";
    if (teams) {
      int reference_team = 0;
#pragma omp parallel num_threads(2) default(none) shared(reference_team)
      {
#pragma omp single
        reference_team = omp_get_num_threads();
      }
      if (reference_team > 1 && read_observed_team() != static_cast<unsigned>(reference_team)) {
        throw std::runtime_error("OpenMP tool did not observe the probe team");
      }
    }
    std::cout << "experiment,fixture,rows,capacity,zone_candidates,index_candidates,blocks_scanned,"
                 "rows_examined,rows_matched,operation,budget,selected_strategy,selected_threads,"
                 "actual_workers,sample,repetitions,elapsed_ns,checksum\n";
    run(suite, teams);
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
