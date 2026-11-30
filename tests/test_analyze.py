"""Check the analysis tables and the optional end-to-end benchmark smoke run."""

import csv
import errno
import io
import json
import os
import resource
import signal
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

BENCH = Path(__file__).resolve().parents[1] / "bench"
sys.path.insert(0, str(BENCH))
import analyze

ANALYZE = BENCH / "analyze.py"
LABELS = ("experiment rows capacity ordering distribution seed predicate lo hi device "
          "target_selectivity actual_selectivity layout strategy mode kernels threads "
          "auto_strategy auto_threads blocks_total blocks_scanned rows_examined rows_matched "
          "first_set repetition_set sample repetitions elapsed_ns ns_per_query checksum query_id "
          "max_threads result_count result_sum build_stage").split()


def fixture(path, matched=2, result_sum=7, first_set="r"):
    with path.open("w", newline="") as stream:
        labels = LABELS if first_set else [label for label in LABELS if label != "first_set"]
        writer = csv.DictWriter(stream, labels)
        writer.writeheader()
        for layout, scale in (("row", 1), ("column", 2)):
            for i in range(1, 6):
                order = (True, False) if first_set == "2r" else (False, True)
                for twice in order:
                    time = scale * i + (10 if twice and layout == "column" else 0)
                    reps = 2 if twice else 1
                    writer.writerow(dict(experiment="exp1", layout=layout, rows=10,
                                         strategy="full", query_id="narrow", predicate="range",
                                         sample=i, ns_per_query=time, elapsed_ns=time * reps,
                                         rows_examined=8, rows_matched=2 if layout == "row"
                                         else matched, result_count=2,
                                         result_sum=7 if layout == "row" else result_sum,
                                         repetition_set="2r" if twice else "r", repetitions=reps,
                                         **({"first_set": first_set} if first_set else {})))


class AnalyzeTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "samples.csv"

    def tables(self, *args):
        return subprocess.run([sys.executable, "-S", str(ANALYZE), str(self.path), *args],
                              text=True, capture_output=True,
                              env=dict(os.environ, PYTHONPATH=""))

    def test_medians_flags_rates_and_ratio(self):
        fixture(self.path)
        proc = self.tables()
        self.assertEqual(proc.returncode, 0, proc.stderr)
        row, col = csv.DictReader(io.StringIO(proc.stdout), delimiter="\t")
        self.assertEqual([float(row[k]) for k in ("min_ns", "median_ns", "max_ns")], [1, 3, 5])
        self.assertEqual([row["r_vs_2r_flag"], col["r_vs_2r_flag"]], ["0", "1"])
        self.assertEqual([row["first_set"], col["first_set"]], ["r", "r"])
        self.assertEqual(float(col["median_2r_ns"]), 16)
        self.assertAlmostEqual(float(col["drift_pct"]), 100 * (16 - 6) / 6)
        self.assertEqual(float(col["time/baseline"]), 2)
        self.assertAlmostEqual(float(row["total_rows/s"]), 10e9 / 3)
        self.assertAlmostEqual(float(row["examined_rows/s"]), 8e9 / 3)

    def test_reports_reverse_order_and_reads_earlier_csvs(self):
        for first_set in ("2r", ""):
            fixture(self.path, first_set=first_set)
            proc = self.tables()
            self.assertEqual(proc.returncode, 0, proc.stderr)
            rows = csv.DictReader(io.StringIO(proc.stdout), delimiter="\t")
            self.assertEqual([row["first_set"] for row in rows], [first_set, first_set])

    def test_withhold_ratio_on_mismatch(self):
        for count, total in ((1, 7), (2, -7)):
            fixture(self.path, count, total)
            proc = self.tables()
            self.assertEqual(proc.returncode, 0, proc.stderr)
            _, col = csv.DictReader(io.StringIO(proc.stdout), delimiter="\t")
            self.assertEqual(col["time/baseline"], "")

    def test_plots_without_matplotlib(self):
        fixture(self.path)
        proc = self.tables("--plots", str(self.path.parent / "plots"))
        self.assertEqual(proc.returncode, 2)
        self.assertIn("require matplotlib", proc.stderr)
        self.assertIn("median_ns", proc.stdout)

    def test_auto_uses_all_eligible_forced_plans_and_accepts_ties(self):
        base = dict.fromkeys(analyze.IDENTITY, "")
        base.update(experiment="exp6", max_threads="2", predicate="equals",
                    rows_matched="3", result_count="3", result_sum="-4")
        forced = [dict(base, strategy=s, threads=t, median=10 if t == "2" else 20)
                  for s in ("full", "zone_map", "index") for t in ("1", "2")]
        auto = dict(base, strategy="auto", auto_strategy="index", auto_threads="2", median=12)
        self.assertEqual(analyze.compare([auto, *forced]), [(1.2, False)])
        auto["auto_threads"] = "1"
        self.assertEqual(analyze.compare([auto, *forced]), [(1.2, True)])
        self.assertEqual(analyze.compare([auto, *forced[:-1]]), [])
        forced[0]["result_sum"] = "0"
        self.assertEqual(analyze.compare([auto, *forced]), [])


