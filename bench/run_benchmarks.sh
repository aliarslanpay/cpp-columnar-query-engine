#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo 'Usage: bench/run_benchmarks.sh --smoke | --final [--out-dir DIR]' >&2
  exit 2
}

case ${1:-} in
  --smoke) mode=smoke; out=results/tmp/phase7-smoke ;;
  --final) mode=final; out=results/phase7 ;;
  *) usage ;;
esac
shift
if (( $# )); then
  [[ $# == 2 && $1 == --out-dir && -n $2 ]] || usage
  out=$2
fi

set -x
cd "$(dirname "$0")/.."
commit=$(git rev-parse HEAD)
status=$(git -c core.filemode=false status --porcelain)
dirty=false
if [[ -n $status ]]; then
  dirty=true
  if [[ $mode == final ]]; then
    echo 'Final run requires a clean working tree.' >&2
    exit 1
  fi
fi

# Count query configurations with the same matrix that drives the invocations.
total=0
phase=count
experiment() {
  local exp=$1 rows=$2 cap=$3 part=${4:-} width blocks configs
  local parts=()
  [[ -z $part ]] || parts=(--part "$part")
  if [[ $phase == run ]]; then
    local csv="$run_dir/$exp${part:+-$part}-$rows-$cap.csv"
    local args=("$exp" "${parts[@]}" --rows "$rows" --capacity "$cap"
                --out "$csv" --git-commit "$commit" --git-dirty "$dirty" "${sample_order[@]}")
    if [[ $mode == final ]]; then
      local log="$run_dir/benchmark.stderr.log" code
      build/release/cqe_bench "${args[@]}" 2>> "$log" || {
        code=$?
        tail -20 -- "$log" >&2
        return "$code"
      }
    else
      build/release/cqe_bench "${args[@]}"
    fi
    return
  fi
  case "$exp-$part" in
    exp1-) configs=$((3 * 2)) ;;
    exp2-) configs=$((2 * 6 * 2)) ;;
    exp3-) configs=$((2 * 4 * 2)) ;;
    exp4-mode) configs=$((4 * 2 * 2)) ;;
    exp4-kernels) configs=$((8 * 2 * 2)) ;;
    exp4-micro) configs=$((2 * 4 * 2 * 2)) ;;
    exp5-)
      blocks=$(((rows + cap - 1) / cap))
      configs=4
      for width in 1 8 64 512; do
        if (( width < blocks )); then configs=$((configs + 4)); fi
      done ;;
    # Six datasets. Each budget times auto once. Forced strategies run at one
    # worker for budget 1 and at four worker counts for budget 8.
    exp6-) configs=$((6 * (16 * (2 + 2 * 5) + 4 * (2 + 3 * 5)))) ;;
  esac
  total=$((total + configs))
}

matrix() {
  local rows=1048576 exp cap part
  [[ $mode == final ]] || rows=100000
  for exp in exp1 exp2 exp3 exp5 exp6; do experiment "$exp" "$rows" 1024; done
  for part in mode kernels micro; do experiment exp4 "$rows" 1024 "$part"; done
  if [[ $mode == final ]]; then
    for exp in exp1 exp2 exp5; do experiment "$exp" 10485760 1024; done
    for cap in 256 4096; do
      for exp in exp2 exp3; do experiment "$exp" 1048576 "$cap"; done
    done
  fi
}
matrix
if [[ $mode == final ]]; then
  parent=$(dirname -- "$out")
  out="$parent/$(basename -- "$out")"
  if [[ -e $out || -L $out ]]; then
    echo "Final output already exists: $out" >&2
    exit 1
  fi
  echo "Final query configurations: $total per run, $((2 * total)) total"
else
  echo "Smoke query configurations: $total"
fi
export OMP_NUM_THREADS=8 OMP_PROC_BIND=close OMP_PLACES=cores OMP_DYNAMIC=FALSE
cmake --preset release -DCQE_BUILD_BENCHMARKS=ON
cmake --build --preset release
phase=run
sample_order=()
if [[ $mode == final ]]; then
  mkdir -p -- "$parent"
  stage=$(mktemp -d -- "$parent/.phase7.XXXXXX")
  trap 'rm -rf -- "$stage"' EXIT
  trap 'exit 129' HUP
  trap 'exit 130' INT
  trap 'exit 143' TERM
  run_dir="$stage/r-first"
  mkdir -- "$run_dir"
  matrix
  run_dir="$stage/2r-first"
  mkdir -- "$run_dir"
  sample_order=(--reverse-samples)
  matrix
  # GNU mv -n can exit successfully without moving anything if the target appeared.
  mv -nT -- "$stage" "$out"
  if [[ -e $stage ]]; then
    echo "Final output already exists: $out" >&2
    exit 1
  fi
  trap - EXIT
else
  run_dir=$out
  mkdir -p -- "$run_dir"
  matrix
fi
