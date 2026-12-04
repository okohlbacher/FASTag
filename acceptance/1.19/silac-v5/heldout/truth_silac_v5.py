"""Per-run SILAC truth of PREREG-silac-v5: truth_silac_v4.py with two changes fixed in PREREG-silac-v5 section 3.3
before any v5 data file was fetched (both from the v4 result, neither from a v5 file):
(v5-a) a modification on K or R whose mass is a label's delta plus an isobaric or chemical tag on the same residue
       (TMT 229.162932, TMTpro 304.207146, iTRAQ4 144.102063, iTRAQ8 304.205360 Da) counts as that label, in every
       mass-based reader (FragPipe psm.tsv and params, pepXML, mzIdentML, label quant); v4 missed TMTpro+K8 (312.2213 Da)
       in PXD073468's psm.tsv;
(v5-b) in a SILAC project, a run whose best search names no SILAC label at all (labels seen: none) is tier
       'no_label_search': every label ambiguous, design 'unresolved', listed and not scored. v4 made every label of such
       a run absent (T1-design), so PXD076071's runs, searched without labels, counted as light-only.
Readers for deposit formats not yet covered are added after the v5 search files are fetched and before any held-out
FASTag run (as in v3 and v4), and named in the truth record:
(v5-r1) PEAKS "DB search psm.csv" (PEAKS 5 export; PXD029481): one row per reported PSM, run from "Source File", the
       C-terminal residue's label from the inline mass after it ("K(+8.01)", 2 decimals, tolerance 0.006 Da); the labels
       a search could see are the label masses that occur on K or R in the table.
(v5-r2) Proteome Discoverer .msf of the legacy schema (PD 1.4-2.1: tables Peptides, PeptidesAminoAcidModifications,
       AminoAcidModifications, no TargetPsms; PXD079779): rank-1 PSMs of confidence level 3 (High), run from
       SpectrumHeaders -> MassPeaks -> WorkflowInputFiles, the C-terminal residue's label from its modification mass
       (label_of_delta, 0.002 Da); the labels seen are the label masses on K or R among the identified PSMs.
(v5-r3) MaxQuant msmsScans.txt (a table of every MS/MS scan, not of PSMs; PXD068486) is not read as msms.txt.
(v5-c) PXD079779 is other_label: its "heavy" search carries 15N metabolic labels on every residue (Label:15N(1..4)),
       not a tested SILAC label (listed, not scored; as Lys6 in v3).

--- truth_silac_v4.py ---
Per-run SILAC truth of PREREG-silac-v4 (= PREREG-silac-v3 section 3.3) from the deposited searches only. No FASTag
output is read.

truth_silac_v3.py extended, after the v4 search files were fetched and before any held-out FASTag run, by:
- MaxQuant msms.txt (one row per identified MS/MS; reverse hits out): the C-terminal label from "Labeling state" with
  the mqpar/summary label set where the column exists, else from the label named on the C-terminal residue in
  "Modified sequence" (labels set as variable modifications: Lys8, Arg10, Lys4, Arg6, Label:...); the search's
  labels are those named in its modifications or its label set;
- FragPipe psm.tsv without fragger.params: the labels a search could see are the label masses that occur on K or R
  in its Assigned Modifications (v3 took none, which would make every label absent);
- PXD070854: a Spectronaut multi-channel report (DIA) names no label per channel: no reader (its runs are no_search).

Usage: python3 -I truth_silac_v5.py MANIFEST DATA_DIR WORKDIR OUT_TSV

MANIFEST  manifest-silac-heldout-v3.tsv (frozen run list)
DATA_DIR  the fetched files (fetch_v3.py): search files are read from <DATA_DIR>/<PXD>/
WORKDIR   scratch for unpacking archives (zip, tar, 7z, gz)

truth_silac_v2.py (PREREG-silac-v2, its rule unchanged), extended after the v3 search files were fetched and before
any held-out FASTag run by: readers for Proteome Discoverer PSM exports (PSMs.txt; .msf: rank-1 PSMs with q <= 0.01),
MaxQuant evidence deposited without its label set (labels per labeling state derived from the mass difference of
the same modified sequence and charge between states, per K or R), the file layout of fetch_v3.py, and the
projects labelled only with an untested label (PXD057266: Lys6, K+6.020129).

Per run r and label L (Lys4, Arg6, Lys8, Arg10): h_L = identifications carrying L, e_L = identifications whose
peptide ends in L's residue (K or R, the C-terminal residue whatever its label), share_L = h_L / e_L.
present: h_L >= 20 and share_L >= 0.05; absent: the search could see L and (h_L <= 2 or share_L <= 0.005), or
the search could not see L (L not among its labels: T1-design); otherwise ambiguous. Identifications:
MaxQuant evidence rows identified by MS/MS (MS/MS count >= 1, labeling state >= 0); FragPipe psm.tsv rows;
FragPipe peptide.tsv rows when only those exist (tier T1-peptide); pepXML top hits with PeptideProphet
probability >= 0.95; mzIdentML rank-1 items that pass the threshold. Label-free projects: T2, all absent.
A run with no row in its search is 'no_search' (every label ambiguous, out of the per-label endpoints).
Projects labelled only with an untested label (Lys6) are 'other_label' (listed, not scored). Renamed deposits
are matched by RAWMAP; a search deposited without its label set takes STATES from the deposited protocol text.
"""
import csv, glob, gzip, io, os, re, shutil, subprocess, sys, tarfile, zipfile, collections
import xml.etree.ElementTree as ET

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")
RES = {"Lys4": "K", "Arg6": "R", "Lys8": "K", "Arg10": "R"}
DELTA = {"Lys4": 4.025107, "Arg6": 6.020129, "Lys8": 8.014199, "Arg10": 10.008269}
RESMASS = {"K": 128.09496, "R": 156.10111}
# (v5-a) tags that may share a residue with a label in one combined modification
TAGS = (0.0, 229.162932, 304.207146, 144.102063, 304.205360)


