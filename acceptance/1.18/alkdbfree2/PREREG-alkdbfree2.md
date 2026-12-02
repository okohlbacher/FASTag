# PREREG-alkdbfree2: held-out test of three opt-in rules of the database-free alkylation call

**FROZEN 2026-12-02, before any held-out data file was fetched and before any FASTag run on a held-out project.**
Nothing below changes after this point; any later change is a listed deviation in the result. Owner decision 2026-12-02 (relayed by the lead): freeze one preregistration with the
alias budget, the NEM fix and the immonium gate as arms, fixed endpoints and a decision rule per arm, and run it;
a default change only for an arm that passes, and only with the owner's approval.

## 0. Freeze record

| Item | Frozen value |
|---|---|
| Source | `feat/alkylation-dbfree-2` at 00696ec3b015b6d4326ac49f808ef301ed79b78d (PR #214; the alias budget is on main since #212, d4e8a3c9) |
| Binary | CI run 46884064213 (linux-x64 build and tests: success), artifact `FASTag-linux-x64-portable`: tarball sha256 ca4221cb2131d01dbfce476f033756f2e9eb1e375afe0ba381513d0700f12f5b, `FASTag/FASTag.bin` sha256 92718ab7bba51062cc0c7bb0bccb4f8af4a4f9ace4f4e7cb3446c91f07b64c81; installed read-only as `/ceph/ibmi/abi/oliver/fastag-bench/fastag/alkdbfree2-00696ec3/` (`VERSION.txt`; `--version` "FASTag 1.17.0 (OpenMS 3.7.0-pre-HEAD-2026-11-02)", smoke-tested on PXD000001 (development)` |
| Selection | `inputs/pool.tsv`, `inputs/candidates.tsv`, `inputs/draw_order.tsv`, `inputs/truth.tsv`, `inputs/candidate_files.tsv` (sha256 in `SHA256SUMS`) |
| Scripts | `scripts/pool.py`, `exclusions.py`, `classify.py`, `draw.py`, `truth.py`, `select_runs.py`, `qualify.py`, `stage.py`, `run.py`, `score.py`, `test_score.py` (prints `SYNTHETIC TEST PASS`); sha256 in `SHA256SUMS` |
| Repository copy | branch `prereg/alkdbfree2`, directory `acceptance/1.18/alkdbfree2/` (the commit that adds it; records/ and the reading sheet stay in output/, hashed in SHA256SUMS) |
| Commands | stage: `python3 -I scripts/stage.py inputs/truth.tsv inputs/candidate_files.tsv .` (IBMI node with the mirror); run: `python3 -I scripts/run.py manifest.tsv /ceph/ibmi/abi/oliver/fastag-bench/fastag/alkdbfree2-00696ec3/FASTag/FASTag 92718ab7bba51062cc0c7bb0bccb4f8af4a4f9ace4f4e7cb3446c91f07b64c81 runs 6 8` (node dax); score: `python3 -I scripts/score.py manifest.tsv runs --json results.json` |

## 1. What is tested

Three opt-in rules of `-alkylation_tags_out` (doc/ALKYLATION-REPORT.md, the last two sections), each developed on
development data only (output/wave-2026-12-02/alkylation-dbfree: 191 development runs):

- **A, alias budget** (`-alkylation_alias_budget 0.5`): Carbamidomethyl and Propionamide readings above
  0.5 x (unmodified-C votes - background) count; replaces `alias_needs_database` for those forms. Development:
  0 -> 40 of 74 CAM runs and 0 -> 5 of 16 acrylamide runs called right; no CAM/Propionamide confusion.
- **B, resolved alias** (`-alkylation_resolved_alias on`): a NEM vote against N+N / M+P counts when the NEM
  immonium ion is there and the pair's internal a-ion is not. Development: 0 -> 3 of 5 NEM runs (and 2 PXD000900
  runs, NEM by spectra and placements).
- **G, immonium gate** (`-alkylation_immonium_gate 0.15`, tested on top of A + B): a reagent call needs 0.15 of
  the form's seeable readings to carry its immonium ion; not assessable (no effect) below 20 seeable readings or
  when fewer than 0.1 of the readings carry the F / Y immonium ions. Development: no veto.

Questions: on Thermo high-resolution DDA runs of public projects FASTag has never seen, does A call CAM and
Propionamide runs that 1.17.0 leaves uncalled, without naming CAM or Propionamide for runs alkylated otherwise or
not at all; does B call NEM runs without false NEM calls; does G cost right calls or remove wrong ones?

## 2. Arms and command

One binary (section 0), one command per run and arm, in its own directory:

    FASTag -in <run.mzML> -out tags.tsv -tag_length 4 -extension 6 -fixed_modifications "" \
      -fragment_tolerance 20 -fragment_tolerance_unit ppm -threads 8 -alkylation_tags_out alkt.tsv <arm options>

| arm | options |
|---|---|
| 0 | none (the 1.17.0 call) |
| A | `-alkylation_alias_budget 0.5` |
| B | `-alkylation_resolved_alias on` |
| AB | `-alkylation_alias_budget 0.5 -alkylation_resolved_alias on` |
| ABG | `-alkylation_alias_budget 0.5 -alkylation_resolved_alias on -alkylation_immonium_gate 0.15` |

The configuration is that of the 1.13 held-out test (PREREG-alknodb, CFG-alknodb-heldout-113), plus the arm
options. The tag TSV is not scored.

## 3. Held-out set (selection done before the freeze, from PRIDE records only)

1. **Pool** (`pool.py`): PRIDE Archive v3 project search, keywords per class (CAM: iodoacetamide, chloroacetamide,
   first 600 hits each; PROP: acrylamide, propionamide; NEM: N-ethylmaleimide, ethylmaleimide; MMTS: methyl
   methanethiosulfonate, MMTS; IAC: iodoacetic acid, iodoacetate; NONE: no/without alkylation phrases and five
   immunopeptidome phrases), instruments Q Exactive / Exploris / Orbitrap Fusion / Lumos / Eclipse / Astral /
   Ascend / Elite. 2,729 hits, 1,892 with such an instrument.
2. **Exclusions** (`exclusions.py`, 4,209 PXDs): every PXD named in a text file of output/, the repository's
   acceptance/, bench/, doc/, README and CHANGELOG, the bench harness (tables naming more than 1,000 PXDs are
   candidate lists, not uses, and are skipped), the 1.13 alknodb exclusion list, selection and staging tables, the
   records read during this development, the PRIDE mirror's data sets and the 1.12 development runs. No FASTag
   output exists for any project of the held-out set.
3. **Mechanical truth prescreen** (`classify.py`, record text only): one reagent class per project, or MIXED (two
   reagents), or OUT (DIA, targeted, top-down, d5-NEM, or no statement). NONE: an explicit statement (grade A), a
   preparation without any reduction/alkylation step and a search stated without fixed modification (grade B), or
   an immunopeptidome (HLA / MHC peptides eluted, not digested) whose protocol has no reduction or alkylation step
   and whose search names its modifications without any cysteine alkylation (grade C).
4. **Draw** (`draw.py`): per class a seeded shuffle (`fastag-alkdbfree2:heldout:2026-12-02:<class>`).
5. **Truth reading** (`truth.py`, one reader, record text only, before any FASTag run on these projects): the first
   30 drawn per class (NEM: all 21) were read; eligible = one reagent stated in the sample preparation (NONE:
   grades A to C) with no contradicting search setting; exclusions are listed with their reason in `truth.tsv`.
   Each class keeps its first 20 eligible projects: **CAM 20, Propionamide 18, NEM 17, MMTS 20, none 20 (95
   projects)**. Iodoacetic acid is not a stratum: its records are unreliable (2 of 2 development projects behave as
   CAM, several records search carbamidomethyl).
6. **Run per project** (`select_runs.py`, names and sizes only, before the freeze; `qualify.py`, after): the
   `.raw` files, name-sorted, without blank / wash / qc / std in the name, 200 MB to 3 GB; the first three are
   tried in order: fetched into the PRIDE mirror (`pxd get`, PRIDE MD5 checked), converted (`pxd convert --to
   mzML`, the mirror's pinned OpenMS FileConverter), and the first that has at least 5,000 MS2 spectra with at
   least 90 % of the MS2 filter strings FTMS/ASTMS and data-dependent (` d `) is the run. A project without such a
   run among its three candidates is replaced by the next eligible project of its class in draw order
   (`eligible_not_used` rows of `truth.tsv`); if none is left, the class is smaller. Replacements are listed in
   the result.

## 4. Primary endpoints (per arm; the call of a run = `alkylation_tags_call reagent` when `status` is `call`)

- right CAM calls on CAM truth (right_cam), right Propionamide calls on Propionamide truth (right_prop), right NEM
  calls on NEM truth (right_nem);
- wrong_camprop_on_other: CAM or Propionamide calls on runs whose truth is neither;
- camprop_confusion: CAM truth called Propionamide or the reverse;
- wrong_nem_on_other: NEM calls on runs whose truth is not NEM;
- accuracy among calls (right / called, all truths) and its Wilson 95 % lower end;
- for G: wrong calls of ABG against AB, and right calls of AB that ABG loses.

## 5. Decision rules (scorer `score.py`, fixed; synthetic test `test_score.py`)

- **INCONCLUSIVE** for every arm when more than 10 % of the runs give no report in any arm.
- **Arm A PASS** iff right_cam + right_prop >= arm 0's + 10, wrong_camprop_on_other <= 1, camprop_confusion <= 1,
  accuracy among A's calls >= 0.85 and its Wilson lower end >= 0.75; else **FAIL**.
- **Arm B PASS** iff right_nem >= arm 0's + 4, wrong_nem_on_other <= 1 and accuracy among B's calls >= 0.85; else
  **FAIL**.
- **Arm G PASS** iff ABG makes no more wrong calls than AB and loses at most 2 of AB's right calls; else **FAIL**.
  (G is a safety rule: a PASS means it is harmless here, not that it helped; whether it removed wrong calls is
  reported.)

A PASS makes the arm a candidate for a default change (e.g. in Characterize), which the owner decides. A FAIL keeps
the option opt-in and experimental. Truth is the record; runs whose spectra contradict it are listed with the
evidence (immonium rates, as in the development write-up) but the verdict uses the record.

## 6. Secondary (no verdict)

Call rates and no-call reasons per stratum and arm; the confusion matrix per arm; `immonium.<form>` and
`immonium_gate.*` rows against the truth; the budget rows (unmodified excess, counted readings); runs per
instrument; the effect of A and B separately and together.

## 7. Known limits, fixed before the run

- One reader, record text only; grade C none is an inference (immunopeptidomes are rarely alkylated) and its runs
  are short HLA peptides with few cysteines (they test false calls, they rarely give one).
- Lab clusters: several Propionamide projects share a lab protocol (DTT / urea / acrylamide, PAC), several NEM
  projects too; one run per project.
- Thermo high-resolution DDA only; timsTOF is not tested (the gate is not assessable there by design).
- The development value of kappa (0.5) and rho (0.15) are kept; nothing is tuned on held-out data; no re-run with
  other settings, no re-scoring.
