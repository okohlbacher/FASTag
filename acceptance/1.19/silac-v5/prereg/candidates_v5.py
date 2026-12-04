# candidates_v5.py (PREREG-silac-v5; = candidates.py of v4 with the v3 and v4 PXDs marked): PRIDE projects matching
# SILAC (newest first), metadata only; marks exclusions.
import json, urllib.request, sys
excl = set(open('mirror_pxds.txt').read().split())
v2 = set("PXD031924 PXD039806 PXD042191 PXD046238 PXD047063 PXD048421 PXD054505 PXD056725 PXD061306 PXD061384 PXD064721 PXD065282 PXD065290 PXD066221 PXD066863 PXD079138 PXD079349 PXD079678 PXD079824 PXD086085 PXD087065 PXD087114".split())
v3 = set("PXD087571 PXD086824 PXD082712 PXD082146 PXD079777 PXD079310 PXD079319 PXD078938 PXD077924 PXD077889 PXD057266 PXD037501 PXD033811 PXD088101 PXD088142 PXD087980 PXD086659 PXD086072 PXD085661".split())
v4 = set("PXD076071 PXD075274 PXD074990 PXD074631 PXD073558 PXD073555 PXD073468 PXD071779 PXD070854 PXD070694 PXD087208 PXD086979 PXD086559 PXD084776 PXD084305 PXD084081".split())
reserved = {"PXD067551", "PXD045734", "PXD042192", "PXD051488", "PXD082747", "PXD046777", "PXD070104", "PXD050961", "PXD047397", "PXD057350", "PXD066866", "PXD059885"}
rows = []
for page in range(int(sys.argv[1]) if len(sys.argv) > 1 else 10):
    url = f"https://www.ebi.ac.uk/pride/ws/archive/v3/search/projects?keyword=SILAC&pageSize=100&page={page}&sortDirection=DESC&sortFields=submissionDate"
    d = json.load(urllib.request.urlopen(url, timeout=60))
    if not d: break
    for p in d:
        acc = p.get('accession'); ins = ';'.join(p.get('instruments') or [])
        flag = 'v2' if acc in v2 else 'v3' if acc in v3 else 'v4' if acc in v4 else 'reserved' if acc in reserved else 'mirror' if acc in excl else ''
        cls = 'timstof' if 'tims' in ins.lower() else 'orbitrap' if any(x in ins.lower() for x in ['exactive', 'orbitrap', 'exploris', 'astral']) else 'other'
        if 'astral' in ins.lower(): cls = 'astral'
        rows.append((acc, p.get('submissionDate'), cls, ins, flag, (p.get('title') or '').replace('\t', ' ')[:110]))
with open('pride_silac_candidates.tsv', 'w') as o:
    o.write('pxd\tsubmitted\tclass\tinstruments\texcluded\ttitle\n')
    for r in rows: o.write('\t'.join(map(str, r)) + '\n')
print(len(rows))
