# PREREG-silac-v6 (DRAFT, not frozen): held-out test of the SILAC v6 candidate (`FASTAG_LABEL_FORMAT=5`)

**Status: draft with the owner's answers of 2026-12-17 (below). Not frozen, not tagged, no held-out candidate listed
or fetched.** The owner approved the freeze and the run (Q4) once the remaining items are done: the checker of the
blinded sentence check is named (section 3.3), `screen_v6.py` and `truth_silac_v6.py` (with v6-c, its exclusion
table and the `v6-c-checker` variant) are written, and the freeze steps of section 6 are run. Section 0 is filled at
the freeze. Until then anything here may change; after it, any change is a listed deviation in the result.
Structure, endpoints, thresholds and decision rule are those of PREREG-silac-v5 (`acceptance/1.19/silac-v5/`, which
took them from v4 and v3); what differs is named in sections 1, 3 and 7.

**Owner decision 2026-12-16 (REPORT Q9, decided):** "Reading the fields a frozen selection rule reads (description,
organism part, instrument, file list) keeps a PXD eligible; reading result or search files, or browsing a project by
hand (an agent reading its text to develop a rule counts), spends it." Its consequences for this draft are in
sections 3.2 and 3.3.

**Owner decisions 2026-12-17 (REPORT Q0-Q4 and Q6-Q9, each as recommended):**
- **Q0 (B):** v6 stays on `feat/silac-v6`; PR #381 stays a draft until a held-out pass. The run uses a CI artifact of
  the branch commit (section 0).
- **Q1:** format 5 stays behind the development variable `FASTAG_LABEL_FORMAT=5`; no `-label_format` option before a
  pass.
- **Q2:** v6-c is the primary truth rule (the round-4 sentence rule of section 3.3, the frozen exclusion table
  `v6c-exclusions.tsv`, INVALID for missing metadata); the v5 rule and v6-c-strict are secondary.
- **Q3:** label-free Orbitrap 30 PXDs x 4 runs (section 3.1).
- **Q4:** freeze and run on a fresh pool after the remaining items (status above).
- **Q6:** the Arg6 shift check stays as is; its bias on label-free noise is a listed limit (section 7).
- **Q7 (b):** the blinded sentence check is adopted (section 3.3, `blinded-check/`). The checker is a person who has
  not seen FASTag's SILAC calls, named by the owner: **`<to be named by the owner>`**. The check is done and its
  record committed with its sha256 before unblinding.
- **Q8 (b):** the rule's known limits stay (section 3.3); the checker's names are the secondary analysis (sections
  3.3 and 4).
- **Q9:** decided 2026-12-16 (above) and extended 2026-12-17: pre-freeze reads of authors' result files by committed
  scripts also spend a PXD; such reads (eligibility, draw, sizing) move after the freeze tag, and their outputs are
  hashed and checked by the runner. Consequences in sections 0, 3.2 and 6.

## 0. Freeze record (filled at the freeze)

