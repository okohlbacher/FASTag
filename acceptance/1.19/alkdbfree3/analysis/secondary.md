## Calls per stratum and arm

**Carbamidomethyl** (40 runs)

| arm | calls (value: runs) |
|---|---|
| 0 | no_call:ambiguous: 34, no_call:few_cys_spectra: 6 |
| A | Carbamidomethyl: 25, no_call:ambiguous: 14, no_call:few_cys_spectra: 1 |
| B | no_call:ambiguous: 34, no_call:few_cys_spectra: 6 |
| AB | Carbamidomethyl: 25, no_call:ambiguous: 14, no_call:few_cys_spectra: 1 |
| ABG | Carbamidomethyl: 25, no_call:ambiguous: 14, no_call:few_cys_spectra: 1 |

**Methylthio** (20 runs)

| arm | calls (value: runs) |
|---|---|
| 0 | Methylthio: 13, no_call:ambiguous: 4, no_call:few_cys_spectra: 3 |
| A | Methylthio: 13, no_call:ambiguous: 4, no_call:few_cys_spectra: 2, Carbamidomethyl: 1 |
| B | Methylthio: 13, no_call:ambiguous: 4, no_call:few_cys_spectra: 3 |
| AB | Methylthio: 13, no_call:ambiguous: 4, no_call:few_cys_spectra: 2, Carbamidomethyl: 1 |
| ABG | Methylthio: 13, no_call:ambiguous: 4, no_call:few_cys_spectra: 2, no_call:immonium_absent: 1 |

**Nethylmaleimide** (5 runs)

| arm | calls (value: runs) |
|---|---|
| 0 | no_call:ambiguous: 5 |
| A | no_call:ambiguous: 5 |
| B | Nethylmaleimide: 3, no_call:ambiguous: 2 |
| AB | Nethylmaleimide: 3, no_call:ambiguous: 2 |
| ABG | Nethylmaleimide: 3, no_call:ambiguous: 2 |

**Propionamide** (19 runs)

| arm | calls (value: runs) |
|---|---|
| 0 | no_call:ambiguous: 17, no_call:few_cys_spectra: 2 |
| A | no_call:ambiguous: 12, Propionamide: 5, Carbamidomethyl: 1, no_call:few_cys_spectra: 1 |
| B | no_call:ambiguous: 17, no_call:few_cys_spectra: 2 |
| AB | no_call:ambiguous: 12, Propionamide: 5, Carbamidomethyl: 1, no_call:few_cys_spectra: 1 |
| ABG | no_call:ambiguous: 12, Propionamide: 5, Carbamidomethyl: 1, no_call:few_cys_spectra: 1 |

**none** (20 runs)

| arm | calls (value: runs) |
|---|---|
| 0 | no_call:ambiguous: 10, no_call:few_cys_spectra: 6, none: 4 |
| A | no_call:ambiguous: 11, no_call:few_cys_spectra: 5, none: 4 |
| B | no_call:ambiguous: 10, no_call:few_cys_spectra: 6, none: 4 |
| AB | no_call:ambiguous: 11, no_call:few_cys_spectra: 5, none: 4 |
| ABG | no_call:ambiguous: 11, no_call:few_cys_spectra: 5, none: 4 |

## Immonium gate (ABG): verdict per stratum, rate of the called form