def label_of_delta(res, d, tol):
    """The label whose delta (alone or plus a tag of TAGS) is within tol of modification mass d on residue res."""
    for L in LABELS:
        if RES[L] == res and any(abs(d - DELTA[L] - t) < tol for t in TAGS): return L
    return None
csv.field_size_limit(1 << 30)


def stem(name):
    return re.sub(r"(\.d\.zip|\.d|\.raw|\.mzML|\.mgf|\.mzXML)$", "", os.path.basename(name.replace("\\", "/")), flags=re.I)


KEEP = re.compile(r"(evidence\.txt|mqpar\.xml|summary\.txt|parameters\.txt|psm\.tsv|\.pep\.xml|\.pepXML|\.mzid|"
                  r"_peptide_label_quant\.tsv|fragger\.params|psm\.csv|\.(zip|tar|7z|gz))$", re.I)


def unpack(path, work):
    """The search-relevant files inside an archive (recursively; KEEP), as paths under work."""
    out = os.path.join(work, os.path.basename(path) + ".x")
    if not os.path.exists(out):
        tmp = out + ".tmp"; shutil.rmtree(tmp, ignore_errors=True); os.makedirs(tmp)
        if path.endswith(".zip"):
            with zipfile.ZipFile(path) as z:
                z.extractall(tmp, [m for m in z.namelist() if KEEP.search(m) and not m.endswith("/")])
        elif path.endswith((".tar", ".tar.gz", ".tgz")):
            with tarfile.open(path) as t:
                t.extractall(tmp, [m for m in t.getmembers() if m.isfile() and KEEP.search(m.name)], filter="data")
        elif path.endswith(".7z"):
            subprocess.run(["7z", "x", "-y", "-o" + tmp, path, "-r", "-i!*evidence.txt", "-i!*mqpar.xml", "-i!*summary.txt",
                            "-i!*parameters.txt", "-i!*psm.tsv"], check=True, stdout=subprocess.DEVNULL)
        elif path.endswith(".gz"):
            with gzip.open(path, "rb") as g, open(os.path.join(tmp, os.path.basename(path)[:-3]), "wb") as o:
                shutil.copyfileobj(g, o)
        os.rename(tmp, out)
    files = []
    for dp, _, fs in os.walk(out):
        for f in fs:
            p = os.path.join(dp, f)
            if p.endswith((".zip", ".tar", ".7z", ".gz")): files += unpack(p, work)
            else: files.append(p)
    return files


def label_of_maxquant(name):
    """MaxQuant label names -> our labels (Lys6 etc. ignored)."""
    m = {"Arg6": "Arg6", "Arg10": "Arg10", "Lys4": "Lys4", "Lys8": "Lys8"}
    return {m[x] for x in re.split(r"[;,\s]+", name or "") if x in m}


def mq_labels(files):
    """Labels per labeling state from mqpar.xml (first parameter group with labels) or parameters/summary."""
    for p in files:
        if os.path.basename(p).lower() == "mqpar.xml":
            root = ET.parse(p).getroot()
            for lm in root.iter("labelMods"):
                states = [label_of_maxquant(s.text) for s in lm.findall("string")]
                if any(states): return states
            for pg in root.iter("parameterGroup"):
                for lm in pg.iter("labelMods"):
                    states = [label_of_maxquant(s.text) for s in lm.findall("string")]
                    if any(states): return states
    for p in files:
        if os.path.basename(p).lower().endswith("summary.txt"):
            with open(p, newline="") as f:
                r = csv.DictReader(f, delimiter="\t")
                for row in r:
                    states = [label_of_maxquant(row.get(f"Labels{i}", "")) for i in range(3) if f"Labels{i}" in row]
                    if any(states): return states
    return None


