"""Run inside monitor20 with prior binary and frozen peer IDs in refine/."""
from pathlib import Path
import concurrent.futures as cf
import csv
import json
import subprocess
import tempfile
import time
from qc_monitor import sha

root = Path('refine')
rawbeans = Path('../spray20')
peers = json.loads((root/'refs.json').read_text())
groups = {
    'RawBeans': {p.stem[-2:]:p for p in rawbeans.glob('QEP*.raw')},
    'CPTAC': {'pdc'+p.stem.split('6_QC')[1]:p for p in rawbeans.glob('*6_QC2*.RAW')},
    'QC4Life': {k:Path('../qc4life')/k/'fresh.raw' for k in peers}
}


def read(p):
    with p.open() as f:
        return list(csv.DictReader(f, delimiter='\t'))


def run(item):
    index,group,key = item
    raw = groups[group][key]
    if group == 'QC4Life':
        refs = [Path('../enhanced20')/k/'events.tsv' for k in peers[key] if k != key]
        assert sha(raw) == json.loads((Path('../enhanced20')/key/'result.json').read_text())['sha256']
    else:
        refs = [rawbeans/(k+'.events.tsv') for k in groups[group] if k != key]
    with tempfile.TemporaryDirectory(dir='.') as folder:
        d=Path(folder)
        times=[]
        expected=None
        repeat=None
        for arm in ('ABBA' if index%2==0 else 'BAAB'):
            cmd=['refine/previous' if arm=='A' else 'build/FASTag',
                 '-in',raw,'-out',d/'tags.tsv','-qc_monitor','-qc_out',d/'qc.tsv',
                 '-qc_dips_out',d/'events.tsv','-qc_ms1_ref','445.120025',
                 '-census_out',d/'census.tsv','-threads','3','-no_progress']
            if arm=='B' and refs:
                cmd+=['-qc_dip_refs',*refs]
            start=time.perf_counter()
            result=subprocess.run(cmd,capture_output=True,text=True)
            times.append([group,key,arm,time.perf_counter()-start])
            if result.returncode:
                raise RuntimeError(key+result.stdout[:400]+result.stderr[-400:])
            qc=read(d/'qc.tsv')
            ev=read(d/'events.tsv')
            common=[r for r in qc if not r['key'].startswith(('tic_drop_alert', 'ms1_tic_', 'dip_reference_', 'dip_suppressed','dip_alerts','dip_isolated_', 'dip_sustained_'))]
            checks=(sha(d/'tags.tsv'),sha(d/'census.tsv'),common,[list(e.values())[:18] for e in ev])
            if expected is not None:
                assert expected==checks,key
            expected=checks
            if arm=='B':
                q={r['key']:r['value'] for r in qc}
                assert len(refs)==int(q['dip_reference_runs'])
                assert sum(int(e['suppressed']) for e in ev)==int(q['dip_suppressed'])
                assert len(ev)==int(q['dip_alerts'])+int(q['dip_suppressed'])
                hashes=(sha(d/'events.tsv'),sha(d/'qc.tsv'))
                if repeat:
                    assert hashes==repeat
                repeat=hashes
                for f in ('qc.tsv','events.tsv'):
                    (root/(key+'.'+f)).write_bytes((d/f).read_bytes())
        print(group,key,'ok',q['dip_alerts'],q['tic_drop_alert'],flush=True)
        return times


if __name__=='__main__':
    items=[(i,g,k) for g,files in groups.items() for i,k in enumerate(sorted(files))]
    with cf.ThreadPoolExecutor(4) as pool:
        blocks=list(pool.map(run,items))
    with (root/'times.tsv').open('w') as f:
        w=csv.writer(f,delimiter='\t')
        w.writerow(['group','key','arm','seconds'])
        for block in blocks:
            w.writerows(block)
