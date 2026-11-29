"""Smoke test for cqe_environment: the output parses as JSON, has every expected key, and
records the git arguments only when they are given.

Usage: python3 tests/check_environment.py <path to cqe_environment>
"""

import json
import subprocess
import sys


def read_environment(*args):
    return json.loads(subprocess.check_output([sys.argv[1], *args], text=True))


required_keys = {
    "compiler", "build_type", "cxx_flags", "cxx_flags_note", "lto", "cpu_model",
    "logical_cores", "mem_total_kib", "kernel_release", "wsl2", "openmp",
    "avx2_compiled", "avx2_supported", "git_commit", "git_dirty",
}
environment = read_environment()
missing_keys = required_keys - environment.keys()
if missing_keys:
    sys.exit(f"Missing environment keys: {sorted(missing_keys)}")
if {"id", "version"} - environment["compiler"].keys():
    sys.exit("Incomplete compiler information")
openmp_keys = {"built", "max_threads", "OMP_NUM_THREADS", "OMP_PROC_BIND", "OMP_PLACES"}
if openmp_keys - environment["openmp"].keys():
    sys.exit("Incomplete OpenMP information")
if environment["git_commit"] is not None or environment["git_dirty"] is not None:
    sys.exit("Omitted git arguments must be null")

commit = "e1" * 20
environment = read_environment("--git-commit", commit, "--git-dirty", "true")
if environment["git_commit"] != commit or environment["git_dirty"] is not True:
    sys.exit("Git arguments were not recorded")