# Deposited raw files renamed against the names inside the search (per PXD; from the names alone):
RAWMAP = {
    # v3: none needed so far (PXD078938 names its runs by path in the .msf; the file name is taken)
}
# Labels of a search whose deposit names no label set (MaxQuant states from the deposited protocol text):
STATES = {}
# Projects labelled only with a label FASTag does not test (section 3.1): listed, not scored.
OTHER_LABEL = {"PXD079779": "15N metabolic labelling (Label:15N(n) on every residue in 170113_368_BW_C_heavy.msf)"}
CURRENT = {"pxd": ""}


def mapped(raw):
    s = stem(raw)
    for a, b in RAWMAP.get(CURRENT["pxd"], []):
        s = re.sub(a, b, s)
    return s


def count_maxquant(evidence, states, want):
    """{run stem: Counter(h_L, e_K, e_R)} over evidence rows identified by MS/MS."""
    out = collections.defaultdict(collections.Counter)
    with open(evidence, newline="", encoding="utf-8-sig", errors="replace") as f:
        r = csv.DictReader(f, delimiter="\t")
        for row in r:
            raw = mapped(row.get("Raw file", ""))
            if raw not in want: continue
            try:
                if int(float(row.get("MS/MS count") or 0)) < 1: continue
            except ValueError:
                continue
            st = row.get("Labeling state", row.get("Labeling State", ""))
            try: st = int(st) if st not in ("", None) else 0
            except ValueError: continue
            if st < 0: continue
            seq = row.get("Sequence", "")
            if not seq or seq[-1] not in "KR": continue
            c = out[raw]; c["e_" + seq[-1]] += 1
            labs = states[st] if states and st < len(states) else set()
            for L in labs:
                if RES[L] == seq[-1]: c["h_" + L] += 1
    return out


def mods_fragpipe(s):
    """'8K(8.0142), 15R(10.0083)' -> [(residue, delta)]."""
    return [(m.group(2), float(m.group(3))) for m in re.finditer(r"(\d*)([A-Zn])\(([-\d.]+)\)", s or "")]


def count_fragpipe(path, want, key):
    """psm.tsv (key=spectrum) or peptide.tsv (key=experiment name -> runs)."""
    out = collections.defaultdict(collections.Counter)
    with open(path, newline="", encoding="utf-8-sig", errors="replace") as f:
        r = csv.DictReader(f, delimiter="\t")
        for row in r:
            run = key(row)
            if run not in want: continue
            seq = row.get("Peptide", "")
            if not seq or seq[-1] not in "KR": continue
            c = out[run]; c["e_" + seq[-1]] += 1
            n = len(seq)
            # the label of the C-terminal residue: a mod at position n on that residue
            for m in re.finditer(r"(\d+)([KR])\(([-\d.]+)\)", row.get("Assigned Modifications", "") or ""):
                if int(m.group(1)) == n:
                    L = label_of_delta(m.group(2), float(m.group(3)), 0.002)
                    if L: c["h_" + L] += 1
    return out


def count_pepxml(path, want, pmin=0.95):
    out = collections.defaultdict(collections.Counter)
    ns = ""
    for ev, el in ET.iterparse(path, events=("end",)):
        tag = el.tag.split("}")[-1]
        if tag != "spectrum_query": continue
        run = stem(re.sub(r"\.\d+\.\d+\.\d+$", "", el.get("spectrum", "")))
        hit = next((h for h in el.iter() if h.tag.split("}")[-1] == "search_hit" and h.get("hit_rank", "1") == "1"), None)
        if run in want and hit is not None:
            prob = None
            for a in hit.iter():
                t = a.tag.split("}")[-1]
                if t in ("peptideprophet_result", "interprophet_result"): prob = float(a.get("probability", "0"))
            if prob is None or prob >= pmin:   # PEAKS pepXML exports carry no prophet result: exported hits count
                seq = hit.get("peptide", "")
                if seq and seq[-1] in "KR":
                    c = out[run]; c["e_" + seq[-1]] += 1
                    for m in hit.iter():
                        if m.tag.split("}")[-1] == "mod_aminoacid_mass" and int(m.get("position", "0")) == len(seq):
                            d = float(m.get("mass", "0")) - RESMASS[seq[-1]]
                            L = label_of_delta(seq[-1], d, 0.01)
                            if L: c["h_" + L] += 1
        el.clear()
    return out


