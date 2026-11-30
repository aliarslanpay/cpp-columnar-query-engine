"""Summarize verified benchmark samples from each input run independently."""

import argparse
import csv
import math
import statistics
import sys
from collections import defaultdict
from pathlib import Path

SAMPLE = {"sample", "repetitions", "elapsed_ns", "ns_per_query", "checksum", "repetition_set"}
IDENTITY = ("experiment", "rows", "capacity", "ordering", "distribution", "seed", "query_id",
            "predicate", "lo", "hi", "device", "target_selectivity", "max_threads")
RESULT = ("rows_matched", "result_count", "result_sum")


def read_run(path):
    groups = defaultdict(lambda: defaultdict(list))
    with open(path, newline="", encoding="ascii") as stream:
        reader = csv.DictReader(stream)
        required = SAMPLE.union(IDENTITY, RESULT, {"layout", "strategy", "mode", "kernels",
                                "threads", "auto_strategy", "auto_threads", "rows_examined"})
        if required.difference(reader.fieldnames or ()):
            raise ValueError(f"{path}: missing CSV columns")
        for row in reader:
            if None in row or None in row.values():
                raise ValueError(f"{path}:{reader.line_num}: wrong field count")
            if row["strategy"] == "build":
                continue
            if "first_set" in row and row["first_set"] not in ("r", "2r"):
                raise ValueError(f"{path}:{reader.line_num}: invalid first_set")
            row.setdefault("first_set", "")  # Earlier CSVs did not record the sample order.
            key = tuple((k, v) for k, v in row.items() if k not in SAMPLE)
            groups[key][row["repetition_set"]].append(
                (int(row["sample"]), int(row["repetitions"]), float(row["ns_per_query"])))
    configs = []
    for key, samples in groups.items():
        if set(samples) != {"r", "2r"}:
            raise ValueError(f"{path}: incomplete repetition sets")
        base, doubled = (sorted(samples[s]) for s in ("r", "2r"))
        r = base[0][1]
        for group, reps in ((base, r), (doubled, 2 * r)):
            if ([i for i, _, _ in group] != list(range(1, 6)) or
                    any(n != reps or n <= 0 or not math.isfinite(t) or t <= 0
                        for _, n, t in group)):
                raise ValueError(f"{path}: invalid sample sequence for {dict(key)}")
        times = [t for _, _, t in base]
        med = statistics.median(times)
        low, high = min(times), max(times)
        median_2r = statistics.median(t for _, _, t in doubled)
        flag = not low <= median_2r <= high
        c = dict(key)
        if not c["result_count"] or (c["experiment"] != "exp4_micro" and not c["result_sum"]):
            raise ValueError(f"{path}: missing verified result")
        configs.append(dict(c, median=med, low=low, high=high, flagged=flag,
                            median_2r=median_2r, drift_pct=(median_2r - med) / med * 100,
                            total_rate=int(c["rows"]) * 1e9 / med,
                            examined_rate=int(c["rows_examined"]) * 1e9 / med))
    if not configs:
        raise ValueError(f"{path}: no query samples")
    return configs


def comparison_key(c):
    key = tuple(c[k] for k in IDENTITY)
    if c["experiment"] in ("exp4_mode", "exp4_kernels", "exp4_micro"):
        return (*key, c["strategy"])
    return key


BASELINES = {"exp1": ("layout", "row"), "exp2": ("strategy", "full"),
             "exp3": ("strategy", "zone_map"), "exp4_mode": ("mode", "fused"),
             "exp4_kernels": ("kernels", "scalar"), "exp4_micro": ("kernels", "scalar"),
             "exp5": ("threads", "1")}


def same_result(left, right):
    return all(left[k] == right[k] for k in RESULT)


