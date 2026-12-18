# Correction notes to the alknodb (1.13) labels, 2026-12-02

The frozen files (PREREG-alknodb.md, the selection tables of commit 2db64cfc and the scored result) are not
changed. These notes record labels that later evidence contradicts; the table with the evidence and the PRIDE
record wording is `acceptance/alkylation-label-corrections.tsv`.

- **Held-out verdict unaffected.** None of the PXDs below is in the 57-run held-out manifest
  (`acceptance/1.13/manifests/alknodb.tsv` of 2db64cfc). PXD022290 and PXD024031 are rows of the selection table
  `truth.tsv` (eligible, Carboxymethyl by their record's "iodoacetic acid") that the manifest did not reach.
  Their spectra behave as Carbamidomethyl (CAM edges; the CAM immonium ion in 0.72 / 0.69 of the CAM readings,
  the Carboxymethyl one in none; PXD022290's own search used carbamidomethyl). A future held-out set that draws
  them should treat their reagent as disputed.
- **Development set (DEV, 1.12 SDRF truth via runs.json / sdrf_truth_runs.tsv).** PXD000900 (5 runs, annotated
  Carbamidomethyl) is Nethylmaleimide (placement call on a database and the NEM immonium ion in 0.77 to 0.94 of
  the NEM readings). PXD020401 (not annotated) is NEM blocking followed by iodoacetamide, not a CAM truth case.
  PXD040230 (annotated Carbamidomethyl) is not alkylated by its protocol (1 mM DTT, no alkylating step) and by
  the placement call. PXD062749 (annotated none) behaves as CAM-containing (22 of 23 CAM readings with the CAM
  immonium ion). PXD003531 (annotated CAM) is phospho-enriched and C-poor, with mixed C forms.
  The development numbers in RESULTS.md / doc/ALKYLATION-REPORT.md were scored against the old labels; with the
  corrected labels the 5 PXD000900 "errors" (NEM calls) and the PXD040230 "error" (none) are right.

**Status revised (2026-12-16).** The label table now records what each relabel rests on (column `evidence_source`)
and marks four as disputed between FASTag's readings and the record (column `status`): PXD000900 (FASTag only; its
record names no alkylating step and its PRIDE PTM list names an iodoacetamide-derivatized residue), PXD024031 and
PXD062749 (FASTag only), and PXD022290 (its record contradicts itself). PXD040230 stays corrected, partly on FASTag's
evidence; PXD003531 and PXD020401 rest on open Sage searches. That PXD000900 "is Nethylmaleimide" and its 5 NEM calls
"are right" (above) rests on FASTag's own readings only, and that the PXD040230 call is right rests partly on them: no
independent search of these runs exists. doc/ALKYLATION-REPORT.md gives the development results with the independent
corrections only, with the partly-FASTag ones added, and with all.
