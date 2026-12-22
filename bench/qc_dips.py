"""Paired QC4Life validation from monitor20, with previous binary in dips/previous."""
import csv
import concurrent.futures as cf
import json
from pathlib import Path
import statistics
import subprocess
import tempfile
import time

from qc_monitor import sha

out = Path('dips')


def read(path):
    with path.open() as f:
        return list(csv.DictReader(f, delimiter='\t'))


def benchmark(item):
    index, raw = item
    token = raw.parent.name
    original = json.loads((Path.home() / 'qc-cohorts-20261218/qc4life' / (token + '.json')).read_text())
    assert sha(raw) == original['sha256']
    timings = []
    hashes = None
    repeated = None
    with tempfile.TemporaryDirectory(dir='.') as folder:
        d = Path(folder)
        for arm in ('ABBAAB' if index % 2 == 0 else 'BAABBA'):
            qc, event = d/'qc.tsv', d/'events.tsv'
            args = ['dips/previous' if arm == 'A' else 'build/FASTag',
                    '-in', str(raw), '-out', str(d/'tags.tsv'), '-qc_out', str(qc),
                    '-census_out', str(d/'census.tsv'), '-threads', '3', '-no_progress',
                    '-qc_monitor', '-qc_ms1_ref', '445.120025']
            if arm == 'B':
                args += ['-qc_dips_out', str(event)]
            start = time.perf_counter()
            result = subprocess.run(args, capture_output=True, text=True)
            elapsed = time.perf_counter() - start
            if result.returncode:
                raise RuntimeError(result.stdout[-500:] + result.stderr[-500:])
            rows = read(qc)
            old = [r for r in rows if not r['key'].startswith('dip_')]
            checks = (sha(d/'tags.tsv'), sha(d/'census.tsv'), old)
            if hashes is not None:
                assert hashes == checks, (token, arm)
            hashes = checks
            q = {r['key']: r['value'] for r in rows}
            assert int(q['count_ms2']) == original['ms2']
            assert int(q['ms2_tagged_e001']) == original['tagged']
            if arm == 'B':
                events = read(event)
                assert len(events) == int(q['dip_events'])
                assert sum(r['status']=='censored' for r in events) == int(q['dip_censored'])
                assert abs(sum(float(r['duration_s']) for r in events)-float(q['dip_observed_s'])) < 1e-6
                stop = 0
                for r in events:
                    assert float(r['start_s']) >= stop
                    stop = float(r['end_s'])
                    assert float(r['duration_s']) >= 2 and int(r['low_scans']) >= 2
                    assert float(r['loss_fraction']) >= .8-1e-12
                    pre, n = int(r['pre_ms2']), int(r['ms2'])
                    flag = 'n/a'
                    if min(pre,n) >= 10 and int(r['pre_tagged']):
                        flag = str(int(2*int(r['tagged'])*pre <= int(r['pre_tagged'])*n))
                    assert flag == r['coincident_loss']
                if repeated:
                    assert repeated == (sha(qc),sha(event))
                repeated = sha(qc),sha(event)
                (out/(token+'.events.tsv')).write_bytes(event.read_bytes())
                (out/(token+'.qc.tsv')).write_bytes(qc.read_bytes())
            timings.append((token, arm, elapsed))
    print(token,'passed', flush=True)
    return timings


if __name__ == '__main__':
    files = sorted(Path('../qc4life').glob('*/fresh.raw'))
    with cf.ThreadPoolExecutor(4) as pool:
        blocks = list(pool.map(benchmark,enumerate(files)))
    with (out/'times.tsv').open('w') as f:
        w = csv.writer(f, delimiter='\t')
        w.writerow(['token','arm','seconds'])
        for block in blocks:
            w.writerows(block)
    for arm in 'AB':
        times = [t for block in blocks for _,a,t in block if a==arm]
        print(arm,statistics.median(times),sum(times))