def count_mzid(path, want):
    out = collections.defaultdict(collections.Counter)
    peps, sdata = {}, {}
    for ev, el in ET.iterparse(path, events=("end",)):
        tag = el.tag.split("}")[-1]
        if tag == "Peptide":
            seq = "".join(x.text or "" for x in el if x.tag.split("}")[-1] == "PeptideSequence")
            mods = [(int(x.get("location", "0")), float(x.get("monoisotopicMassDelta", "0")), x.get("residues", ""))
                    for x in el if x.tag.split("}")[-1] == "Modification"]
            peps[el.get("id")] = (seq, mods); el.clear()
        elif tag == "SpectraData":
            sdata[el.get("id")] = stem(el.get("location", "") or el.get("name", ""))
        elif tag == "SpectrumIdentificationResult":
            run = sdata.get(el.get("spectraData_ref"), "")
            if run in want:
                for it in el:
                    if it.tag.split("}")[-1] != "SpectrumIdentificationItem": continue
                    if it.get("rank") != "1" or it.get("passThreshold") not in ("true", "1"): continue
                    seq, mods = peps.get(it.get("peptide_ref"), ("", []))
                    if seq and seq[-1] in "KR":
                        c = out[run]; c["e_" + seq[-1]] += 1
                        for loc, d, res in mods:
                            if loc == len(seq):
                                L = label_of_delta(seq[-1], d, 0.01)
                                if L: c["h_" + L] += 1
                    break
            el.clear()
    return out


def classify(c, seen):
    row = {}
    for L in LABELS:
        h, e = c.get("h_" + L, 0), c.get("e_" + RES[L], 0)
        sh = h / e if e else 0.0
        if L not in seen: t = "absent"
        elif h >= 20 and sh >= 0.05: t = "present"
        elif h <= 2 or sh <= 0.005: t = "absent"
        else: t = "ambiguous"
        row.update({f"h_{L}": h, f"e_{L}": e, f"share_{L}": f"{sh:.4f}", f"truth_{L}": t})
    return row


def design(row):
    pres = [L for L in LABELS if row[f"truth_{L}"] == "present"]
    if all(row[f"truth_{L}"] == "absent" for L in LABELS): return "light-only"
    if not pres: return "unresolved"
    if all(float(row[f"share_{L}"]) >= 0.8 for L in pres): return "heavy-only"
    return "single-label" if len(pres) == 1 else "mixed"




# ---- per-PXD configuration (written after the search files were fetched, before any held-out FASTag run) ----

def count_label_quant(path, run, pmin=0.95):
    """FragPipe peptide_label_quant.tsv of one experiment (= one run): identified light and heavy forms."""
    out = collections.defaultdict(collections.Counter)
    with open(path, newline="", encoding="utf-8-sig", errors="replace") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            seq = row.get("Peptide Sequence", "")
            if not seq or seq[-1] not in "KR": continue
            def ok(k):
                try: return float(row.get(k) or "nan") >= pmin
                except ValueError: return False
            light, heavy = ok("Best Light PeptideProphet Probability"), ok("Best Heavy PeptideProphet Probability")
            c = out[run]
            c["e_" + seq[-1]] += light + heavy
            if heavy:
                m = re.search(r"([KR])\[([-\d.]+)\]$", row.get("Heavy Modified Peptide", "") or "")
                if m:
                    L = label_of_delta(m.group(1), float(m.group(2)), 0.002)
                    if L: c["h_" + L] += 1
    return out


def fragpipe_labels(params):
    """Labels a FragPipe search could see: variable mods at a label delta on K or R."""
    seen = set()
    for line in open(params, errors="replace"):
        m = re.match(r"\s*variable_mod_\d+\s*=\s*([-\d.]+)\s+(\S+)", line)
        if m:
            d, res = float(m.group(1)), m.group(2)
            for r in "KR":
                L = label_of_delta(r, d, 0.002) if r in res else None
                if L: seen.add(L)
    return seen


def mzid_labels(path):
    seen = set()
    for ev, el in ET.iterparse(path, events=("end",)):
        t = el.tag.split("}")[-1]
        if t == "SearchModification":
            res, d = el.get("residues", ""), float(el.get("massDelta", "0"))
            for r in "KR":
                L = label_of_delta(r, d, 0.002) if r in res else None
                if L: seen.add(L)
        elif t == "SpectraData":
            break
    return seen


def pepxml_labels(path):
    seen = set()
    for ev, el in ET.iterparse(path, events=("end",)):
        t = el.tag.split("}")[-1]
        if t == "aminoacid_modification":
            aa, d = el.get("aminoacid", ""), float(el.get("massdiff", "0"))
            L = label_of_delta(aa, d, 0.002) if aa in "KR" else None
            if L: seen.add(L)
        elif t == "spectrum_query":
            break
    return seen




