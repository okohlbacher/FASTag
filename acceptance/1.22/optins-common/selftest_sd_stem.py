#!/usr/bin/env python3
"""Self-check of common.sd_stem and the mzid run binding (acceptance/1.22, r4 2026-12-16). Standard library only.

usage: python3 -I -B selftest_sd_stem.py      (exit 0 and 'ok N checks', else each failure and exit 1)

1. Every spectrum, peak-list and compression extension the old cut at the first '.' handled (r3b and before) still
   gives the run name, in any case and stacked ('run.raw.mzML.gz'): for a run name without a '.', the new rule and
   the old cut agree.
2. A run name with a '.' keeps it ('x_1.5ug.raw' gives 'x_1.5ug'; the old cut gave 'x_1').
3. Edge cases: no extension, an unknown one, an extension alone, Windows and URL paths.
4. truth_mzid on a synthetic two-SpectraData mzid (Windows '.wiff.scan' and URL '.mzML.gz' locations): each run binds
   to its own results only; a run with no SpectraData is Invalid.
"""
import os, re, sys, tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common as C  # noqa: E402

fails, n = [], 0


def check(what, got, want):
    global n
    n += 1
    if got != want:
        fails.append(f"{what}: got {got!r}, want {want!r}")


def old_cut(loc):
    return re.split(r"[\\/]", loc)[-1].split(".")[0]


# 1. The extensions of the round-3 review (.dta .pkl .mz5 .mzMLb .mzdb .wiff .wiff.scan .d .raw .mzML .mzXML .mgf
#    .ms2, compression) and the rest of SPECTRA_EXT, in the case the instruments and converters write them.
OLD = [".dta", ".pkl", ".mz5", ".mzMLb", ".mzdb", ".wiff", ".wiff.scan", ".d", ".raw", ".RAW", ".mzML", ".mzXML",
       ".mgf", ".MGF", ".ms2", ".ms1", ".apl", ".mzData", ".mzpeak", ".wiff2", ".gz", ".bz2", ".xz", ".zst", ".zip",
       ".7z", ".rar", ".tar", ".tgz"]
missing = sorted({e.lower() for e in OLD} - set(getattr(C, "SPECTRA_EXT", ())))
check("extensions listed in SPECTRA_EXT", missing, [])
for e in OLD:
    for ext in (e, e.lower(), e.upper()):
        for loc in ("run" + ext, "/data/x/run" + ext, "C:\\data\\run" + ext):
            check(loc, C.sd_stem(loc), "run")
            check(f"{loc} (old cut)", C.sd_stem(loc), old_cut(loc))
for stack in ("run.raw.mzML", "run.mzML.gz", "run.mgf.bz2", "run.d.zip", "run.wiff.scan.gz", "run.raw.mzML.tar.gz",
              "run.RAW.MZML.GZ", "run.mzXML.zst", "run.dta.tgz"):
    check(stack, C.sd_stem(stack), "run")
    check(f"{stack} (old cut)", C.sd_stem(stack), old_cut(stack))
# 2. Dots inside run names.
for loc, want in (("x_1.5ug.raw", "x_1.5ug"), ("/d/x_1.5ug.mzML.gz", "x_1.5ug"), ("QC_2.1.wiff.scan", "QC_2.1"),
                  ("C:\\data\\C-H1_Eide.MGF", "C-H1_Eide"), ("a.b.c", "a.b.c"), ("pep_0.5Da.d", "pep_0.5Da")):
    check(loc, C.sd_stem(loc), want)
# 3. Edge cases.
for loc, want in (("run", "run"), ("", ""), ("run.mzid", "run.mzid"), ("run.txt", "run.txt"), (".mzML", ".mzML"),
                  (".raw.gz", ".raw"), ("file:///C:/data/run.raw", "run"), ("dir.d/run.mgf", "run"),
                  ("run.scan", "run.scan"), ("rund", "rund")):
    check(repr(loc), C.sd_stem(loc), want)

# 4. Binding through truth_mzid.
MZID = """<?xml version="1.0" encoding="UTF-8"?>
<MzIdentML xmlns="http://psidev.info/psi/pi/mzIdentML/1.1" id="t" version="1.1.0">
 <SequenceCollection>
  <DBSequence id="DB1" accession="sp|P12345|T_HUMAN"/>
  <Peptide id="P1"><PeptideSequence>PEPTIDEK</PeptideSequence></Peptide>
  <Peptide id="P2"><PeptideSequence>SAMPLER</PeptideSequence></Peptide>
  <PeptideEvidence id="E1" dBSequence_ref="DB1" peptide_ref="P1" isDecoy="false"/>
  <PeptideEvidence id="E2" dBSequence_ref="DB1" peptide_ref="P2" isDecoy="false"/>
 </SequenceCollection>
 <DataCollection>
  <Inputs>
   <SpectraData id="SD1" location="C:\\data\\x_1.5ug.wiff.scan"/>
   <SpectraData id="SD2" location="file:///data/other.mzML.gz"/>
  </Inputs>
  <AnalysisData><SpectrumIdentificationList id="L">
   <SpectrumIdentificationResult id="R1" spectraData_ref="SD1" spectrumID="scan=7">
    <SpectrumIdentificationItem id="I1" rank="1" passThreshold="true" peptide_ref="P1">
     <PeptideEvidenceRef peptideEvidence_ref="E1"/></SpectrumIdentificationItem>
   </SpectrumIdentificationResult>
   <SpectrumIdentificationResult id="R2" spectraData_ref="SD2" spectrumID="scan=8">
    <SpectrumIdentificationItem id="I2" rank="1" passThreshold="true" peptide_ref="P2">
     <PeptideEvidenceRef peptideEvidence_ref="E2"/></SpectrumIdentificationItem>
   </SpectrumIdentificationResult>
  </SpectrumIdentificationList></AnalysisData>
 </DataCollection>
</MzIdentML>
"""
with tempfile.TemporaryDirectory() as tmp:
    p = os.path.join(tmp, "t.mzid")
    with open(p, "w") as f:
        f.write(MZID)

    def bind(run):
        try:
            return C.truth_mzid(p, run)
        except C.Invalid:
            return "Invalid"
    check("mzid run x_1.5ug", bind("x_1.5ug"), {7: ("PEPTLDEK", frozenset({"P12345"}))})
    check("mzid run other", bind("other"), {8: ("SAMPLER", frozenset({"P12345"}))})
    for run in ("x_1", "x_1.5ug.wiff", "zzz"):
        check(f"mzid run {run}", bind(run), "Invalid")

for f in fails:
    print("FAIL", f)
print(f"ok {n} checks" if not fails else f"FAILED {len(fails)} of {n} checks")
sys.exit(1 if fails else 0)
