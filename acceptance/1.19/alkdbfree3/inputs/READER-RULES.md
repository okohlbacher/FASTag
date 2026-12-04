# Reader rules for the alkdbfree3 truth reading (fixed before reading; same rule as alkdbfree2)

Source: the PRIDE project record only (inputs/records/<PXD>.json: title, projectDescription,
sampleProcessingProtocol, dataProcessingProtocol). Do not open any data file, file listing, SDRF, FTP or web page.
The reading sheet (inputs/reading_sheet.txt) shows the key sentences per drawn project; read the full record JSON
whenever the sheet is not enough to decide.

Decision per project: `eligible` or `excluded` (with a short reason). Eligible means the record states ONE cysteine
alkylation reagent in the sample preparation of the class drawn (or, for none, the grades below) and no search
setting contradicts it.

General exclusions (any class): two different C reagents in the preparation (e.g. NEM block then iodoacetamide,
two workflows with different reagents); only a search setting and no preparation statement; the search's fixed C
modification contradicts the stated reagent (e.g. iodoacetamide but propionamide searched, acrylamide but
carbamidomethyl searched, MMTS but carbamidomethyl searched); top-down / intact proteins / DIA / targeted
(PRM/SRM) / crosslinking-only; synthetic peptides only; isotope-coded reagents (d5-NEM, ICAT, iodoTMT) as the
alkylation; chemoproteomics where the reagent is a probe (e.g. iodoacetamide-alkyne, IA-DTB) rather than a plain
alkylation of all cysteines; protocol only by reference with no reagent named; sample source not described.

Per class:
- CAM (Carbamidomethyl): iodoacetamide or chloroacetamide alkylation in the preparation (in-gel or in-solution).
  An SDS-PAGE gel (polyacrylamide) is fine; acrylamide used as an alkylating agent is not.
- PROP (Propionamide): acrylamide used to alkylate cysteines in the preparation (not just a gel matrix or a
  capillary coating), with the search not using carbamidomethyl as fixed. Propionamide only as a variable search
  setting without a preparation statement: excluded.
- NEM (Nethylmaleimide): N-ethylmaleimide used to alkylate / block cysteines of the analysed sample in the
  preparation, and no second C reagent afterwards (NEM-then-reduce-then-biotin/IAA switch assays: excluded). NEM
  only as a deubiquitinase / protease inhibitor in a lysis buffer, with a different reagent (or none stated) for
  alkylation: excluded (if another reagent is stated it belongs to that class, but here it is simply excluded).
- MMTS (Methylthio): methyl methanethiosulfonate used to block cysteines in the preparation (common with iTRAQ
  kits). Search setting only: excluded.
- NONE (no alkylation): grade A, an explicit statement that the sample was not reduced/alkylated or not
  alkylated; grade B, a complete preparation without any reduction/alkylation step and a search stated with no
  fixed modification; grade C, an immunopeptidome (HLA / MHC peptides eluted, not digested) whose protocol has no
  reduction or alkylation step and whose search names its modifications without any cysteine alkylation.
  Exclude: a C alkylation searched (e.g. propionamide, carbamidomethyl as variable suggests unknown state is fine
  only if the prep clearly states none), purified single proteins with no or one cysteine, covalent cysteine
  adducts searched, synthetic peptides.

Output: a TSV with header `pxd	class	decision	reason`, one row per project read, class as drawn (CAM, PROP, NEM,
MMTS, NONE), decision `eligible` or `excluded`, reason `-` for eligible, else a few words (as in alkdbfree2:
"alkylation reagent not stated", "two workflows (CAM / propionamide)", "MMTS but CAM searched (contradiction)").
