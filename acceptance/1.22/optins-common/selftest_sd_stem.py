#!/usr/bin/env python3
"""Self-check of common.sd_stem and the mzid run binding (acceptance/1.22, r4 2026-12-16; r5 the same day).
Standard library only.

usage: python3 -I -B selftest_sd_stem.py      (exit 0 and 'ok N checks', else each failure and exit 1)

1. Every extension in SPECTRA_EXT (open, vendor and peak-list formats, compression and archive suffixes; the list
   below must equal it) gives the run name, in any case and stacked ('run.raw.mzML.gz'): for these extensions and a
   run name without a '.', the new rule and the old cut at the first '.' (r3b and before) agree. The old cut removed
   any extension; one not in SPECTRA_EXT now stays part of the name ('run.xyz'), so such an mzid does not bind and is
   Invalid (3 and 4), where r3b bound it.
2. A run name with a '.' keeps it ('x_1.5ug.raw' gives 'x_1.5ug'; the old cut gave 'x_1').
3. Edge cases: no extension, an unknown one, an extension alone, Windows and URL paths, a file inside a Bruker '.d'.
4. truth_mzid on a synthetic four-SpectraData mzid (Windows '.wiff.scan', URL '.mzML.gz', Shimadzu '.LCD' and an
   unknown '.xyz' location): each run binds to its own results only; a run with no SpectraData, or one whose location carries an
   extension outside SPECTRA_EXT, is Invalid.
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
#    .ms2, compression), r4's rest and r5's vendor and peak-list ones (.lcd .baf .yep .fid .tdf .t2d .cdf .cms2), in
#    the case the instruments and converters write them. EXT must cover SPECTRA_EXT both ways.
EXT = [".dta", ".pkl", ".mz5", ".mzMLb", ".mzdb", ".wiff", ".wiff.scan", ".d", ".raw", ".RAW", ".mzML", ".mzXML",
       ".mgf", ".MGF", ".ms2", ".ms1", ".apl", ".mzData", ".mzpeak", ".wiff2", ".gz", ".bz2", ".xz", ".zst", ".zip",
       ".7z", ".rar", ".tar", ".tgz",
       ".lcd", ".LCD", ".baf", ".yep", ".fid", ".tdf", ".t2d", ".cdf", ".CDF", ".cms2"]
missing = sorted({e.lower() for e in EXT} - set(getattr(C, "SPECTRA_EXT", ())))
check("extensions listed in SPECTRA_EXT", missing, [])
check("SPECTRA_EXT entries tested here", sorted(set(getattr(C, "SPECTRA_EXT", ())) - {e.lower() for e in EXT}), [])
for e in EXT:
    for ext in (e, e.lower(), e.upper()):
        for loc in ("run" + ext, "/data/x/run" + ext, "C:\\data\\run" + ext):
            check(loc, C.sd_stem(loc), "run")
            check(f"{loc} (old cut)", C.sd_stem(loc), old_cut(loc))
for stack in ("run.raw.mzML", "run.mzML.gz", "run.mgf.bz2", "run.d.zip", "run.wiff.scan.gz", "run.raw.mzML.tar.gz",
              "run.RAW.MZML.GZ", "run.mzXML.zst", "run.dta.tgz", "run.lcd.zip", "run.baf.gz", "run.cdf.gz",
              "run.cms2.bz2", "run.t2d.7z"):
    check(stack, C.sd_stem(stack), "run")
    check(f"{stack} (old cut)", C.sd_stem(stack), old_cut(stack))
# 2. Dots inside run names.
for loc, want in (("x_1.5ug.raw", "x_1.5ug"), ("/d/x_1.5ug.mzML.gz", "x_1.5ug"), ("QC_2.1.wiff.scan", "QC_2.1"),
                  ("C:\\data\\C-H1_Eide.MGF", "C-H1_Eide"), ("a.b.c", "a.b.c"), ("pep_0.5Da.d", "pep_0.5Da")):
    check(loc, C.sd_stem(loc), want)
# 3. Edge cases.
for loc, want in (("run", "run"), ("", ""), ("run.mzid", "run.mzid"), ("run.txt", "run.txt"), (".mzML", ".mzML"),
                  (".raw.gz", ".raw"), ("file:///C:/data/run.raw", "run"), ("dir.d/run.mgf", "run"),
                  ("run.scan", "run.scan"), ("rund", "rund"), ("run.xyz", "run.xyz"), ("run.xyz.mzML", "run.xyz"),
                  ("C:\\x\\run.d\\analysis.tdf", "analysis"), ("runlcd", "runlcd"), ("run.ms2x", "run.ms2x")):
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
   <SpectraData id="SD3" location="D:\\lab\\sh_run.LCD"/>
   <SpectraData id="SD4" location="/data/odd.xyz"/>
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
   <SpectrumIdentificationResult id="R3" spectraData_ref="SD3" spectrumID="scan=9">
    <SpectrumIdentificationItem id="I3" rank="1" passThreshold="true" peptide_ref="P1">
     <PeptideEvidenceRef peptideEvidence_ref="E1"/></SpectrumIdentificationItem>
   </SpectrumIdentificationResult>
   <SpectrumIdentificationResult id="R4" spectraData_ref="SD4" spectrumID="scan=10">
    <SpectrumIdentificationItem id="I4" rank="1" passThreshold="true" peptide_ref="P2">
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
    check("mzid run sh_run (.LCD)", bind("sh_run"), {9: ("PEPTLDEK", frozenset({"P12345"}))})
    check("mzid run odd.xyz (location kept whole)", bind("odd.xyz"), {10: ("SAMPLER", frozenset({"P12345"}))})
    for run in ("x_1", "x_1.5ug.wiff", "zzz", "odd", "sh_run.LCD"):
        check(f"mzid run {run}", bind(run), "Invalid")

for f in fails:
    print("FAIL", f)
print(f"ok {n} checks" if not fails else f"FAILED {len(fails)} of {n} checks")
sys.exit(1 if fails else 0)
