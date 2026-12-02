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
