"""Run from a scratch directory with baseline, build/FASTag and ../qc4life inputs."""
import concurrent.futures as cf
import csv, hashlib, json, statistics, subprocess, tempfile, time
from pathlib import Path

def sha(p):
    with p.open('rb') as f:
        return hashlib.file_digest(f,'sha256').hexdigest()

def run(pair):
    i,p=pair
    k=p.parent.name
    original=json.loads((Path.home()/'qc-cohorts-20261218/qc4life'/(k+'.json')).read_text())
    assert sha(p)==original['sha256']
    arms={'A':['./baseline'],'B':['build/FASTag','-qc_monitor'],
          'C':['build/FASTag','-qc_monitor','-qc_ms1_ref','445.120025'],
          'D':['build/FASTag']}
    data=[]
    with tempfile.TemporaryDirectory(dir='.') as folder:
        d=Path(folder)
        for arm in ('ABCDDCBA' if i%2==0 else 'DCBAABCD'):
            args=arms[arm]+['-in',str(p),'-out',str(d/'tags.tsv'),'-qc_out',str(d/'qc.tsv'),
                            '-census_out',str(d/'census.tsv'),'-threads','3','-no_progress']
            start=time.perf_counter()
            result=subprocess.run(args,capture_output=True,text=True)
            elapsed=time.perf_counter()-start
            if result.returncode: raise RuntimeError(result.stdout[-600:]+result.stderr[-600:])
            with open(d/'qc.tsv') as f: rows=list(csv.DictReader(f,delimiter='\t'))
            old=[r for r in rows if r['section']!='monitor']
            qc={r['key']:r['value'] for r in rows}
            checks=(sha(d/'tags.tsv'),sha(d/'census.tsv'),old)
            if data:
                assert checks[:2]==expected[:2], (k,arm,'tags or census')
                assert old==expected[2], (k,arm,[r['key'] for r in old if r not in expected[2]][:10])
            expected=checks
            if arm in 'BC':
                for suffix,total in [('_ms2','count_ms2'),('_tagged','ms2_tagged_e001')]:
                    assert sum(int(v) for key,v in qc.items() if key.startswith('rt_') and key.endswith(suffix))==int(qc[total])
                assert int(qc['tic_dips_80'])==int(qc['tic_dips_80_censored'])+int(next(r['n'] for r in rows if r['key']=='tic_dips_80_total_s'))
                (Path(k+arm+'.tsv')).write_bytes((d/'qc.tsv').read_bytes())
            data.append([k,arm,elapsed,qc['count_ms2'],qc['ms2_tagged_e001'],original['ms2'],original['tagged']])
    print(k,'ok',flush=True)
    return data

if __name__=='__main__':
    files=sorted(Path('../qc4life').glob('*/fresh.raw'))
    with cf.ThreadPoolExecutor(4) as pool:
        results=[r for block in pool.map(run,enumerate(files)) for r in block]
    with open('paired.tsv','w') as f:
        w=csv.writer(f,delimiter='\t')
        w.writerow(['token','arm','wall_s','ms2','tagged','queue_ms2','queue_tagged'])
        w.writerows(results)
    for arm in 'ABCD':
        t=[r[2] for r in results if r[1]==arm]
        print(arm,statistics.median(t),sum(t),max(t))
