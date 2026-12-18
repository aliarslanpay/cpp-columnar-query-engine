# Measurements

The Phase 7 and v0.1 measurements describe the source versions named with their raw files. In
those versions, automatic equality scans discover both zone-map and index candidates. The current
executor uses only the index postings for equality discovery. The
[controlled scan validation](#controlled-scan-validation) compares the two.

## What was measured, and what was not

Phase 7 compares row and column layouts, full and pruned scans, equality indexes, execution
modes, selection kernels and worker budgets. It also tests the fitted selector on separate data.
The v0.1 sections retain the original calibration, discovery, index build, ordering and append
results. Experiment 7 uses the existing append measurement.

Both studies used warm data on one WSL2 machine. Cold-cache behaviour, other machines and
selector calibration at other block capacities remain unmeasured. No minimum speedup is assumed.

## Phase 7

### Conditions and source

The operator recorded the following conditions manually: laptop on AC power, Windows power plan
`High performance`, other applications closed.

The environment records agree across both runs. Each raw CSV has a sibling `.environment.json`,
for example `results/phase7/r-first/exp2-1048576-1024.environment.json`. All record commit
`4c43b040155998621c126ed5c6b6f24d7fb6ccc1` and `git_dirty=false`.

The CPU model is 11th Gen Intel(R) Core(TM) i7-11800H @ 2.30GHz, with 16 logical CPUs and 8,001,404
KiB of memory visible to WSL2 (7,813.87 MiB). The v0.1 table reported 7,813 whole MiB. The kernel
is `6.18.58.1-microsoft-standard-WSL2`. The CPU, logical CPU count, kernel and Clang version agree
with v0.1. The final JSON records the kernel, without a distro version, swap size or physical core
count.

The compiler was Clang 18.1.3 (1ubuntu1). The Release flags were `-O3 -DNDEBUG`, with LTO
disabled. Only `src/kernels_avx2.cpp` used `-mavx2`. AVX2 was compiled and supported. OpenMP was
enabled with `OMP_NUM_THREADS=8`, `OMP_PROC_BIND=close`, `OMP_PLACES=cores` and
`OMP_DYNAMIC=FALSE`. The runtime reported a maximum of 8 threads. Phase 7 records requested
worker limits (`threads` for forced scans, `auto_threads` for the chosen plan) and the auto
budget (`max_threads`). Actual team sizes were recorded separately in the controlled OMPT probes.

### Commands, raw files and timing

Run from a clean checkout of the measured commit with an unused final destination.

```bash
export CMAKE_BUILD_PARALLEL_LEVEL=2
bench/run_benchmarks.sh --final
p=results/phase7
python3 bench/analyze.py "$p"/r-first/*.csv --plots "$p"/plots > "$p/r-first/analysis.txt"
python3 bench/analyze.py "$p"/2r-first/*.csv > "$p/2r-first/analysis.txt"
```

[Primary tables](../results/phase7/r-first/analysis.txt) and
[repeat tables](../results/phase7/2r-first/analysis.txt) contain every query configuration.
The file names in each section are relative to the indicated run in `results/phase7/`.
Each run contains 1,836 verified query configurations, 18,360 samples and 70 separate build records.
The JSON command lines retain the relative temporary output directory used before publication.
The [plots](../results/phase7/plots/) show primary medians and sample ranges.

Each warm-up compares COUNT and SUM with the reference. For isolated selection kernels it
checks the offsets against the scalar kernel and the count against a direct count. Each
`benchmark.stderr.log` contains the verification and repetition flag for every configuration.
Generation, store construction and index construction have separate `build_stage` rows with
one elapsed time per build. They are excluded from query times.

The steady clock measures batches. After warm-up, r doubles until a batch takes at least 5 ms.
Each of five pairs then measures r and 2r calls, starting with r in the primary run and 2r in
the repeat. Every call uses a compiler barrier and contributes to the checksum. The v0.1
scan harness measured only the r samples. Phase 7 records the environment per invocation.

The experiment tables below use the primary analysis command above. Query time is the r median
in microseconds, with [min, max] over its five samples. Values are rounded for display. Rel. is
median time divided by the matched baseline median in the same CSV. Values above one are slower.
Only ratios printed by the analyzer for equal results are shown. Total M/s uses table rows per
second in millions. Exam. M/s counts only examined rows per second in millions. A pruned scan
can have high total throughput while examining zero rows. Target and actual matches are shown
as percentages of all input rows. A dash in Target means the device role sets no numeric target.

For the time-sorted, uniform dataset in r-first/exp6-1048576-1024.csv, generation took 28.33 ms,
building the zone-mapped column table took 17.38 ms, and adding the index took 104.48 ms. These
are individual build observations. Read the stage name and elapsed nanoseconds with:

```bash
awk -F, '$4=="time_sorted" && $5=="uniform" && $14=="build" {print $35, $28}' \
  results/phase7/r-first/exp6-1048576-1024.csv
```

### Experiment 1. Row and column full scans

Uniform devices in timestamp order, capacity 1,024 and one worker. Both layouts scan all rows.
Narrow and wide are timestamp ranges, and common is device equality. The row store is the
baseline.

Between runs, the absolute change in the r median across these configurations was 35.98% at the
median and 69.49% at p90.

1,048,576 rows.

Raw file in `r-first/`: `exp1-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| narrow | row | 1 | 1.00012 | 1516 [1509, 1626] | 691.7 | 691.7 | 1 |
| narrow | column | 1 | 1.00012 | 762 [754, 820] | 1376 | 1376 | 0.5028 |
| wide | row | 50 | 50 | 1736 [1524, 1862] | 604.1 | 604.1 | 1 |
| wide | column | 50 | 50 | 1010 [917, 1082] | 1038 | 1038 | 0.5822 |
| common | row | - | 0.110245 | 2021 [1929, 2097] | 518.9 | 518.9 | 1 |
| common | column | - | 0.110245 | 709 [700, 727] | 1479 | 1479 | 0.3509 |

10,485,760 rows.

Raw file in `r-first/`: `exp1-10485760-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| narrow | row | 1 | 1.00001 | 21520 [20810, 29268] | 487.3 | 487.3 | 1 |
| narrow | column | 1 | 1.00001 | 9768 [9263, 10797] | 1073 | 1073 | 0.4539 |
| wide | row | 50 | 50 | 17751 [17418, 20435] | 590.7 | 590.7 | 1 |
| wide | column | 50 | 50 | 10310 [9972, 12603] | 1017 | 1017 | 0.5808 |
| common | row | - | 0.103025 | 16718 [15969, 17730] | 627.2 | 627.2 | 1 |
| common | column | - | 0.103025 | 10475 [8144, 11605] | 1001 | 1001 | 0.6266 |

The primary column median was lower for every tested query at both sizes. For common equality
the time ratio changed from 0.351 at 1,048,576 rows to 0.627 at 10,485,760 rows. Both layouts
examined the same number of rows.

### Experiment 2. Selectivity and ordering

Uniform devices, one worker and serial fused scans. Time and shuffle denote timestamp order and a
seeded permutation of the same rows. Full scan is the baseline. The main table gives the full
sweep. The other sizes show the narrow range in both orderings.

Between runs, the absolute change in the r median across these configurations was 17.66% at the
median and 62.05% at p90.

1,048,576 rows, capacity 1,024. Query denotes ordering.

Raw file in `r-first/`: `exp2-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| time | full | 0 | 0 | 807 [793, 835] | 1300 | 1300 | 1 |
| time | zone | 0 | 0 | 1.65 [1.6, 1.7] | 6.347e+05 | 0 | 0.002048 |
| time | full | 0.1 | 0.10004 | 756 [753, 796] | 1387 | 1387 | 1 |
| time | zone | 0.1 | 0.10004 | 3.26 [3.19, 3.42] | 3.212e+05 | 627.3 | 0.004319 |
| time | full | 1 | 1.00012 | 868 [811, 891] | 1208 | 1208 | 1 |
| time | zone | 1 | 1.00012 | 11.57 [11.41, 11.79] | 9.061e+04 | 973.4 | 0.01333 |
| time | full | 10 | 10 | 854 [836, 891] | 1228 | 1228 | 1 |
| time | zone | 10 | 10 | 92.67 [91.66, 112] | 1.131e+04 | 1138 | 0.1085 |
| time | full | 50 | 50 | 817 [795, 823] | 1284 | 1284 | 1 |
| time | zone | 50 | 50 | 427 [413, 713] | 2454 | 1229 | 0.5232 |
| time | full | 100 | 100 | 910 [892, 939] | 1152 | 1152 | 1 |
| time | zone | 100 | 100 | 935 [897, 1002] | 1122 | 1122 | 1.027 |
| shuffle | full | 0 | 0 | 812 [810, 820] | 1291 | 1291 | 1 |
| shuffle | zone | 0 | 0 | 1.66 [1.65, 1.77] | 6.308e+05 | 0 | 0.002047 |
| shuffle | full | 0.1 | 0.10004 | 1066 [835, 1551] | 984.1 | 984.1 | 1 |
| shuffle | zone | 0.1 | 0.10004 | 838 [828, 871] | 1251 | 1251 | 0.7866 |
| shuffle | full | 1 | 1.00012 | 936 [876, 974] | 1120 | 1120 | 1 |
| shuffle | zone | 1 | 1.00012 | 1007 [892, 1091] | 1041 | 1041 | 1.076 |
| shuffle | full | 10 | 10 | 1636 [1552, 1731] | 641 | 641 | 1 |
| shuffle | zone | 10 | 10 | 1773 [1680, 1889] | 591.3 | 591.3 | 1.084 |
| shuffle | full | 50 | 50 | 4365 [4279, 4482] | 240.2 | 240.2 | 1 |
| shuffle | zone | 50 | 50 | 3976 [3910, 4309] | 263.8 | 263.8 | 0.9108 |
| shuffle | full | 100 | 100 | 866 [827, 949] | 1211 | 1211 | 1 |
| shuffle | zone | 100 | 100 | 847 [815, 1240] | 1238 | 1238 | 0.978 |

10,485,760 rows, capacity 1,024. Query denotes ordering.

Raw file in `r-first/`: `exp2-10485760-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| time | full | 0.1 | 0.100002 | 9671 [9599, 10339] | 1084 | 1084 | 1 |
| time | zone | 0.1 | 0.100002 | 25.07 [24.8, 26.93] | 4.182e+05 | 490.1 | 0.002593 |
| shuffle | full | 0.1 | 0.100002 | 11449 [11244, 11888] | 915.9 | 915.9 | 1 |
| shuffle | zone | 0.1 | 0.100002 | 10869 [10706, 11859] | 964.7 | 964.7 | 0.9493 |

1,048,576 rows, capacity 256. Query denotes ordering.

Raw file in `r-first/`: `exp2-1048576-256.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| time | full | 0.1 | 0.10004 | 742 [736, 762] | 1414 | 1414 | 1 |
| time | zone | 0.1 | 0.10004 | 8.28 [8.22, 8.67] | 1.266e+05 | 154.6 | 0.01116 |
| shuffle | full | 0.1 | 0.10004 | 1676 [895, 1916] | 625.5 | 625.5 | 1 |
| shuffle | zone | 0.1 | 0.10004 | 1645 [1411, 3415] | 637.5 | 637.5 | 0.9812 |

1,048,576 rows, capacity 4,096. Query denotes ordering.

Raw file in `r-first/`: `exp2-1048576-4096.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| time | full | 0.1 | 0.10004 | 826 [803, 935] | 1270 | 1270 | 1 |
| time | zone | 0.1 | 0.10004 | 3.5 [3.45, 3.66] | 2.999e+05 | 1171 | 0.004234 |
| shuffle | full | 0.1 | 0.10004 | 820 [809, 850] | 1278 | 1278 | 1 |
| shuffle | zone | 0.1 | 0.10004 | 849 [815, 910] | 1235 | 1235 | 1.035 |

At 1,048,576 rows and capacity 1,024, range_0.001 returned COUNT 1,049 and SUM -546,745 in both
orderings. The zone map examined 2,048 time-sorted rows and all 1,048,576 shuffled rows. On
shuffled data it sometimes took longer than the full scan: the primary ratio was 1.076 at the 1%
target. At the 100% target in time order it also scanned every row, with a ratio of 1.027.

### Experiment 3. Equality on device-sorted data

1,048,576 rows sorted by device, one worker, uniform and Zipf device frequencies. The queries
select the most frequent, median-frequency, least frequent and absent device. The zone-map scan is
the baseline. The index lists candidate blocks for each id.

Between runs, the absolute change in the r median across these configurations was 22.19% at the
median and 61.40% at p90.

Capacity 1,024. Query gives distribution and device role.

Raw file in `r-first/`: `exp3-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| uniform/common | zone | - | 0.110245 | 3.13 [3.07, 3.25] | 3.352e+05 | 654.7 | 1 |
| uniform/common | index | - | 0.110245 | 1.36 [1.28, 1.43] | 7.727e+05 | 1509 | 0.4338 |
| uniform/median | zone | - | 0.0999451 | 3.53 [3.05, 5.22] | 2.971e+05 | 580.3 | 1 |
| uniform/median | index | - | 0.0999451 | 1.29 [1.28, 1.35] | 8.129e+05 | 1588 | 0.3655 |
| uniform/rare | zone | - | 0.0890732 | 3.13 [3.1, 3.17] | 3.348e+05 | 654 | 1 |
| uniform/rare | index | - | 0.0890732 | 1.27 [1.21, 1.28] | 8.266e+05 | 1614 | 0.4051 |
| uniform/absent | zone | - | 0 | 1.61 [1.54, 1.66] | 6.515e+05 | 0 | 1 |
| uniform/absent | index | - | 0 | 0.0234 [0.0228, 0.0239] | 4.479e+07 | 0 | 0.01454 |
| zipf/common | zone | - | 13.3806 | 85.17 [83.13, 87.69] | 1.231e+04 | 1659 | 1 |
| zipf/common | index | - | 13.3806 | 87.43 [81.32, 89.2] | 1.199e+04 | 1616 | 1.027 |
| zipf/median | zone | - | 0.0266075 | 3.01 [2.98, 3.41] | 3.479e+05 | 679.4 | 1 |
| zipf/median | index | - | 0.0266075 | 1.2 [1.19, 1.23] | 8.727e+05 | 1705 | 0.3986 |
| zipf/rare | zone | - | 0.0114441 | 2.25 [2.2, 2.3] | 4.654e+05 | 454.5 | 1 |
| zipf/rare | index | - | 0.0114441 | 0.6236 [0.6153, 0.6749] | 1.681e+06 | 1642 | 0.2768 |
| zipf/absent | zone | - | 0 | 1.63 [1.56, 1.7] | 6.42e+05 | 0 | 1 |
| zipf/absent | index | - | 0 | 0.0231 [0.0224, 0.0235] | 4.537e+07 | 0 | 0.01415 |

Capacity 256. Query gives distribution and device role.

Raw file in `r-first/`: `exp3-1048576-256.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| uniform/common | zone | - | 0.110245 | 8.67 [8.56, 8.78] | 1.209e+05 | 177.1 | 1 |
| uniform/common | index | - | 0.110245 | 1.04 [1.02, 1.08] | 1.011e+06 | 1481 | 0.1195 |
| uniform/rare | zone | - | 0.0890732 | 7.43 [7.31, 7.44] | 1.412e+05 | 172.4 | 1 |
| uniform/rare | index | - | 0.0890732 | 0.8193 [0.755, 0.8452] | 1.28e+06 | 1562 | 0.1103 |
| zipf/common | zone | - | 13.3806 | 136 [119, 148] | 7697 | 1032 | 1 |
| zipf/common | index | - | 13.3806 | 98.49 [96.12, 99.33] | 1.065e+04 | 1427 | 0.723 |
| zipf/rare | zone | - | 0.0114441 | 7.45 [7.11, 7.78] | 1.408e+05 | 34.37 | 1 |
| zipf/rare | index | - | 0.0114441 | 0.2304 [0.2168, 0.2824] | 4.55e+06 | 1111 | 0.03094 |

Capacity 4,096. Query gives distribution and device role.

Raw file in `r-first/`: `exp3-1048576-4096.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| uniform/common | zone | - | 0.110245 | 8.28 [5.77, 9.83] | 1.266e+05 | 989.1 | 1 |
| uniform/common | index | - | 0.110245 | 6.83 [6.53, 7.87] | 1.535e+05 | 1200 | 0.8246 |
| uniform/rare | zone | - | 0.0890732 | 3.01 [2.99, 3.11] | 3.479e+05 | 1359 | 1 |
| uniform/rare | index | - | 0.0890732 | 2.97 [2.55, 5.99] | 3.535e+05 | 1381 | 0.9844 |
| zipf/common | zone | - | 13.3806 | 85.82 [81.62, 87.75] | 1.222e+04 | 1671 | 1 |
| zipf/common | index | - | 13.3806 | 83.66 [79.6, 134] | 1.253e+04 | 1714 | 0.9749 |
| zipf/rare | zone | - | 0.0114441 | 4.46 [3.87, 4.92] | 2.353e+05 | 919 | 1 |
| zipf/rare | index | - | 0.0114441 | 2.5 [2.49, 2.62] | 4.194e+05 | 1638 | 0.561 |

At capacity 1,024 the index found the absent device without examining any rows. The rare Zipf
device required one index block. The common Zipf device required 141,312 examined rows, and its
index median was slightly higher than the zone-map median (ratio 1.027). That gap is small
relative to the 22.19% median change across runs.

### Experiment 4. Fused and selection-vector scans

1,048,576 time-sorted rows, uniform devices, capacity 1,024 and one worker. Fused is the baseline
for each strategy. The zone-map pair is the primary comparison: candidate discovery and the block
executor are shared. The full/fused scan uses a contiguous loop while full/scalar visits every
block and writes selection scratch. That pair also measures the execution-path difference. Scalar
denotes selection-vector execution.

Between runs, the absolute change in the r median across these configurations was 25.72% at the
median and 80.12% at p90.

All timestamp ranges, with full and zone-map paths.

Raw file in `r-first/`: `exp4-mode-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| range | full/fused | 1 | 1.00012 | 845 [814, 887] | 1241 | 1241 | 1 |
| range | full/scalar | 1 | 1.00012 | 710 [706, 746] | 1476 | 1476 | 0.8405 |
| range | zone/fused | 1 | 1.00012 | 11.55 [11.07, 16.76] | 9.08e+04 | 975.4 | 1 |
| range | zone/scalar | 1 | 1.00012 | 13.07 [12.91, 13.31] | 8.025e+04 | 862.1 | 1.131 |
| range | full/fused | 10 | 10 | 745 [740, 756] | 1408 | 1408 | 1 |
| range | full/scalar | 10 | 10 | 830 [802, 848] | 1263 | 1263 | 1.115 |
| range | zone/fused | 10 | 10 | 119 [110, 119] | 8814 | 886.6 | 1 |
| range | zone/scalar | 10 | 10 | 159 [119, 275] | 6577 | 661.6 | 1.34 |
| range | full/fused | 50 | 50 | 923 [909, 939] | 1136 | 1136 | 1 |
| range | full/scalar | 50 | 50 | 1840 [1224, 1943] | 570 | 570 | 1.994 |
| range | zone/fused | 50 | 50 | 502 [470, 534] | 2090 | 1047 | 1 |
| range | zone/scalar | 50 | 50 | 541 [539, 583] | 1939 | 971.6 | 1.077 |
| range | full/fused | 100 | 100 | 1053 [1042, 1124] | 995.5 | 995.5 | 1 |
| range | full/scalar | 100 | 100 | 1659 [1503, 1721] | 632.1 | 632.1 | 1.575 |
| range | zone/fused | 100 | 100 | 1144 [1061, 1191] | 916.2 | 916.2 | 1 |
| range | zone/scalar | 100 | 100 | 2615 [2216, 3013] | 401 | 401 | 2.285 |

In the primary zone-map pair the selection-vector path took longer at every measured density. At
the 100% target its median was 2.285 times the fused median. At the 1% target the zone-map ratio
was 1.131, smaller in relative magnitude than the observed 25.72% median run-to-run change.

### Experiment 4. Scalar and AVX2 end to end

1,048,576 time-sorted rows, uniform devices, capacity 1,024 and one worker. Each scan filters into
a selection vector and aggregates the selected amounts. Scalar is the baseline for the same query
and scan. The table includes selective and dense ranges and a present and absent device. The
remaining queries are in the linked analysis.

Between runs, the absolute change in the r median across these configurations was 34.66% at the
median and 101.86% at p90.

Full and zone-map scans.

Raw file in `r-first/`: `exp4-kernels-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| range | full/scalar | 1 | 1.00012 | 798 [764, 1091] | 1314 | 1314 | 1 |
| range | full/avx2 | 1 | 1.00012 | 697 [643, 1347] | 1505 | 1505 | 0.8732 |
| range | zone/scalar | 1 | 1.00012 | 16.12 [14.16, 21] | 6.505e+04 | 698.8 | 1 |
| range | zone/avx2 | 1 | 1.00012 | 9.65 [9.34, 9.85] | 1.087e+05 | 1167 | 0.5985 |
| range | full/scalar | 100 | 100 | 2860 [2341, 3143] | 366.7 | 366.7 | 1 |
| range | full/avx2 | 100 | 100 | 1423 [901, 1833] | 736.8 | 736.8 | 0.4977 |
| range | zone/scalar | 100 | 100 | 1220 [1197, 1261] | 859.6 | 859.6 | 1 |
| range | zone/avx2 | 100 | 100 | 958 [844, 1282] | 1095 | 1095 | 0.7853 |
| common | full/scalar | - | 0.110245 | 514 [505, 525] | 2042 | 2042 | 1 |
| common | full/avx2 | - | 0.110245 | 258 [254, 263] | 4068 | 4068 | 0.5019 |
| common | zone/scalar | - | 0.110245 | 521 [502, 890] | 2014 | 1982 | 1 |
| common | zone/avx2 | - | 0.110245 | 383 [268, 417] | 2740 | 2697 | 0.7349 |
| absent | full/scalar | - | 0 | 460 [453, 468] | 2278 | 2278 | 1 |
| absent | full/avx2 | - | 0 | 227 [225, 234] | 4618 | 4618 | 0.4933 |
| absent | zone/scalar | - | 0 | 1.62 [1.59, 1.65] | 6.488e+05 | 0 | 1 |
| absent | zone/avx2 | - | 0 | 1.66 [1.58, 1.7] | 6.333e+05 | 0 | 1.025 |

The common equality full scan took about half the scalar selection time with AVX2 (ratio 0.502).
The absent device's zone-map scan examined zero rows with either kernel, giving a nearly flat
ratio of 1.025. Filter throughput has little bearing on a scan that discards all blocks.

### Experiment 4. Isolated selection kernels

Each call filters one shuffled block of 1,024 or 4,096 rows. The filename records the driver
arguments. CSV rows and capacity record the actual block length. The equality column is binary,
derived from the timestamp mask at each density. Range and equality therefore select the same
offsets. These calls omit aggregation. Scalar is the baseline.

Between runs, the absolute change in the r median across these configurations was 9.79% at the
median and 59.13% at p90.

Query gives block length and predicate. Eq means equality.

Raw file in `r-first/`: `exp4-micro-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| 1024/range | scalar | 0 | 0 | 0.715 [0.6914, 0.7231] | 1432 | 1432 | 1 |
| 1024/range | avx2 | 0 | 0 | 0.3698 [0.3691, 0.3747] | 2769 | 2769 | 0.5171 |
| 1024/eq | scalar | 0 | 0 | 0.6812 [0.4902, 0.7483] | 1503 | 1503 | 1 |
| 1024/eq | avx2 | 0 | 0 | 0.2227 [0.2116, 0.2374] | 4598 | 4598 | 0.3269 |
| 1024/range | scalar | 1 | 0.976562 | 0.6988 [0.6853, 0.7203] | 1465 | 1465 | 1 |
| 1024/range | avx2 | 1 | 0.976562 | 0.3621 [0.3528, 0.3637] | 2828 | 2828 | 0.5183 |
| 1024/eq | scalar | 1 | 0.976562 | 0.4588 [0.4493, 0.4765] | 2232 | 2232 | 1 |
| 1024/eq | avx2 | 1 | 0.976562 | 0.2155 [0.211, 0.2208] | 4752 | 4752 | 0.4696 |
| 1024/range | scalar | 50 | 50.0977 | 0.7492 [0.7434, 0.7638] | 1367 | 1367 | 1 |
| 1024/range | avx2 | 50 | 50.0977 | 0.3609 [0.3584, 0.3708] | 2837 | 2837 | 0.4818 |
| 1024/eq | scalar | 50 | 50.0977 | 0.7301 [0.5946, 1.28] | 1403 | 1403 | 1 |
| 1024/eq | avx2 | 50 | 50.0977 | 0.2219 [0.2205, 0.2561] | 4614 | 4614 | 0.304 |
| 1024/range | scalar | 100 | 100 | 0.7666 [0.7614, 0.7738] | 1336 | 1336 | 1 |
| 1024/range | avx2 | 100 | 100 | 0.3781 [0.3757, 0.3813] | 2708 | 2708 | 0.4933 |
| 1024/eq | scalar | 100 | 100 | 0.4664 [0.4634, 0.472] | 2195 | 2195 | 1 |
| 1024/eq | avx2 | 100 | 100 | 0.219 [0.2135, 0.2238] | 4675 | 4675 | 0.4696 |
| 4096/range | scalar | 0 | 0 | 2.78 [2.68, 2.81] | 1476 | 1476 | 1 |
| 4096/range | avx2 | 0 | 0 | 1.9 [1.81, 2.13] | 2153 | 2153 | 0.6855 |
| 4096/eq | scalar | 0 | 0 | 1.82 [1.76, 1.88] | 2250 | 2250 | 1 |
| 4096/eq | avx2 | 0 | 0 | 0.7998 [0.7727, 0.8206] | 5121 | 5121 | 0.4393 |
| 4096/range | scalar | 1 | 1.00098 | 2.6 [2.59, 2.64] | 1573 | 1573 | 1 |
| 4096/range | avx2 | 1 | 1.00098 | 1.26 [1.2, 1.27] | 3246 | 3246 | 0.4848 |
| 4096/eq | scalar | 1 | 1.00098 | 1.87 [1.82, 2.11] | 2190 | 2190 | 1 |
| 4096/eq | avx2 | 1 | 1.00098 | 0.8214 [0.8124, 0.8535] | 4987 | 4987 | 0.4392 |
| 4096/range | scalar | 50 | 50 | 2.79 [2.77, 2.83] | 1469 | 1469 | 1 |
| 4096/range | avx2 | 50 | 50 | 1.37 [1.25, 2.25] | 2996 | 2996 | 0.4903 |
| 4096/eq | scalar | 50 | 50 | 2.08 [2.01, 2.88] | 1965 | 1965 | 1 |
| 4096/eq | avx2 | 50 | 50 | 0.882 [0.8689, 0.8849] | 4644 | 4644 | 0.4232 |
| 4096/range | scalar | 100 | 100 | 2.73 [2.64, 2.78] | 1498 | 1498 | 1 |
| 4096/range | avx2 | 100 | 100 | 1.24 [1.21, 1.26] | 3304 | 3304 | 0.4534 |
| 4096/eq | scalar | 100 | 100 | 1.83 [1.82, 1.86] | 2238 | 2238 | 1 |
| 4096/eq | avx2 | 100 | 100 | 1.39 [1.15, 1.89] | 2950 | 2950 | 0.7588 |

Every primary AVX2 median was lower than the corresponding scalar median. On 4,096-row blocks at
full density, the AVX2/scalar ratio was 0.453 for ranges and 0.759 for equality. These ratios
cover offset production only.

### Experiment 5. Workers and candidate rows

Time-sorted rows, uniform devices and capacity 1,024. Each zone-map scan uses fused execution. The
query names the requested width in blocks. Endpoint ties can include neighbouring rows or blocks.
The baseline has a one-worker budget.

Between runs, the absolute change in the r median across these configurations was 15.29% at the
median and 76.70% at p90.

1,048,576 rows. Path is the worker budget.

Raw file in `r-first/`: `exp5-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 0.0976562 | 0.0976562 | 2.48 [2.38, 2.61] | 4.225e+05 | 412.6 | 1 |
| 1 | 2 | 0.0976562 | 0.0976562 | 2.44 [2.36, 2.59] | 4.305e+05 | 420.4 | 0.9815 |
| 1 | 4 | 0.0976562 | 0.0976562 | 2.34 [2.31, 2.69] | 4.476e+05 | 437.1 | 0.9439 |
| 1 | 8 | 0.0976562 | 0.0976562 | 2.38 [2.31, 2.55] | 4.413e+05 | 431 | 0.9573 |
| 8 | 1 | 0.78125 | 0.78125 | 8.55 [8.39, 10.91] | 1.227e+05 | 958.6 | 1 |
| 8 | 2 | 0.78125 | 0.78125 | 6.79 [6.68, 6.87] | 1.544e+05 | 1206 | 0.7947 |
| 8 | 4 | 0.78125 | 0.78125 | 7.1 [6.93, 7.24] | 1.477e+05 | 1154 | 0.8308 |
| 8 | 8 | 0.78125 | 0.78125 | 8.69 [7.86, 13.47] | 1.207e+05 | 942.8 | 1.017 |
| 64 | 1 | 6.25 | 6.2501 | 63.25 [61.46, 66.2] | 1.658e+04 | 1052 | 1 |
| 64 | 2 | 6.25 | 6.2501 | 32.31 [31.46, 33.9] | 3.245e+04 | 2060 | 0.5109 |
| 64 | 4 | 6.25 | 6.2501 | 19.55 [19.26, 19.71] | 5.362e+04 | 3404 | 0.3091 |
| 64 | 8 | 6.25 | 6.2501 | 32.38 [22.24, 34.42] | 3.238e+04 | 2056 | 0.5119 |
| 512 | 1 | 50 | 50.0001 | 545 [538, 568] | 1924 | 964 | 1 |
| 512 | 2 | 50 | 50.0001 | 309 [307, 546] | 3392 | 1700 | 0.5672 |
| 512 | 4 | 50 | 50.0001 | 175 [153, 186] | 5996 | 3004 | 0.3209 |
| 512 | 8 | 50 | 50.0001 | 207 [156, 212] | 5064 | 2537 | 0.38 |
| 1024 | 1 | 100 | 100 | 2065 [1519, 3720] | 507.9 | 507.9 | 1 |
| 1024 | 2 | 100 | 100 | 494 [473, 547] | 2121 | 2121 | 0.2395 |
| 1024 | 4 | 100 | 100 | 251 [247, 270] | 4184 | 4184 | 0.1214 |
| 1024 | 8 | 100 | 100 | 235 [234, 292] | 4459 | 4459 | 0.1139 |

10,485,760 rows. Path is the worker budget.

Raw file in `r-first/`: `exp5-10485760-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 0.00976562 | 0.00976562 | 16.37 [15.6, 17.02] | 6.406e+05 | 62.56 | 1 |
| 1 | 2 | 0.00976562 | 0.00976562 | 15.61 [15.03, 22.65] | 6.717e+05 | 65.6 | 0.9537 |
| 1 | 4 | 0.00976562 | 0.00976562 | 16.61 [15.89, 18.27] | 6.312e+05 | 61.64 | 1.015 |
| 1 | 8 | 0.00976562 | 0.00976562 | 17.56 [16.91, 18.48] | 5.972e+05 | 58.32 | 1.073 |
| 8 | 1 | 0.078125 | 0.078125 | 24.5 [23.91, 24.58] | 4.281e+05 | 334.4 | 1 |
| 8 | 2 | 0.078125 | 0.078125 | 33.74 [24.21, 40.64] | 3.108e+05 | 242.8 | 1.377 |
| 8 | 4 | 0.078125 | 0.078125 | 36.93 [29.09, 39.63] | 2.84e+05 | 221.9 | 1.507 |
| 8 | 8 | 0.078125 | 0.078125 | 26.01 [24.44, 44.7] | 4.032e+05 | 315 | 1.062 |
| 64 | 1 | 0.625 | 0.62501 | 183 [171, 190] | 5.741e+04 | 364.4 | 1 |
| 64 | 2 | 0.625 | 0.62501 | 58.37 [57.3, 109] | 1.796e+05 | 1140 | 0.3196 |
| 64 | 4 | 0.625 | 0.62501 | 41.1 [40.35, 57.18] | 2.551e+05 | 1619 | 0.225 |
| 64 | 8 | 0.625 | 0.62501 | 56.64 [53.04, 59.01] | 1.851e+05 | 1175 | 0.3101 |
| 512 | 1 | 5 | 5.00001 | 871 [444, 1029] | 1.204e+04 | 603.2 | 1 |
| 512 | 2 | 5 | 5.00001 | 249 [238, 252] | 4.206e+04 | 2107 | 0.2863 |
| 512 | 4 | 5 | 5.00001 | 138 [135, 235] | 7.605e+04 | 3810 | 0.1583 |
| 512 | 8 | 5 | 5.00001 | 229 [178, 233] | 4.569e+04 | 2289 | 0.2635 |
| 10240 | 1 | 100 | 100 | 16717 [11114, 16769] | 627.3 | 627.3 | 1 |
| 10240 | 2 | 100 | 100 | 5833 [5586, 6421] | 1798 | 1798 | 0.3489 |
| 10240 | 4 | 100 | 100 | 5382 [5178, 5492] | 1948 | 1948 | 0.3219 |
| 10240 | 8 | 100 | 100 | 5352 [5090, 5407] | 1959 | 1959 | 0.3201 |

On 10,485,760 rows, all three multi-worker budgets were slower than budget 1 at the eight-
block width. At the 512-block width, budget 4 had the lowest primary median. When the range
covered the table, budgets 4 and 8 had nearly equal medians (5,382 and 5,352
microseconds). Their sample ranges overlapped.

### Experiment 6. Automatic plan selection

1,048,576 rows, capacity 1,024, time-sorted, shuffled and device-sorted data, each with uniform
and Zipf devices. Each dataset has random timestamp ranges and common, median, rare and absent
equality queries. Budgets are one and eight workers. The fitted constants still come from the
131,072-row v0.1 fixture.

Between runs, the absolute change in the r median across these configurations was 29.23% at the
median and 127.02% at p90.

Use `exp6-1048576-1024.csv` in each run separately. Group by ordering, distribution, `query_id`
and `max_threads`. Check that COUNT and SUM agree, then take the median of
`elapsed_ns / repetitions` over the five `repetition_set=r` samples for auto and each forced
(`strategy`, `threads`) pair.

- **Within budget (historical).** This is the comparison in `bench/analyze.py` and the archived
  `analysis.txt` files. Take the lowest forced median over full and zone-map scans,
  plus index scans for equality, at requests of 1, 2, 4 or 8 up to `max_threads`.
- **Planner-eligible.** For the measured planner (`4c43b04`), apply one further filter before
  taking the minimum. Keep a forced pair if `threads == 1` or `threads <= blocks_scanned`,
  using that forced scan's candidate count. This keeps serial requests even for empty scans.

Divide the end-to-end auto median (including discovery and selection) by each minimum.
Count a decision as nonbest if the forced median for (`auto_strategy`, `auto_threads`) exceeds
that minimum. Ties count as best. Report the median and nearest-rank p90 across decisions.

| Run | Comparison | Auto/best median [min, max] | p90 | Nonbest / decisions |
|---|---|---:|---:|---:|
| r-first | Within budget | 1.324 [0.623, 194.018] | 2.308 | 112/240 |
| r-first | Planner-eligible | 1.324 [0.623, 194.018] | 2.308 | 111/240 |
| 2r-first | Within budget | 1.436 [0.544, 112.572] | 4.784 | 122/240 |
| 2r-first | Planner-eligible | 1.436 [0.544, 109.989] | 4.784 | 121/240 |

Both aggregate medians are unchanged. In each run only the `time_sorted`, Zipf, `range_5`
decision at budget 8 changes classification. The fastest forced scan (`zone_map/4`) requested
four workers for three candidate blocks. Auto chose the fastest eligible pair, `zone_map/2`.

The gap counts and examples below use the historical within-budget comparison.

In r-first, 63 of the 112 nonbest choices had a forced-plan gap below the experiment's median
run-to-run change, and 90 were below its p90. Comparing the same two plans across runs, 75 gaps
were smaller than the larger of those plans' own relative changes. Timing alone cannot establish a
repeatable penalty for these close pairs.

In 2r-first, 39 of the 122 nonbest choices had a forced-plan gap below the experiment's median
run-to-run change, and 83 were below its p90. Comparing the same two plans across runs, 72 gaps
were smaller than the larger of those plans' own relative changes. Timing alone cannot establish a
repeatable penalty for these close pairs.

The forced-plan gap is (chosen forced median / fastest forced median - 1) in percent. This
comparison isolates the plan choice from the cost of dispatch. The variability thresholds are
descriptive, without a statistical significance test.

Largest end-to-end ratio in r-first: shuffled, uniform, query absent, budget 1. In microseconds,
auto took 4.64 [3.32, 6.43] and chose zone_map/1 (forced: 1.71 [1.6, 1.77]). The fastest forced
scan was index/1 at 0.0239 [0.0233, 0.0242].

Largest end-to-end ratio in 2r-first: time_sorted, uniform, query absent, budget 8. In
microseconds, auto took 2.68 [1.74, 2.92] and chose zone_map/1 (forced: 2.52 [2.05, 2.76]). The
fastest forced scan was index/8 at 0.0238 [0.0236, 0.024].

One decision in detail: time-sorted uniform data, range_0 and a one-worker budget. Rel. is auto /
best forced. The analyzer leaves the two forced ratios empty.

Raw file in `r-first/`: `exp6-1048576-1024.csv`. Use the primary analysis command above.

| Query | Path | Target % | Actual % | us [min, max] | Total M/s | Exam. M/s | Rel. |
|---|---|---:|---:|---:|---:|---:|---:|
| range_0 | zone_map/auto | 3.71599 | 3.71609 | 35.22 [34.38, 36.34] | 2.978e+04 | 1134 | 0.7972 |
| range_0 | full | 3.71599 | 3.71609 | 833 [804, 858] | 1259 | 1259 | - |
| range_0 | zone | 3.71599 | 3.71609 | 44.17 [34.66, 65.81] | 2.374e+04 | 904.1 | - |

### Repetition flags and run-to-run variability

Inputs are the two `analysis.txt` files produced by the commands above from all raw CSVs in
`results/phase7/{r-first,2r-first}/`. Match configurations on experiment, size, capacity,
ordering, distribution, seed, query id, layout, strategy, mode, kernels, threads and budget.
For each configuration, flag a run if its 2r median falls outside its r [min, max]. Signed
drift is `100 * (median_2r - median_r) / median_r` within a run. Priority requires flags in
both runs, equal drift direction and at least 5% absolute drift in each. No flags were removed.

Across runs, change is `100 * abs(r_repeat / r_primary - 1)` for each matched r median.
The table reports its median and nearest-rank p90. Each configuration has equal weight.
The two flag columns count the primary (r-first) and repeat (2r-first) runs respectively.

| Experiment | Configs | Primary | Repeat | Both | Priority | Median change % | p90 % |
|---|---:|---:|---:|---:|---:|---:|---:|
| exp1 | 12 | 2 | 1 | 1 | 0 | 35.98 | 69.49 |
| exp2 | 96 | 7 | 7 | 1 | 0 | 17.66 | 62.05 |
| exp3 | 48 | 4 | 6 | 0 | 0 | 22.19 | 61.40 |
| exp4_kernels | 32 | 1 | 1 | 0 | 0 | 34.66 | 101.86 |
| exp4_micro | 32 | 4 | 1 | 0 | 0 | 9.79 | 59.13 |
| exp4_mode | 16 | 2 | 0 | 0 | 0 | 25.72 | 80.12 |
| exp5 | 40 | 2 | 1 | 0 | 0 | 15.29 | 76.70 |
| exp6 | 1560 | 96 | 107 | 6 | 0 | 29.23 | 127.02 |
| all | 1836 | 118 | 124 | 8 | 0 | 27.89 | 114.23 |

Of the eight configurations flagged twice, seven reversed drift direction. The remaining exp6
configuration drifted -1.58% in the primary run and -8.31% in the repeat. No configuration met
the priority rule. Single-run flags and smaller repeated drifts remain in
both analysis files.

### Limits

On this machine the median of the absolute r-median changes was 27.89% and p90 was 114.23% across
both runs (raw files and calculation above). Each section gives the corresponding range of
variability for its comparison. Worker scheduling, CPU frequency and cache residency were not
controlled. Warm-up does not imply that a large table fits in the last-level cache.

The recorded disassembly inspection covered only the scalar select_range and select_equals bodies
in kernels.cpp.o. No code-generation conclusion follows for the other loops. These repeated warm
runs provide no cold-cache or cross-machine evidence.

## v0.1 measurements

### Environment

| Item | Value |
|---|---|
| CPU | 11th Gen Intel Core i7-11800H @ 2.30 GHz; 8 cores, 16 logical CPUs visible to WSL2; L2 10 MiB (8 instances), L3 24 MiB |
| Memory visible to WSL2 | 7,813 MiB (`free -m`), 2,048 MiB swap |
| OS | Ubuntu 24.04.5 LTS on WSL2, kernel 6.18.58.1-microsoft-standard-WSL2, x86-64 |
| Compiler | Ubuntu clang 18.1.3 with libstdc++ 13.3.0 and glibc 2.39 |
| OpenMP | LLVM libomp 18.1.3 (`libomp-18-dev`, `libomp5-18`) |
| Build tools | CMake 3.28.3, Ninja 1.11.1 |
| Scripts | Python 3.12.3, standard library only |

The CSV files do not embed this metadata. The values above were read on the measurement machine
with `lscpu`, `free`, `uname`, `ldd --version`, `dpkg-query` and the tools' `--version` output.

### Build flags

The benchmarks use the `release` preset: `CMAKE_BUILD_TYPE=Release` with
`CMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG"`, no `-march` option and no link-time optimization. In
the build's `compile_commands.json`, with the source directory shortened to `.`, a library
source is compiled as:

```text
/usr/bin/clang++-18 -I./include -O3 -DNDEBUG -std=c++20 -Wall -Wextra -Wpedantic -Wshadow
  -Wconversion -Werror -fopenmp=libomp -o CMakeFiles/cqe.dir/src/executor.cpp.o
  -c ./src/executor.cpp
```

The benchmark sources use the same flags. Each benchmark links the separately compiled static
library `libcqe.a` and `/usr/lib/llvm-18/lib/libomp.so`. The preset files and these flags did
not change between the commits used for these v0.1 measurements.

### Commands

```bash
cmake --preset release -DCQE_BUILD_CALIBRATION=ON -DCQE_BUILD_APPEND_BENCHMARK=ON \
  -DCQE_BUILD_ORDERING_BENCHMARK=ON
cmake --build --preset release
mkdir -p results/tmp
env OMP_DYNAMIC=FALSE OMP_NUM_THREADS=8 OMP_PROC_BIND=close OMP_PLACES=cores \
  build/release/cqe_calibrate > results/tmp/calibration.csv 2> results/tmp/calibration.log
build/release/cqe_bench_append > results/tmp/append.csv
env OMP_DYNAMIC=FALSE OMP_NUM_THREADS=8 OMP_PROC_BIND=close OMP_PLACES=cores \
  build/release/cqe_bench_ordering > results/tmp/ordering.csv 2> results/tmp/ordering.log
python3 bench/summarize_results.py --scan results/tmp/calibration.csv \
  --append results/tmp/append.csv --ordering results/tmp/ordering.csv
python3 bench/fit_costs.py results/tmp/calibration.csv
```

`results/tmp/` is ignored by git, so a new run never replaces the committed files. Without
arguments, `summarize_results.py` reads the committed files. The committed runs configured one
benchmark option at a time; enabling several does not change how any benchmark is compiled.

`cqe_calibrate` runs every scan configuration once and compares its result with the reference
before timing it. A mismatch skips that configuration's timing and makes the program exit with
status 1. It also checks the index scan for devices 0, 4 and 6 before any timing and, if that
check fails, skips all index timings and exits with status 1. `cqe_bench_ordering` checks both
scans of both orderings the same way, and also requires the reference results of the two
orderings to agree. In both programs the timed repetitions are not compared with the reference
again: each repetition's result is folded into the checksum written with the sample.
`cqe_bench_append` throws, and exits with a non-zero status, if the maintained and rebuilt tables
or a query result disagree after any batch.

### Raw files and source versions

The paths below are relative to `results/`.

- `scan-calibration.csv` and `scan-calibration.stderr.txt` came from `cqe_calibrate` with
  the OpenMP settings above. The measured sources match published commit `be31ffc` except
  for the placeholder selector, which always chose a serial full scan. The coefficient fit
  uses forced scans and discovery. Its auto rows are unused.
- `scan-calibration-final.csv` and `scan-calibration-final.stderr.txt` came from
  `cqe_calibrate` with the same settings and the fitted selector. The measured tree is
  identical to published commit `be31ffc`. This CSV supplies the v0.1 scan tables.
- `append-maintenance.csv` came from `cqe_bench_append`. It used the library sources of
  published commit `249898a`. The files differ from the measured sources only in comments.
- `ordering-pruning.csv` and `ordering-pruning.stderr.txt` came from `cqe_bench_ordering`
  with the OpenMP settings above. It used the library sources of published commit `e159770`,
  with `bench/bench_ordering.cpp` and its build option added. The library files differ from
  the measured sources only in comments.

After `be31ffc`, append maintenance introduced a two-segment index view: the sorted base
and a per-device delta found in a `std::map`. The calibration timings use the earlier lookup.
The append and ordering runs use the same library code. The v0.1 calibration and append
programs also exited with status 0 and passed their reference checks in the release review.
Only the original timings are shown.

### Fixtures

Scan fixture counts below use `results/scan-calibration-final.csv` and
`python3 bench/summarize_results.py`. Predicate definitions are in `bench/calibrate.cpp`.

**Scan fixture** (`bench/calibrate.cpp`): 131,072 rows in 128 full blocks of 1,024 rows. Row `i`
has `timestamp = i`, `device_id = 0` for even `i` and `9` for odd `i`, except row 1,025, which
has device 4, and `amount = (i mod 17) - 8`. The column data is 131,072 * 20 bytes = 2.5 MiB, so
it fits in the last-level cache. Both calibration runs used timestamp order.

| Scenario | Predicate | Zone-map candidates | Index candidates |
|---|---|---:|---:|
| `range_k`, k in {1, 4, 16, 64, 128} | `0 <= timestamp <= k * 1024 - 1` | k | n/a |
| `range_0` | `0 <= timestamp <= -1` (an empty range) | 0 | n/a |
| `device_common` | `device_id == 0` (every block) | 128 | 128 |
| `device_rare` | `device_id == 4` (one row, block 1) | 128 | 1 |
| `device_absent` | `device_id == 6` (no row) | 128 | 0 |

Every block's device range is `[0, 9]` (block 1 also holds 4), so the zone map cannot exclude any
block for an equality predicate; only the index can.

**Append fixture** (`bench/bench_append.cpp`): the table starts with 32,755 rows (32 blocks of
1,024 rows minus 13, so the last block is partial). Initial row `i` has `device_id = i / 1024`.
Appended rows draw `device_id` from 97 ids, and all rows draw `amount` from [-15, 15], from one
`std::mt19937` stream with seed 37; `timestamp` is the row number. Both the maintained table and
the rebuilt table consume the same batches.

Source: `results/append-maintenance.csv`. Run `python3 bench/summarize_results.py`.

| Scenario | Rows per batch | Batches per sequence |
|---|---:|---:|
| `single` | 1 | 128 |
| `partial` | 257 | 32 |
| `multi` | 2,305 | 16 |

**Ordering fixture** (`bench/bench_ordering.cpp`): `generate_events` with 1,048,576 rows, seed 7
and the default configuration (1,000 uniformly distributed devices, timestamp steps in [0, 3]
from 1,700,000,000,000, amounts in [-1,000,000, 1,000,000]), in two orderings: `TimeSorted`
(clustered: timestamps non-decreasing, so each block covers a narrow time span) and `Shuffled`
(a Fisher-Yates permutation of the same rows from the same seeded stream). Blocks hold 1,024
rows, giving 1,024 blocks and 20 MiB of column data. The predicate is
`1700000787873 <= timestamp <= 1700000789458`, the timestamps of rows 524,288 and 525,335 in
time order; it matches 1,048 rows (0.0999%). The reference result, COUNT 1,048 and SUM
-19,998,005, was computed independently on each ordering's rows and was the same for both.

### Timing method

**Scans (`cqe_calibrate`):**

- Clock: `std::chrono::steady_clock`. One untimed warm-up call per configuration, which also
  starts the OpenMP team for parallel scans.
- Repetitions start at 1 and double until one batch of calls takes at least 5 ms. Then five
  samples are timed with that repetition count.
- Before every call an empty `asm volatile` statement with a `"memory"` clobber takes the column
  data pointers as inputs, so the compiler cannot hoist or merge the repeated calls. Each result
  passes through another empty `asm volatile` statement and is added to a checksum that is
  written with the sample.
- Before a scan configuration is timed, one untimed call's result is compared with the reference
  evaluator, and before any timing the index scan is checked for devices 0, 4 and 6
  (`index_verified=yes` in the `.stderr.txt` file). The discovery steps return candidate counts
  and are not compared with the reference.
- Reported value: the median over the five samples of `elapsed_ns / repetitions`, with the minimum
  and maximum of the same per-call values in brackets.
- Auto timings include zone-map candidate discovery, the index lookup for equality predicates,
  the decision and the scan.
- The worker budget is passed to each call. `OMP_NUM_THREADS=8`, `OMP_PROC_BIND=close`,
  `OMP_PLACES=cores` and `OMP_DYNAMIC=FALSE` were set for the process.
- The index build time is one unrepeated measurement of constructing the `IndexedTable` from a
  prebuilt `ZoneMappedTable`. It is reported separately from query time.
- `cqe_bench_ordering` uses the same method (warm-up, repetitions doubled to at least 5 ms,
  five samples, the same compiler barriers), with a worker budget of 1. Both scans of both
  orderings were compared with the reference before timing (`verified=yes` in its
  `.stderr.txt` file).

**Append (`cqe_bench_append`):**

- Each batch call is timed once, with no repetition and no compiler barrier. "Rebuild" constructs a
  new zone-mapped, indexed table over all rows so far and replaces the previous one, which
  includes destroying it.
- Six samples per scenario; the first is a warm-up and is not written. The order of append and
  rebuild alternates between samples.
- After every batch, outside the timed regions, the columns, the zones, the postings of all 97
  devices and an index query are compared between the maintained table, the rebuilt table and
  the reference.
- A sequence time is the sum of its measured batch calls; `summarize_results.py` checks every
  sequence row against its batch rows. Batch medians pool all individual calls, including the
  calls that grow buffers or compact the index.

### Limits

- One machine, a WSL2 virtual machine and warm caches. The scan and append fixtures fit in the
  last-level cache; the 20 MiB ordering fixture is close to its 24 MiB size. There are no
  cold-cache claims, and the host's scheduling and frequency behaviour were not controlled.
- Five samples per configuration. Several multi-worker configurations have a wide or bimodal
  spread, so the brackets matter as much as the medians.
- The v0.1 scan programs timed fused execution.
- The v0.1 ordering experiment is a single run with one predicate.
- The v0.1 harness did not run the repetition-doubling check or inspect emitted code.
  Phase 7 reports its interleaved check and scope of disassembly above.
- The auto rows use the same fixture as the coefficient fit, and only five samples. They show the
  end-to-end cost of auto on that fixture, not how well the selector generalizes.
- The two calibration runs, on the same fixture and machine, give noticeably different
  multi-worker coefficients (see "Cost-model coefficients").

### Results: equality predicates

Both budget tables use `results/scan-calibration-final.csv`.
Run `python3 bench/summarize_results.py`.

Worker budget 8, median nanoseconds per query [min, max]:

| Device | Index candidates | Full | Zone map | Index | Auto | Blocks scanned by auto |
|---|---:|---:|---:|---:|---:|---:|
| common | 128 | 24243 [23208, 24354] | 25051 [24496, 25811] | 25357 [25160, 26174] | 25581 [25117, 26403] | 128 |
| rare | 1 | 26277 [25397, 26629] | 29368 [28511, 30506] | 848 [812, 871] | 1702 [1095, 2075] | 1 |
| absent | 0 | 26448 [25376, 26938] | 25264 [25193, 26575] | 26 [19, 32] | 361 [350, 522] | 0 |

Worker budget 1:

| Device | Index candidates | Full | Zone map | Index | Auto | Blocks scanned by auto |
|---|---:|---:|---:|---:|---:|---:|
| common | 128 | 78937 [72906, 93496] | 82793 [82276, 92346] | 82399 [80936, 86054] | 76811 [75394, 77517] | 128 |
| rare | 1 | 78134 [74613, 89252] | 106658 [103901, 141812] | 737 [665, 984] | 1235 [1128, 1411] | 1 |
| absent | 0 | 103732 [82758, 152834] | 141295 [121104, 156276] | 23 [19, 33] | 407 [386, 432] | 0 |

- **Common device: flat to slightly negative.** The index lists all 128 blocks, so it saves
  nothing. At budget 8 the forced index scan (25357 ns) and auto (25581 ns) were 4.6% and 5.5%
  slower than the forced full scan (24243 ns). At budget 1, auto (76811 ns) and the full scan
  (78937 ns) are within each other's spread.
- **Rare device.** The index scan reads one block: 848 ns against 26277 ns for the full scan at
  budget 8. Auto chose the one-block index scan, and its time (1702 ns) includes a zone-map pass
  over all 128 blocks, which alone took a median of 387 ns.
- **Absent device.** The index proves that no block can match (26 ns). Auto took 361 ns, about
  the cost of the zone-map pass measured on its own (384 ns). The zone map cannot help, because
  6 lies inside every block's range.

### Results: pruning and serial against parallel scans

Source: `results/scan-calibration-final.csv`. Run `python3 bench/summarize_results.py`.

Timestamp ranges on time-ordered rows, median nanoseconds per query [min, max], at worker
budgets 1, 4 and 8:

| Scenario | Zone-map blocks | Full, 1 | Full, 4 | Full, 8 | Zone map, 1 | Zone map, 4 | Zone map, 8 |
|---|---:|---:|---:|---:|---:|---:|---:|
| range_0 | 0 | 106481 [98018, 124600] | 28116 [26731, 35947] | 27508 [25333, 42597] | 250 [242, 316] | 234 [210, 252] | 424 [235, 452] |
| range_1 | 1 | 90518 [90010, 93644] | 25168 [25011, 25798] | 24778 [24611, 24848] | 991 [985, 1063] | 1012 [992, 1020] | 1376 [1375, 1380] |
| range_16 | 16 | 97874 [95358, 119899] | 27221 [26248, 27989] | 28575 [15562, 30390] | 12841 [12726, 13122] | 4931 [4903, 5103] | 6750 [6623, 6998] |
| range_128 | 128 | 102408 [100844, 114927] | 28629 [28520, 30831] | 31298 [29740, 31521] | 115355 [114184, 117177] | 29070 [28625, 29168] | 31040 [30264, 31732] |

`summarize_results.py` also prints `range_4` and `range_64`.

- **Pruning pays when it excludes blocks.** On time-ordered rows a one-block range took 991 ns
  serially against 90518 ns for the serial full scan; an empty range skipped every block.
- **Without pruning, the zone-map path costs more.** With all 128 blocks as candidates, the
  serial zone-map scan (115355 ns) was slower than the serial contiguous full scan (102408 ns).
  The zone-map path runs the block executor, and the serial full scan does not.
- **Parallel work needs enough blocks.** For 16 candidate blocks, a budget of 4 brought the
  zone-map scan from 12841 ns to 4931 ns, and a budget of 8 was slower (6750 ns). With one
  candidate block only one worker runs, yet the budget-8 median (1376 ns) was higher than the
  serial one (991 ns); this was not investigated.
- **Budgets 4 and 8.** Over all 16 forced and auto configurations that scan 128 blocks, a
  budget of 4 was 3.2 to 5.8 times faster than a budget of 1, apart from the three bimodal cases
  below. A budget of 8 was between 2% faster and 19% slower than a budget of 4 in 13 of the 16
  configurations. In the other three (`device_rare` full and zone map, `range_128` auto), the
  budget-4 samples were bimodal, for example 26233 to 48412 ns for the `device_rare` full scan.
- **An unexplained auto result.** For `range_128` at budget 1, the cost model picks the serial
  full scan (predicted 84256 ns against 104904 ns for a serial zone-map scan), so auto should cost
  about one forced serial full scan plus a zone-map pass (655 ns). It took 147193 ns
  [145623, 148531] against 102408 ns for the forced full scan. The gap was consistent across the
  five samples and was not investigated.

### Results: clustered against shuffled rows

Run `python3 bench/summarize_results.py` for this table.

Source: `results/ordering-pruning.csv`. The same 1,048,576 rows and one narrow timestamp range,
worker budget 1, median nanoseconds per query [min, max]:

| Ordering | Scan | Blocks scanned | Rows examined | Rows matched | Time |
|---|---|---:|---:|---:|---:|
| clustered | full | 1024 / 1024 | 1048576 | 1048 | 735759 [701039, 744046] |
| clustered | zone map | 2 / 1024 | 2048 | 1048 | 3482 [3477, 3562] |
| shuffled | full | 1024 / 1024 | 1048576 | 1048 | 780421 [766535, 787640] |
| shuffled | zone map | 1024 / 1024 | 1048576 | 1048 | 813585 [774439, 844139] |

- **Clustered rows prune.** The matching rows lie in 2 blocks; the zone-map scan examined 2,048
  rows and took 3482 ns, against 735759 ns for the full scan.
- **Shuffled rows do not.** Every block's timestamp range overlapped the predicate, so no block
  could be skipped. The zone-map scan, which adds a metadata pass and runs the block executor,
  examined every row and was 4% slower than the full scan (813585 against 780421 ns).
- Both scans of both orderings returned the reference result. This is one predicate, one size
  and one run; it shows the mechanism, not a general ratio.

### Results: candidate discovery

Source: `results/scan-calibration-final.csv`. Run `python3 bench/summarize_results.py`.

Serial discovery alone, median nanoseconds per call [min, max]:

| Scenario | Zone-map candidates | Zone-map pass | Index candidates | Index lookup |
|---|---:|---:|---:|---:|
| device_common | 128 | 344 [328, 400] | 128 | 3 [3, 3] |
| device_rare | 128 | 387 [376, 670] | 1 | 4 [4, 6] |
| device_absent | 128 | 384 [363, 533] | 0 | 4 [4, 4] |
| range_0 | 0 | 215 [203, 359] | n/a | n/a |
| range_1 | 1 | 241 [238, 259] | n/a | n/a |
| range_128 | 128 | 655 [366, 671] | n/a | n/a |

`summarize_results.py` also prints `range_4`, `range_16` and `range_64`. The zone-map pass reads
all 128 zones and allocates its candidate vector; the index lookup returns borrowed spans. These
timings are from `be31ffc`, whose lookup did not consult a delta.

### Results: index build time and size

The index build records are single stderr observations. Read them directly with
`grep -E 'build|bytes' results/scan-calibration{,-final}.stderr.txt`.

From the `.stderr.txt` file of each calibration run, for 131,072 rows in 128 blocks of 1,024 rows:

| Run | Build time (ns, one measurement) | Logical bytes |
|---|---:|---:|
| `scan-calibration` | 2729434 | 2104 |
| `scan-calibration-final` | 2545912 | 2104 |

The 2,104 logical bytes are 3 directory entries of 16 bytes and 257 block ids of 8 bytes
(128 for device 0, 128 for device 9 and 1 for device 4). The column data of the same table is
2,621,440 bytes. Building the index creates and sorts one `(device, block)` pair per row; a
lookup is a binary search in the three-entry directory.

### Results: append with maintenance against a full rebuild

Experiment 7 retains this v0.1 result. Phase 6 did not change append code.
Run `python3 bench/summarize_results.py` for all append tables.

Source: `results/append-maintenance.csv` (library provenance above). Median nanoseconds [min, max]:

| Scenario | Rows per batch | Batches | Merges per sequence | Append, per batch | Rebuild, per batch | Append, sequence | Rebuild, sequence | Rebuild / append (sequence medians) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| single | 1 | 128 | 1 | 530.5 [128.0, 123142.0] | 458746.0 [418850.0, 1674737.0] | 165884.0 [143648.0, 182639.0] | 80919685.0 [80009487.0, 86446206.0] | 487.8 |
| partial | 257 | 32 | 8 | 22222.5 [19604.0, 42983.0] | 777574.0 [461461.0, 2497257.0] | 736652.0 [714520.0, 746269.0] | 25558626.0 [25162088.0, 27176960.0] | 34.7 |
| multi | 2305 | 16 | 11 | 87554.0 [72911.0, 254811.0] | 1751654.5 [653489.0, 3047044.0] | 1489852.0 [1463213.0, 1660229.0] | 28428075.0 [28086660.0, 28970974.0] | 19.1 |

Batch appends split by whether the index compacted its delta during the call:

| Scenario | Calls without merge | Append without merge | Calls with merge | Append with merge |
|---|---:|---:|---:|---:|
| single | 635 | 524.0 [128.0, 123142.0] | 5 | 4405.0 [4186.0, 4764.0] |
| partial | 120 | 22051.5 [19807.0, 33842.0] | 40 | 23032.0 [19604.0, 42983.0] |
| multi | 25 | 85761.0 [73249.0, 101934.0] | 55 | 88380.0 [72911.0, 254811.0] |

- A rebuild costs work proportional to the whole table, an append work proportional to the
  batch, so the advantage shrinks as batches grow: from 487.8 times for single rows to 19.1 times
  for batches of 2,305 rows. The table starts at 32,755 rows and grows to at most 69,635 rows
  (`multi`).
- A single-row append that compacted the index took a median 4405 ns, against 524 ns without a
  merge. The five largest single-row times (74529 to 123142 ns) are the first append of each
  sample, the call that has to grow the column buffers.
- These are warm in-memory measurements on one small fixture. Rebuild here includes copying the
  rows into a new column store.

### Cost-model coefficients

Run both fits from the repository root.

```bash
python3 bench/fit_costs.py results/scan-calibration.csv
python3 bench/fit_costs.py results/scan-calibration-final.csv
```

The selector's constants in `src/strategy.cpp` are the output of `fit_costs.py` on
`results/scan-calibration.csv` (sources of `be31ffc` with the placeholder selector; the fit uses
only forced scans and discovery timings, never auto rows). The same script applied to
`results/scan-calibration-final.csv` gives the second column, which is shown only to make the
run-to-run variation visible; the source does not use it.

| Coefficient | From `scan-calibration.csv` (used) | From `scan-calibration-final.csv` |
|---|---:|---:|
| Serial contiguous full scan, ns per block | 658.25 | 700.03 |
| Budget 1, setup ns, ns per block | 0.00, 819.56 | 0.00, 817.23 |
| Budget 2, setup ns, ns per block | 1278.88, 350.88 | 1147.84, 364.54 |
| Budget 4, setup ns, ns per block | 1085.69, 260.72 | 1305.06, 192.95 |
| Budget 8, setup ns, ns per block | 2566.59, 182.35 | 3479.81, 183.47 |

The budget-4 dense anchor moved from 34458 ns to 26002 ns between the runs. In the fitting run,
budget 8 beat 4 at 128 blocks. In the final run, budget 4 was faster in most 128-block
configurations. A selector fitted on five samples of one run inherits that noise.

## Controlled scan validation

`bench/validate_scans.cpp` adds fixed-match candidate density, populated index deltas, isolated
serial auto versus forced timing, a worker sweep, and fixed-count candidate placement. It also
compares capacities and within-block match placement. The existing `cqe_bench exp6` supplies
uniform and Zipf workloads in time-sorted, device-sorted and shuffled order.

Build the validation driver from the repository root in the Release Clang/LLVM OpenMP environment.

```bash
out=results/tmp/validation
mkdir -p "$out"
cmake --preset release -DCQE_BUILD_BENCHMARKS=ON -DCQE_BUILD_CALIBRATION=ON
cmake --build --preset release
clang++-18 -std=c++20 -O3 -fopenmp=libomp -fPIC -shared \
  bench/observe_team.cpp -o "$out/libvalidate_ompt.so"
clang++-18 -std=c++20 -O3 -DNDEBUG -fopenmp=libomp -I include \
  bench/validate_scans.cpp build/release/libcqe.a -L "$out" -lvalidate_ompt \
  -Wl,-rpath,'$ORIGIN' -o "$out/validate"
export OMP_NUM_THREADS=8 OMP_PROC_BIND=close OMP_PLACES=cores OMP_DYNAMIC=FALSE
OMP_TOOL=disabled "$out/validate" all > "$out/scans.csv"
OMP_TOOL=enabled OMP_TOOL_LIBRARIES="$PWD/$out/libvalidate_ompt.so" \
  "$out/validate" all --teams > "$out/teams.csv"
```

Use the `priority` and `controls` suites to run subsets. `serial` isolates the dense range from
parallel regions. `first-team` takes one worker budget and times the first scan in a fresh process.
The timed suites verify each result before timing, calibrate batches to at least 1 ms, and randomize
operation order within each of seven sample rounds. Divide `elapsed_ns` by `repetitions`. The
separate team probe checks that the OpenMP tool sees a known team before observing the real scans.
An empty scan is recorded with zero scan workers.

For a before-and-after comparison, use separate checkouts of `4c43b04` and `9b6362a`. Compile
the same driver twice, using the headers and Release library from the corresponding checkout
each time. Run `priority` once with the original binary first and once with the updated binary
first. Compare auto with the forced plan it selected and the fastest forced scan within budget
that passes the candidate-count filter in [Experiment 6](#experiment-6-automatic-plan-selection).
For a comparison limited to plans the updated planner can select, also exclude zone-map scans
for equality.

### Equality discovery results

The original library was built from `4c43b04`. The experiment ran under Ubuntu 24.04 on WSL2,
on an i7-11800H with eight cores, sixteen logical CPUs and 24 MiB of L3, using Clang 18.1.3 and
LLVM libomp 18.1.3. Release used `-O3 -DNDEBUG`, with AVX2 enabled for the AVX2 translation unit.

The table gives ranges of medians from two alternating-order `priority` comparisons. All rows
use a worker budget of one and capacity 1,024. The selected index scan was the fastest forced
scan for these queries in both comparisons.

| Fixture | Original auto (µs) | Updated auto (µs) | Updated forced index (µs) |
|---|---:|---:|---:|
| 128 blocks, absent inside min/max | 0.662–0.675 | 0.039–0.046 | 0.035 |
| 4,096 blocks, absent inside min/max | 8.38–11.97 | 0.030–0.042 | 0.031–0.039 |
| 4,096 blocks, one base posting | 11.92–12.10 | 0.834–1.116 | 0.809–1.114 |
| 4,096 blocks, one base and one delta posting | 13.94–17.66 | 1.486–1.845 | 1.485–2.310 |
| 4,096 blocks, one delta-only posting | 13.35–17.86 | 0.775–1.214 | 0.742–1.202 |

The original absent-device time tracked the standalone zone pass. The updated path can finish
from an empty posting view; the rare-device path proceeds directly to scanning its exact blocks.
Times in the tens of nanoseconds include loop and benchmark-call overhead. The durable result is
the removal of the all-zone traversal, visible in the absolute difference at 4,096 blocks.

### Dense timestamp anomaly

Four serial-only process runs of the original binary gave median auto/full ratios of 1.036,
1.016, 1.011 and 0.992. The standalone zone discovery medians were 0.294–0.313 µs, and
staged discovery plus the forced full scan had medians within about 2 µs of the forced scan.
Release disassembly confirmed that auto calls the same full-scan entry point. The archived
44% gap did not reproduce under this control. The original cause could not be established.

### Independent workload

`cqe_bench exp6 --rows 1048576 --capacity 4096 --seed 41` ran on both libraries. Its 240
automatic cases combine three physical orderings, two device distributions, sixteen timestamp
ranges, four devices and two worker budgets. The harness verifies `COUNT` and `SUM` against the
reference and checks how timings vary when the repetition count is doubled.

The twelve absent-device cases went from 0.464–1.186 µs to 0.023–0.072 µs, comparing the
per-case medians. The holdout script applies the Experiment 6 candidate-count filter and keeps
forced zone-map scans for equality in both versions, even though updated auto cannot choose them.
Across all forty-eight equality cases, the median auto/best ratio moved from 1.57 to 1.19
and the 90th percentile from 24.89 to 2.42. Among the thirty-six cases with matches,
the median ratio moved from 1.33 to 1.26 and the 90th percentile from 2.14 to 2.45.
This ratio uses sampled timings as an empirical best and can fall below one when the samples
vary. Substantial drift in the same forced configurations across runs limits conclusions
about dense equality and narrow ranges.

Recompute the ratios from the archived CSVs by running this command from the repository root.

```bash
python3 results/validation/holdout_summary.py holdout-before.csv holdout-after.csv
```

The uniform rare device had 956 matching rows and occupied 252 of 256 shuffled blocks or one
device-sorted block. The rare Zipf device had 119 matching rows and occupied 96 shuffled blocks
or one device-sorted block. Those counts explain why row frequency alone gives a weaker signal
for scan choice than block occupancy.

Four alternating `holdout-recheck` comparisons isolated four apparent regressions. The shuffled
uniform median-device query, which selected serial full in both versions, had auto medians of
573–599 µs before and 559–596 µs after. Its forced median moved with auto. The three timestamp
queries retained their plans and showed run-to-run variation in both auto and forced timings.
The original holdout outliers did not establish a repeatable regression.

### Other controlled results

- **Candidate density.** In the original `priority` run, spreading 128 identical matches over
  1, 8, 32, 64 or 128 blocks gave serial forced-index medians of 1.12, 8.62, 29.04, 67.41 and
  135.24 µs. The zone map admitted all 128 blocks throughout.
- **Parallel crossover.** The 16-block forced-zone case favored budget 4 over 8 in
  `baseline-calibrate.csv` (5.17 versus 8.97 µs) and budget 8 in both alternating `priority` runs.
  The large `exp5` scan of 4,096 blocks took 6.66, 3.46, 2.19 and 2.79 ms at budgets 1, 2, 4 and
  8. The sample ranges for budgets 4 and 8 overlapped. In separate probes, OMPT recorded teams
  of 2, 4 and 8 when enough candidates were available and three workers for a forced budget of
  four or eight over three candidates. The driver reports one worker for a nonempty serial scan.
- **Candidate placement.** At 64 candidate blocks, the original one-worker index medians were
  72 µs for contiguous IDs and 99 µs for random IDs. The sample ranges overlapped. Random
  placement was slightly faster at 2,048 candidates in both runs. These results leave the size
  and cause of a locality effect unresolved. The experiment used repeated queries and collected
  no cache, TLB or bandwidth counters.
- **Block capacity.** At fixed 4,096 examined rows, capacities 256, 1,024 and 4,096 produced
  16, four and one candidate blocks. Original discovery medians were 3.69, 0.64 and 0.12 µs, while
  the whole zone-map query took 7.82, 5.70 and 5.18 µs. A narrow query matching 16 rows scanned
  one block at every capacity, which cost 2.20, 1.82 and 7.20 µs end to end. This exposes the
  trade-off between metadata traversal and unnecessary rows in a candidate block.
- **Kernel match density.** At one match per 1,024-row block, the original clustered equality
  fixture took 102 µs for fused execution, 58 µs for scalar selection and 36 µs for AVX2
  selection at one worker. At 100% matches those medians were 101, 167 and 119 µs. The dense
  comparison varied by run, so these measurements establish a sparse AVX2 opportunity for this
  fixture and leave the general crossover unresolved.

The raw output of this run is in [results/validation/](../results/validation/): the CSV files,
environment records, analysis tables, OpenMP team probes and Release disassembly. The compiled
binaries, the libraries and the CTest logs are not included, and the host name is removed from
`host.txt`. The run wrote to `results/tmp/validation/`. Its `run.sh` records the original
commands and output path. The analysis scripts `inspect.py` and `holdout_summary.py` read the
CSV filenames given on the command line relative to their own directory.