def mq_states_from_masses(evidence):
    """Labels per MaxQuant labeling state from the evidence alone: the observed mass difference (m/z x charge; MaxQuant's
    Mass column is the unlabelled mass) of one modified sequence and charge between state s and state 0, per K and
    per R (sequences with only K or only R); a label counts for a state with at least 10 such sequences."""
    by = collections.defaultdict(dict)
    with open(evidence, newline="", encoding="utf-8-sig", errors="replace") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            st = row.get("Labeling state", row.get("Labeling State", ""))
            # MaxQuant's Mass is the unlabelled peptide's; the observed form is m/z x charge
            try: st = int(st); z = int(row.get("Charge") or "0"); m = (float(row.get("m/z") or "nan") - 1.007276467) * z
            except ValueError: continue
            if z <= 0: continue
            if st < 0 or m != m: continue
            by[(row.get("Modified sequence", ""), row.get("Charge", ""))].setdefault(st, m)
    votes = collections.defaultdict(collections.Counter)
    for (mseq, _), d in by.items():
        if 0 not in d: continue
        seq = re.sub(r"[^A-Z]", "", mseq.replace("_", ""))
        nk, nr = seq.count("K"), seq.count("R")
        for st, m in d.items():
            if st == 0: continue
            dm = m - d[0]
            if nk and not nr: res, n = "K", nk
            elif nr and not nk: res, n = "R", nr
            else: continue
            for L in LABELS:
                if RES[L] == res and abs(dm / n - DELTA[L]) < 0.005: votes[st][L] += 1
    if not votes: return None
    nst = max(votes) + 1
    states = [set()] + [set() for _ in range(1, nst)]
    for st, c in votes.items():
        for L, k in c.items():
            if k >= 10: states[st].add(L)
    return states if any(states) else None


PD_LABEL = {"Label:2H(4)": ("K", "Lys4"), "Label:13C(6)15N(2)": ("K", "Lys8"), "Label:13C(6)15N(4)": ("R", "Arg10")}


def pd_label(res, name):
    if name == "Label:13C(6)": return "Arg6" if res == "R" else None   # 13C6 on K is Lys6 (untested)
    # combined tag + label modifications on K (PXD087571, pSILAC-TMTpro: "TMTproK8" = TMTpro on Lys8)
    if res == "K" and re.fullmatch(r"TMT\w*K8|Lys8", name): return "Lys8"
    if res == "K" and re.fullmatch(r"TMT\w*K4|Lys4", name): return "Lys4"
    r = PD_LABEL.get(name)
    return r[1] if r and r[0] == res else None


def pd_count(rows, want, out, seen):
    """rows: (run stem, plain sequence, modifications string)."""
    for run, seq, mods in rows:
        if run not in want or not seq or seq[-1] not in "KR": continue
        c = out[run]; c["e_" + seq[-1]] += 1
        for part in (mods or "").split(";"):
            m = re.match(r"\s*([A-Z])(\d+)\((.*)\)\s*$", part)
            if not m: continue
            res, pos, name = m.group(1), int(m.group(2)), m.group(3)
            L = pd_label(res, name)
            if L: seen.add(L)
            if L and pos == len(seq) and res == seq[-1]: c["h_" + L] += 1


def count_pd_txt(path, want, seen):
    out = collections.defaultdict(collections.Counter)
    def rows():
        with open(path, newline="", encoding="utf-8-sig", errors="replace") as f:
            for row in csv.DictReader(f, delimiter="\t"):
                if row.get("Confidence", "High") != "High": continue
                if row.get("Rank", "1") not in ("1", ""): continue
                ann = row.get("Annotated Sequence", "")
                seq = (ann.split(".")[1] if ann.count(".") >= 2 else ann).upper()
                yield stem(row.get("Spectrum File", "")), seq, row.get("Modifications", "")
    pd_count(rows(), want, out, seen)
    return out


