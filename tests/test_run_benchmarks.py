"""Exercise final matrix orchestration using controlled commands."""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "bench" / "run_benchmarks.sh"
MATRIX = [
    *(f"exp{i}-1048576-1024" for i in (1, 2, 3, 5, 6)),
    *(f"exp4-{part}-1048576-1024" for part in ("mode", "kernels", "micro")),
    *(f"exp{i}-10485760-1024" for i in (1, 2, 5)),
    *(f"exp{i}-1048576-{cap}" for cap in (256, 4096) for i in (2, 3)),
]


class FinalRunTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.out = self.root / "final output" / "phase7"
        self.trace = self.root / "trace"
        self.env = dict(os.environ, PATH=f"{self.root / 'bin'}:{os.environ['PATH']}",
                        TRACE=str(self.trace), TARGET=str(self.out))
        self.script = self.root / "bench" / SCRIPT.name
        self.script.parent.mkdir()
        shutil.copyfile(SCRIPT, self.script)
        self.stub("bin/git", """
case "$*" in
  'rev-parse HEAD') echo test-commit ;;
  '-c core.filemode=false status --porcelain') echo "${DIRTY:-}" ;;
  *) exit 3 ;;
esac
""")
        self.stub("bin/cmake", "")
        self.stub("build/release/cqe_bench", """
csv= order=r
while (( $# )); do
  case $1 in
    --out) csv=$2; shift ;;
    --git-commit) [[ $2 == test-commit ]] || exit 4; shift ;;
    --git-dirty) [[ $2 == false ]] || exit 4; shift ;;
    --reverse-samples) order=2r ;;
  esac
  shift
done
[[ ! -e $TARGET && -n $csv && $csv == "${TARGET%/*}"/.phase7.*/"$order-first"/*.csv ]] ||
  exit 5
[[ $OMP_NUM_THREADS == 8 && $OMP_PROC_BIND == close && $OMP_PLACES == cores &&
   $OMP_DYNAMIC == FALSE ]] || exit 6
if [[ "${FAIL_MATCH:-}" == "$order:${csv##*/}" ]]; then exit 17; fi
printf '%s\n' "$order" > "$csv"
printf '{}\n' > "${csv%.csv}.environment.json"
printf 'verified=yes repetition_flag=no %s\n' "${csv##*/}" >&2
""")

    def stub(self, path, body):
        path = self.root / path
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(
            "#!/usr/bin/env bash\nset -eu\n"
            'printf "%s\\t" "${0##*/}" "$@" >> "$TRACE"\n'
            'printf "\\n" >> "$TRACE"\n' + body
        )
        path.chmod(0o755)

    def run_final(self, **env):
        return subprocess.run(
            ["bash", str(self.script), "--final", "--out-dir", str(self.out)],
            env=dict(self.env, **env), text=True, capture_output=True
        )

    def calls(self):
        return [line.rstrip("\t").split("\t") for line in self.trace.read_text().splitlines()]

    def test_dirty_tree_fails_before_creating_output_or_building(self):
        proc = self.run_final(DIRTY=" M example")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("Final run requires a clean working tree.", proc.stderr)
        self.assertFalse(self.out.parent.exists())
        self.assertEqual([call[0] for call in self.calls()], ["git", "git"])

    def test_failed_second_matrix_does_not_publish(self):
        proc = self.run_final(FAIL_MATCH="2r:exp3-1048576-1024.csv")
        self.assertEqual(proc.returncode, 17, proc.stderr)
        self.assertEqual(sum(call[0] == "cqe_bench" for call in self.calls()), len(MATRIX) + 3)
        self.assertFalse(self.out.exists())
        self.assertEqual(list(self.out.parent.iterdir()), [])

    def test_builds_once_publishes_both_orders_and_refuses_to_overwrite(self):
        proc = self.run_final()
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertRegex(proc.stdout, r"Final query configurations: 1836 per run, 3672 total")
        calls = self.calls()
        self.assertEqual(calls[:4], [
            ["git", "rev-parse", "HEAD"],
            ["git", "-c", "core.filemode=false", "status", "--porcelain"],
            ["cmake", "--preset", "release", "-DCQE_BUILD_BENCHMARKS=ON"],
            ["cmake", "--build", "--preset", "release"],
        ])
        self.assertEqual(len(calls[4:]), 2 * len(MATRIX))
        for i, (order, stem) in enumerate((o, s) for o in ("r", "2r") for s in MATRIX):
            call = calls[4 + i]
            self.assertEqual(call[0], "cqe_bench")
            self.assertEqual(Path(call[call.index("--out") + 1]).name, f"{stem}.csv")
            self.assertEqual("--reverse-samples" in call, order == "2r")
            output = self.out / f"{order}-first"
            self.assertEqual((output / f"{stem}.csv").read_text(), f"{order}\n")
            self.assertEqual((output / f"{stem}.environment.json").read_text(), "{}\n")
        for order in ("r", "2r"):
            self.assertEqual(
                (self.out / f"{order}-first" / "benchmark.stderr.log").read_text().splitlines(),
                [f"verified=yes repetition_flag=no {stem}.csv" for stem in MATRIX],
            )
        self.assertEqual(list(self.out.parent.iterdir()), [self.out])

        proc = self.run_final()
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("Final output already exists:", proc.stderr)
        self.assertEqual([call[0] for call in self.calls()[len(calls):]], ["git", "git"])


if __name__ == "__main__":
    unittest.main()