| Item | Frozen value |
|---|---|
| Source | `feat/silac-v6` at C++ commit `<sha>` (branch only, PR #381 a draft: owner Q0 (B)); the freeze commit adds only `acceptance/1.24/silac-v6/` and is tagged `prereg/silac-v6`; any later C++ change before the result voids this preregistration |
| PRIDE rule | No committed script reads an author's result or search file before the tag (owner 2026-12-16, extended 2026-12-17): the screen and the run list read PRIDE project JSON and file listings (names) only; search files are first read by the truth step (section 6, step 3) |
| Binary | CI run `<id>` on `<sha>`, artifact `FASTag-linux-x64-portable` (tarball and `FASTag.bin` sha256), installed read-only on dax; `--version`; smoke test on a development run equal to the development build |
| Command | `FASTAG_LABEL_FORMAT=5 FASTag -in <run> -out tags.tsv -label_out label.tsv -threads 16 -no_progress`; everything else at the defaults of that build; `FASTAG_SILAC3_SET`, `FASTAG_SILAC3_DUMP`, `FASTAG_SILAC4_FEATURES`, `FASTAG_DIGEST_DIR` unset |
| Candidates | PRIDE `search/projects?keyword=SILAC`, newest first, 1000 projects, retrieved at the freeze; the PRIDE JSON the screen reads (sha256 per file) |
| Screen | `screen_v6.py` = v5's `screen_v5.py` with the exclusions of section 3.2 |
| Run list | `manifest-silac-heldout-v6.tsv` (sha256 at the freeze), from metadata only |
| Fetch | private pxd root on dax scratch (v5 deviation D1 made the rule): `pxd get` of the named files (PRIDE MD5 and size checked); sha256 per file in `fetch-log.tsv` |
| Runner | `run_heldout_v6.sh` (= v5's with the command above), on dax, 6 runs x 16 threads, niced; before the first run it checks the sha256s of the truth record (truth table, `v6c-exclusions.tsv`) against the committed values and stops on a difference |
| Scorer | `score_silac_v6.py` = `score_silac_v5.py` reading the run section `silac5`; development check in `dev_check/`; it checks the sha256s of the truth record and of the blinded-check record (`blinded-check/heldout/SHA256.txt`) and stops on a difference or a missing record |
| Truth | `truth_silac_v6.py` = `truth_silac_v5.py` plus rule v6-c (section 3.3) with its label rule: `design_labels()` of `dev/truth_v6.py` (its sentence rule `design_matches()` on the text fields and PTM names, then the label PTM accessions), pinned by `dev/test_truth_v6.py`; the secondary variant `v6-c-checker` (the checker's names from the committed record in place of `design_labels()`); readers for new deposit formats added before any held-out run |
| v6-c exclusions | `v6c-exclusions.tsv`: every label v6-c takes out of scoring (run, label, what the search saw, the matched metadata text, its kind and context) and every run made invalid by missing metadata; written by the truth script from metadata and search files only, committed with the truth record (sha256) before any held-out FASTag run |
| Blinded check | `blinded-check/` (INSTRUCTIONS.md, record-TEMPLATE.tsv, `blinded_check.py` and its test); checker `<to be named by the owner>`; after the truth record: `heldout/sentences.tsv` (`dev/truth_v6.py ... sentences`), `heldout/sheet.tsv` and `heldout/record.tsv` (`blinded_check.py prepare`); the filled record validated and committed with its sha256 (`heldout/SHA256.txt`) before unblinding (section 3.3) |

## 1. What is tested

Format 5 = format 4 as tested in v5 (charge inference; Arg6 against heavy proline; the MS1 check of the heavy-only
call), with two changes made from the v5 result on development data only (doc/DESIGN-digest.md, "Label report
format 5"):

- **(a)** the y1 check reads high-resolution MS2 only (an ion-trap MS2 does not vote), and an MS2 of the heavy form
  that shows both the light and the heavy y1 confirms. In v5 all nine recall misses were true pairs that the y1 check
  stopped.
- **(b)** an MS1-pair call needs the median measured shift of the pairs it counts (`<L>.pairs_shift_median`; Arg6:
  heavy-proline pairs left out, as from `Arg6.pairs`) within 2 mDa of the label's exact mass. In v5 a blank run's
  Lys4 call sat at the decoy-ratio threshold with a median 3.8 mDa off. Format 4's `pro_conversion` guard (the
  median of the whole Arg6 window nearer heavy proline) still applies after the check.

Every other rule and constant is v5's. Without the variable every output is byte-identical to main (section 7).

Questions as in v3-v5: on fresh public SILAC and label-free runs, does format 5 (a) find the labels that are there,
(b) without calling labels that are not there, (c) and call more labelled runs correctly than the 1.16 `label_call`
without more false SILAC calls on light-only runs?

## 2. Frozen software and settings

As PREREG-silac-v5 section 2, with the command of section 0. Baseline (CFG-v1): the `label_call` rows of the same
`label.tsv`. Input: Thermo `.raw` and Bruker `.d.zip` read directly.

## 3. Held-out set

### 3.1 Strata and quotas

As v5: Orbitrap (`.raw`; any Orbitrap MS1 instrument, any MS2 analyzer) and timsTOF (`.d.zip`). Orbitrap: **10
SILAC PXDs** (<= 6 runs each) and **label-free PXDs for about 120 light-only runs**; timsTOF: every eligible SILAC
PXD and 3 label-free PXDs (fewer than 10 SILAC PXDs: inconclusive by the owner's rule).

**Label-free Orbitrap: 30 PXDs x 4 runs (v5: 20 x 6).** E3 light-only allows format 5 at most +0.02 false SILAC calls
per light-only run more than the 1.16 call: with about 130 light-only runs, two. If format 5's true rate is 0.5 % it
passes with probability 0.97 (binomial, 130 runs, <= 2 calls); at 1 % 0.86; at 2 % 0.52; at 3 % 0.25. False calls
cluster by project (v5: four of five in one PXD), so more projects with fewer runs each measure the rate across
labs and instruments better for the same runs. Decided by the owner on 2026-12-17 (Q3): 30 x 4.

**E1 power.** At the pooled thresholds (>= 0.80 and Wilson low >= 0.70), 45 truth-present pairs need >= 38 called:
probability 0.92 at a true recall of 0.90, 0.64 at 0.85. v5 had 44 present pairs from 10 SILAC PXDs; the quota stays.

### 3.2 Candidates, exclusions and the list

Rules: `screen_v5.py` (PREREG-silac-v5 section 3.2: owner's Orbitrap rule of a readable per-run search file by name;
<= 6 runs per SILAC PXD), unchanged except the exclusions:

1. **Excluded in addition:** the 34 PXDs of the v5 test (its frozen `manifest-silac-heldout-v5.tsv`);
   every PXD in the group's PRIDE mirror at the freeze; every PXD whose runs other FASTag studies used at the freeze
   (run lists, staging and truth tables); every PXD read during the v6 development (section 7: only the v3, v4 and v5
   sets, already excluded). **Since the owner's rule of 2026-12-16:** also every PXD whose result or search files any
   FASTag work read before the freeze, or whose project text a person or an agent read by hand, as recorded at the
   freeze (the other preregistrations' fixed lists name such reads, e.g. the 2026-12-08 lines added to
   PREREG-extension-da-stop's and PREREG-recon-loc's fixed lists on 2026-12-16). PRIDE metadata listings and file
   listings (selection records) spend nothing. **Extended 2026-12-17:** a read of an author's result or search file
   by a committed script before the freeze spends the PXD too, whatever it is for (eligibility, draw, sizing); such
   reads move after the freeze tag, and the runner checks the sha256s of their outputs. This test plans none before
   the tag: the screen and the run list use PRIDE project JSON and file listings (names) only, and the first search
   file is read by the truth step after the tag (section 6, step 3). The development reads are in line with the
   rule: the PRIDE projects the v6 work queried were all of the v3, v4 and v5 sets or of the named exclusions below
   (session records checked, 2026-12-16). Still excluded: v2 (22), v3 (19), v4 (16), PXD067551, PXD045734,
   PXD046238, PXD061306 and the reserved lists of v4 and v5.
2. **Label-free Orbitrap:** 30 PXDs x 4 runs (section 3.1), newest first from the PRIDE "Orbitrap" keyword listing,
   v5's eligibility rules.
3. **Recorded, not used for selection:** the MS2 analyzer each SILAC project's metadata names (Orbitrap or ion trap),
   for the secondary analysis of change (a).

As in v5, a readable file name does not guarantee per-run truth: runs without one are `no_search` (listed, not
scored). If fewer than 15 truth-present Orbitrap pairs or 15 light-only Orbitrap runs result, Orbitrap is
inconclusive; no PXD is added after the freeze. Runs FASTag refuses are task failures (a miss where an endpoint
needs a call; on a light-only run no SILAC call; listed).

### 3.3 Truth per run

PREREG-silac-v5 section 3.3 (T1 search-based: present h_L >= 20 and share >= 0.05; absent h_L <= 2 or share <= 0.005
or the search could not see L; else ambiguous; T2 label-free: every label absent; `no_search`, `other_label`; v5-a
combined modifications; v5-b a search that names no label), with one change, the primary truth rule (owner Q2,
2026-12-17):

- **v6-c, a search that sees only part of the design:** in a T1 run, a label the run's search could not see is
  `unseen` (not scored, as ambiguous) **when the project's PRIDE metadata names it**: title, project description,
  sample and data processing protocols and identified PTM names and accessions, read from the frozen screen
  listing. The rule is `design_labels()` of `dev/truth_v6.py`: its sentence rule `design_matches()` on the text
  fields and PTM names (items 1-4), then the label PTM accessions (last bullet of item 2). A port that keeps
  `design_matches()` alone drops the accessions. Review round 4, the last automated round, made it a sentence rule
  in which every weak form needs a tie; round 5 made this text and the code agree. It reads one sentence at a time:
  1. **Sentences.** Each field and each PTM name is split at line breaks, at ';' before white space ("Arg10;Lys8"
     stays one sentence) and at '.', '!' or '?' before white space, never inside matched brackets (a parenthesis
     stays with its sentence), and not after an abbreviation that runs on ("e.g.", "cat. no.", "approx."). After a
     single letter, "al.", "wt." or "Inc." the text splits only when the next word starts upper-case as written
     ("solvent B. Histone" and "Ong et al. The" split, "E. coli" does not). Every check below looks only inside one
     sentence; no character window crosses a sentence end.
  2. **Strong forms** name a label by themselves:
     - isotope names: 13C6 15N2 (Lys8) and 13C6 15N4 (Arg10), also with purities between ("13C6, 99%; 15N2, 99%"),
       "U-" prefixes and Unicode digits; 4,4,5,5-D4 and 2H(4) (Lys4); 13C6 with 14N4 (Arg6);
     - an isotope unit tied to a lysine/arginine word, after it ("L-Arginine-HCl, 13C6", "L-lysine-2H4"), before it
       ("13C6-labelled arginine", "deuterated (D4) L-lysine") or before "(K)"/"(R)". The label follows from residue
       and isotopes: lysine with D4 is Lys4, with 13C6 15N2 Lys8 (13C6 alone is Lys6, none of the four); arginine
       with 13C6 (14N4) is Arg6, with 13C6 15N4 Arg10. On a word with a number the unit must name that number's label
       ("13C6-Arg10" names nothing);
     - the exact masses 4.0251, 8.0142 and 10.0083;
     - a mass shift tied to a residue: a lysine/arginine word or K/R, then the mass ("lysine (+8)", "K +4.0251",
       "K (4.025107)"); the mass, then the residue ("+10 Da Arg", "4.025107 (K)", "8.0142 daltons for lysine"); or a
       DIA-NN channel ("KR,4.025107:6.020129"). Residue, then mass: the mass needs '+' or three decimals ("lysine
       (8 Da)" names nothing). Mass, then residue: "Da" or "dalton(s)" between them, with any number ("8 Da lysine"
       names Lys8, "+10 Da Arg" Arg10), or a mass with three decimals right before "(K)"/"(R)" ("4.025107 (K)");
       '+' does not count here ("+8 lysine", "+8 (K)" and "8.014 lysine" name nothing), nor "Da" before "(K)" ("+8
       Da (K)"). A channel: three decimals.
     - PTM accessions: PRIDE cuts PSI-MOD names at a comma (MOD:00582, 13C6 15N2 lysine, is stored as "6x(13)C"),
       so the label accessions name their labels (PSI-MOD 00942, 01331, 00582, 00587; Unimod 481, 259, 267;
       Label:13C(6), UNIMOD:188, is Arg6 or Lys6 and names nothing).
  3. **Weak forms** are K/R tokens (K4, K8, R6, R10; glued "K8R10" is two tokens) and lysine/arginine with a number
     ("Lys8", "lysine 8", "Arg10"). Each is also a residue number, a clone, sample or antibody name. A weak form names
     its label only with **(a) label words in the same sentence** and **(b) a tie of its own**. The mass 10.008
     (Arg10, three decimals) is weak too, but needs (a) only, no tie.
     - (a) SILAC (or the name spelled out), isotope(s), 13C/15N, a label state (light, medium, intermediate, heavy;
       not heavy chain), label/labelled/labelling (not label-free), incorporation, channel(s), multiplicity (not "of
       infection"), N-plex, amino acid(s), medium/media, DMEM/RPMI, a mass shift on K/R; for a pair also K0/R0; for
       a pair or set (not a single token) also a concentration anywhere in the sentence ("K8 and R10 were added at
       146 and 84 mg/L" names both).
     - (b) a pair: a SILAC token of the other residue in its list ("K8 and R10", "R10/K8", "Arg10;Lys8"); a set, for
       glued Lys/Arg words only, on both sides: the same residue with another SILAC number ("Lys4 and Lys8",
       "Lys-4/Lys-8"; not "lysine 4 and lysine 8" or "Lys 4 and Lys 8", and bare "K4 and K8" is not, keratins K4/K8
       are common); or an annotation right next to it: a label state before ("heavy arginine (R10)"; "medium" only
       with a label or amino-acid word, since "Medium: R10" is RPMI) or in brackets after ("R10 (heavy)"), where a
       medium or intermediate state ties Lys4 and Arg6 only, never Lys8 or Arg10 ("SILAC intermediate R10 was used."
       names nothing, "medium heavy R10" names Arg10 through "heavy"); a label word ("labelled with K8", "Lys8 as
       heavy label"), a concentration ("146 mg/L Lys8"), or an isotope unit or mass after it that names the same
       label ("Arginine 6 [13C6]", "Lys8 (+8.014 Da)").
     - A lysine/arginine word alone is no tie: "H3 lysine K4", "methylated lysine (K4)" and "lysine 4 of histone H3"
       are residue numbers. Lists are tokens joined by ',', '/', ';', "and", "or", brackets, states, amino-acid words
       or concentrations, at most 30 characters apart, skipping bracket groups without a token ("K8 (Cambridge
       Isotope Laboratories) and R10 (...)"), at one bracket depth.
  4. **Negatives** veto a form inside its sentence:
     - weak forms: a list with a K/R number that no SILAC label has (residue lists such as "K5, K8, K12 and K16", or
       K8/K18); a histone, modification or residue-position word (mutation, residue, position, site) before or
       after ("H3 K4", "H3 at lysine 4", "acetylation at K8", "lysine 4 of histone H3", "Lys4-me3"; a histone word
       right before also vetoes a label list: "histones (Lys8/Arg10)"); antibody and protein names ("anti-K8",
       "keratin K8", "R10 heavy chain"); sample, patient, clone, donor or replicate names (and similar) directly
       before, singular or plural ("replicate R10"; not "samples (K8, R10)"); mTRAQ or dimethyl right before; a
       time or unit after ("arginine 6 h", "R10 min", "10.008 mm"; for the mass 10.008 the only negative); the R6/2
       mouse line;
     - forms on lysine (Lys4, Lys8; strong or weak): "and N-termini" right after the form (also ',', '/' or '&'
       before N-term, amino terminus or α-amine) is a chemical label ("+4 Da on lysine and N-termini") and vetoes
       that form only, not its list and not a form on arginine ("Lys8 and Arg10 and N-terminal acetylation" names
       both). The text is read from the end of the matched form, so a closing bracket in between ("lysine (+4) and
       N-termini", "K(+4) and N-termini") or a second form of the same label that ends earlier (the exact mass in
       "4.025107 (K) and N-termini", the isotope name in "13C6 15N2 lysine and N-termini") escapes the veto (a known
       limit, below);
     - strong forms: a time or unit after, and a chemical label reagent anywhere in the sentence (mTRAQ, ICPL,
       dimethyl labels, reductive methylation, "Succinyl:", succinic anhydride; "succinyl labelling" and
       "dimethylation" alone are none), whose Unimod names and mass shifts use the same notation ("mTRAQ D8 (13C6
       15N2)", "Dimethyl:2H(4)", "ICPL:2H(4)"); also when the sentence names SILAC labels besides the reagent (a
       known limit, below).

     R10 used as a medium ("in R10", "R10 (10% FCS)", "R10 medium") needs no negative of its own: without a tie it
     fails (b), in SILAC text too.

  `dev/test_truth_v6.py` pins the rule: every false and true example of the review rounds and their rechecks (84
  sentences that must name nothing, 66 with their labels), every realistic failure of the round-3 attacks (49
  precision and 46 recall sentences, 3 whole PRIDE records), 29 known limits pinned as they are (below), 13 sentence
  splits and the 34 development PXDs. Of the 345 round-3 attack cases the round-3 rule failed 171 (72 rated
  realistic); round 4 fails 29 (2 realistic, 10 plausible, 17 contrived), each a listed limit or a variant of one;
  round 5 fails the same 29. The doc sync of 2026-12-17 changed no code (only docstrings; the syntax tree without
  them is identical), so these counts stand.
  The development PXDs name the same labels as under rounds 1 to 3, except PXD037501, which names Arg10 and Lys8
  through its PTM accessions; its search saw both, so no truth changes. Two parts of (a) were adapted from the
  design on that evidence: the label-set words and K0/R0 in a pair. Ablation on the round-5 rule (label(s),
  channel(s), multiplicity and N-plex taken out of (a), K0/R0 not counted): two development PXDs name fewer labels.
  PXD065857 names none (its only label sentence, "The Arginine R10 and Lysine K8 labels ... were specified", needs
  "labels"), and PXD070854 loses Arg6 and Lys4 ("channel 2 (Arg6, Lys4) and channel 3 (Arg10, Lys8) were defined"
  needs "channel"). PXD075274 ("Arg10 and Lys8 were defined as heavy labels") keeps its names through "heavy";
  multiplicity, N-plex and K0/R0 decide no development PXD. No truth table changes: the runs of both PXDs are
  `no_search`, which v6-c does not touch. A label the metadata does not name stays absent, which keeps the
  cross-label absent pairs (Arg6 in an Arg10 design). The design is recomputed: a run with an `unseen` label is not
  light-only. Made from the v5 result: PXD066402's protocol names a medium (Lys4/Arg6) and a heavy (Lys8/Arg10)
  medium; its search looked for Lys4/Arg6 only, so v5 scored its four Lys8+Arg10 calls as false (4 of the 5 false
  SILAC calls).

  **Known limits of the rule.** Errors go both ways. A label the rule names wrongly (over-naming) becomes `unseen`
  and hides a false format-5 call: it counts **for** format 5. A label it fails to name (under-naming) stays
  truth-absent and is scored: it counts **against** format 5. The test pins examples of both as they behave now.
  - Over-naming:
    - negation and comparison: a label named in a negated or contrasting clause is named ("Lys4/Arg6 were not used;
      cells were labelled with Lys8/Arg10" names all four; "Unlike the original three-plex SILAC (Lys4/Arg6 and
      Lys8/Arg10), we used only Lys6" names all four; "D4-lysine was not used" names Lys4);
    - spike-in standards (AQUA, SpikeTides: "C-terminal 13C6 15N2 lysine or 13C6 15N4 arginine") look like SILAC
      labels and are named;
    - clone, group or sample names that pair K/R in a sentence with label words ("SILAC-labelled K4 and R6 cells
      were compared"), when no sample word stands right before them;
    - a chemical label described without its reagent word (dimethyl, mTRAQ) unless "and N-termini" follows the end
      of a form on lysine directly: after a closing bracket, or with a second form of the same label that ends
      earlier, the label is named ("Intermediate labels add lysine (+4) and N-termini.", "K(+4) and N-termini" and
      "4.025107 (K) and N-termini" name Lys4; "13C6 15N2 lysine and N-termini were labelled." names Lys8);
    - numbers in a label sentence read as labels ("heavy lysine 4, 8 and 24 h" names Lys4, "heavy arginine 6 x 10^6
      cells" Arg6);
    - "R10 medium" as a SILAC additive with a concentration ("50 mg/l R10 medium additive").
  - Under-naming:
    - a single weak form without a tie, also in SILAC text ("SILAC mice were fed a Lys8 diet", "SILAC-labeled plants
      (Arg10)", "SILAC ... with K8", "we used Lys8 instead of Lys4", which names nothing);
    - context only in another sentence or field: a line break or "; " ends the sentence, also inside a list ("heavy" +
      line break + "lysine (Lys8)", "SILAC labels: Lys8; Arg10." names Lys8 only), and label tokens on a line of
      their own after a "SILAC labels:" line;
    - a sample word directly before a list vetoes it ("SILAC samples: K8/R10 (heavy)");
    - a one-residue list of bare tokens or of spelled or spaced words ("K4 and K8", "SILAC lysine 4 and lysine 8",
      "SILAC Lys 4 and Lys 8"; "Lys4 and Lys8" is named);
    - a medium or intermediate state as the only tie of Lys8 or Arg10 ("SILAC intermediate R10 was used.");
    - conflicting writing ("13C6-Arg10") and misspellings ("lysin (K8)", "Lys(8)");
    - a chemical label reagent vetoes every strong form of its sentence, also in a combined SILAC and chemical-label
      sentence ("Cells were SILAC-labelled with 13C6 15N2 lysine and 13C6 15N4 arginine and peptides were then
      labelled with mTRAQ"; "SILAC (L-lysine 13C6 15N2, L-arginine 13C6 15N4) was combined with dimethyl
      labelling" names nothing). In the development set this touches only PXD086824 (SILAC and mTRAQ/plexDIA): one
      veto, on its PTM name "mTRAQ:13C(6)15N(2)", which is the mTRAQ Δ8 reagent; its one sentence with both SILAC
      and mTRAQ holds no label form. Its truth does not depend on the veto: without the veto the project names the
      same labels (Arg10 and Lys8, through other sentences, PTM names and accessions), its searches saw Arg10 and
      Lys8, and every truth table is byte-identical;
    - a histone word right before a label list vetoes the list ("Heavy-labelled histones (Lys8/Arg10) were mixed
      with light histones"; "SILAC-labelled histone H3 (K8/R10) was used as a spike-in" names nothing); without
      this veto the development PXDs name the same labels;
    - "and N-termini" right after a form on lysine vetoes it also when the N-termini carry another modification
      ("Arg10 and Lys8 and N-terminal acetylation" names Arg10 only);
    - a residue, then an integer mass with "Da" but no '+' ("lysine (8 Da) and arginine (10 Da)" names nothing);
      a mass with '+' but without "Da", then the residue ("SILAC: +8 (K) and +10 (R) were set.", "SILAC: +8
      lysine." name nothing).
  - Lys6 (13C6 lysine, K+6.0201) is not one of the four labels (v5: `other_label`).
  - A kit name alone ("SILAC Protein Quantitation Kit") names no label, because it does not say which isotopes the
    kit holds. No kit name occurs in the development metadata.
  - Sentence ends are found by punctuation and case. An unusual abbreviation can split a sentence and lose its
    context; a missing full stop can join two sentences.
  - Only the four text fields, the PTM names and the PTM accessions are read.
  These limits stay open: the review ended with round 4 (2026-12-16). Round 5 (the same day) added no pattern and no
  label form: it narrowed the chemical-label negative to the scope written here, made this text and the code agree,
  and listed four under-naming limits (the reagent and histone vetoes, "Arg10 and Lys8 and N-terminal", "lysine (8
  Da)"). The doc sync of 2026-12-17 (the round-5 verifier's list) changed no code either: it corrected the text on
  mass then residue, glued sets, medium states, the reach of the "and N-termini" veto and "succinyl labelling", and
  listed and pinned the limits that follow (9 more). Fixing the limits needs patterns for single cases or a reading
  of negation, which the design does not do. The owner accepted them on 2026-12-17 (Q8 (b)); the blinded check
  below measures them on the held-out metadata.
- **Every v6-c exclusion is recorded** in `v6c-exclusions.tsv` with the matched text, its kind and context and a
  snippet, and frozen with the truth record; the result lists them.
- **Missing metadata is a state, not a fallback:** a T1 run that needs the metadata (a label its search could not
  see is truth-absent) while the frozen listing holds no usable metadata for its project (none, unreadable, not a
  JSON object, or a JSON with none of title, project description and the sample and data processing protocols, such
  as an error reply) is **invalid**: tier `no_meta`, every label `invalid`, not scored, listed in
  `v6c-exclusions.tsv` and counted in the result. The freeze checks that the listing holds the metadata of every
  listed PXD, so none is expected.
- Reported alongside (secondary; decide nothing): the endpoints under the v5 rule (no v6-c), under v6-c-strict
  (every label a search could not see `unseen`, named or not) and under `v6-c-checker` (the blinded check's names,
  below).

The metadata is read only through the frozen listing (as the screen reads it); no result file of a held-out run is
opened before the truth record is committed. Under the owner's rule of 2026-12-16 (Q9) the frozen screen and the truth
script read the fields a frozen selection rule reads, so the pool stays eligible; the truth step reads search files
of the drawn runs after the freeze, as the protocol prescribes, which uses those PXDs up for later tests as the run
does.

**Blinded check of the matched sentences (adopted by the owner on 2026-12-17: Q7 (b), Q8 (b)).** One step before
unblinding: after the truth record is committed and before any FASTag result of a held-out run is opened (section 6,
step 4). Tools, template and the checker's instructions are in `blinded-check/`, frozen with this file.
- `dev/truth_v6.py <truth table> <PRIDE listing> sentences blinded-check/heldout/sentences.tsv` lists, for every PXD
  of the committed truth table, each metadata sentence that holds a label form, with the rule's verdict (named,
  vetoed and why, no label words, or no tie), each label PTM accession, and each sentence with SILAC words (SILAC,
  isotope, 13C/15N, lysine/arginine) but no label form, so the checker also sees what the rule could not read (on
  the 34 development PXDs: 148 named forms, 1 veto, 121 such sentences). It lists no FASTag result.
- `blinded-check/blinded_check.py prepare` turns that list into the checker's sheet (`heldout/sheet.tsv`: each
  sentence and accession once, with an id, without the rule's verdicts, so the check does not lean on the rule; 174
  rows for the 34 development PXDs) and the record to fill (`heldout/record.tsv`: one row per PXD and label; `n/a`
  for a PXD without usable metadata, `no` where nothing is listed).
- The checker is a person who has not seen FASTag's SILAC calls and did not develop or tune format 5 or the rule,
  named by the owner: **`<to be named by the owner>`**. Following `blinded-check/INSTRUCTIONS.md`, from the sheet
  only, they record for each PXD and label whether the metadata names the label (yes or no, the sentence ids, a
  note).
- `blinded_check.py validate` checks the record (every PXD and label once, sentence ids of that PXD, checker and
  date filled, the sheet's sha256). The record and the sha256s of the sentence list, the sheet and the record
  (`heldout/SHA256.txt`) are committed before unblinding; the scorer stops without them (section 0). FASTag may run
  before that commit, but no output of a held-out run is opened or summarised until then.
- The rule stays the primary truth and decides the endpoints. Secondary analysis (section 4): the endpoints with the
  checker's names in place of the rule's where the two disagree (`v6-c-checker`). The result lists every
  disagreement (`blinded_check.py compare`).

The owner's PRIDE rule does not block the check: the checker reads the text of PXDs already drawn, after the freeze,
which spends them only for later tests, as this test's run does.

## 4. Endpoints

PREREG-silac-v5 section 4, unchanged, on format 5's call (`ms1pair <L>.call`, run section `silac5`): E1 recall (class
>= 0.70; pooled thresholds >= 0.80 with Wilson low >= 0.70), E2 false-present (class <= 0.08; pooled thresholds
<= 0.05 with Wilson high <= 0.10), E3 against the 1.16 call (labelled runs v6 - v1 >= +0.20; light-only false SILAC
v6 - v1 <= +0.02). Class conclusive with >= 10 SILAC PXDs listed, >= 15 truth-present pairs, >= 15 light-only runs.
The Orbitrap class is also judged at the pooled thresholds ("orbitrap@pooled").

Secondary (decide nothing): per label and class; `y1_check`, `y1_both`, `y1_low_res` and `shift_check` per pair
against truth; the calls (a) and (b) changed against format 4's rules on the same runs (the format-5 report holds the
counts); runs with ion-trap MS2; every light-only run with a SILAC call; per PXD; the timsTOF runs; the endpoints
under the v5 rule and v6-c-strict; the endpoints under `v6-c-checker` (the blinded check's names where they differ
from the rule's; owner Q8 (b)) with every disagreement between the checker and the rule.

## 5. Decision rule (v5's)

- timsTOF inconclusive: no change for it; pooled inconclusive as well.
- Orbitrap passes E1, E2 and E3 at the pooled thresholds: format 5 may become an experimental, opt-in option
  (`-label_format 5` or a successor) and its SILAC call may replace the SILAC part of `label_call` **for Orbitrap
  runs only** (a default change), **proposed to the owner**; no threshold chosen from held-out results.
- E2 fails: format 5 stays a development variable; false-present cases listed.
- E1 or E3 fails with E2 passing: format 5 stays a development variable; no default change.
- Orbitrap inconclusive: no change.

## 6. Steps (in order; the owner approved them on 2026-12-17, Q4, once the remaining items of the status are done)

1. Freeze commit (`acceptance/1.24/silac-v6/`: this file with the checker's name, screen and candidate scripts,
   listing sha256s, manifest, exclusion lists, fetch, runner, scorer and its development check, truth script,
   `blinded-check/`, FREEZE-SHA256.txt), tag `prereg/silac-v6`; frozen binary from CI, installed read-only on dax,
   sha256s recorded before any run. Before the tag no committed script reads an author's result or search file
   (owner's PRIDE rule, extended 2026-12-17).
2. Fetch runs and search files (private pxd root on dax scratch); sizes, MD5 (pxd) and sha256 recorded.
3. Truth script on the search files and the frozen listing only; commit truth table, `v6c-exclusions.tsv` and
   sha256s (truth record) before any FASTag run on a held-out file.
4. Blinded check (section 3.3): sentence list, sheet and record from the committed truth table and the frozen
   listing; the checker fills the record; `blinded_check.py validate`; commit the record and `heldout/SHA256.txt`
   before any output of a held-out run is opened.
5. Run once (the runner checks the truth record's sha256s); score once (the scorer checks those and the blinded-check
   record's); RESULT-silac-v6.md with every endpoint, PASS/FAIL/INCONCLUSIVE, the per-run table, the secondary
   analyses and every disagreement between the checker and the rule. Nothing is tuned after unblinding.

## 7. Development evidence (in-sample; does not enter the decision)

Development data only: **the used-up v3, v4 and v5 held-out sets** (390 runs; 372 run: the 18 timsTOF label-free runs
v5 could not read were not fetched), refetched on 2026-12-16 into a private pxd root on dax scratch
(`dev/fetch_dev.sh`; the run list `tiers.tsv` is in the project folder with the results). **No new PXD was read** for v6; the fresh pool of section 3 is untouched.
Truth: each set's frozen table brought to the v5 rule (v4 set: v5-b from its `labels seen` column, PXD073468's labels
ambiguous for v5-a, `dev/patch_v4.txt`), then v6-c (`dev/truth_v6.py`, PRIDE metadata of the 34 development SILAC
PXDs in `dev/pride_meta/`). The review hardened the rule in four rounds; round 3 made it a sentence rule, round 4
(the last) gave every weak form a tie of its own (section 3.3). A fifth pass (round 5) changed no pattern: it made
the text and the code agree (the chemical-label negative narrowed to a form on lysine, as written); the doc sync of
2026-12-17 changed only docstrings, tests and this text. After each round
the truth tables are byte-identical to the first patterns': 12 v6-c exclusions, all of them PXD066402's Lys8 and
Arg10 by strong forms, and none invalid. Every variant ran on one build of the branch after the review fixes (dax, OpenMS efc03828), next to the frozen v5 binary for
format 4. Runner `dev/eval_all.sh` (`dev/run_v6.sh`, `dev/chain2.sh`), scorer `dev/score_silac_v6.py` via
`dev/eval_v6.py`; results in the project folder `output/w1216-silac-next/` (REPORT.md, `dev-eval-2/`; the first
evaluation in `dev-eval/`).

- The frozen v5 binary reproduces the v5 held-out Orbitrap result exactly on the refetched runs (E1 35/44, E2 10/527,
  E3 17/19 vs 3/19 and 5/124 vs 0/124). Format 4's rules in the branch build (all v6 changes off) give the same call
  for every label of every run (372 x 4), so (a) and (b) are measured on one build.
- Orbitrap, the three sets together (v5 rule; with v6-c in brackets), format 4 -> format 5: E1 125/134 -> 133/134;
  E2 10/739 -> 9/739 (2/727 -> 1/727); labelled runs correct 53/55 -> 54/55 (1.16 call 12/55); light-only false
  SILAC 5/164 -> 4/164 (1/160 -> 0/160; 1.16 call 0). By the v5 endpoints: E1 and E2 pass at the pooled thresholds;
  E3 fails under the v5 rule (PXD066402's four Lys8+Arg10 runs) and passes under v6-c.
- v5 set alone: E1 35/44 -> 43/44. (a) recovers all nine v5 misses (seven by not counting ion-trap MS2: PXD068487 x4,
  PXD067012 x2, PXD066402 T11; two by both y1 ions: PXD066753 Seq76083, PXD066763 R01_A); (b) loses one of them
  (PXD066763 R01_A Lys8, median 8.0101 Da, likely Arg10 pairs read two isotopes low) and removes the blank-run Lys4
  false call (PXD084070, +3.8 mDa). The remaining Orbitrap false-present pair: PXD067415 OT_15 Lys4 (ratio 2.4,
  median -0.3 mDa; truth share 0.0047, just under the 0.005 absent line).
- v4 set: no scored Orbitrap call changed (E1 24/24, E2 0/98, E3 12/12, 0/18); timsTOF: (b) removes one of three
  label-free Arg6 calls (PXD084776; E2 3/72 -> 2/72, light-only 3/18 -> 2/18). v3 set: no scored call changed
  (Orbitrap E1 66/66, E2 0/114, E3 24/24 vs 8/24, 0/22; timsTOF 0/96, 0/24). timsTOF, all sets: E1 6/6, E2 3/180 ->
  2/180, light-only false SILAC 3/42 -> 2/42.
- Not scored: format 5 also turns 10 truth-ambiguous labels of SILAC projects from not detected to present (v5 set
  5, v4 set 3, v3 set 2), and 3 truth-absent Arg6 labels (PXD083695) from `not_assessable` (heavy proline) to not
  detected: their Arg6 pairs' own median is 2.4-2.5 mDa low. (Before the review fix the shift check read the whole
  Arg6 window's median and moved 8 labels so; the other 5 are `not_assessable` again, as in format 4.)
- Ablations (`FASTAG_SILAC3_SET`): (a) alone 134/134 with every false call of format 4; (b) alone keeps the nine
  misses. A decoy ratio of 3 on top of format 5 removes the last false-present pairs (Orbitrap and timsTOF) but loses
  two Orbitrap and two timsTOF true pairs; not taken.
- Identity: without the variable, against a build of main df4d7b47 on the 372 development runs: exit code equal on
  all; on the 358 that both builds run (14 refused alike: exit 11 x 8, exit 3 x 6) `tags.tsv`, `label.tsv`, stdout
  and stderr equal (paths, times and memory masked); on 14 of them every output option in three passes (479 files
  equal, the idXML run date masked); Mac: baseline and score identity tests against a main build pass. With the
  variable `tags.tsv` stays equal and `label.tsv` keeps main's rows as a byte prefix (358/358, every variant); with
  the variable and no `-label_out`, the variable is ignored with a warning.
- Known limits: Lys6 (13C6 lysine) has Arg6's mass shift and is called Arg6; ion-trap MS2 runs rest on MS1 pairs
  alone (no y1 vote); the shift check can fail a true label when a second label's pairs, read at the wrong isotope,
  fall in its window (PXD066763 R01_A); for Arg6 the heavy-proline split at 6.0170 Da cuts the low side of a broad
  noise distribution, so the median of the Arg6 pairs left sits about 2 mDa high on label-free runs and the shift
  check barely filters them (PXD084776 timsTOF: two of three Arg6 false calls pass at +1.85 and +1.99 mDa; kept as
  is by the owner on 2026-12-17, Q6); the
  `pro_conversion` guard still reads the whole window's median, so a true Arg6 next to heavy proline is not
  assessable, as in format 4; timsTOF MS2 show no y1 here (the check says `few`), and timsTOF stays inconclusive
  (4 development SILAC PXDs in all).
