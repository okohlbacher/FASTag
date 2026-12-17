# Blinded sentence check: instructions for the checker (PREREG-silac-v6, section 3.3)

Adopted by the owner on 2026-12-17 (Q7 (b), Q8 (b)). The checker is **`<to be named by the owner>`**.

## Who checks

A person the owner names, who has **not seen FASTag's SILAC calls** on the held-out runs and did not develop or tune
format 5 or the v6-c rule. Until your record is committed, do not open FASTag output, the `results/` folder or the
RESULT file of this test, and do not ask anyone about them.

## What you get

After the truth record is committed (PREREG section 6, step 3), in `blinded-check/heldout/`:

- `sheet.tsv`: for each held-out PXD, the sentences of its PRIDE metadata (title, description, sample and data
  processing protocols, identified PTM names) that hold a SILAC label form or SILAC words (SILAC, isotope, 13C/15N,
  lysine/arginine), one row each with an id (`S0001`, ...), and the project's label PTM accessions. It holds no FASTag
  result and not the rule's verdict.
- `record.tsv`: one row per PXD and label, for you to fill.

## What you decide

For each PXD and each of the four labels: **does the metadata say this label was used in this project?**

| Label | Also written | Isotopes | Mass shift |
|---|---|---|---|
| Lys4 | K4, lysine 4, D4-lysine | 4,4,5,5-D4 (2H4) | +4.025 Da on K |
| Arg6 | R6, arginine 6 | 13C6 (14N4) | +6.020 Da on R |
| Lys8 | K8, lysine 8 | 13C6 15N2 | +8.014 Da on K |
| Arg10 | R10, arginine 10 | 13C6 15N4 | +10.008 Da on R |

Lys6 (13C6 lysine, +6.020 Da on K), Lys0/Arg0 (light) and other labels are none of the four.

- **yes**: a sentence says the project's samples carry the label (SILAC media, cells, animals or plants, a SILAC-labelled
  spike-in such as labelled histones or a super-SILAC mix), or that the project's search set it as a SILAC label.
  One clear sentence is enough. A PTM accession row of the label counts as yes unless the sentences show it is
  something else.
- **no**:
  - the label is named as not used, in a comparison or as another study's design ("Lys4/Arg6 were not used",
    "unlike the triple SILAC of ...");
  - synthetic heavy peptides (AQUA, SpikeTides, PRM standards) or chemical labels (dimethyl, mTRAQ, ICPL, TMT) whose
    shifts look alike;
  - residue positions and modifications (H3K4, "K8 acetylation", "lysine 4 of histone H3"), protein, antibody or
    keratin names (keratin K8), clone, sample or mouse-line names (R6/2), RPMI "R10" medium, times or doses ("heavy
    lysine 4, 8 and 24 h");
  - "heavy lysine" or "heavy arginine" without the isotopes, the mass or the number: the label is not named.
- Rows marked `n/a` (no usable metadata) or `no` with "nothing listed" are filled in already: leave them.

Judge from the sheet only, so that you and the rule read the same text: do not open the PRIDE page, the paper, the
files or any search or result file. Read a sentence the plain way; if it stays unclear, decide and say why in the
note. If these instructions do not settle a case, ask the owner (not the people who ran FASTag) and note the answer.

## How to fill `record.tsv`

| Column | What to write |
|---|---|
| `named` | `yes` or `no` |
| `sentence_ids` | for `yes`: the id(s) of the sentence(s) that name the label, separated by commas (`S0003, S0007`); for `no`: `-`, or the id of a sentence that made you decide no |
| `note` | optional, one line, no tabs |

Fill the `# checker:` line (your name) and the `# date:` line (the day you finish, YYYY-MM-DD) at the top. Leave the
two sha256 lines as they are. Keep the file tab-separated text; if a spreadsheet saves it, keep the tabs and the `#`
lines. `record-TEMPLATE.tsv` shows the format.

## When you are done

1. `python3 -I blinded_check.py validate heldout/sheet.tsv heldout/record.tsv` must print `OK` and the record's
   sha256. It refuses a record with a missing row, an unknown sentence id, or an empty checker or date line.
2. The record and its sha256 (in `heldout/SHA256.txt`) are committed **before any FASTag result of a held-out run
   is opened** (the repository ignores `*.tsv`: `git add -f`). After that the record is not changed; a later remark
   goes into the RESULT, not the record.

The rule stays the primary truth. Your names replace the rule's where the two disagree in a secondary analysis
(PREREG section 4), and the RESULT lists every disagreement (`blinded_check.py compare`).
