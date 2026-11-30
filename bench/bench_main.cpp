// Runs one scan experiment and writes its verified samples and environment.
#include "environment_record.hpp"
#include "harness.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <vector>

#include <unistd.h>

#include "cqe/dataset.hpp"
#include "cqe/executor.hpp"
#include "cqe/kernels.hpp"
#include "cqe/reference.hpp"

namespace {
using namespace cqe;
using namespace cqe::bench;

struct Options {
  std::string experiment, part;
  std::size_t rows = 1'048'576, capacity = 1024;
  std::uint64_t seed = 7;
  std::optional<int> threads;
  std::filesystem::path out;
  std::optional<std::string_view> commit;
  std::optional<bool> dirty;
  bool smoke = false;
  bool reverse_samples = false;
};

template <class T>
T number(std::string_view value) {
  T result{};
  const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
  if (error != std::errc{} || end != value.data() + value.size()) {
    throw std::invalid_argument("invalid integer: " + std::string(value));
  }
  return result;
}

Options parse(int argc, char* argv[]) {
  if (argc < 2) {
    throw std::invalid_argument("usage: cqe_bench exp1..exp6 [options]");
  }
  Options o;
  o.experiment = argv[1];
  if (o.experiment.size() != 4 || !o.experiment.starts_with("exp") ||
      o.experiment[3] < '1' || o.experiment[3] > '6') {
    throw std::invalid_argument("unknown experiment");
  }
  bool rows_given = false;
  for (int i = 2; i < argc; ++i) {
    const std::string_view key = argv[i];
    if (key == "--smoke") {
      o.smoke = true;
      continue;
    }
    if (key == "--reverse-samples") {
      o.reverse_samples = true;
      continue;
    }
    if (++i == argc) {
      throw std::invalid_argument("missing value for " + std::string(key));
    }
    const std::string_view value = argv[i];
    if (key == "--rows") {
      o.rows = number<std::size_t>(value);
      rows_given = true;
    } else if (key == "--capacity") {
      o.capacity = number<std::size_t>(value);
    } else if (key == "--seed") {
      o.seed = number<std::uint64_t>(value);
    } else if (key == "--part" && o.experiment == "exp4") {
      o.part = value;
    } else if (key == "--threads" && (o.experiment == "exp5" || o.experiment == "exp6")) {
      o.threads = number<int>(value);
      if (*o.threads != 1 && *o.threads != 2 && *o.threads != 4 && *o.threads != 8) {
        throw std::invalid_argument("threads must be 1, 2, 4 or 8");
      }
    } else if (key == "--out") {
      o.out = value;
    } else if (key == "--git-commit") {
      o.commit = value;
    } else if (key == "--git-dirty" && (value == "true" || value == "false")) {
      o.dirty = value == "true";
    } else {
      throw std::invalid_argument("invalid option: " + std::string(key));
    }
  }
  if (o.smoke && !rows_given) {
    o.rows = 100'000;
  }
  if (o.experiment == "exp4" && o.part != "mode" && o.part != "kernels" && o.part != "micro") {
    throw std::invalid_argument("exp4 requires --part mode, kernels or micro");
  }
  if (o.rows == 0 || o.capacity == 0) {
    throw std::invalid_argument("rows and capacity must be positive");
  }
  if (o.out.empty()) {
    o.out = o.experiment + (o.part.empty() ? "" : "-" + o.part) + ".csv";
  }
  return o;
}

template <class Build>
auto build(std::ostream& out, Fields config, std::string stage, Build construct) {
  const auto start = Clock::now();
  auto value = construct();
  const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
  config["strategy"] = "build";
  config["build_stage"] = stage;
  config["elapsed_ns"] = std::to_string(elapsed.count());
  write_row(out, config);
  std::cerr << "build_stage=" << stage << " elapsed_ns=" << elapsed.count() << '\n';
  return value;
}

Pointers pointers(const ColumnStore& store) {
  return {store.timestamps().data(), store.device_ids().data(), store.amounts().data()};
}

struct Case {
  Query query;
  std::string id, target;
};

std::vector<Case> queries(const Options& o, std::span<const Event> rows,
                          std::int32_t device_count) {
  std::vector<std::int64_t> times;
  times.reserve(rows.size());
  for (const auto& row : rows) {
    times.push_back(row.timestamp);
  }
  std::sort(times.begin(), times.end());
  std::vector<Case> cases;
  auto range = [&](double target, std::string id, std::optional<std::size_t> start = {}) {
    const auto selected = range_for_selectivity(times, target, start);
    cases.push_back({{selected.range}, std::move(id), decimal(target)});
  };
  const auto devices = devices_by_frequency(rows, device_count);
  const auto add_devices = [&] {
    constexpr std::array names{"common", "median", "rare", "absent"};
    for (std::size_t i = 0; i < names.size(); ++i) {
      cases.push_back({{DeviceEquals{devices[i]}}, names[i], ""});
    }
  };
  if (o.experiment == "exp1") {
    range(0.01, "narrow");
    range(0.5, "wide");
    cases.push_back({{DeviceEquals{devices[0]}}, "common", ""});
  } else if (o.experiment == "exp2") {
    for (const double target : {0., 0.001, 0.01, 0.1, 0.5, 1.}) {
      range(target, "range_" + decimal(target));
    }
  } else if (o.experiment == "exp3") {
    add_devices();
  } else if (o.experiment == "exp4") {
    for (const double target : {0.01, 0.1, 0.5, 1.}) {
      range(target, "range_" + decimal(target));
    }
    if (o.part == "kernels") {
      add_devices();
    }
  } else if (o.experiment == "exp5") {
    const BlockLayout layout(rows.size(), o.capacity);
    std::set<std::size_t> widths{1, 8, 64, 512};
    widths.insert(layout.block_count());
    for (const auto width : widths) {
      if (width <= layout.block_count()) {
        const auto first = (layout.block_count() - width) / 2;
        const auto lo = layout.block(first).begin;
        const auto end = layout.block(first + width - 1).end;
        const double target = static_cast<double>(end - lo) / static_cast<double>(rows.size());
        cases.push_back({{TimestampRange{times[lo], times[end - 1]}},
                         "blocks_" + std::to_string(width), decimal(target)});
      }
    }
  } else {
    // Separate random stream. All datasets at the same size use the same query draws.
    constexpr std::uint64_t query_seed = 0x7e57;
    std::mt19937_64 rng(o.seed == query_seed ? query_seed + 1 : query_seed);
    std::uniform_real_distribution<double> log_fraction(-4., 0.);
    for (int i = 0; i < 16; ++i) {
      const double target = std::pow(10., log_fraction(rng));
      const auto count = static_cast<std::size_t>(std::round(target * static_cast<double>(o.rows)));
      const auto start = std::uniform_int_distribution<std::size_t>(0, o.rows - count)(rng);
      range(target, "range_" + std::to_string(i), start);
    }
    add_devices();
  }
  if (o.smoke) {
    cases.resize(1);
  }
  return cases;
}

Fields query_fields(Fields fields, const Case& c) {
  fields["query_id"] = c.id;
  fields["target_selectivity"] = c.target;
  if (const auto* range = std::get_if<TimestampRange>(&c.query.predicate)) {
    fields["predicate"] = "range";
    fields["lo"] = std::to_string(range->lo);
    fields["hi"] = std::to_string(range->hi);
  } else {
    fields["predicate"] = "equals";
    fields["device"] = std::to_string(std::get<DeviceEquals>(c.query.predicate).value);
  }
  return fields;
}

std::string strategy_name(ScanStrategy s) {
  switch (s) {
    case ScanStrategy::Full: return "full";
    case ScanStrategy::ZoneMap: return "zone_map";
    case ScanStrategy::Index: return "index";
  }
  throw std::logic_error("unknown strategy");
}

template <class Run>
bool scan(std::ostream& out, Fields config, const Pointers& data, QueryResult expected,
          std::size_t rows, bool reverse_samples, Run run) {
  escape(data);
  const auto warm = run();
  auto execution = [](const auto& value) -> Execution {
    if constexpr (std::is_same_v<std::decay_t<decltype(value)>, AutoExecution>) {
      return value.execution;
    } else {
      return value;
    }
  };
  const auto checked = execution(warm);
  if (!verify_result(config, checked.result, expected)) {
    return false;
  }
  if constexpr (std::is_same_v<std::decay_t<decltype(warm)>, AutoExecution>) {
    config["auto_strategy"] = strategy_name(warm.plan.strategy);
    config["auto_threads"] = std::to_string(warm.plan.threads);
  }
  if (config["experiment"] != "exp1") {
    config["blocks_total"] = std::to_string(checked.stats.blocks_total);
    config["blocks_scanned"] = std::to_string(checked.stats.blocks_scanned);
  }
  config["rows_examined"] = std::to_string(checked.stats.rows_examined);
  config["rows_matched"] = std::to_string(checked.stats.rows_matched);
  config["actual_selectivity"] = decimal(static_cast<double>(checked.stats.rows_matched) /
                                         static_cast<double>(rows));
  config["result_count"] = std::to_string(checked.result.count);
  config["result_sum"] = std::to_string(checked.result.sum);
  measure(out, config, data, reverse_samples, [&] {
    const auto e = execution(run());
    return static_cast<std::uint64_t>(e.result.count) ^ static_cast<std::uint64_t>(e.result.sum)
           ^ e.stats.rows_examined;
  });
  return true;
}

bool layouts(std::ostream& out, const Fields& base, std::span<const Event> rows,
             const std::vector<Case>& cases, bool reverse_samples) {
  const auto row = build(out, base, "row_store", [&] { return RowStore(rows); });
  const auto col = build(out, base, "column_store", [&] { return ColumnStore(rows); });
  bool ok = true;
  for (const auto& c : cases) {
    const auto expected = reference_evaluate(rows, c.query);
    auto f = query_fields(base, c);
    f["strategy"] = "full";
    f["mode"] = "fused";
    f["threads"] = "1";
    auto time_store = [&](const auto& store, const Pointers& data, std::string name) {
      f["layout"] = name;
      return scan(out, f, data, expected, rows.size(), reverse_samples, [&] {
        const auto result = full_scan(store, c.query);
        return Execution{result, {0, 0, 0, rows.size(), static_cast<std::uint64_t>(result.count)}};
      });
    };
    ok &= time_store(row, {row.rows().data(), nullptr, nullptr}, "row");
    ok &= time_store(col, pointers(col), "column");
  }
  return ok;
}

bool block_queries(std::ostream& out, const Options& o, const Fields& base,
                   std::span<const Event> rows, const std::vector<Case>& cases,
                   const ZoneMappedTable& table, const IndexedTable* indexed) {
  bool ok = true;
  const auto data = pointers(table.store());
  for (const auto& c : cases) {
    const auto expected = reference_evaluate(rows, c.query);
    const auto* device = std::get_if<DeviceEquals>(&c.query.predicate);
    auto f = query_fields(base, c);
    f["layout"] = "column";
    auto time_scan = [&](auto run) {
      ok &= scan(out, f, data, expected, rows.size(), o.reverse_samples, run);
    };
    auto forced = [&](ScanStrategy strategy, int threads, ScanMode mode = ScanMode::Fused,
                      KernelChoice kernel = KernelChoice::Scalar) {
      f["strategy"] = strategy_name(strategy);
      f["threads"] = std::to_string(threads);
      f["mode"] = mode == ScanMode::Fused ? "fused" : "selection";
      f["kernels"] = mode == ScanMode::Fused ? "" : (kernel == KernelChoice::Scalar ? "scalar"
                                                                                    : "avx2");
      const ScanOptions settings{mode, threads, kernel};
      switch (strategy) {
        case ScanStrategy::Full:
          time_scan([&] { return full_scan(table, c.query, settings); });
          break;
        case ScanStrategy::ZoneMap:
          time_scan([&] { return zone_map_scan(table, c.query, settings); });
          break;
        case ScanStrategy::Index:
          time_scan([&] { return index_scan(*indexed, *device, settings); });
          break;
      }
    };
    if (o.experiment == "exp2") {
      f["threads"] = "1";
      f["mode"] = "fused";
      f["strategy"] = "full";
      time_scan([&] { return full_scan(table, c.query); });
      f["strategy"] = "zone_map";
      time_scan([&] { return zone_map_scan(table, c.query); });
    } else if (o.experiment == "exp4") {
      for (const auto s : {ScanStrategy::Full, ScanStrategy::ZoneMap}) {
        if (o.part != "kernels") {
          forced(s, 1);
        }
        forced(s, 1, ScanMode::SelectionVector);
        if (o.part == "kernels") {
          forced(s, 1, ScanMode::SelectionVector, KernelChoice::Avx2);
        }
      }
    } else if (o.experiment == "exp3") {
      forced(ScanStrategy::ZoneMap, 1);
      forced(ScanStrategy::Index, 1);
    } else if (o.experiment == "exp5") {
      for (int t : {1, 2, 4, 8}) {
        if (!o.threads || *o.threads == t) {
          forced(ScanStrategy::ZoneMap, t);
        }
      }
    } else {
      const std::vector<int> budgets = o.threads ? std::vector{*o.threads} : std::vector{1, 8};
      for (const int budget : budgets) {
        f["max_threads"] = std::to_string(budget);
        f["mode"] = "fused";
        f["threads"] = "";
        f["strategy"] = "auto";
        time_scan([&] { return auto_scan(*indexed, c.query, budget); });
        for (int t : {1, 2, 4, 8}) {
          if (t <= budget) {
            forced(ScanStrategy::Full, t);
            forced(ScanStrategy::ZoneMap, t);
            if (device) {
              forced(ScanStrategy::Index, t);
            }
          }
        }
      }
    }
  }
  return ok;
}

bool dataset(std::ostream& out, const Options& o, Ordering ordering, DeviceDistribution dist) {
  Fields base{{"experiment", o.part.empty() ? o.experiment : "exp4_" + o.part},
              {"rows", std::to_string(o.rows)}, {"capacity", std::to_string(o.capacity)},
              {"seed", std::to_string(o.seed)}, {"ordering", std::string(to_string(ordering))},
              {"distribution", std::string(to_string(dist))}};
  GeneratorConfig gen{o.rows, o.seed};
  gen.device_distribution = dist;
  const auto rows = build(out, base, "generate", [&] { return generate_events(gen, ordering); });
  const auto cases = queries(o, rows, gen.device_count);
  if (o.experiment == "exp1") {
    return layouts(out, base, rows, cases, o.reverse_samples);
  }
  auto table = build(out, base, "zone_mapped_table", [&] {
    return ZoneMappedTable(rows, o.capacity);
  });
  if (o.experiment == "exp3" || o.experiment == "exp6") {
    const auto indexed = build(out, base, "index", [&] { return IndexedTable(std::move(table)); });
    return block_queries(out, o, base, rows, cases, indexed.table(), &indexed);
  }
  return block_queries(out, o, base, rows, cases, table, nullptr);
}

bool micro(std::ostream& out, const Options& o) {
  bool ok = true;
  for (const std::size_t n : {1024U, 4096U}) {
    Fields base{{"experiment", "exp4_micro"}, {"rows", std::to_string(n)},
                {"capacity", std::to_string(n)}, {"seed", std::to_string(o.seed)},
                {"ordering", "shuffled"}};
    // Generate one shuffled block. Derive a binary device column from each timestamp
    // predicate so both kernels see the same matching offsets at that density.
    const auto rows = build(out, base, "generate", [&] {
      return generate_events(GeneratorConfig{n, o.seed}, Ordering::Shuffled);
    });
    const auto col = build(out, base, "column_store", [&] { return ColumnStore(rows); });
    const auto times = col.timestamps();
    std::vector<std::int64_t> sorted(times.begin(), times.end());
    std::sort(sorted.begin(), sorted.end());
    std::vector<std::int32_t> devices(n);
    std::vector<RowOffset> offsets(n), scalar(n);
    for (const double target : {0., 0.01, 0.5, 1.}) {
      const auto [range, matches] = range_for_selectivity(sorted, target);
      std::transform(times.begin(), times.end(), devices.begin(), [&](auto t) {
        return static_cast<int>(range.lo <= t && t <= range.hi);
      });
      for (const bool equals : {false, true}) {
        const auto brute = equals ? std::count(devices.begin(), devices.end(), 1)
                                  : std::count_if(times.begin(), times.end(), [&](auto t) {
                                      return range.lo <= t && t <= range.hi;
                                    });
        const auto reference = equals ? select_equals(devices, 1, scalar)
                                      : select_range(times, range.lo, range.hi, scalar);
        for (const bool avx : {false, true}) {
          Case c{{equals ? Predicate{DeviceEquals{1}} : Predicate{range}},
                 std::string(equals ? "equals_" : "range_") + decimal(target), decimal(target)};
          auto f = query_fields(base, c);
          f["layout"] = "column";
          f["strategy"] = equals ? "select_equals" : "select_range";
          f["mode"] = "selection";
          f["kernels"] = avx ? "avx2" : "scalar";
          f["threads"] = "1";
          const Pointers data{times.data(), devices.data(), offsets.data()};
          auto time_kernel = [&](auto run) {
            escape(data);
            const auto count = run();
            if (count != static_cast<std::size_t>(brute) || count != matches ||
                count != reference || count > n ||
                !std::equal(offsets.begin(), offsets.begin() + brute, scalar.begin())) {
              std::cerr << "kernel mismatch " << f["query_id"] << " rows=" << n
                        << " kernels=" << f["kernels"] << '\n';
              ok = false;
              return;
            }
            f["blocks_total"] = f["blocks_scanned"] = "1";
            f["rows_examined"] = std::to_string(n);
            f["rows_matched"] = f["result_count"] = std::to_string(count);
            f["actual_selectivity"] = decimal(static_cast<double>(count) / static_cast<double>(n));
            measure(out, f, data, o.reverse_samples, run);
          };
          if (equals && avx) {
            time_kernel([&] { return select_equals_avx2(devices, 1, offsets); });
          } else if (equals) {
            time_kernel([&] { return select_equals(devices, 1, offsets); });
          } else if (avx) {
            time_kernel([&] { return select_range_avx2(times, range.lo, range.hi, offsets); });
          } else {
            time_kernel([&] { return select_range(times, range.lo, range.hi, offsets); });
          }
        }
      }
      if (o.smoke) {
        break;
      }
    }
  }
  return ok;
}

bool run(std::ostream& out, const Options& o) {
  if ((o.part == "micro" || o.part == "kernels") && !avx2_supported()) {
    throw std::runtime_error("scalar/AVX2 comparison requires AVX2 support");
  }
  if (o.part == "micro") {
    return micro(out, o);
  }
  std::vector orderings{Ordering::TimeSorted};
  if (o.experiment == "exp2" || o.experiment == "exp6") {
    orderings.push_back(Ordering::Shuffled);
  }
  if (o.experiment == "exp3") {
    orderings = {Ordering::DeviceSorted};
  } else if (o.experiment == "exp6") {
    orderings.push_back(Ordering::DeviceSorted);
  }
  std::vector distributions{DeviceDistribution::Uniform};
  if (o.experiment == "exp3" || o.experiment == "exp6") {
    distributions.push_back(DeviceDistribution::Zipf);
  }
  if (o.smoke) {
    orderings.resize(1);
    distributions.resize(1);
  }
  bool ok = true;
  for (auto ordering : orderings) {
    for (auto dist : distributions) {
      ok &= dataset(out, o, ordering, dist);
    }
  }
  return ok;
}

namespace fs = std::filesystem;

// One writer at a time for each completion marker. Both temporary files share the
// destination filesystem, and a partial CSV cannot match a *.csv glob.
struct TemporaryOutputs {
  const fs::path directory, csv, environment;

