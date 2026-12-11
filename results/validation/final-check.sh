#!/usr/bin/env bash
set -euo pipefail
d=results/tmp/validation
b=build/validation-release
bash -n "$d/run.sh"
export OMP_DYNAMIC=FALSE OMP_NUM_THREADS=8 OMP_PROC_BIND=close OMP_PLACES=cores OMP_TOOL=disabled
for csv in "$d"/baseline-exp*.csv "$d"/holdout-*.csv "$d"/baseline-cap256.csv "$d"/large-parallel.csv; do
  test -s "${csv%.csv}.environment.json"
  python3 bench/analyze.py "$csv" > "${csv%.csv}.tsv"
done
cmake --build "$b" -j 6
ctest --test-dir "$b" --output-on-failure -j 4 > "$d/final-ctest.log"
tail -10 "$d/final-ctest.log"