def compare(configs):
    groups = defaultdict(list)
    for c in configs:
        groups[comparison_key(c)].append(c)
    decisions = []
    for group in groups.values():
        exp = group[0]["experiment"]
        if exp == "exp6":
            auto = [c for c in group if c["strategy"] == "auto"]
            forced = [c for c in group if c["strategy"] != "auto"]
            if len(auto) != 1:
                continue
            a = auto[0]
            strategies = ["full", "zone_map"] + (["index"] if a["predicate"] == "equals" else [])
            required = {(s, str(t)) for s in strategies for t in (1, 2, 4, 8)
                        if t <= int(a["max_threads"])}
            if ({(c["strategy"], c["threads"]) for c in forced} != required or
                    len(forced) != len(required) or any(not same_result(a, c) for c in forced)):
                continue
            best = min(c["median"] for c in forced)
            winners = {(c["strategy"], c["threads"]) for c in forced if c["median"] == best}
            a["ratio"] = a["median"] / best
            decisions.append((a["ratio"], (a["auto_strategy"], a["auto_threads"]) not in winners))
        else:
            field, value = BASELINES[exp]
            baseline = [c for c in group if c[field] == value]
            if len(baseline) == 1:
                for c in group:
                    if same_result(c, baseline[0]):
                        c["ratio"] = c["median"] / baseline[0]["median"]
    return decisions


def plot(configs, dest, plt):
    experiments = defaultdict(list)
    for c in configs:
        experiments[c["experiment"].split("_")[0]].append(c)
    dest.mkdir(parents=True, exist_ok=True)
    for name, group in experiments.items():
        fig, ax = plt.subplots(figsize=(9, 5), layout="constrained")
        series = defaultdict(list)
        for i, c in enumerate(group, 1):
            label = "/".join(filter(None, (c["strategy"], c["layout"], c["mode"], c["kernels"])))
            series[label].append((i, c["median"], c["low"], c["high"]))
        for label, points in series.items():
            x, y, lo, hi = zip(*points)
            ax.errorbar(x, y, yerr=([m - v for m, v in zip(y, lo)],
                                    [v - m for m, v in zip(y, hi)]),
                        fmt=".", linewidth=0.6, label=label)
        ax.set(xlabel="Configuration (table order)", ylabel="Time per call (ns)",
               title=name, yscale="log")
        ax.legend(fontsize="small")
        fig.savefig(dest / f"{name}.png")
        plt.close(fig)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", nargs="+", type=Path)
    parser.add_argument("--plots", type=Path)
    args = parser.parse_args()
    decisions, all_configs = [], []
    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    labels = ("experiment", "rows", "capacity", "ordering", "distribution", "seed", "query_id",
              "predicate", "lo", "hi", "device", "target_selectivity", "actual_selectivity",
              "layout", "strategy", "mode", "kernels", "threads", "max_threads", "auto_strategy",
              "auto_threads", "rows_examined", "rows_matched", "result_count", "result_sum",
              "first_set")
    writer.writerow(("file", *labels, "median_ns", "min_ns", "max_ns", "median_2r_ns",
                     "drift_pct", "r_vs_2r_flag", "total_rows/s", "examined_rows/s",
                     "time/baseline"))
    for path in args.csv:
        configs = read_run(path)
        decisions.extend(compare(configs))
        for c in configs:
            writer.writerow((path, *(c[k] for k in labels), c["median"], c["low"], c["high"],
                             c["median_2r"], c["drift_pct"], int(c["flagged"]),
                             c["total_rate"], c["examined_rate"],
                             c.get("ratio", "")))
        all_configs.extend(configs)
    if decisions:
        ratios = sorted(r for r, _ in decisions)
        # Nearest-rank 90th percentile, including when there is just one decision.
        p90 = ratios[math.ceil(0.9 * len(ratios)) - 1]
        misses = sum(missed for _, missed in decisions)
        print(f"auto/best forced: median={statistics.median(ratios):g} p90={p90:g} "
              f"max={ratios[-1]:g} nonbest={misses}/{len(ratios)}")
    if args.plots:
        try:
            import matplotlib.pyplot as plt
        except ImportError:
            print("Plots require matplotlib; tables are available above.", file=sys.stderr)
            return 2
        plot(all_configs, args.plots, plt)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as error:
        sys.exit(str(error))
