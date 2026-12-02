"""Scorer check on development data only (PREREG-silac-v3 section 0): design truth of PXD067551 (REPORT.md: Lys8
only, Arg10 only, Lys8+Arg10, unlabelled) and the 177 PXD045734 lens runs (label-free), from a dev batch folder.
Usage: python3 -I dev_truth_v3.py DEV_DIR OUTDIR"""
import os, sys
dev, out = sys.argv[1:3]
L = ("Lys4", "Arg6", "Lys8", "Arg10")
os.makedirs(out, exist_ok=True)
with open(os.path.join(out, "dev_truth.tsv"), "w") as tr, open(os.path.join(out, "dev_runs.tsv"), "w") as rn, \
        open(os.path.join(out, "dev_manifest.tsv"), "w") as mn:
    tr.write("pxd\tfile\tinstrument_class\ttier\tdesign\t" + "\t".join(f"h_{l}\te_{l}\tshare_{l}\ttruth_{l}" for l in L) + "\n")
    rn.write("pxd\tfile\tlabel_tsv\n")
    mn.write("pxd\tgroup\tinstrument_class\trole\tfile\tsize\tmd5\teligible\n")
    for d in sorted(os.listdir(dev)):
        p = os.path.join(dev, d, "label.tsv")
        if not os.path.exists(p): continue
        s = d.upper()
        if d.startswith("ctrl_"): pxd, cls, pres, grp = "PXD045734", "orbitrap", set(), "label-free"
        else:
            pxd, cls, grp = "PXD067551", "timstof", "silac"
            pres = set() if "FIC_" in s else {"Lys8"} if "_T0_MYO_" in s else {"Arg10"} if "_T0_EMSC_" in s else {"Lys8", "Arg10"}
        des = "light-only" if not pres else ("single-label" if len(pres) == 1 else "mixed")
        tr.write(f"{pxd}\t{d}\t{cls}\tdev-design\t{des}\t" + "\t".join(f"-\t-\t-\t{'present' if l in pres else 'absent'}" for l in L) + "\n")
        rn.write(f"{pxd}\t{d}\t{os.path.abspath(p)}\n")
        mn.write(f"{pxd}\t{grp}\t{cls}\trun\t{d}\t0\t\t\n")
