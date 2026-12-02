# candidates.py: PRIDE projects matching SILAC (newest first), metadata only; marks exclusions.
import json, urllib.request, sys
excl = set(open('mirror_pxds.txt').read().split())
v2 = set("PXD031924 PXD039806 PXD042191 PXD046238 PXD047063 PXD048421 PXD054505 PXD056725 PXD061306 PXD061384 PXD064721 PXD065282 PXD065290 PXD066221 PXD066863 PXD079138 PXD079349 PXD079678 PXD079824 PXD086085 PXD087065 PXD087114".split())
reserved = {"PXD067551", "PXD045734", "PXD042192", "PXD051488", "PXD082747", "PXD046777", "PXD070104", "PXD050961", "PXD047397", "PXD057350", "PXD066866", "PXD059885"}
rows = []
for page in range(int(sys.argv[1]) if len(sys.argv) > 1 else 6):
    url = f"https://www.ebi.ac.uk/pride/ws/archive/v3/search/projects?keyword=SILAC&pageSize=100&page={page}&sortDirection=DESC&sortFields=submissionDate"
    d = json.load(urllib.request.urlopen(url, timeout=60))
    if not d: break
    for p in d:
        acc = p.get('accession'); ins = ';'.join(p.get('instruments') or [])
        flag = 'v2' if acc in v2 else 'reserved' if acc in reserved else 'mirror' if acc in excl else ''
        cls = 'timstof' if 'tims' in ins.lower() else 'orbitrap' if any(x in ins.lower() for x in ['exactive', 'orbitrap', 'exploris', 'astral']) else 'other'
        if 'astral' in ins.lower(): cls = 'astral'
        rows.append((acc, p.get('submissionDate'), cls, ins, flag, (p.get('title') or '').replace('\t', ' ')[:110]))
with open('pride_silac_candidates.tsv', 'w') as o:
    o.write('pxd\tsubmitted\tclass\tinstruments\texcluded\ttitle\n')
    for r in rows: o.write('\t'.join(map(str, r)) + '\n')
print(len(rows))