def count_pd21_msf(con, want, seen):
    """(v5-r2) legacy PD .msf schema (no TargetPsms)."""
    out = collections.defaultdict(collections.Counter)
    files = {fid: stem(name.replace("\\", "/")) for fid, name in con.execute("select FileID, FileName from WorkflowInputFiles")}
    mods = collections.defaultdict(list)
    for pid, pos, d in con.execute("select pam.PeptideID, pam.Position, am.DeltaMass from PeptidesAminoAcidModifications pam "
                                   "join AminoAcidModifications am on am.AminoAcidModificationID = pam.AminoAcidModificationID"):
        mods[pid].append((pos, d))
    q = ("select p.PeptideID, p.Sequence, mp.FileID from Peptides p join SpectrumHeaders sh on sh.SpectrumID = p.SpectrumID "
         "join MassPeaks mp on mp.MassPeakID = sh.MassPeakID where p.SearchEngineRank = 1 and p.ConfidenceLevel = 3")
    for pid, seq, fid in con.execute(q):
        seq = (seq or "").upper()
        if not seq: continue
        for pos, d in mods.get(pid, []):
            if 0 <= pos < len(seq) and seq[pos] in "KR":
                L = label_of_delta(seq[pos], d, 0.002)
                if L: seen.add(L)
        run = files.get(fid, "")
        if run not in want or seq[-1] not in "KR": continue
        c = out[run]; c["e_" + seq[-1]] += 1
        for pos, d in mods.get(pid, []):
            if pos == len(seq) - 1:
                L = label_of_delta(seq[-1], d, 0.002)
                if L: c["h_" + L] += 1; break
    return out


def count_pd_msf(path, want, seen, qmax=0.01):
    import sqlite3
    out = collections.defaultdict(collections.Counter)
    con = sqlite3.connect("file:" + path + "?mode=ro", uri=True)
    tables = {r[0] for r in con.execute("select name from sqlite_master where type = 'table'")}
    if "TargetPsms" not in tables and "Peptides" in tables:
        return count_pd21_msf(con, want, seen)
    files = {fid: stem(name.replace("\\\\", "/")) for fid, name in con.execute("select FileID, FileName from WorkflowInputFiles")}
    def rows():
        for seq, mods, fid, q, rank in con.execute("select Sequence, Modifications, SpectrumFileId, qValue, SearchEngineRank from TargetPsms"):
            if rank not in (1, None) or q is None or q > qmax: continue
            yield files.get(fid, ""), (seq or "").upper(), mods
    pd_count(rows(), want, out, seen)
    return out

MSMS_LABEL = {"Lys8": "Lys8", "Arg10": "Arg10", "Lys4": "Lys4", "Arg6": "Arg6",
              "Label:13C(6)15N(2)": "Lys8", "Label:13C(6)15N(4)": "Arg10", "Label:2H(4)": "Lys4"}


def msms_mod_label(res, name):
    if name == "Label:13C(6)" or name == "Arg6" and res == "R": return "Arg6" if res == "R" else None
    L = MSMS_LABEL.get(name)
    return L if L and RES[L] == res else None


def count_msms(path, want, states, seen):
    """MaxQuant msms.txt: identified MS/MS rows per run."""
    out = collections.defaultdict(collections.Counter)
    def rows_of(f):
        # Line by line, tab-split; a line without the header's field count is skipped (counted): one deposit
        # (PXD071779) has billions of stray line breaks inside its peak-list columns.
        head = f.readline().rstrip("\r\n").split("\t")
        idx = {k: i for i, k in enumerate(head)}
        rows_of.fields = head
        need = len(head)
        for line in f:
            v = line.rstrip("\r\n").split("\t")
            if len(v) != need:
                rows_of.skipped += 1
                continue
            yield {k: v[i] for k, i in idx.items() if k in ("Raw file", "Sequence", "Modifications", "Modified sequence",
                                                              "Labeling state", "Reverse")}
    rows_of.skipped = 0
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        r = rows_of(f)
        first = next(r, None)
        has_state = "Labeling state" in rows_of.fields
        import itertools
        for row in itertools.chain([first] if first else [], r):
            if (row.get("Reverse") or "").strip() == "+": continue
            raw = mapped(row.get("Raw file", ""))
            seq = row.get("Sequence", "")
            # every label named in the modifications counts as seen (the search could see it)
            for part in (row.get("Modifications") or "").split(","):
                nm = re.sub(r"^\d+\s+", "", part.strip())
                for res in "KR":
                    Lm = msms_mod_label(res, nm)
                    if Lm: seen.add(Lm)
            if raw not in want or not seq or seq[-1] not in "KR": continue
            c = out[raw]; c["e_" + seq[-1]] += 1
            if has_state and states:
                try: st = int(row.get("Labeling state") or "0")
                except ValueError: continue
                for L in (states[st] if 0 <= st < len(states) else set()):
                    if RES[L] == seq[-1]: c["h_" + L] += 1
            else:
                m = re.search(r"([KR])\(([^()]*(?:\([^()]*\)[^()]*)*)\)_?$", row.get("Modified sequence", "") or "")
                if m:
                    L = msms_mod_label(m.group(1), m.group(2))
                    if L and m.group(1) == seq[-1]: c["h_" + L] += 1
    if rows_of.skipped: print(f"  {os.path.basename(path)}: {rows_of.skipped} malformed lines skipped", flush=True)
    return out


