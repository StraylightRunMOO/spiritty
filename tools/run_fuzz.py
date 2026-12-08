"""Run bounded sanitizer-backed fuzzing without modifying checked-in seeds."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

build = pathlib.Path(sys.argv[1]).resolve()
seconds = int(sys.argv[2]) if len(sys.argv) > 2 else 30
seeds = pathlib.Path(__file__).resolve().parent.parent / "test/fuzz/corpus"
with tempfile.TemporaryDirectory(prefix="esc-fuzz-") as tmp:
    corpus = pathlib.Path(tmp) / "corpus"
    shutil.copytree(seeds, corpus)
    for name in ("parser", "terminal"):
        subprocess.run([str(build / "test" / (name + "_fuzz")),
                        "-max_total_time=" + str(seconds), "-max_len=4096", str(corpus)],
                       check=True)
