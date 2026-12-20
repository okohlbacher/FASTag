"""Measure the Windows streaming thread setter with a paired, same-runner test."""
import copy
import hashlib
import json
import os
from pathlib import Path
import random
import re
import statistics
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

binary, fixture, root = (Path(arg).resolve() for arg in sys.argv[1:])
root.mkdir(parents=True, exist_ok=True)
ns = "{http://psi.hupo.org/ms/mzml}"
ET.register_namespace("", ns[1:-1])
document = ET.parse(fixture).getroot()
if document.tag != ns + "mzML":
    document = document.find(ns + "mzML")
spectra = document.find(f".//{ns}spectrumList")
original = list(spectra)
for item in original:
    spectra.remove(item)
for iteration in range(64):
    for item in original:
        spectrum = copy.deepcopy(item)
        index = len(spectra)
        spectrum.set("index", str(index))
        spectrum.set("id", f"controllerType=0 controllerNumber=1 scan={index + 1}")
        spectra.append(spectrum)
spectra.set("count", str(len(spectra)))
ET.ElementTree(document).write(root / "replicated.mzML", encoding="utf-8", xml_declaration=True)

env = os.environ.copy()
env.pop("FASTAG_PROBE_THREAD_LOCAL", None)
env["FASTAG_MZPEAK_PATH"] = "stream"
env["FASTAG_TIMING"] = "1"

def execute(args, environment):
    start = time.perf_counter()
    process = subprocess.run([str(binary), *map(str, args)], cwd=root, env=environment,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                             encoding="utf-8", errors="replace")
    wall = time.perf_counter() - start
    if process.returncode:
        print(process.stdout, flush=True)
        process.check_returncode()
    return wall, process.stdout

execute(["-in", "replicated.mzML", "-out", "conversion.tsv",
         "-out_spectra", "replicated.mzpeak", "-threads", "4"], env)
print(json.dumps({"logical_cpus": os.cpu_count(), "spectra": len(spectra)}), flush=True)
rng = random.Random(433)
for threads in (8, 16):
    for mode, flags in (("stream", []), ("subsample", ["-subsample", "50%"])):
        ratios = []
        wall_times = {"global": [], "thread-local": []}
        hashes = set()
        counts = set()
        for pair in range(7):
            order = ["global", "thread-local"]
            rng.shuffle(order)
            timings = {}
            for variant in order:
                current_env = env.copy()
                if variant == "thread-local":
                    current_env["FASTAG_PROBE_THREAD_LOCAL"] = "1"
                prefix = f"{threads}-{mode}-{pair}-{variant}"
                tag = root / f"{prefix}.tsv"
                wall, log = execute(["-in", "replicated.mzpeak", "-out", tag,
                                     "-threads", threads, *flags], current_env)
                (root / f"{prefix}.log").write_text(log, encoding="utf-8")
                assert "FASTAG_MZPEAK_PATH stream" in log, log
                count = re.search(r"^\d+ MS2 spectra, \d+ tags.*", log, re.M)
                assert count, log
                counts.add(count.group())
                hashes.add(hashlib.sha256(tag.read_bytes()).hexdigest())
                tag.unlink()
                timings[variant] = wall
                if pair:
                    wall_times[variant].append(wall)
            print(json.dumps({"threads": threads, "mode": mode, "pair": pair,
                              "order": order, **timings}), flush=True)
            if pair:
                ratios.append(timings["thread-local"] / timings["global"])
        assert len(hashes) == 1 and len(counts) == 1, (hashes, counts)
        print("PROBE_RESULT " + json.dumps({
            "threads": threads, "mode": mode, "pairs": len(ratios),
            "global_median_s": statistics.median(wall_times["global"]),
            "thread_local_median_s": statistics.median(wall_times["thread-local"]),
            "median_paired_ratio": statistics.median(ratios),
            "paired_ratio_range": [min(ratios), max(ratios)],
            "counts": counts.pop(), "tags_byte_identical": True,
        }), flush=True)