  explicit TemporaryOutputs(const fs::path& marker)
      : directory(marker.string() + ".tmp"),
        csv(directory / "samples.tmp"),
        environment(directory / "environment.tmp") {
    if (!fs::create_directory(directory)) {
      throw fs::filesystem_error("create temporary output directory", directory,
                                 std::make_error_code(std::errc::file_exists));
    }
  }

  ~TemporaryOutputs() {
    std::error_code ignored;
    fs::remove(csv, ignored);
    fs::remove(environment, ignored);
    fs::remove(directory, ignored);
  }
};

template <class Write>
void write_output(const fs::path& path, Write write) {
  std::ofstream stream;
  stream.exceptions(std::ios::failbit | std::ios::badbit);
  const char* operation = "open";
  try {
    errno = 0;
    stream.open(path);
    operation = "write";
    errno = 0;
    write(stream);
    operation = "close";
    errno = 0;
    stream.close();
  } catch (const std::ios_base::failure& error) {
    const int code = errno;
    throw fs::filesystem_error(operation, path,
                               code ? std::error_code(code, std::generic_category())
                                    : error.code());
  }
}
}  // namespace

int main(int argc, char* argv[]) {
  try {
    const auto o = parse(argc, argv);
    auto env_path = o.out;
    env_path.replace_extension(".environment.json");
    if (o.out == env_path) {
      throw std::invalid_argument("CSV and environment paths coincide");
    }
    const TemporaryOutputs temp(env_path);
    write_output(temp.environment, [&](auto& env) {
      write_environment(env, o.commit, o.dirty, {argv, static_cast<std::size_t>(argc)});
    });
    bool ok = false;
    write_output(temp.csv, [&](auto& csv) {
      write_header(csv);
      ok = run(csv, o);
    });
    if (!ok) {
      return 1;
    }
    // Invalidate any old marker before publishing a new CSV. Publish the new marker last.
    if (::unlink(env_path.c_str()) != 0 && errno != ENOENT) {
      throw fs::filesystem_error("remove old completion marker", env_path,
                                 std::error_code(errno, std::generic_category()));
    }
    fs::rename(temp.csv, o.out);
    fs::rename(temp.environment, env_path);
    return 0;
  } catch (const fs::filesystem_error& error) {
    std::cerr << error.what() << " (" << error.code().category().name()
              << '=' << error.code().value() << ")\n";
    return 1;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