| truth | pxd | AB call | ABG call | verdict | seeable n | rate | F/Y reference |
|---|---|---|---|---|---|---|---|
| Carbamidomethyl | PXD055637 | Carbamidomethyl | Carbamidomethyl | pass | 1650 | 0.902 | 0.874 (1760) |
| Carbamidomethyl | PXD077298 | Carbamidomethyl | Carbamidomethyl | pass | 32 | 0.906 | 0.544 (57) |
| Carbamidomethyl | PXD052070 | Carbamidomethyl | Carbamidomethyl | pass | 1670 | 0.65 | 0.846 (1821) |
| Carbamidomethyl | PXD023252 | Carbamidomethyl | Carbamidomethyl | pass | 354 | 0.672 | 0.877 (413) |
| Carbamidomethyl | PXD063535 | Carbamidomethyl | Carbamidomethyl | pass | 397 | 0.62 | 0.722 (525) |
| Carbamidomethyl | PXD066488 | Carbamidomethyl | Carbamidomethyl | not_assessable | 0 | - | - (0) |
| Carbamidomethyl | PXD044379 | Carbamidomethyl | Carbamidomethyl | pass | 1286 | 0.743 | 0.769 (1500) |
| Carbamidomethyl | PXD046084 | Carbamidomethyl | Carbamidomethyl | pass | 772 | 0.456 | 0.802 (853) |
| Carbamidomethyl | PXD072931 | Carbamidomethyl | Carbamidomethyl | pass | 186 | 0.774 | 0.721 (233) |
| Carbamidomethyl | PXD068574 | Carbamidomethyl | Carbamidomethyl | pass | 3674 | 0.842 | 0.916 (4356) |
| Carbamidomethyl | PXD062452 | Carbamidomethyl | Carbamidomethyl | pass | 1102 | 0.877 | 0.891 (1335) |
| Carbamidomethyl | PXD083450 | Carbamidomethyl | Carbamidomethyl | pass | 2434 | 0.952 | 0.971 (2794) |
| Carbamidomethyl | PXD070730 | Carbamidomethyl | Carbamidomethyl | pass | 1367 | 0.674 | 0.835 (1573) |
| Carbamidomethyl | PXD065411 | Carbamidomethyl | Carbamidomethyl | pass | 639 | 0.695 | 0.847 (924) |
| Carbamidomethyl | PXD047499 | Carbamidomethyl | Carbamidomethyl | pass | 2189 | 0.777 | 0.924 (2490) |
| Carbamidomethyl | PXD055740 | Carbamidomethyl | Carbamidomethyl | pass | 1244 | 0.659 | 0.687 (1423) |
| Carbamidomethyl | PXD050893 | Carbamidomethyl | Carbamidomethyl | pass | 1397 | 0.868 | 0.916 (1622) |
| Carbamidomethyl | PXD069398 | Carbamidomethyl | Carbamidomethyl | pass | 69 | 0.754 | 0.79 (81) |
| Carbamidomethyl | PXD069826 | Carbamidomethyl | Carbamidomethyl | not_assessable | 0 | - | - (0) |
| Carbamidomethyl | PXD067550 | Carbamidomethyl | Carbamidomethyl | not_assessable | 13 | 0.692 | 0.467 (15) |
| Carbamidomethyl | PXD067574 | Carbamidomethyl | Carbamidomethyl | pass | 1594 | 0.93 | 0.932 (1868) |
| Carbamidomethyl | PXD056167 | Carbamidomethyl | Carbamidomethyl | pass | 298 | 0.815 | 0.256 (313) |
| Carbamidomethyl | PXD068142 | Carbamidomethyl | Carbamidomethyl | pass | 110 | 0.555 | 0.806 (124) |
| Carbamidomethyl | PXD072296 | Carbamidomethyl | Carbamidomethyl | pass | 248 | 0.871 | 0.909 (298) |
| Carbamidomethyl | PXD076181 | Carbamidomethyl | Carbamidomethyl | pass | 373 | 0.968 | 0.998 (437) |
| Propionamide | PXD031216 | Propionamide | Propionamide | pass | 813 | 0.857 | 0.646 (888) |
| Propionamide | PXD018520 | Carbamidomethyl | Carbamidomethyl | pass | 252 | 0.746 | 0.824 (272) |
| Propionamide | PXD037502 | Propionamide | Propionamide | pass | 933 | 0.927 | 0.987 (1081) |
| Propionamide | PXD070711 | Propionamide | Propionamide | pass | 158 | 0.88 | 0.835 (127) |
| Propionamide | PXD026623 | Propionamide | Propionamide | pass | 2206 | 0.631 | 0.436 (2556) |
| Propionamide | PXD007994 | Propionamide | Propionamide | pass | 363 | 0.865 | 0.911 (440) |
| Nethylmaleimide | PXD010970 | Nethylmaleimide | Nethylmaleimide | pass | 1753 | 0.898 | 0.927 (1919) |
| Nethylmaleimide | PXD063019 | Nethylmaleimide | Nethylmaleimide | pass | 63 | 0.698 | 0.53 (83) |
| Nethylmaleimide | PXD021661 | Nethylmaleimide | Nethylmaleimide | pass | 552 | 0.572 | 0.886 (722) |
| Methylthio | PXD071225 | Methylthio | Methylthio | pass | 1057 | 0.693 | 0.932 (1328) |
| Methylthio | PXD033717 | Methylthio | Methylthio | pass | 1714 | 0.708 | 0.973 (1959) |
| Methylthio | PXD074741 | Methylthio | Methylthio | pass | 668 | 0.439 | 0.811 (809) |
| Methylthio | PXD007916 | Methylthio | Methylthio | pass | 123 | 0.325 | 0.919 (160) |
| Methylthio | PXD005184 | Methylthio | Methylthio | pass | 180 | 0.6 | 0.979 (233) |
| Methylthio | PXD058325 | Methylthio | Methylthio | pass | 450 | 0.558 | 0.969 (547) |
| Methylthio | PXD046331 | Methylthio | Methylthio | pass | 2506 | 0.514 | 0.938 (3295) |
| Methylthio | PXD001304 | Methylthio | Methylthio | pass | 336 | 0.893 | 0.996 (476) |
| Methylthio | PXD064872 | Carbamidomethyl | no_call:immonium_absent | veto | 36 | 0 | 1 (43) |
| Methylthio | PXD039922 | Methylthio | Methylthio | pass | 242 | 0.517 | 0.865 (281) |
| Methylthio | PXD042662 | Methylthio | Methylthio | pass | 729 | 0.519 | 0.895 (876) |
| Methylthio | PXD068077 | Methylthio | Methylthio | pass | 4745 | 0.762 | 0.971 (5103) |
| Methylthio | PXD044230 | Methylthio | Methylthio | pass | 235 | 0.689 | 0.751 (374) |
| Methylthio | PXD024912 | Methylthio | Methylthio | pass | 157 | 0.631 | 0.645 (234) |

