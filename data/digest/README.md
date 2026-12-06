# Digest data for `-digest_out` and `-massgap_out`

FASTag looks for this directory at `<bin>/../share/FASTag/digest` (a normal
install) or `<bin>/share-FASTag-digest` (the flat release tarball), or wherever
`FASTAG_DIGEST_DIR` points.

| file | used by | content |
|---|---|---|
| `digest_models.tsv` | `-digest_out` | protease models: cleavage rules over a proteome background |
| `massgap_mods.tsv` | `-massgap_out` | the modifications combined to explain mass gaps |
| `psm_calibration_v2.tsv` | `tools/psm_anchor.py --base` | the v2 PSM estimate's development calibration: rates of near-empty (< 15 peaks), tagged and untagged MS2 per class, the 90 % interval factor and the QC-failure limits; not validated, and not read by the CLI since 1.21 (`-qc_psm_estimate_v2` was removed): `tools/psm_anchor.py` anchors it on a lab's searched runs into a `-qc_psm_calibration` table |

`digest_models.tsv` has the format of `-digest_models` (columns `model`,
`class`, `end`, `residue`, `freq`; `#` lines are its header). Each model is
uniform over its cleaving residues at P1 (C) or P1' (N), and the background at
the other end (`*`). The residues follow ExPASy PeptideCutter and OpenMS
`ProteaseDB`; Glu-C cuts after E only. The `background` rows are the residue
composition of the UniProt human reference proteome (UP000005640), Ile (I)
counted as Leu (L); written by `tools/digest_models.py`. Source: UniProt (The UniProt
Consortium, *Nucleic Acids Res.* 2025), CC BY 4.0.

Without `-digest_models`, a `-recon_fasta` or `-fasta` replaces this background
with its own composition (one count added to every residue when it lacks one). HLA ligand or proteasome models are not shipped; give
them in a `-digest_models` table.

`massgap_mods.tsv` lists a Unimod name, an OpenMS modification id (whose
monoisotopic mass is used) and a prior per modification.