def count_peaks_psm(path, want, seen):
    """(v5-r1) PEAKS 'DB search psm.csv': {run stem: Counter}; labels seen added to `seen`."""
    out = collections.defaultdict(collections.Counter)
    with open(path, newline="", encoding="utf-8-sig", errors="replace") as f:
        for row in csv.DictReader(f):
            pep = row.get("Peptide", "") or ""
            for m in re.finditer(r"([KR])((?:\([+-][\d.]+\))+)", pep):
                for d in re.findall(r"\(([+-][\d.]+)\)", m.group(2)):
                    L = label_of_delta(m.group(1), float(d), 0.006)
                    if L: seen.add(L)
            run = stem(row.get("Source File", ""))
            if run not in want: continue
            plain = re.sub(r"\([^)]*\)", "", pep)
            plain = plain.split(".")[1] if plain.count(".") >= 2 else plain
            if not plain or plain[-1] not in "KR": continue
            c = out[run]; c["e_" + plain[-1]] += 1
            m = re.search(r"([KR])((?:\([+-][\d.]+\))*)$", pep.split(".")[1] if pep.count(".") >= 2 else pep)
            if m and m.group(2):
                ds = [float(d) for d in re.findall(r"\(([+-][\d.]+)\)", m.group(2))]
                L = next((x for x in (label_of_delta(m.group(1), d, 0.006) for d in ds + [sum(ds)]) if x), None)
                if L: c["h_" + L] += 1
    return out


def fragpipe_seen(path):
    """Labels whose mass occurs on K or R in a psm.tsv's Assigned Modifications."""
    seen = set()
    with open(path, newline="", encoding="utf-8-sig", errors="replace") as f:
        for i, row in enumerate(csv.DictReader(f, delimiter="\t")):
            for m in re.finditer(r"\d+([KR])\(([-\d.]+)\)", row.get("Assigned Modifications", "") or ""):
                L = label_of_delta(m.group(1), float(m.group(2)), 0.002)
                if L: seen.add(L)
            if i > 200000: break
    return seen


def truth_for(pxd, runs, files, work, label_override=None):
    """{run stem: (counts, seen labels, tier, source)} for one PXD: the search with the most identifications per run."""
    want = set(runs)
    best = {}
    def offer(counts, seen, tier, src):
        for r, c in counts.items():
            n = c.get("e_K", 0) + c.get("e_R", 0)
            if r not in best or n > best[r][4]: best[r] = (c, seen, tier, src, n)
    allf = []
    for f in files:
        allf += unpack(f, work) if f.endswith((".zip", ".tar", ".7z", ".gz")) else [f]
    # MaxQuant: every evidence.txt, labels from the mqpar.xml / summary.txt next to it (or anywhere in the set)
    for ev in [f for f in allf if re.search(r"(^|[-_])evidence\.txt$", os.path.basename(f), re.I)]:
        d = os.path.dirname(ev); near = [f for f in allf if os.path.dirname(f) in (d, os.path.dirname(d))]
        states = STATES.get(pxd, {}).get(os.path.basename(ev)) or mq_labels(near) or mq_labels(allf) or mq_states_from_masses(ev)
        if not states: continue
        seen = set().union(*states)
        offer(count_maxquant(ev, states, want), seen, "T1", os.path.relpath(ev, work))
    for f in allf:
        b = os.path.basename(f)
        if b.endswith("psm.tsv"):
            par = next((x for x in allf if x.endswith("fragger.params")), None)
            seen = fragpipe_labels(par) if par else fragpipe_seen(f)
            offer(count_fragpipe(f, want, lambda row: stem(re.sub(r"\.\d+\.\d+\.\d+$", "", row.get("Spectrum", "")))), seen, "T1", os.path.relpath(f, work))
        elif re.search(r"msms[^/]*\.txt$", b, re.I) and not re.search(r"msmsScans", b, re.I):
            d = os.path.dirname(f); near = [x for x in allf if os.path.dirname(x) in (d, os.path.dirname(d))]
            states = mq_labels(near) or mq_labels(allf)
            sn = set().union(*states) if states else set()
            cnt = count_msms(f, want, states, sn)
            offer(cnt, sn, "T1", os.path.relpath(f, work))
        elif b.endswith((".pep.xml", ".pepXML")):
            offer(count_pepxml(f, want), pepxml_labels(f), "T1", os.path.relpath(f, work))
        elif b.endswith(".mzid"):
            offer(count_mzid(f, want), mzid_labels(f), "T1", os.path.relpath(f, work))
        elif b.endswith("_PSMs.txt") or b == "PSMs.txt":
            sn = set(); cnt = count_pd_txt(f, want, sn); offer(cnt, sn, "T1", os.path.relpath(f, work))
        elif b.endswith(".msf"):
            sn = set(); cnt = count_pd_msf(f, want, sn); offer(cnt, sn, "T1", os.path.relpath(f, work))
        elif b == "DB search psm.csv":
            sn = set(); cnt = count_peaks_psm(f, want, sn); offer(cnt, sn, "T1", os.path.relpath(f, work))
    # FragPipe per-experiment label quant (peptide level), experiment name inside the run name
    lq = [f for f in allf if f.endswith("_peptide_label_quant.tsv")]
    if lq:
        par = next((x for x in allf if x.endswith("fragger.params")), None)
        seen = fragpipe_labels(par) if par else set()
        for f in lq:
            exp = os.path.basename(f)[: -len("_peptide_label_quant.tsv")]
            hits = [r for r in runs if re.search(r"(^|_)" + re.escape(exp) + r"(_|$)", r)]
            if len(hits) == 1:
                offer(count_label_quant(f, hits[0]), seen, "T1-peptide", os.path.relpath(f, work))
    return best


