#!/usr/bin/env bash
set -euo pipefail
b=build/validation-release
d=results/tmp/validation
export OMP_DYNAMIC=FALSE OMP_NUM_THREADS=8 OMP_PROC_BIND=close OMP_PLACES=cores
export OMP_TOOL=disabled

compile() {
  clang++-18 -std=c++20 -O3 -fopenmp=libomp -fPIC -shared bench/observe_team.cpp -o "$d/libvalidate_ompt.so"
  clang++-18 -std=c++20 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror \
    -fopenmp=libomp -I include bench/validate_scans.cpp "$2" -L "$d" -lvalidate_ompt \
    -Wl,-rpath,'$ORIGIN' -o "$d/validate-$1"
}

controlled() {
  echo "Running controlled $1 $2"
  "$d/validate-$1" "$2" > "$d/$3.csv"
}

existing() {
  local exp=$1 label=$2
  shift 2
  echo "Running existing $label"
  "$b/cqe_bench" "$exp" "$@" --out "$d/$label.csv" 2> "$d/$label.log"
}

case "$1" in
  baseline)
    grep '100% tests passed' "$d/baseline-ctest.log"
    cp "$b/libcqe.a" "$d/libcqe-before.a"
    cp "$b/cqe_bench" "$d/cqe_bench-before"
    cp "$b/cqe_calibrate" "$d/cqe_calibrate-before"
    "$b/cqe_environment" --git-commit 4c43b04 --git-dirty false > "$d/environment.json"
    { lscpu; free -m; uname -a; clang++-18 --version; dpkg-query -W libomp5-18; cat /sys/fs/cgroup/cpu.max; taskset -pc $$; } > "$d/host.txt"
    for entry in calibrate bench_ordering bench_append; do
      echo "Running $entry"
      "$b/cqe_$entry" > "$d/baseline-$entry.csv" 2> "$d/baseline-$entry.log"
    done
    ;;&
  baseline|experiments)
    compile before "$d/libcqe-before.a"
    controlled before controls controlled-before-controls
    for exp in exp1 exp2 exp3 exp5 exp6; do "$d/cqe_bench-before" "$exp" --rows 131072 --out "$d/baseline-$exp.csv" 2> "$d/baseline-$exp.log"; done
    for part in mode kernels micro; do "$d/cqe_bench-before" exp4 --part "$part" --rows 131072 --out "$d/baseline-exp4-$part.csv" 2> "$d/baseline-exp4-$part.log"; done
    ;;
  probe)
    compile before "$d/libcqe-before.a"
    OMP_TOOL=enabled OMP_TOOL_LIBRARIES="$PWD/$d/libvalidate_ompt.so" OMP_TOOL_VERBOSE_INIT=stderr \
      "$d/validate-before" priority --teams > "$d/teams-before.csv"
    ;;
  verify)
    cmake --build "$b" -j 6
    ctest --test-dir "$b" --output-on-failure -j 4 > "$d/after-ctest.log"
    tail -10 "$d/after-ctest.log"
    cp "$b/libcqe.a" "$d/libcqe-after.a"
    compile before "$d/libcqe-before.a"
    compile after "$d/libcqe-after.a"
    for version in before after; do
      objdump -dCr -Mintel "$d/libcqe-$version.a" > "$d/assembly-$version.txt"
      if ! OMP_TOOL=enabled OMP_TOOL_LIBRARIES="$PWD/$d/libvalidate_ompt.so" \
        "$d/validate-$version" all --teams > "$d/teams-$version.csv"; then
        echo "Could not capture OMPT teams for $version" >&2
      fi
    done
    for i in 1 2 3 4; do
      versions=(before after)
      if (( i % 2 == 0 )); then versions=(after before); fi
      for version in "${versions[@]}"; do
        controlled "$version" serial "$version-serial-$i"
      done
    done
    for i in 1 2; do
      versions=(before after)
      if (( i % 2 == 0 )); then versions=(after before); fi
      for version in "${versions[@]}"; do
        controlled "$version" priority "$version-priority-$i"
      done
    done
    controlled before controls controlled-before-controls
    controlled after controls controlled-after-controls
    for i in {1..9}; do
      for team in 1 2 4 8; do "$d/validate-before" first-team "$team"; done
    done > "$d/first-team.csv"
    "$b/cqe_calibrate" > "$d/after-calibrate.csv" 2> "$d/after-calibrate.log"
    for side in before after; do
      runner=$b/cqe_bench
      if [[ $side == before ]]; then runner=$d/cqe_bench-before; fi
      echo "Running holdout $side"
      "$runner" exp6 --rows 1048576 --capacity 4096 --seed 41 --out "$d/holdout-$side.csv" 2> "$d/holdout-$side.log"
    done
    existing exp2 baseline-cap256 --rows 1048576 --capacity 256 --seed 41
    existing exp5 large-parallel --rows 4194304 --capacity 1024 --seed 41
    ;;
  full)
    bash "$0" verify
    for exp in exp1 exp2 exp3 exp5 exp6; do
      echo "Running original $exp"
      "$d/cqe_bench-before" "$exp" --rows 131072 --out "$d/baseline-$exp.csv" 2> "$d/baseline-$exp.log"
    done
    for part in mode kernels micro; do
      echo "Running original exp4 $part"
      "$d/cqe_bench-before" exp4 --part "$part" --rows 131072 --out "$d/baseline-exp4-$part.csv" 2> "$d/baseline-exp4-$part.log"
    done
    ;;
  recheck)
    for ((i = 0; i < 480; ++i)); do
      if [[ -f $d/baseline-exp4-micro.environment.json ]]; then break; fi
      sleep 1
    done
    test -f "$d/baseline-exp4-micro.environment.json"
    for version in before after; do compile "$version" "$d/libcqe-$version.a"; done
    for i in 1 2 3 4; do
      versions=(before after)
      if (( i % 2 == 0 )); then versions=(after before); fi
      for version in "${versions[@]}"; do
        controlled "$version" holdout-recheck "$version-recheck-$i"
      done
    done
    ;;
esac