def check_sample_order(path, first_set):
    second_set = "r" if first_set == "2r" else "2r"
    with path.open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    samples = [r for r in rows if r["strategy"] != "build"]
    expected = [(first_set, group, str(i)) for i in range(1, 6)
                for group in (first_set, second_set)]
    actual = [(r["first_set"], r["repetition_set"], r["sample"]) for r in samples]
    count, remainder = divmod(len(actual), len(expected))
    if not count or remainder or actual != expected * count:
        raise ValueError(f"{path}: incorrect {first_set}-first sample order")
    if any(r["first_set"] for r in rows if r["strategy"] == "build"):
        raise ValueError(f"{path}: build records must leave first_set empty")
    if samples[0]["experiment"] == "exp2" and any(
            (r["threads"], r["mode"], r["kernels"]) != ("1", "fused", "") for r in samples):
        raise ValueError(f"{path}: incorrect exp2 execution labels")


def check_failed_output(args, csv_path, env):
    marker = csv_path.with_suffix(".environment.json")
    old = csv_path.read_bytes(), marker.read_bytes()

    def limit_file_size():
        signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
        limit = len(old[1]) + 128
        resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit))

    proc = subprocess.run(args, env=env, text=True, capture_output=True, preexec_fn=limit_file_size)
    if (proc.returncode != 1 or "samples.tmp" not in proc.stderr
            or f"generic={errno.EFBIG}" not in proc.stderr
            or not any(f"filesystem error: {op}" in proc.stderr for op in ("write", "close"))):
        raise ValueError(f"expected a CSV I/O error with its path and code: {proc.stderr}")
    if (csv_path.read_bytes(), marker.read_bytes()) != old:
        raise ValueError("a failed write changed completed output")

    csv_path.unlink()
    csv_path.mkdir()
    proc = subprocess.run(args, env=env, text=True, capture_output=True)
    if proc.returncode != 1 or "rename" not in proc.stderr or str(csv_path) not in proc.stderr:
        raise ValueError(f"expected a CSV publication error: {proc.stderr}")
    if marker.exists() or list(csv_path.parent.glob("*.tmp")):
        raise ValueError("failed publication left a completion marker or temporary files")


def smoke(program):
    env = dict(os.environ, OMP_NUM_THREADS="8", OMP_DYNAMIC="FALSE")
    with tempfile.TemporaryDirectory() as folder:
        paths = []
        for exp, part in (("exp1", ""), ("exp2", ""), ("exp3", ""), ("exp4", "mode"),
                          ("exp4", "kernels"), ("exp4", "micro"), ("exp5", ""), ("exp6", "")):
            path = Path(folder) / f"{exp}{part}.csv"
            args = [program, exp, "--smoke", "--rows", "4096", "--out", str(path)]
            if part:
                args.extend(["--part", part])
            subprocess.run(args, env=env, check=True)
            record = json.loads(path.with_suffix(".environment.json").read_text())
            if record["command_line"] != args or record["omp_dynamic"] != "FALSE":
                raise ValueError("incorrect benchmark environment")
            check_sample_order(path, "r")
            paths.append(path)
        path = Path(folder) / "exp2-reverse.csv"
        args = [program, "exp2", "--smoke", "--rows", "4096", "--out", str(path),
                "--reverse-samples"]
        subprocess.run(args, env=env, check=True)
        check_sample_order(path, "2r")
        paths.append(path)
        subprocess.run([sys.executable, str(ANALYZE), *paths], check=True)
        sample_fields = ("first_set", "repetition_set", "sample")
        for path in (paths[1], paths[-1]):
            with path.open(newline="") as stream:
                samples = (row for row in csv.DictReader(stream) if row["first_set"])
                print(path.name, ",".join(sample_fields) + ":",
                      " ".join(",".join(row[key] for key in sample_fields)
                               for row in list(samples)[:4]))
        check_failed_output(args, path, env)


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--smoke":
        smoke(sys.argv[2])
    else:
        unittest.main()