def main():
    man, root, work, out = sys.argv[1:5]
    overrides = {}
    if len(sys.argv) > 5:   # optional TSV: pxd, evidence basename, labels per state (L;H joined by '|'), source
        for r in csv.DictReader(open(sys.argv[5]), delimiter="\t"):
            overrides.setdefault(r["pxd"], {})[r["evidence"]] = [label_of_maxquant(x) for x in r["states"].split("|")]
    rows = list(csv.DictReader(open(man), delimiter="\t"))
    by = collections.OrderedDict()
    for r in rows: by.setdefault(r["pxd"], []).append(r)
    res = []
    for pxd, rs in by.items():
        runs = [r for r in rs if r["role"] == "run"]
        if runs[0]["group"] == "label-free":
            for r in runs:
                row = {f"{k}_{L}": v for L in LABELS for k, v in (("h", 0), ("e", 0), ("share", "0.0000"), ("truth", "absent"))}
                res.append(dict(pxd=pxd, file=r["file"], instrument_class=r["instrument_class"], tier="T2", design="light-only",
                                source="label-free project (design)", **row))
            continue
        files = sorted(glob.glob(os.path.join(root, pxd, "*")))
        files = [f for f in files if not re.search(r"\.(raw|d\.zip|part|bad)$", f)]
        w = os.path.join(work, pxd); os.makedirs(w, exist_ok=True)
        CURRENT["pxd"] = pxd
        if pxd in OTHER_LABEL:
            for r in runs:
                row = {f"{k}_{L}": v for L in LABELS for k, v in (("h", ""), ("e", ""), ("share", ""), ("truth", "other_label"))}
                res.append(dict(pxd=pxd, file=r["file"], instrument_class=r["instrument_class"], tier="other_label",
                                design="other-label", source=OTHER_LABEL[pxd], **row))
            print(pxd, "other label:", OTHER_LABEL[pxd], flush=True)
            continue
        best = truth_for(pxd, [stem(r["file"]) for r in runs], files, w, overrides.get(pxd))
        for r in runs:
            s = stem(r["file"])
            if s in best and not best[s][1]:
                # (v5-b) the search names no SILAC label: not scored
                c, seen, tier, src, n = best[s]
                row = {f"{k}_{L}": v for L in LABELS for k, v in (("h", 0), ("e", c.get("e_" + RES[L], 0)), ("share", ""), ("truth", "ambiguous"))}
                tier, d = "no_label_search", "unresolved"
            elif s in best:
                c, seen, tier, src, n = best[s]
                row = classify(c, seen); d = design(row)
            else:
                row = {f"{k}_{L}": v for L in LABELS for k, v in (("h", 0), ("e", 0), ("share", ""), ("truth", "ambiguous"))}
                tier, src, d, seen = "no_search", "-", "unresolved", set()
            res.append(dict(pxd=pxd, file=r["file"], instrument_class=r["instrument_class"], tier=tier, design=d,
                            source=f"{src} (labels seen: {'+'.join(sorted(seen)) or 'none'})", **row))
        print(pxd, sum(1 for r in res if r["pxd"] == pxd and r["tier"] != "no_search"), "of", len(runs), "runs with a search", flush=True)
    keys = ["pxd", "file", "instrument_class", "tier", "design"] + [f"{k}_{L}" for L in LABELS for k in ("h", "e", "share", "truth")] + ["source"]
    with open(out, "w") as f:
        wr = csv.DictWriter(f, keys, delimiter="\t"); wr.writeheader(); wr.writerows(res)


if __name__ == "__main__":
    main()