## Runs whose call differs between arms

| truth | pxd | 0 | A | B | AB | ABG |
|---|---|---|---|---|---|---|
| Carbamidomethyl | PXD055637 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD077298 | no_call:few_cys_spectra | Carbamidomethyl | no_call:few_cys_spectra | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD071840 | no_call:few_cys_spectra | no_call:ambiguous | no_call:few_cys_spectra | no_call:ambiguous | no_call:ambiguous |
| Carbamidomethyl | PXD052070 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD023252 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD063535 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD066488 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD044379 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD046084 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD072931 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD068574 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD062452 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD083450 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD070730 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD065411 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD047499 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD055740 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD050893 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD069398 | no_call:few_cys_spectra | Carbamidomethyl | no_call:few_cys_spectra | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD069826 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD067550 | no_call:few_cys_spectra | Carbamidomethyl | no_call:few_cys_spectra | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD067574 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD056167 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD068142 | no_call:few_cys_spectra | Carbamidomethyl | no_call:few_cys_spectra | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD072296 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Carbamidomethyl | PXD076181 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Propionamide | PXD031216 | no_call:ambiguous | Propionamide | no_call:ambiguous | Propionamide | Propionamide |
| Propionamide | PXD018520 | no_call:ambiguous | Carbamidomethyl | no_call:ambiguous | Carbamidomethyl | Carbamidomethyl |
| Propionamide | PXD037190 | no_call:few_cys_spectra | no_call:ambiguous | no_call:few_cys_spectra | no_call:ambiguous | no_call:ambiguous |
| Propionamide | PXD037502 | no_call:ambiguous | Propionamide | no_call:ambiguous | Propionamide | Propionamide |
| Propionamide | PXD070711 | no_call:ambiguous | Propionamide | no_call:ambiguous | Propionamide | Propionamide |
| Propionamide | PXD026623 | no_call:ambiguous | Propionamide | no_call:ambiguous | Propionamide | Propionamide |
| Propionamide | PXD007994 | no_call:ambiguous | Propionamide | no_call:ambiguous | Propionamide | Propionamide |
| Nethylmaleimide | PXD010970 | no_call:ambiguous | no_call:ambiguous | Nethylmaleimide | Nethylmaleimide | Nethylmaleimide |
| Nethylmaleimide | PXD063019 | no_call:ambiguous | no_call:ambiguous | Nethylmaleimide | Nethylmaleimide | Nethylmaleimide |
| Nethylmaleimide | PXD021661 | no_call:ambiguous | no_call:ambiguous | Nethylmaleimide | Nethylmaleimide | Nethylmaleimide |
| Methylthio | PXD064872 | no_call:few_cys_spectra | Carbamidomethyl | no_call:few_cys_spectra | Carbamidomethyl | no_call:immonium_absent |
| none | PXD024212 | no_call:few_cys_spectra | no_call:ambiguous | no_call:few_cys_spectra | no_call:ambiguous | no_call:ambiguous |

## Wrong calls (call is a reagent or none that differs from the truth)

- arm 0: 0
- arm A: 2: PXD018520 truth Propionamide called Carbamidomethyl; PXD064872 truth Methylthio called Carbamidomethyl
- arm B: 0
- arm AB: 2: PXD018520 truth Propionamide called Carbamidomethyl; PXD064872 truth Methylthio called Carbamidomethyl
- arm ABG: 1: PXD018520 truth Propionamide called Carbamidomethyl
