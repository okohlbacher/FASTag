<img src="gui/src/assets/logo.svg" alt="FASTag logo" width="80" align="right">

# FASTag — a fast parallel mass spectrometry tagger and tag-based filter

[![release](https://img.shields.io/github/v/release/okohlbacher/FASTag?label=release&color=5b5fd6)](https://github.com/okohlbacher/FASTag/releases/latest)
[![licence](https://img.shields.io/badge/licence-BSD--3--Clause-5b5fd6)](LICENSE)
[![platforms](https://img.shields.io/badge/platforms-macOS%20%C2%B7%20Linux%20%C2%B7%20Windows-5b5fd6)](#install)
[![project page](https://img.shields.io/badge/docs-okohlbacher.github.io%2FFASTag-5b5fd6)](https://okohlbacher.github.io/FASTag/)

Partial sequence tags from peptide MS/MS spectra, and a filter that keeps only
the spectra whose tags occur in sequences you supply.

A reimplementation of the [DirecTag](https://doi.org/10.1021/pr800154p)
algorithm as an [OpenMS](https://www.openms.de) TOPP tool, parallelised and
with memory bounded independently of file size on the default path (see
Performance for the bound and the options that keep per-run state).

What changed in each release: [CHANGELOG.md](CHANGELOG.md).

**How to cite.** Cite the FASTag release you used (GitHub shows the entry from
[CITATION.cff](CITATION.cff) under "Cite this repository"; the repository is
archived by [Software Heritage](https://archive.softwareheritage.org/browse/origin/?origin_url=https://github.com/okohlbacher/FASTag),
origin `swh:1:ori:6ec7356bbacb9bf3110bf84321f3b4b1c65394fd`, and each release
requests a new save),
together with the DirecTag algorithm (Tabb DL et al., *J. Proteome Res.* 2008,
7:3838, [doi:10.1021/pr800154p](https://doi.org/10.1021/pr800154p)) and OpenMS
(Pfeuffer J et al., *Nat. Methods* 2024,
[doi:10.1038/s41592-024-02197-7](https://doi.org/10.1038/s41592-024-02197-7)).
A FASTag article is in preparation; this section will name it once it is published.

## What it does

A *sequence tag* is a short peptide read inferred directly from a fragment-ion
ladder — no database search, no precursor digest. FASTag is a **fast, sensitive
prefilter**: it tells you what is worth looking at before you commit to a slow
method. Typical uses:

- Narrow a huge search space to the spectra that carry a tag matching your
  protein(s) of interest, via `-fasta`.
- Get a sense of what is in a run — species, contaminants, a specific protein —
  without running a full database search.
- Feed tags into a downstream tool that consumes them (open-modification search,
  spectral clustering, de novo seeding).

It is a prefilter, not a final identification method: it is tuned for recall,
not specificity — a tag matching a sequence is a reason to look closer, not an
identification in itself.

## How it works

Each MS2 spectrum's peaks form a graph: an edge connects two peaks whose m/z
difference matches a single amino acid residue's mass within the fragment
tolerance. A **tag** is a walk through that graph — a chain of residue-mass
edges — read as a short partial sequence.

**Seeding.** Every walk of length `-tag_length` (default 3 residues) is a
candidate seed.

**Scoring.** Each candidate is scored on three properties, combined by Fisher's
method as if they were independent (they are not -- all three come from the
same peaks, so the chi-squared tail is optimistic) into a single E-value, the
combined p-value times the number of candidates the spectrum produced:

- **Intensity** — how unlikely it is that peaks this strong would form a valid
  tag by chance, given the spectrum's overall intensity distribution.
- **m/z fidelity** — how closely the peaks fit ideal residue masses: the
  spread of the peaks back-projected onto one position, each deviation in
  units of the tolerance at its own peak.
- **Complementarity** — whether a tag's flanking masses are corroborated by a
  complementary ion elsewhere in the spectrum (b/y pairs summing to the
  precursor mass).

DirecTag computes the intensity term by enumerating every `C(n, k)` subset of
peak ranks — combinatorial in tag length, and impractical past length 4 or 5.
FASTag computes the same quantity as a restricted-partition count via dynamic
programming, `O(k·n·s_max)` — polynomial instead of combinatorial. The
recurrence equals the enumeration exactly; the tests check it against
exhaustive enumeration for k ≤ 5 and n ≤ 12, and the tables are computed in
double precision (exact counts while C(n,k) ≤ 2^53, rounded beyond) and stored
as float. This is what makes tag lengths above four practical at all.

The E-value ranks tags; it is not a calibrated expected count. On random
spectra (150 uniform peaks) it overstates significance about 1.5x at 0.5 Da
with gaps off and is strongly conservative at 0.02 Da, so read it as a score.

**Extension** (`-extension`). A seed is a *minimum* length: each scored seed can
be walked further along the graph at either end and rescored at its realised
length, recovering longer tags a fixed seed length alone would miss.

**Gaps** (`-gaps 1`). A tag can cross one missing peak — two peaks separated by
a two-residue combined mass, with no peak between them that an ordinary
two-step path would use, bridge the hole, with up to eight spellings (both
orders of each composition within the tolerance, in order of pair mass)
spelled out as candidates. At high-resolution tolerances a window holds at
most seven; at 0.3 Da a few windows (S+R, T+R) exceed the cap and lose their
heaviest compositions. On by default, because it lets a
tag continue past a missing fragment ion; how many more identified spectra gain a
correctly placed tag with gaps on is being measured on public data (see
Validation). Because a gapped tag asserts an unobserved split, it
is systematically over-ranked relative to its real correctness, which
`-gap_penalty` corrects; disable gaps entirely with `-gaps 0`. MS2 tagged at a Da fragment tolerance (ion-trap
MS2 under the per-analyser tolerance, or a run with `-fragment_tolerance_unit Da`) have no gaps since
1.16.6 (the switch `-gaps_da` that restored them was removed in 1.21): at 0.5 Da almost every peak pair 114-372 Da apart matches
some residue pair, so the gapped spellings took half the run time while tag agreement with database search was
the same or slightly better without them (preregistered held-out test on 1,080 CPTAC ion-trap runs: top-1 +0.0008,
top-5 +0.0015, CPU -49 %). **The E-value scale changes there:** fewer candidate spellings make the E-values of an
ion-trap spectrum smaller, so more ion-trap spectra pass a fixed cut such as E <= 0.01 (on CPTAC 60 % of the
MS2 instead of 43 %), and those that pass are less often identified (59 % -> 51 % by MSFragger at 1 % FDR). The
best-scoring spectra are as good as before: taking as many spectra by best E-value as passed E <= 0.01 with gaps,
the same share is identified (individual spectra can change places, as their candidate counts change by different
factors). Re-derive E-value thresholds for ion-trap data (FASTag 1.20 and earlier with `-gaps_da on` keep the 1.16.5
scale). Orbitrap and other ppm MS2 are unchanged byte for byte. In a run that mixes ion-trap and ppm MS2, the ppm spectra keep their
tags, but what is pooled over the run follows the ion-trap tags too: the `q_db` of `-entrapment_fasta`, the species,
digest and label reports, the census summary and `-qc_out`.

**Modifications.** `-fixed_modifications` (default `Carbamidomethyl (C)`) shifts
a residue's mass; `-variable_modifications` adds a modified alternative, written
inline in the tag as `X[Name]`. Both take any OpenMS (Unimod) name. Residue-specific
modifications only — a terminal modification shifts the whole precursor and is
already carried in the reported flanking masses.

**Sequence filtering** (`-fasta`). Reported tags can be restricted to ones
occurring in proteins you supply. Matching:

- folds I/L (isobaric — an emitted `L` says nothing about which residue it
  really was),
- tries both orientations (tags are stored N→C under a y-ion assumption, so a
  b-ion-derived tag reads reversed against the protein),
- accepts isobaric residue-pair substitutions within `-isobaric_tolerance`
  (default 0.04 Da), pairs in either order: `N`=`GG`, `Q`=`GA`/`AG`,
  `K`=`GA`/`AG`, `R`=`GV`/`VG`, `W`=`AD`/`DA`/`GE`/`EG`/`SV`/`VS` at the default
  tolerance (fixed modifications shift these masses before the pairs are derived).

A short tag occurs in almost any protein by chance, so a minimum tag length for
filtering is derived from database size unless you set `-fasta_min_length`.
Every filtered run reports matches beside the number expected by chance, so a
count is never mistaken for signal:

```
  len         tags      matched    by chance enrichment
    4        17454          316          291       1.1x  <- at chance
    7          212          212            2      86.0x
    9          108          108            0     999.0x
```

## Install

**[okohlbacher.github.io/FASTag](https://okohlbacher.github.io/FASTag/)** offers
the right build for whatever you are reading this on. Everything is also on the
[latest release](https://github.com/okohlbacher/FASTag/releases/latest); each file name carries the release version
(`<version>` below, e.g. `1.21.3`; releases up to 1.14.0 named the files
without it):

| platform | desktop app | command line |
|---|---|---|
| macOS, Apple silicon | [`FASTag-<version>-gui-macos-arm64.dmg`](https://github.com/okohlbacher/FASTag/releases/latest) | [`FASTag-<version>-macos-arm64.dmg`](https://github.com/okohlbacher/FASTag/releases/latest) |
| Windows x64 | [`FASTag-<version>-gui-windows-x64-setup.exe`](https://github.com/okohlbacher/FASTag/releases/latest) | [`FASTag-<version>-windows-x64.zip`](https://github.com/okohlbacher/FASTag/releases/latest) |
| Linux x64 | [`fastag-gui_<version>_amd64.deb`](https://github.com/okohlbacher/FASTag/releases/latest) · [`FASTag-<version>-gui-linux-x64.tar.gz`](https://github.com/okohlbacher/FASTag/releases/latest) | [`FASTag-<version>-linux-x64.tar.gz`](https://github.com/okohlbacher/FASTag/releases/latest) |
| Linux arm64 | [`fastag-gui_<version>_arm64.deb`](https://github.com/okohlbacher/FASTag/releases/latest) · [`FASTag-<version>-gui-linux-arm64.tar.gz`](https://github.com/okohlbacher/FASTag/releases/latest) | [`FASTag-<version>-linux-arm64.tar.gz`](https://github.com/okohlbacher/FASTag/releases/latest) |

Intel Macs are no longer built from 1.16.2 on: [1.16.1](https://github.com/okohlbacher/FASTag/releases/tag/v1.16.1)
is the last Intel release.
On macOS both are also on [Homebrew](https://github.com/okohlbacher/homebrew-fastag):
`brew install --cask okohlbacher/fastag/fastag` (desktop app) or
`brew install --cask okohlbacher/fastag/fastag-cli` (command line, `FASTag` on your PATH).
The casks need macOS 14 (Sonoma) or later; on macOS 13.4 to 13.x install the disk images
from the release page instead.

**Thermo .raw and the RawFileReader licence (from 1.15.2).** Every download
above except the Linux AppImage reads Thermo `.raw` files directly, and so
includes Thermo Fisher Scientific's RawFileReader and a .NET runtime (MIT).
RawFileReader is not under FASTag's BSD 3-Clause licence but under Thermo's own
(`LICENSES/ThermoRawFileReader-License.doc`, as text
`LICENSES/ThermoRawFileReader-License.txt`, in every bundle). By installing or
using FASTag you accept it; in particular **you may not redistribute the
RawFileReader assemblies** (`ThermoFisher.CommonCore.*.dll`) to others, nor
exploit them commercially without Thermo's written consent. The Windows
installer and the macOS disk images ask you to agree before they install or
open; the tarballs, the `.deb`, the Windows zip and the Homebrew casks carry the
same licence files and the terms at the end of `THIRD-PARTY-NOTICES.txt`. To
run FASTag without RawFileReader, delete the bundle's
`openms_thermo_bridge/managed` folder: `.raw` is then refused and every other
format is read as before. The AppImage ships without it (see BOM.md, Vendor
readers); convert `.raw` with ThermoRawFileParser there. Bruker timsTOF `.d`
input (opentims, MIT) is in every bundle, the AppImage included.

A disk image or archive holds a `FASTag/` folder — run `FASTag/FASTag`
(Linux/macOS) or `FASTag/FASTag.bat` (Windows); everything else inside is a
bundled dependency the wrapper needs, not something to run directly. The
Linux/macOS wrapper sets `OPENBLAS_NUM_THREADS=1` unless you set it yourself:
OpenBLAS arrives with libOpenMS and otherwise starts one spinning thread per
core at load, which FASTag never uses. The desktop app does the same for the
CLI it launches, on every platform.

**Windows on ARM64** (e.g. Snapdragon laptops, Windows 11 in Parallels on an
Apple silicon Mac) runs the x64 build emulated. There the CLI must start with
`MIMALLOC_DISABLE_REDIRECT=1`: the x64 heap redirection cannot patch the ARM64
C runtime, and without it `FASTag.exe` stops at start-up with "The application
was unable to start correctly (0xc0000142)" (1.13.0–1.13.2, also in the desktop
app). From the release after 1.13.2 the desktop app and `FASTag.bat` set it themselves; only if
you start `FASTag.core.exe` (or the app's bundled `FASTag.exe`) directly, set it
once with `setx MIMALLOC_DISABLE_REDIRECT 1` and open a new prompt.

**Windows desktop app: where it installs.** Windows 10 or 11, x64 or ARM64
(emulated, see above), with the Microsoft Edge WebView2 runtime, which current
Windows 10 and 11 already have (the installer downloads it otherwise, so a
machine without it needs a network connection). Started by an administrator,
the installer asks for whom to install: all users (preselected) or only the
current user. A standard user installs for themselves, with no administrator
prompt. The installer (about 310 MB) includes the taxonomy index of the
species report, packed (`tax_k7.ftz`, 219 MB; up to 1.16 the 1.14 GB
`tax_k7.taxdb`); the installed app takes about 0.6 GB. The first species run
unpacks the index once into `%LOCALAPPDATA%\de.openms.fastag\taxdb` (1.14 GB),
and later runs map it from there.

| What | Where | Removed by uninstall? |
|---|---|---|
| App, bundled CLI (`resources\fastag\bin\FASTag.exe` and its DLLs), OpenMS data, taxonomy dumps and index (`resources\fastag\share\FASTag\taxonomy\tax_k7.ftz`; `tax_k7.taxdb` up to 1.16), digest models | all users: `C:\Program Files\FASTag`; per user: `%LOCALAPPDATA%\Programs\FASTag` (a per-user install of 1.13.3 or earlier stays in `%LOCALAPPDATA%\FASTag`) | yes |
| A taxonomy index you installed yourself (source build or custom install) | the folder `FASTAG_TAXONOMY_DIR` names, or a file you copied into the install | no: the uninstaller removes only what it installed |
| The unpacked taxonomy index (`tax_k7-<sha256>.taxdb`, 1.14 GB), when the app carries it packed (`tax_k7.ftz`) | `%LOCALAPPDATA%\de.openms.fastag\taxdb` | only with "Delete app data" |
| The same, in a folder `FASTAG_TAXDB_CACHE` names | that folder | no, unless it lies inside the app data folders above and "Delete app data" is ticked |
| Settings (`settings.json`) | `%APPDATA%\de.openms.fastag` (Roaming: follows the user) | only with "Delete app data" |
| History, run markers, `last-failure.log`, `leftovers-kept.json` | `%LOCALAPPDATA%\de.openms.fastag` (moved there once from `%APPDATA%` by the first start after 1.13.3) | only with "Delete app data" |
| WebView2 profile | `%LOCALAPPDATA%\de.openms.fastag\EBWebView` | only with "Delete app data" |
| Run outputs | beside the input, or where you chose | never, unless saved inside the app data folders above and "Delete app data" is ticked |

The index-only asset `FASTag-<version>-taxonomy-k7.tar.gz` is needed only for
a source build or a custom install: unpack it with Windows' own `tar`
(`tar -xzf FASTag-<version>-taxonomy-k7.tar.gz`), keep the unpacked
`share-FASTag-taxonomy` folder (besides the index it holds the NCBI taxonomy
files, which FASTag reads from the same folder) where you like and set
`FASTAG_TAXONOMY_DIR` to that folder (`setx FASTAG_TAXONOMY_DIR <folder>`, then
start FASTag again). The app checks for the index before a run with the species
report and says where it looks.

Silent install and uninstall, for IT deployment:
`FASTag-<version>-gui-windows-x64-setup.exe /S` installs for all users when run elevated
and for the current user otherwise; `/S /AllUsers` (elevated) and
`/S /CurrentUser` choose. The install folder follows the scope (`/D=` is not
honoured). `<install>\uninstall.exe /S` uninstalls; a silent uninstall never
deletes the app data. Installing in one scope removes an install of FASTag in
the other scope first, so an upgrade of a 1.13.x per-user install to all users
leaves one copy and one Apps entry (a standard user cannot remove an
all-users install and is told so). Uninstall also keeps the install folder's
registry entry (`Software\OpenMS\FASTag`; registry names ignore case, so it is
the `Software\openms\FASTag` of earlier versions), which the next install reuses. For
AppLocker or WDAC rules, the all-users install is the one under `%ProgramFiles%`.

**macOS 13.4 or later.** macOS ships as a disk image only, signed with a
Developer ID certificate, notarized and **stapled**, so it opens with no network
connection — a plain tarball cannot carry a notarization ticket.

**Linux desktop app: Ubuntu 22.04 or newer, Debian 12 or newer** (glibc 2.35
and WebKitGTK 4.1). The `.deb`, `fastag-gui_<version>_amd64.deb` on the release
page (`_arm64.deb` on arm64; Debian package `fastag-gui`), pulls in `libwebkit2gtk-4.1-0` and
`libgtk-3-0` (`sudo apt install ./fastag-gui_<version>_amd64.deb`); the tarball needs them
installed and runs as `FASTag-gui/bin/fastag`. A best-effort
`FASTag-<version>-gui-linux-x64.AppImage` carries its own WebKitGTK 4.1, takes GTK 3,
EGL and GL from the desktop, and needs FUSE 2 (`libfuse2`, or `libfuse2t64`
on Ubuntu 24.04) or `APPIMAGE_EXTRACT_AND_RUN=1`. RHEL-family systems (RHEL,
Rocky, Alma) are not supported by the desktop app: RHEL 9 has glibc 2.34 and
only WebKitGTK API 4.0. Use the command line there; it keeps the older floor of
glibc 2.28, so the CLI tarball also runs on RHEL/Rocky 8 and 9 and other older
systems.

**Windows builds are not code-signed**, so SmartScreen will warn on first run.

**Building from source** needs OpenMS 3.7 (develop), a C++23 compiler with OpenMP and
CMake ≥ 3.28. FASTag builds against OpenMS develop at
[`191469db77`](https://github.com/OpenMS/OpenMS/commit/191469db779830d6ec31cf2193b81c5e85c60687),
compiled from source with the libraries listed in
[`.github/env/openms.yml`](.github/env/openms.yml). [BUILDING.md](BUILDING.md) gives the
steps: environment, OpenMS, FASTag, tests and the desktop app.

## Desktop GUI

User manual with screenshots: [doc/MANUAL.md](doc/MANUAL.md). **File > Open Example Data** loads the example run that ships with the app.

A cross-platform desktop app ([`gui/`](gui/)) wraps the CLI: pick spectra, set
parameters from a form generated out of the tool's own `-write_ini`, watch a
progress bar with the phase of the run and the time left, and browse the tags and the ranked species report (with a
"Relative to top taxon" column showing each taxon's evidence relative to the
top hit, and an Adjusted column after `-species_deconvolve`). The **Database
hit** filter on `fasta_hit` offers All, In database (`fwd`/`rev`), Entrapment
(`efwd`/`erev`) or Not in database; **Export shown rows…** writes the filtered rows, in
the shown columns, to a new TSV, and a `-columns res_conf` table also exports as Stitch or ALPS
reads, byte for byte what `tools/tags_to_denovo.py` writes. The tags table can be walked
by keyboard; Cmd/Ctrl+C copies the active row and Cmd/Ctrl+Shift+C its USI, and Enter opens its
spectrum in the **Spectrum** tab: the peaks FASTag tagged (`-dump_spectrum`, under the run's own
options) as a stick plot with zoom, the tag's b and y ladders drawn on them, each with the error of its steps,
and the spectrum's other tags. The tab needs a CLI whose `--helphelp` lists `-dump_spectrum`; with an
older one it is hidden and the row action says "Spectrum view needs FASTag 1.12 or later". A failed run quotes FASTag's reason and offers
its command line to copy. A run never outlives the app: if the app is killed,
the CLI ends within seconds (a watchdog on macOS and Linux, plus the parent-death
signal on Linux; a kill-on-close job per run on Windows, which a browser or editor the app
opens is never part of), and the files such a run, or a cancelled or failed one, left behind
are offered for removal at the next start (of an interrupted run, only what it wrote while it
was alive: a result remade later, or an older one it had not rewritten yet, is never offered). A **Digest** tab
shows the `-digest_out`, `-label_out` and `-massgap_out` reports: the protease
call or no-call with its reason, sequence logos P4..P1 | P1'..P4' of the
observed tag ends and of the called and runner-up models (in bits against the
background in use), the label counts, a histogram of the mass gaps and the mass-gap peaks. A
**Mass shifts** tab draws the `-delta_out` (or `-massgap_out`) gap peaks with the 68 known
masses of a bundled list (the mass-gap report's 38 modifications and 30 more common deltas) marked over them (dotted: an isotope error or a missed-cleavage
residue, not a modification; exact isobars named together) and the CLI's explained peaks
and best names labelled (hover or the arrow keys for each value, the tallest row within
3 px with a shift before the zero bin, or the same values as a table), zooms (drag across the chart, ±25 Da, + and −, a
range bar that pans; the Bins table follows the zoom), warns when too few spectra are
placed for any conclusion, and shows the `-recon_out` placements, the gap peaks and an
mzTab `-recon_id_out` in one keyboard table with filters (kept, with their sort, across tab
switches); without a FASTA it offers to choose one and run again, and when a FASTA run
placed too few spectra with an extension below 3 it offers the run with extension 3.
Without its run's `-massgap_out`, a `-delta_out` is matched with the window the CLI uses for
the run's fragment tolerance (0.02 Da in ppm, 0.5 Da in Da) when the app knows the run,
else with an assumed 0.5 Da window, and the chart says which. Its **By residue** view is the `residues` column as a
mass-shift × residue matrix, for one run or the tables of several runs pooled by mass (or by
`family`), with the localized share of all shifted spectra and, when the run's
`-delta_counts_out` lies beside the table, the survey's count from placed spectra to localized sites. The tab's
tables (bins, mass shifts, placements, spectra per shift) do not list gaps under 0.5 Da in size (unshifted
placements), which the files keep, and the tab uses the full window width. Tables up to 128 MB open in the app; larger ones
open only in a spreadsheet. A **Glyco** tab lists the `-glyco_out` spectra, flagged ones first by their
oxonium intensity. Setup goes through four steps (Task, Inputs, Settings,
Outputs & run) and starts with **Generate tags**, generating tags from **all input
spectra** with per-residue confidence. Six more tasks follow: **Characterize a run**,
**Species**, **Mass-shift survey**, **Database reduction**, **Run QC** and
**Identifiability triage**. Choose a file, check the **Instrument** preset (the MS2
fragment tolerance) and the output, then **Run**; presets store only what differs from
their task, and
**Export INI…** writes the same parameters for `FASTag -ini`. The
window has four views, switched from the top bar or with Cmd/Ctrl+1..4:
**Setup**, **Results**, **Batch** and **History** (every recorded run, with
its exact command line to copy, its settings to load back into Setup, and a
Re-run of the same command line); a
progress pill in the top bar follows the run from any view (the Batch view compares a batch with its SDRF: organism by NCBI taxid, protease, label, modifications, instrument and tolerance, with a corrections TSV), and a finished
run in the background raises a system notification. Spectra, FASTA,
taxonomy, tags and report files can be dropped anywhere on the window. A
built-in **Help** side panel (F1, or the Help button), with a search, covers
every tab, setting and error message. Light, dark and system themes. It is built with
[Tauri 2](https://tauri.app) — a Rust backend and the OS's native webview, not a
bundled browser. The CLI remains the source of truth; the GUI shells out to it.

To build or run the app from source, follow [BUILDING.md](BUILDING.md#5-desktop-app-optional):
`tauri dev` and `tauri build` need a staged CLI in `gui/src-tauri/resources/fastag/`.

Installable bundles ship with every release: signed, notarized and stapled disk
images for macOS (also on Homebrew, above), an installer for Windows, which
is not yet code-signed (see above), and from 1.12.0 a `.deb` and a tarball for
Linux x64 (from 1.15.0 also Linux arm64; glibc ≥ 2.35, WebKitGTK 4.1: Ubuntu 22.04, Debian 12) — see the install table at the top. Details in [gui/README.md](gui/README.md).

For a first run, keep **Generate tags**, choose spectra, confirm the
MS2 analyser's tolerance, then run and inspect **Results → Tags**. For a
separate survey, choose **Characterize a run** and read **Results → Overview**;
that task reads all spectra and enables species, digest, label, alkylation
and glyco reports. For a quicker look at a large run, set **Spectra to read**
to a share. The
[desktop first-run guide](gui/README.md#first-run) explains the tasks,
outputs, checks and result views.

## Usage

New to FASTag? [doc/TUTORIAL.md](doc/TUTORIAL.md) is a ten-minute walkthrough on the
small *E. coli* example shipped in `examples/` (commands, expected counts and output),
followed by a PXD000001 walkthrough.

```bash
# tags for every spectrum
FASTag -in run.mzML -out tags.tsv

# high-resolution data, seed 3 extended to at most 15 residues
FASTag -in run.mzML -out tags.tsv -extension 6 -fragment_tolerance 20

# ion-trap MS2 the file does not mark as such -- set the tolerance yourself
# (spectra marked ion-trap are tagged at 0.5 Da without it)
FASTag -in run.mzML -out tags.tsv -fragment_tolerance 0.3 -fragment_tolerance_unit Da

# isotope collapsing and one gap are on by default; turn both off for
# maximum speed, or to match a tool that has no equivalent
FASTag -in run.mzML -out tags.tsv -no_deisotope -gaps 0

# only tags occurring in a protein of interest, plus the spectra carrying them;
# tag_length + 2 x extension must reach the length the database needs
# (about 4 for one protein, 7 or 8 for a proteome: use -extension 3 there)
FASTag -in run.mzML -out tags.tsv -fasta in-house.fasta -extension 1 -out_spectra hits.mzML

# mzPeak in, mzPeak out -- any combination of mzML and mzpeak works
FASTag -in run.mzpeak -out tags.tsv
FASTag -in run.mzML   -out tags.tsv -out_spectra hits.mzpeak
```

**The fragment tolerance must match the analyser.** A high-resolution
tolerance on low-resolution data is silent and looks exactly like bad data — on
an ion-trap file, 20 ppm returned 3,007 tags where 0.3 Da returned 824,959.
Since 1.15.5 FASTag tags each MS2 spectrum at the tolerance of the analyser the
file names (the per-analyser tolerance, the default): ion-trap spectra at
`-fragment_tolerance_itms` (0.5 Da), all others at `-fragment_tolerance`. The
placement and mass-shift reports use `-fragment_tolerance`, so give an ion-trap
run a Da tolerance when you ask for them. For spectra whose analyser the file
does not name, FASTag infers resolution from peak spacing and warns when it
disagrees with the tolerance, but the setting is yours.

## File formats

`-in` accepts mzML, [mzPeak](https://github.com/OpenMS/mzpeak) or MGF (mzML
and MGF also gzip-compressed, see [Compressed input](#compressed-input-mzmlgz-mgfgz)), and,
in a build with timsTOF support, a Bruker timsTOF run as a `.d` directory or a
zipped `.d.zip` (see [Bruker timsTOF](#bruker-timstof-d-dzip)), and, in a build
with Thermo support, a Thermo `.raw` (see [Thermo .raw](#thermo-raw)); `-out` is TSV; `-out_spectra` writes mzML or mzPeak, chosen by extension. All
six in/out combinations work, and on centroided input the container does not
change the tags: a run read as mzPeak gives the same spectra as the same run
read as mzML, and a run written to mzPeak and tagged again reproduces the
original tag set. This is checked byte for byte in ctest on archives FASTag
writes itself, and outside ctest on public runs converted by mzpeak-convert
(both layouts). Profile MS2 differs; see Performance.

An input FASTag cannot decode at all — an mzPeak archive in an encoding
OpenMS does not support, say — ends the run with the reader's own message on
`Error:` and a non-zero exit code (see Exit codes), rather than aborting.

### Raw DIA input is refused

FASTag tags MS2 spectra of one precursor each (DDA, PRM, and the pseudo-DDA
spectra DIA tools derive). In raw DIA the "precursor" of an MS2 is an
isolation window that holds several peptides, usually without a charge, so its
tags would get wrong flanking masses and complement statistics. Since 1.12
such input is refused: the run ends with exit code 11 before any output is
opened (files from an earlier run stay as they were), an error that names the
window scheme and recommends generating pseudo-DDA spectra first, for example
`DIAspeXtract -in run.mzML -out run.pseudo.mzML` (diaTracer also works for
Bruker .d), and one machine-readable line on stderr,
`FASTAG_REFUSED reason=raw_dia windows=<n> median_width=<Th>`. FASTag then
tags the pseudo-DDA file as any DDA run. DIAspeXtract is free:
[its releases](https://github.com/okohlbacher/diaspextract/releases) have the
command-line program and a desktop app with installers for Windows, macOS and
Linux; the desktop app's raw-DIA block and failure banner have an
"Open download page" button for them.

The check reads the metadata of the first 4000 MS2 (`-acquisition_probe_spectra`)
before tagging, through the reader the run uses, and logs one
`Acquisition check:` line on stderr. Its rule follows prose-auto: raw DIA
visits the same isolation windows in the same order every cycle. A run is
refused when its selected-ion m/z repeat with a period equal to the number of
distinct values (at least 5, periodicity at least 0.2 over at least 10 repeats,
consecutive MS2 on the same window counted once, as frame-split diaPASEF writes
them; converted diaPASEF varies the order of the windows inside a frame, which
lowers the periodicity to 0.26-0.53 on public runs), the windows (read from the isolation window target) cover at least 80%
of a range of at least 100 Th, and at least half of the MS2 carry no charge; or,
without recorded windows, when at least 90% are uncharged and the repeating
m/z values form a regular grid at most 50 Th apart, as window centres do (at
least 80% of the spacings between consecutive values within 20% of their
median; an uncharged PRM or inclusion list of arbitrary targets is not one).
Since 1.13 two more window schemes are refused. First, tiling windows the run keeps
returning to without one cycle (each window at least 10 times, and at least 99% of
the MS2 in the second half of the probe on an m/z already seen in the first half), as when a
method repeats blocks of windows. Second, a periodic or returning tiling scheme whose
MS2 all carry the same charge (at least 99%): some DIA methods write a default
charge, 2+ or 3+, on every MS2. A tiling scheme with mixed charges
is still tagged with a warning; a periodic scheme whose windows do not tile a range
is PRM or an inclusion list and passes; so do DDA with wide windows and
pseudo-DDA spectra, which DIAspeXtract (its software entry and `spx_*`
userParams) and diaTracer (its software entry) mark in the mzML. The
thresholds were frozen after a development sweep over 183 public data sets. The
preregistered release test on a fresh PRIDE sample (E7-03, 213 files and 37
pseudo-DDA files) **failed**. Raw diaPASEF and Astral DIA were refused 12/12
each. Orbitrap DIA was refused only 7/12 and the SWATH stratum 10/12, against
>= 90%. 8 of 202 files that had to pass were refused (upper 95% bound 7.0%),
all drawn from Astral projects labelled DDA. All 37 pseudo-DDA files passed.
That test ran the 1.12 rule, which only warned about charged tiling DIA. Post-hoc readings (not a
re-score; only partly checked against vendor scan filters) are that the 8 refused files may be DIA
runs filed as DDA, and that 4 of the missed DIA files, which showed no repeating
window scheme, may be DDA library runs (see
[doc/ACQUISITION-RELEASE-TEST.md](doc/ACQUISITION-RELEASE-TEST.md)). The 1.13 additions were
developed on that sample, which is therefore no test of them: there they refuse 3 more
Orbitrap DIA files (2 with a default charge, 1 with repeated window blocks) and one file
drawn as Tribrid DDA that is a 150 x 4 Th scheme with charge 2+ on every MS2; no other
call changes, on that sample or on the 224 development files (3 known DIA runs with a
default charge go from warned to refused). A second preregistered test of the revised rule on 98 fresh public Thermo files (truth per file from scan filters and isolation windows, `acceptance/1.13/PREREG-acqcheck2.md`) **passed**: 0 of 58 data-dependent or targeted files were refused, and 35 of 37 DIA files (the 1.12 rule: 19 of 37); it held no Astral, timsTOF or SCIEX file. A third preregistered test, of FASTag 1.13.4 on 135 Astral, Orbitrap, timsTOF and SCIEX files (`acceptance/1.14/PREREG-acqcheck3.md`), refused 60 of 60 DIA files (Astral 21, diaPASEF 14, SWATH 11, Orbitrap window schemes 14) and 0 of 75 non-DIA files (ddaPASEF, SCIEX IDA, Astral and Orbitrap DDA, PRM); no criterion failed, but it is **inconclusive**, because it had only 3 Astral DDA files (minimum 8) and no closed-window DIA file (doc/ACQUISITION-RELEASE-TEST.md). A fourth preregistered test, of FASTag 1.14.0 on 157 Thermo files (`acc115/acqcheck4`), refused 0 of 86 non-DIA files (12 of them Astral DDA) and 70 of 71 DIA files (Astral 28 of 28); no criterion failed, but it is again **inconclusive**: only 1 closed-window DIA file was found (minimum 5). If a file
you know is DDA is refused, rerun with `-acquisition_check warn` or `off`. A mixed file
is judged on its first MS2; `-stream` is not checked.

`-acquisition_check warn` tags raw DIA anyway (experts; the tags are those
of FASTag 1.11, with a warning), and `-acquisition_check off` skips the check.

### mzML

FASTag reads the mzML index directly and takes each spectrum's metadata from the
same XML it decodes for peaks, so there is no serial metadata pass before
tagging starts and memory does not grow with the file beyond a fixed buffer
(see Performance).

**A file with no index, or a stale one** — a tool edited it without rewriting
the index — has its spectrum offsets rebuilt by a parallel scan and is then read
at full speed. FASTag warns when it did this and names the file; re-index it
(with `FileConverter`, for instance) to skip the scan on later runs. A file the
fast reader cannot understand at all still falls back to loading the whole run
into memory, with its own warning. `-out_spectra` runs need run-level metadata
and read it up front instead.

**A userParam name with a non-ASCII character** (`Column temperature (°C)`, say)
makes the OpenMS FASTag builds against (since 1.22.0, OpenMS/OpenMS#11046)
refuse the whole file. FASTag's own reader accepts it, so only a run that reads
the file through OpenMS stops: with `-out_spectra`, exit 3 with OpenMS's message
and a line saying to run again without `-out_spectra`. To write the spectra as
well, replace those characters in the file first.

**Param groups and index offsets.** Spectrum, scan, precursor and selected-ion
parameters given through `referenceableParamGroupRef`s are read as OpenMS's
`MzMLFile` reads them; SCIEX MS Data Converter keeps the MS level and the scan
window only there (before 1.16 FASTag read every spectrum of such a file as
MS1, found no MS2 and exited with 0; see Exit codes, 13). An index whose
offsets point into the whitespace just before each `<spectrum` (SCIEX MS Data
Converter: 9 or 10 bytes early; ThermoRawFileParser: 3) is used as it is.

**A selected ion m/z of 0** (or below 0, or not a number) is read as no
selected ion m/z: the precursor takes the isolation window target m/z, as when
`MS:1000744` is missing. mzpeak-convert 0.18 (`--to mzml` from a Bruker `.d`)
writes 0 for every precursor Bruker stored without a monoisotopic m/z (5,952
MS2 of the PXD054073 run); read as 0, these spectra yield no tags. The run
summary warns with the number of such spectra and how many took the target.
This is the one place where FASTag reads an mzML differently from OpenMS's
`MzMLFile`, which keeps the 0. Every input path does the same: the indexed
reader, the OpenMS fallback (no usable index, `-out_spectra`, which also writes
the target as the selected ion m/z) and mzPeak archives that store a 0 next to
an isolation target. An MGF has no isolation target: a `PEPMASS` of 0 stays
unusable and is counted in its own warning.

### mzPeak

mzPeak is a Parquet-backed format (Parquet tables in a ZIP container). FASTag
reads and writes it through OpenMS's `MzPeakFile`. At up to 8 threads, the
tagging stream reads the archive front to back with OpenMS's decoding threads,
starting at the open, while FASTag's tagging threads take the spectra from it
as they arrive; MS1 peaks are dropped on read, since nothing uses them. Every
other read is a pass of its own over the whole archive: one metadata-only pass
for the acquisition check and the ion-trap probe's candidate screen, a peak
pass for the screened candidates only when the screen keeps one (an ion-trap
MS2), and one more for `-out_spectra`. An Orbitrap run thus opens its archive
twice, an ion-trap run three times (CHANGELOG 1.23.0 has the counts per
option).

Above 8 threads, FASTag reads the archive by index instead (since 1.23.2), where
its OpenMS has `OnDiscMzPeakExperiment` (the OpenMS FASTag builds against since
1.23.1 has it), unless the run uses `-subsample`: each tagging thread reads the
spectra it tags through a reader of its own, as from an indexed mzML, and the
reads before tagging read only the spectra they need, so a run opens its
archive once and decodes its peaks once. There the stream would read ahead, and
reading by index needed less memory in nearly every case measured, on Linux at
9-192 threads (CHANGELOG 1.23.2 has the numbers and the exceptions); macOS,
Windows and more than 192 threads were not measured. The tags and every other
output are the same on both paths. OpenMS writes a spectrum's parameters to
`-out_spectra` `.mzML` in the order in which the process first met their
names, and both paths meet names on several threads at once, so a run with
`-out_spectra` `.mzML` first reads the metadata of every spectrum once, in
file order, on one thread (about 0.5 s for 166,697 spectra): the parameters
then come in the archive's order on both paths and at every thread count.
Without it, an archive whose spectra carry different parameters could have
them written in an order other than the file's, often one that changed from
run to run. By index the
chromatograms are read at the open, as the stream reads them before its first
spectrum, so an archive whose chromatograms cannot be read exits 3 on both
paths. By index, a damaged peak array is reported as `error reading mzPeak
spectrum:` (the stream: `error reading mzPeak spectra:`; exit 3 either way).
By index only the spectra a run reads are decoded, so damage in the peaks of
spectra outside a `-subsample` mask can go unnoticed, as with an indexed mzML;
a run with `-subsample` therefore streams at any thread count, as before
1.23.2, and decodes every spectrum. The environment variable
`FASTAG_MZPEAK_PATH=stream` or `random` chooses the path at any thread count
(`random` with `-subsample` too).

**Profile MS2 is centroided on read.** Archives converted from raw files
routinely store profile MS2 with an empty centroid facet, and tagging profile
samples rather than peaks costs real recall, so FASTag centroids them on read
(`PeakPickerHiRes`).
Picking runs in the tagging threads, so it parallelises. Profile MS2 in mzML
is tagged as read; `-pick_profile off` switches picking off for mzPeak too.

**Limitations of the mzPeak path** (in OpenMS's `MzPeakFile`, as of the OpenMS
commit above):

- Reading is slower than reading the same run as mzML above one thread. On one
  Orbitrap run (PXD064064, 166,697 spectra) at the defaults, FASTag 1.23.1,
  streaming (its default), took 1.5x (point) and 1.6x (chunked) the mzML wall
  time at 128 threads (1.03 and 1.08 s against 0.69 s), 1.1x at 8 threads and
  0.93x at 1 thread, with the same tags (two AMD EPYC 9654;
  [formats-1.23.1](bench/results/formats-1.23.1/RESULT.md)).
- `-subsample` streams (unless `FASTAG_MZPEAK_PATH=random`): it reads the
  whole archive and drops the spectra not chosen; it cannot skip ahead.
- Streamed, `-out_spectra` with an mzPeak input reads the archive once more,
  with its peaks.
- `-out_spectra` to `.mzpeak` streams peaks to OpenMS while retaining
  spectrum metadata and the indices of tagged spectra. With older OpenMS
  builds lacking `MzPeakFile::storeStreaming()`, FASTag also keeps all
  selected peaks in memory until export.
- The archive carries peaks, MS level, retention time, polarity, native IDs,
  precursors and source files, but no activation, chromatograms, instrument
  configuration, data-processing history or run references (mzPeakValidator
  reports the missing run references as errors).
- `-out_spectra` to `.mzpeak` refuses spectra with an ion mobility per peak
  (timsTOF frames), with an error; write `.mzML` instead.

A FASTag built against an OpenMS without mzPeak support (`OPENMS_ENABLE_MZPEAK`
off) refuses `.mzpeak` on either side with a message saying so, rather than
reporting a clean run over an empty file.

### MGF

A Mascot Generic Format peak list (`-in run.mgf`) is read like an indexed mzML:
one parallel scan of the bytes finds where every `BEGIN IONS` … `END IONS`
block starts and ends (16 bytes per spectrum kept; the scan itself peaks at
about 32 bytes per block while it runs), and then each tagging thread reads
the blocks it is given, at random, with its own file handle. The reader's
memory does not grow with the file beyond those offsets (FASTag's own state
can grow with the number of tags reported, for any input format), every
thread count gives the same output, and `-out_spectra`, `-subsample` and
`-progress_events` work as on mzML. The scan also checks the file's block structure
(its markers) **before any output is opened**: a block without `END IONS`
before the next `BEGIN IONS` or the end of the file (a truncated file), or a
block larger than 256 MiB, stops the run with an error naming the lowest such
block, its byte offset and its TITLE. Text outside the blocks is ignored, as
OpenMS ignores it, but an `END IONS` line there (a block whose `BEGIN IONS`
line is lost) and text that looks like a spectrum (a peak line, `PEPMASS=`,
`TITLE=`, `RTINSECONDS=` or `SCANS=`) are counted in a warning with the byte
offset of the first, so no spectrum is dropped silently.

Each block becomes one MS2 spectrum, the way OpenMS's `MascotGenericFile`
reads it, and its spectrum ID is **`index=<k>`**, the block's 0-based position
(PSI-MS `MS:1000774`, multiple peak list nativeID format). The TITLE is kept as
metadata (written to `-out_spectra`) but never used as the ID. In `-out_spectra`
`.mzML`, TITLE and SCANS come in the order of the first block that carries
either, at every thread count.

| MGF | read as |
|---|---|
| `PEPMASS=mz [intensity]` | precursor m/z (and intensity). Missing or not finite: a precursor at m/z 0, counted as MS2 with no tags, and counted in a warning |
| `CHARGE=` one value | its magnitude: `2`, `2+`, `+2` are 2; `3-`, `-3` and `-3-` are 3 with negative polarity |
| `CHARGE=` several values (`2+ and 3+`, `2+,3+`), `0`, or none | no charge, tagged as 2+ like an mzML precursor without one; the values are kept as possible charges, and the no-charge warning counts them |
| `RTINSECONDS=t` | retention time in seconds; a range `a-b` gives its midpoint. `nan` or `inf`: no retention time, counted in a warning |
| `MSLEVEL=` | the MS level, a whole number ≥ 1 (default 2); MS1 blocks are skipped as in mzML |
| `TITLE=` | metadata `TITLE`, as written (control bytes and invalid UTF-8 replaced by `?`) |
| `SCANS=n` | metadata `Scan_ID` (sanitised like TITLE, counted); names the USI scan when it is one number |
| `mz intensity [charge]` | a peak, in file order; the fragment charge is ignored. A line that looks like a peak but does not start with a digit (`-100 5`, `.5 5`, `nan 5`) is an error wherever it is |
| `#`, `;`, `!`, `/` lines | comments, ignored anywhere in a block |
| a file-level `CHARGE=` before the first block | not applied (as in OpenMS), with a warning when a block has no `CHARGE` of its own |

FASTag parses the blocks itself, with the number parsers OpenMS's
`MascotGenericFile` uses, so peaks and precursors are bit-identical to what
OpenMS reads (checked block by block in ctest). It differs from OpenMS on
purpose where OpenMS fails or guesses: multi-value and negative CHARGE and
RTINSECONDS ranges (OpenMS refuses the file), `MSLEVEL=2abc` (an error, not 2),
TITLE (never parsed for a time in minutes), comment lines after the peaks
(ignored, not an error), a peak line not starting with a digit (OpenMS skips it
before the first peak and fails on it after), and a leading UTF-8 byte-order
mark (skipped).

A malformed block (a peak line that is not two numbers or does not start with
a digit, a non-numeric PEPMASS, CHARGE, RTINSECONDS or MSLEVEL, or a key after
the peaks) stops the run with an error naming it, when the thread that reads it
gets there. That can be after the reports are open; the partial `-out`,
`-recon_out` and `-glyco_out` are then removed (the other reports are written
only after the loop). With several such blocks, which one is named can depend
on the thread timing. Blocks that `-subsample` skips are not parsed.

**A gzip-compressed MGF** (`.mgf.gz`) is read from 1.24, streamed (see
Compressed input, below); `.bz2` and `.zip` are refused: decompress them first.

**An MGF carries less than an mzML.** No MS1, no instrument, no scan window, no
activation, no ion mobility (no MGF key for it is common; AlphaTims writes
it inside TITLE, which FASTag does not parse), no polarity (except a negative
CHARGE), no isolation window, and no precursor intensity unless PEPMASS has a
second value. `-digest_out` reports these as absent and judges timsTOF data
by their whole-number intensities instead (see its section), and
`-out_spectra` invents none of them: its isolation-window target is PEPMASS,
with no offsets, where an mzML run writes the instrument's target. Its source
file is the MGF, named with the MGF's SHA-1 as FileConverter writes it (one
more read of the file). With `-recon_id_out`, OpenMS's mzIdentML writer logs
"please prefer mzML files as primary MS runs" for an MGF; the file is written
all the same.

**Same tags as the mzML it came from.** `tools/mzml_to_mgf.py` (pyteomics)
writes an mzML's MS2 as MGF with every peak exact: FASTag on that MGF gives
`tags.tsv`, `-recon_out`, `-delta_out`, `-glyco_out` and the species report
byte-identical to FASTag on the mzML once column 1 (the spectrum ID) is
removed (the reports of `-digest_out`, `-label_out` and `-massgap_out` differ
only in the input's name and, in the digest, the metadata rows), provided no
`-subsample` is used (the subsample is drawn over all spectra, MS1 included,
so the two runs draw different spectra). The tolerance
probe (the warning that no two peaks are closer than 20 times the fragment
tolerance) is also placed over all spectra, so for an MGF and its mzML it can
name different numbers, or appear for only one of the two. TITLE holds the
mzML native ID of each block and is the stable key back to the mzML;
`index=<k>` is the k-th block written, which is the k-th MS2 of the mzML only
when no MS2 was left out (see below). The precursor m/z is the one FASTag's
mzML reader reads: the selected ion m/z when it is above 0, else the isolation
window target m/z when it is above 0, which is all diaTracer writes. An MS2 without peaks
(ddaPASEF conversions write some) becomes a block without peak lines, which
FASTag skips as it skips the empty spectrum in the mzML (`--skip-empty` leaves
it out instead, for readers that refuse empty blocks; the tags stay the same).
An MS2 without a precursor, which FASTag ignores in an mzML, is left out: no
precursorList, or only precursors with neither a selected ion nor an isolation
window target above 0. Both kinds of left-out MS2 shift `index=<k>` of the
blocks after them. A negative charge state is written as `CHARGE=<z>-`, which
FASTag reads as charge z in negative mode, while its mzML reader keeps the
negative value and counts it as no charge, so negative-mode spectra can tag
differently from the two inputs. The converter counts each case on
stderr. **OpenMS FileConverter's
mzML→MGF is lossy** (m/z to 15 and intensities to 6 significant digits, so peak
ranks can tie or swap), and tags from its MGFs can differ slightly. Its
MGF→mzML direction is exact.

### Compressed input (.mzML.gz, .mgf.gz)

From 1.24, `-in` reads gzip-compressed mzML and MGF directly (`.mzML.gz`,
`.mgf.gz`, as `gzip`, `pigz` or `bgzip` writes them; a file of several gzip
members is one stream). The file is **streamed through zlib, never held
whole**: neither the decompressed text nor an uncompressed copy is made.
Every output is the same as for the decompressed file, byte for byte, at any
`-threads`, except where the file's own name or path is recorded (Names,
below); the log says once, on stderr, that the file was read this way, with
its decompressed size and access points.

- **How.** A gzip stream cannot be entered in the middle, so FASTag first
  decompresses the file once, front to back, in one thread (the index pass).
  That pass checks every member (CRC and length) and keeps an access point
  about every MiB of decompressed text: the compressed position and the
  32 KiB of text before it, all zlib needs to go on from there (the method of
  zlib's `examples/zran.c`). Then the readers read the decompressed text at
  the offsets a plain file has, by the same code as for the plain file (the
  mzML reader with the file's own index, the MGF reader, OpenMS's spectrum
  decoder for `-out_spectra`): each read decompresses from the access point
  before it, or goes on from where that reader stopped.
- **Tagging beside the index pass.** For an mzML whose spectrumList states
  its count (at most one spectrum per 8 compressed bytes, more than real
  files hold), the tagging loop does not wait for the pass. The pass finds
  each spectrum's start as it decompresses (as the scan of a file without an
  index finds them) and keeps the last 32 MiB of text; a tagging thread reads
  a spectrum as soon as the pass is past it, from those 32 MiB or else
  through the access points, and waits only for spectra the pass has not
  reached yet. The pass in turn waits while the slowest thread's next
  spectrum is about to leave the 32 MiB. When the pass ends, the spectra it
  found are checked against the file's index (without a usable index,
  against the count): when they differ, the outputs begun are dropped and
  the file is read once more, the pass first, with a WARN. On stdout, the
  lines that open the run (the modifications, for one) then come twice, and
  the one "FASTag took" timing line is the second reading's. Read after the
  pass, as described above: MGF, runs with `-out_spectra`, runs whose
  probes measure the spectra before tagging (`-complement_window auto`,
  which `-fragment_tolerance_unit Da` implies, and `-ion_series auto`), and
  runs with an output that is a device or pipe (`-out /dev/stdout`, a
  FIFO), which is written directly and could not be dropped. The
  ion-trap tolerance probe (per-analyser tolerance, the default without
  `-uniform_tolerance`) runs beside the loop, which tags ion-trap MS2 once
  it is done.
  `FASTAG_GZ_OVERLAP=0` in the environment reads every file after the pass.
- **Memory.** The plain file's, plus the access points' windows (at most
  2,048 points, 64 MiB; a file whose text exceeds 2 GiB gets one point every
  2, 4, 8 ... MiB), plus per reader copy (one per thread; the probes' copies
  are gone before the tagging loop's are made) zlib's state with its 32 KiB
  window, a 32 KiB read buffer and a ring of the text it decompressed last,
  which serves short reads backwards: 1 MiB while the 1 MiB rings in use
  stay within 32 MiB, else 64 KiB. So the rings take at most 32 MiB plus
  64 KiB per thread, and a copy about 130 KiB with the rest. Tagging beside
  the pass adds its 32 MiB of recent text and 9 bytes per spectrum (the
  starts it found; at its end 8 more while they are checked against the
  index). The rows waiting to be written in input order are held to about
  64 MiB: past that, a thread starts no spectrum far ahead of the one the
  writer waits for. On PXD047793 (one diaTracer mzML of 24.7 GB with
  3,086,644 MS2, 8.57 GB as `.mzML.gz`, 1,473 access points, one every
  16 MiB; kim, AMD EPYC 9654, 384 logical cores; default options, peak
  resident set size and wall time by `/usr/bin/time`):

  | threads | plain | `.mzML.gz` |
  |---|---|---|
  | 8 | 599 MiB, 121.4 s | 743 MiB, 122.9 s |
  | 64 | 590 MiB, 15.5 s | 746 MiB, 54.9 s |
  | 384 | 251 MiB, 5.4 s | 575 MiB, 55.3 s |

  The tags were identical. At 8 threads tagging is the slower part, and the
  compressed file took as long as the plain one; at 64 and 384 threads the
  run takes as long as the index pass, one thread decompressing 24.7 GB of
  text with the tagging threads beside it. A file above 4 GiB decompressed
  is read as any other (the gzip trailer states the size modulo 4 GiB;
  FASTag does not use it).
- **What reads it again.** Everything that reads spectra by index works on
  the stream through the access points: the tagging loop and its threads,
  the acquisition, tolerance and complement probes, the MS1 reads of
  `-check_header_charge`, the profile samples of `-qc_out`, `-dump_spectrum`
  and `-out_spectra` (the spectra are read again by index to write them). Three
  cases decompress the whole text once more, in parallel through the access
  points, as the plain file is read once more: an MGF (its blocks are found
  by a parallel scan before tagging), an mzML with no index or a stale one
  (its spectrum offsets are rebuilt by the same scan), and the run-level
  metadata `-out_spectra` needs (OpenMS parses the file once, streaming it
  through its own gzip reader, as it parses a plain file). An mzML that
  FASTag's reader cannot read and whose index OpenMS cannot use either is
  loaded whole by OpenMS, as such a plain file is.
- **Detection.** By the gzip bytes at the start of the file and the name: a
  `.gz` name whose content is not gzip is refused (exit 6), and a gzip file
  named `.mzML` or `.mgf` is read as well, with the outputs of the
  decompressed file. Before 1.24, OpenMS loaded such an mzML whole, and some
  outputs differed from the plain file's; such an MGF was refused (no
  `BEGIN IONS` block, exit 4).
- **Names.** The run is named without `.gz`: the `-usi_collection` run, the
  mzQC run label, the run metadata and the shortlist header. Where a path must
  find the file it stays the `.gz` file: the mzQC `inputFiles` entry,
  `-recon_id_out`'s spectra data, the recorded parameters and, for MGF input,
  the source file (name and SHA-1) that `-out_spectra` records.
- **Errors.** A truncated or damaged file fails in the index pass, before any
  output is opened (beside tagging: with the outputs begun removed), with
  exit code 3 (INPUT_FILE_CORRUPT): "Cannot read
  '<file>': the gzip stream ends early: the file is truncated (an incomplete
  download or copy?). No output was written." or "... the gzip data are
  damaged (zlib: ...)". Bytes after the last member that start no member are
  ignored, as `gzip -d` ignores them. A file that changes after the index pass
  fails the read that finds it.
- **`-probe_input`** decompresses only as far as the spectra it reads: the
  acquisition probe's (10 x `-acquisition_probe_spectra`) and, for mzML, at
  least the first 5,000. When the file has more, the probe stops there and
  says so: `spectra` has `"ms1":null,"ms2":null` (not counted),
  `"whole_file":false` and `"spectra_read"`, and `index` is `"not_checked"`;
  its other records are those of the plain file. On the PXD047793
  `.mzML.gz` it took 0.84 s and 125 MiB (the plain probe, which counts all
  3.1 million spectra, 20.5 s and 259 MiB). A smaller file is read to its
  end and probed as the plain file; its spectrum heads are then read in
  parallel through the access points, which decompresses the text a second
  time (PXD000001, 450 MB of text and 7,534 spectra, Apple M4 Max: 1.7 s and
  90 MiB; the plain file 0.24 s and 65 MiB). `-dump_spectrum` runs the index
  pass and reads its one spectrum.
- **Not read:** `.bz2` and `.zip` of mzML or MGF, and a compressed mzPeak
  (`.mzpeak.gz`; an mzPeak is already a compressed archive), each refused
  with exit 6 and "Decompress it first".
- **Desktop app.** The file dialog, drag and drop, Add folder and Add files
  take `.mzML.gz` and `.mgf.gz` (`run.mzML.gz` writes `run.tags.tsv`), and
  the check before the run reads them as above. Another compressed spectra
  file (`.bz2`, a zipped mzML, MGF or `.raw`, `.mzpeak.gz`) is named with its
  compression and "decompress it first" instead of being added.

### Bruker timsTOF (.d, .d.zip)

A timsTOF DDA-PASEF run is read directly, as a `.d` directory or as a zipped
`.d.zip` (the form PRIDE often serves), through OpenMS's `BrukerTimsFile`
(opentims, MIT licensed; Bruker's own SDK is neither needed nor used). The
release bundles (from 1.15.2) read it; a source build needs an OpenMS with
`WITH_OPENTIMS=ON` (see BUILDING.md), and a build without it refuses `.d`
input with a message saying so.

```bash
FASTag -in run.d     -out tags.tsv -fragment_tolerance 20 -fragment_tolerance_unit ppm
FASTag -in run.d.zip -out tags.tsv -fragment_tolerance 20 -fragment_tolerance_unit ppm
```

- **Spectra.** One MS2 spectrum per precursor: OpenMS merges the PASEF
  windows of a precursor (over all frames it was fragmented in) and centroids
  them. The MS1 frames are not decoded. Precursor m/z is the monoisotopic m/z
  from `analysis.tdf`; m/z and 1/K0 come from the run's own calibration tables
  (`MzCalibration`, `TimsCalibration`).
- **Unknown charge.** A precursor whose monoisotopic peak the acquisition
  software did not find has no charge in `analysis.tdf` (2-3 % of the
  precursors in the PXD040281 runs measured); its m/z is that of its most
  intense isotope peak. FASTag keeps the charge as unknown: `-unknown_charge`
  decides how such a spectrum is tagged (`assume2`, the default, tags it as 2+
  and records the charge source `assumed`; `infer` calls the charge from the
  fragments), and the stderr log, the run summary and the `charge_source`
  columns count them.
- **Counts without decoding.** Before anything is decoded FASTag reads the
  run's frame and precursor counts from `analysis.tdf` by SQL and logs them
  (`Bruker timsTOF input (analysis.tdf): ... frames, ... MS1, ... DDA-PASEF
  MS/MS, ... dia-PASEF MS/MS; ... precursors, ... without a charge`). For a
  `.d.zip` only `analysis.tdf` is extracted for this.
- **dia-PASEF is refused** from those same tables (a `DiaFrameMsMsWindows`
  table with rows, or dia-PASEF MS/MS frames), with exit code 11 and the
  `FASTAG_REFUSED reason=raw_dia` line, as for other raw DIA; nothing is
  unpacked or decoded first. `-acquisition_check warn` or `off` hands the run
  to the reader anyway.
- **Temporary space for `.d.zip`.** The run's data files are unpacked once, into
  OpenMS's temporary directory (`OPENMS_TMPDIR`, else `TMPDIR`), and removed
  after the last read (with `-qc_out`, after tagging) or when the run is
  cancelled (on Windows it stays when the run is cancelled while the copy is
  being written or read): about the archive's size again (8.06 GB for a 7.73 GB
  PXD040281 run). FASTag refuses up front when that directory has less than
  1.5x the archive's size free and names it; point `OPENMS_TMPDIR` at a local
  disk or `/dev/shm`, or unzip once and give the `.d` directory.
- **Memory.** The MS2 spectra are held in memory (not the MS1 frames): 4.6-4.9
  GB peak RSS for a 120-min run of 200,000 precursors, tagging with 32 threads.
- **Native IDs and USI.** Spectra keep OpenMS's native IDs,
  `frame=<F> scan=<S> precursor=<P>`: the first PASEF window of precursor
  `P` (Bruker's `Precursors.Id`). Converters that do not merge per precursor
  (mzdata, timsrust, msconvert) write one spectrum per PASEF window instead
  (`merged=<n> frame=<F> startScan=<S> endScan=<E>`); the two meet on frame
  and scan of the first window. With `-usi_collection` the USI run is the name
  without `.d` / `.d.zip`, and the index is `index:<i>`, the spectrum's
  position among the run's MS2 spectra as FASTag reads them, since a spectrum
  merged from several windows has no PSI native ID of its own.
- **Not yet:** `-dump_spectrum` does not read `.d` (it says so), and
  `-probe_input` answers a `.d` with `"status":"not_probed"` (see Probe and
  spectrum dump). The app then says "Not checked before the run" for a `.d`
  or `.d.zip`, holds nothing and runs it; the checks come from the run's
  reports. timsTOF data without ion mobility (`analysis.tsf`) and QTOF
  `.baf` data are refused.

### Thermo .raw

The release bundles from 1.15.2 (all but the AppImage; see Install for the
licence) and any FASTag built against an OpenMS with `WITH_THERMO_RAW=ON`
(BUILDING.md) read Thermo `.raw` files directly (`-in run.raw`), through
OpenMS's `OnDiscThermoRawExperiment`: the openms-thermo-bridge around Thermo's
RawFileReader, hosted in a .NET 8 runtime. Other builds refuse a `.raw` with a
message; convert it with
[ThermoRawFileParser](https://github.com/compomics/ThermoRawFileParser) then.

- **Runtime.** The release bundles carry a .NET 8 runtime (`dotnet/` beside
  the executable) and use it unless `DOTNET_ROOT` names another; a source
  build needs a .NET 8 (or newer) runtime installed, with `DOTNET_ROOT` set if
  it is not where .NET installs itself. The bridge's managed
  files (`ThermoWrapperManaged.dll`, Thermo's CommonCore assemblies) are found
  where `OPENMS_THERMO_MANAGED_DIR` points, in OpenMS's
  `share/OpenMS/openms_thermo_bridge/managed`, or in `managed/` beside the
  executable or the bridge library. When the managed files or a .NET 8 (or
  newer) runtime are missing (1.24: looked for where OpenMS and its bridge
  look; for the runtime, hostfxr in `DOTNET_ROOT`, else where the .NET host
  looks: `DOTNET_ROOT_<ARCH>`, else `DOTNET_ROOT`, else the install
  locations; and `Microsoft.NETCore.App` in `DOTNET_ROOT` when that is a
  folder, else beside hostfxr), the run and
  `-probe_input` exit 6 (ILLEGAL_PARAMETERS) before any output is opened, with
  one message that starts "this build cannot read Thermo .raw files:" and says
  what is missing and where it was looked for (the Linux AppImage, which
  carries no Thermo reader, says it this way). A runtime that is there but
  fails to start ends the run with exit 3 and a hint.
- **Runtime settings (1.16.6, 1.16.7).** FASTag starts the runtime with tiered
  PGO off (`DOTNET_TieredPGO=0`) and, from 16 threads on, the server GC with 4
  heaps whose threads are not pinned to cores (`DOTNET_gcServer=1`,
  `DOTNET_GCHeapCount=4`, `DOTNET_GCNoAffinitize=1`). With fewer threads the
  workstation GC stays (1.16.7, as in 1.16.5). On one PXD001945 and one
  PXD000561 run (CHANGELOG, 1.16.7 entry), the workstation GC at 4 and 8
  threads peaked 0.33–0.58 GB lower than the server GC and took 2–13 % less
  CPU, at 3–16 % more wall time; at 32 threads the server GC took 6–20 % less
  wall time and 12–22 % less CPU. A value you set yourself, as `DOTNET_…` or
  `COMPlus_…`, wins: `DOTNET_gcServer=0` keeps the workstation GC at any
  thread count, and `DOTNET_gcServer=1` gives the server GC at any thread
  count, with the runtime's heap count (a heap per core) unless
  `DOTNET_GCHeapCount` is set too. A positive `DOTNET_GCHeapCount` alone, with
  more than one thread, gives the server GC with that many heaps at any thread
  count (as in 1.16.6); 0 or a malformed count does not. They change how fast
  the reader runs, never what it reads.
- **Reading.** The scan headers are indexed once (about 1 s for 30,000 scans);
  each tagging thread then decodes the scans it is given through its own
  handle, like the indexed mzML path. Memory stays per thread, plus the .NET
  runtime (peak RSS 1.5–2.3× that of the same run as mzML on the runs below).
- **Centroids.** Tagging reads Thermo's own centroids (vendor peak picking,
  set explicitly: the reader's default is the acquired profile). Profile
  scans as acquired stay available to code that measures peak shapes
  (`FASTag::Thermo::open(path, Representation::PROFILE)` in
  `src/ThermoInput.h`), and so does the resolving power the instrument states
  per scan ("mass resolving power", MS:1000800; `massResolvingPower()`), for
  the run QC.
- **Reference and exception peaks.** OpenMS's reader leaves out the peaks
  Thermo flags as reference or exception peaks (the lock-mass calibrant at
  m/z 445.12 and others). ThermoRawFileParser keeps them unless given `-x`
  (`--excludeExceptionData`). A `.raw` therefore gives exactly the tags of its
  `ThermoRawFileParser -f=2 -x` conversion, but not of a default conversion:
  on three development runs the tag sets of `.raw` and default conversion
  overlapped with Jaccard 0.86–0.98 (below).
- **Identifiers.** Native IDs are Thermo's
  `controllerType=0 controllerNumber=1 scan=N`, as in ThermoRawFileParser's
  and msconvert's mzML, so the tag table's `spectrum` column, the USI
  (`-usi_collection`: run = file name without `.raw`, `scan:N`) and
  `-census_ids` joins are the same for a run read as `.raw` or as mzML.
  `-out_spectra` writes the tagged spectra as mzML or mzPeak with the Thermo
  native-ID format (MS:1000768).
- **Precursors.** m/z is the selected ion m/z the reader gives (the
  monoisotopic m/z of the scan trailer where the instrument found one, as in
  ThermoRawFileParser); a precursor without a charge stays charge 0, tagged per
  `-unknown_charge` and counted with its charge source like any other input.
- **Not yet:** `-dump_spectrum` refuses `.raw`, and `-probe_input` answers a
  `.raw` with `"status":"not_probed"` (see Probe and spectrum dump). The app
  then says "Not checked before the run" for a `.raw`, holds nothing and runs
  it. When the probe exits 6 ("this build cannot read Thermo .raw files: ...",
  as above), the app shows a red flag with that message instead. A zipped
  `.raw.zip` is refused as compressed.
- **Licence.** RawFileReader is Thermo Fisher Scientific's, under its own
  licence (`share/OpenMS/LICENSES/ThermoRawFileReader-License.doc` of the
  OpenMS install), not FASTag's BSD 3-Clause licence. A build that reads `.raw` prints
  the notice that licence requires with `--version` and in `--help`:
  "RawFileReader reading tool. Copyright © 2016 by Thermo Fisher Scientific,
  Inc. All rights reserved." The desktop app shows it in Help > About. The
  release bundles include RawFileReader (all but the AppImage); its terms for
  you are under Install, the distribution terms and how the bundles meet them
  in BOM.md (Vendor readers).

Checked on three development runs (two PXD000561 Orbitrap Velos/Elite runs,
one PXD045734 Q Exactive run; FASTag 1.15.2): every spectrum, native ID,
retention time, precursor m/z and charge, filter string and peak equal to the
ThermoRawFileParser 2.0 `-f=2 -x` conversion, and every FASTag output (tags,
census, `-recon_out`, the mass-shift survey tables) byte-identical once the
input name is masked. Against the default conversion only the reference and
exception peaks differ. ctest `thermo_cli_test` checks the build's gate
always, and a real run when `FASTAG_THERMO_RAW` (and `FASTAG_THERMO_MZML` for
the spectrum-level comparison, `thermo_parity`) name one; no `.raw` is
vendored.

## Command-line reference

| Option | Default | Meaning |
|---|---|---|
| `-in <file>` | — | Input spectra: mzML, mzpeak or MGF (mzML and MGF also gzip-compressed, `.mzML.gz`, `.mgf.gz`, streamed), a Thermo `.raw` file (builds with the Thermo reader: every release bundle but the Linux AppImage, see Thermo .raw), or a Bruker timsTOF `.d` directory or `.d.zip` (DDA-PASEF; builds with timsTOF support, see File formats) |
| `-out <file>` | — | Tab-separated tag list. Omit with `-qc_out` to count tags without writing a tag file. |
| `-preset <name>` | none | The settings of an app workflow, for each option the run does not give: `export_tags` (`-extension 3 -columns res_conf`), `species` (`-extension 2`), `mass_shift` (`-extension 3`), `characterize` (`-extension 2`), `db_reduction` (the shortlist recipe: `-tag_length 4 -extension 6 -shortlist_min_spectra 1 -shortlist_gapped on -recon_min_length 6 -shortlist_max_evalue 100 -recon_missed_cleavages 2`; doc/SHORTLIST.md). An option on the command line wins, and one in an `-ini` file when its value is not the default. The outputs stay to be named. `data/cli/presets.tsv` holds them; the app's workflows read the same file |
| `-fasta <file>` | none | Report only tags occurring in these sequences |
| `-out_spectra <file>` | none | Write spectra carrying a reported tag here, as mzML or mzpeak (by extension). Memory for indices and metadata grows with the spectrum count. An mzpeak archive also carries the run's mzQC (`run.mzQC`) when `-qc_out` names a `.mzQC` file |
| `-tag_length <n> ...` | 3 | Seed tag length in residues, or several in one pass over the input, e.g. `-tag_length 3 4 5` (`-tag_lengths` until 1.20). Each length is tagged, scored and capped by `-max_tags` exactly as on its own, and a spectrum's rows are those runs' rows in ascending length. A tag several lengths report (same tag, charge, flanking masses and gapped flag, typically after extension) is kept only from the length that scores it best (lowest E-value; ties go to the shorter length), in every output. Masses are compared at full precision, so two different readings that merely print alike are both kept. The caps apply per length before this, so a spectrum can end up with fewer rows than they allow. `-delta_out` samples the lowest-E-value placed tag across lengths, and the species report pools a spectrum's tags across lengths. Several lengths are not combined with `-entrapment_fasta`. 4 under `-preset db_reduction` |
| `-extension <n>` | 0 | Max residues appended per terminus; 0 disables extension (max 12); 6 under `-preset db_reduction` |
| `-extension_da_stop` | off | Advanced, opt-in (a flag since 1.21; `on|off` until 1.20). With `-extension`, for MS2 tagged at a Da fragment tolerance (ion trap, by analyzer): stop extending at a step that more than one residue mass fits within the tolerance (each residue reaching its nearest peak), or whose peak has no complementary ion. Without it the extension is that of 1.19.0 and earlier (the closest fit at every step). ppm MS2 are not affected. A default change awaits a preregistered held-out test (#151) |
| `-extension_ppm_stop` | off | Advanced, opt-in. With `-extension`, for MS2 tagged at a ppm fragment tolerance (Orbitrap, TOF, by analyzer): the stop of `-extension_da_stop` (more than one residue mass fits the step, or its peak has no complementary ion). Without it the extension is that of 1.24 and earlier (the closest fit at every step). MS2 tagged in Da are not affected. A default change awaits a preregistered held-out test (#151 follow-up) |
| `-gaps <n>` | 1 | Allow a tag to cross one missing peak (0 or 1) |
| `-no_deisotope` | off | Do not collapse isotope clusters to their monoisotopic peak, and do not move multiply-charged fragments onto the singly-charged scale, before peak selection |
| `-fragment_tolerance <value>` | 20 | Fragment mass tolerance |
| `-fragment_tolerance_unit <ppm\|Da>` | ppm | Tolerance unit |
| `-uniform_tolerance` | off | Advanced. Tag every MS2 spectrum with `-fragment_tolerance`, as before 1.15.5 (`-uniform_tolerance` until 1.20). Without it (since 1.15.5) each MS2 spectrum is tagged with the tolerance of its analyser (filter string, as a cvParam or the spectrum userParam OpenMS writes, else the scan's or the run's instrument configuration). Ion-trap (ITMS) spectra use `-fragment_tolerance_itms` and a complement window measured on the run's ion-trap spectra; Orbitrap, FT-ICR, TOF and spectra without analyser information use `-fragment_tolerance`. Only the tags change: placement, mass-shift and other reports use `-fragment_tolerance`. Not under `-stream`. mzPeak input reads the ion-trap probe before tagging (streamed, in a pass of its own; by index, above 8 threads, only the candidates; the same probe as the run read as mzML, so the same tags); it screens the probe's candidates by their metadata first and skips that read when none is ion trap; an archive needs its filter strings for that, which OpenMS keeps in mzPeak only with OpenMS/OpenMS#10955 (in the OpenMS FASTag builds against from 1.18; archives FASTag 1.17 and earlier wrote lack them): an archive without them (or any other analyser information) has no ion-trap spectra and keeps `-fragment_tolerance`. `off` is the 1.15.4 behaviour |
| `-fragment_tolerance_itms <Da>` | 0.5 | Fragment tolerance of ion-trap MS2 spectra under the per-analyser tolerance (the default) |
| `-max_peaks <n>` | 400 | Peaks kept per spectrum, at most 1024; 0 means 1024, not unlimited. Higher values use more memory. Also caps `-peaks_per_window` |
| `-peaks_per_window <n>` | 10 | Keep this many peaks per 100 Da window instead of the strongest `-max_peaks` overall; 0 disables |
| `-max_tags <n>` | 50 | Tags reported per spectrum; 0 = unlimited |
| `-max_evalue <value>` | 20 | E-value cutoff; 0 disables |
| `-gap_penalty <value>` | 100 | Rank gapped tags as if their E-value were this many times worse. Never removes a tag at the `-max_evalue` cutoff (applied to the unpenalised value), but under `-max_tags` it decides which tags fill the capped slots, and the printed `evalue` of a gapped row includes it. 1 disables |
| `-isobaric_tolerance <value>` | 0.04 | Isobaric residue-pair substitution tolerance when matching `-fasta` and when reconciling against `-recon_fasta`; 0 requires exact strings |
| `-fasta_min_length <n>` | 0 | Ignore tags shorter than this when matching `-fasta`; 0 derives a floor from database size |
| `-db_orientation <both\|forward>` | both | Also match a tag reversed (b-ion reading), or only as written; applies to `-fasta` matching and `-recon_fasta` reconciliation |
| `-fixed_modifications <mods>` | `Carbamidomethyl (C)` | Shift residue masses; not annotated in the tag. OpenMS (Unimod) names, e.g. `'TMT6plex (K)'` |
| `-variable_modifications <mods>` | none | Add a modified alternative, written inline as `X[Name]`, e.g. `'Phospho (S)'` |
| `-usi_collection <id>` | none | Append a `usi` column naming each tag's spectrum as a Universal Spectrum Identifier in this collection (`PXDnnnnnn`, …, or `USI000000`; see Output) |
| `-keep_subsumed_tags` | off | Advanced. Write every tag to `-out` (`-keep_subsumed_tags` until 1.20). Without it a tag is left out of `-out`: a tag whose peaks are a run of another tag's that reads the same residues on them, in the same spectrum (same fragment charge, ion series and precursor hypothesis), when that tag is at least as significant, E-value <= its own (a longer tag with a worse E-value keeps the shorter one; of two identical tags the lower E-value stays). At `-tag_length 3 4 5` on PXD003531 it drops 41% of the rows and 1.3% of the PSM spectra lose their only correct tag; held out on PXD020401, 45% and 0.85% (a 5,000-spectrum sample; its truth had Carbamidomethyl fixed, but the run was blocked with N-ethylmaleimide first: on all PSM spectra 0.95%, and 0.98% with the C forms variable; see Subsumed tags). Only the `-out` rows change; the digest, label, alkylation, census tag statistics, species evidence, placements and `-qc_out` count every tag; with `-entrapment_fasta` a target tag is never left out for an entrapment-only one. At one seed length without `-extension` no tag lies in another; `off` writes every tag (see Subsumed tags) |
| `-columns <names>` | none | Extra tag TSV columns, written in this order whatever the order given (the flags `-terminus`, `-proforma`, `-res_conf` until 1.20): `terminus` appends `series` and `terminus`: which series (b or y) a tag was read off, from a terminal anchor of one of its two readings of a kind that was measured to hold, and every anchor token found (see Terminal anchors); `series` is `-` above 25 ppm or 0.02 Da and on c/z rows (not measured; `terminus` still lists their tokens); not with `-stream`. `proforma` appends a ProForma 2.0 column for each tag (see Output). `res_conf` appends per-residue confidences 0..100, N→C, space-separated (see Assembly export) |
| `-recon_out <file>` | none | Reconcile reported tags against a protein database: one row per placement with protein, peptide, position, flank agreement, localized mass gap and its interpretation (see Reconciliation). Requires `-recon_fasta` (a file or a shipped proteome's name) or `-fasta` |
| `-recon_fasta <file\|name>` | `-fasta` | Database for `-recon_out`; independent of the membership filter, so a proteome-scale reconciliation never forces the filter's per-length index build. Or a shipped proteome by its name (`-recon_proteome` until 1.20): `human`, `mouse`, `yeast` or `ecoli`, the UniProt reference proteomes of `-alkylation_proteome` (`share/FASTag/alkylation`, checked against their sha256), a file of that name in the working directory is refused as ambiguous (exit 6; give `./human` for the file); the database of `-recon_out` (and `-delta_out`, `-massgap_out`, `-recon_id_out`). Tags place on them from 8 residues (human, mouse) or 7 (yeast, ecoli): at `-tag_length 3`, give `-extension 3` or 2. A name is ignored, with a warning, without `-recon_out` and with `-shortlist_out`, `-fasta_out` or `-search_config_out` (they need a FASTA file). Decoy entries are placed like targets; without a hand-off a warning counts them (1.24; see Mass-shift survey) |
| `-recon_missed_cleavages <n>` | 1 | Missed tryptic cleavages in reconciliation windows; 2 under `-preset db_reduction` |
| `-recon_min_length <n>` | 0 | Shortest tag worth reconciling; 0 derives the chance-match floor from database size, decoys included (8 up to 54.5 M residues, 9 up to 801 M, 10 above; a warning above 8); 6 under `-preset db_reduction` |
| `-recon_localize` | off | Localize each reconciliation's mass gap to one residue of its region by the b/y fragments it shifts; appends `loc_site` (residue + 1-based protein position, the first on a tie), `loc_score` (b/y ion/charge matches) and `loc_ties` (sites sharing that score; 1 = unique) to `-recon_out`. Requires `-recon_out` |
| `-recon_loc_detail` | off | Advanced: with `-recon_localize`, also append `loc_evidence` (`loc_score` less the best score of any other site of the region; 0 on a tie or a one-residue region), `loc_sites` (every site sharing `loc_score`, `;`-separated, the first = `loc_site`) and `pep_start` (the peptide's first residue, 1-based in the protein, so `loc_site` less `pep_start` is the site's 0-based index in `peptide`, without the FASTA) to `-recon_out`. The other columns are unchanged. Requires `-recon_localize` |
| `-recon_loc_neutral_loss` | off | Advanced: with `-recon_localize`, a phosphorylation gap (+79.966 Da within `-fragment_tolerance` of the flank it is on, as the flank match: the peptide's mass for the precursor-derived flank) also counts, for a site on S or T, each b/y ion it shifts at that ion's mass less H3PO4 (97.977 Da), the loss that dominates pS/pT spectra in HCD and CID. `loc_score` and `loc_evidence` then count these ions too, so their scale differs from a run without it. The gap is judged by mass alone: sulfation (+79.957 Da) passes at a tolerance above 9.5 mDa, and a loss ion of a shifted ion sits where the water loss of the unshifted one does, which then counts for S/T sites only (a pY can lose to an S/T rival). Only the `loc_*` columns of gaps of that mass change; `-delta_out` is not affected. Development data only (see CHANGELOG); off by default. Requires `-recon_localize` |
| `-recon_id_out <file>` | none | The `-recon_out` placements as identifications: idXML, mzid or mzTab by extension (see Reconciliation). NOT FDR-controlled. Requires `-recon_out` |
| `-delta_out <file>` | none | Aggregated mass-shift histogram over reconciliations (one best placement per spectrum), with the sites the spectra's fragments determine and the Unimod and PSI-MOD entries that fit them (see Mass-shift survey). Candidates, NOT identifications, NOT FDR-controlled. Requires placements: `-recon_out`, or a shortlist output (`-shortlist_out`, `-fasta_out` or `-search_config_out`) |
| `-delta_spectra_out <file>` | none | Advanced: the `-delta_out` sample of every spectrum, one line each in input order: `spectrum` (native ID), `delta` (Da, 6 decimals), `row` (the `-delta_out` row it counts in; `-` for a bin no 1.15 row took), `interp` (`delta_interp`), `peptide`, `site` (residue) and `site_pos` (1-based in `peptide`) of the best-scoring site, written also when the gap is unlocalized (`-` when exact), `localized` (the site class as in `residues`; `-` when not fragment-localized or sequence-constrained, or exact), `loc_evidence` (site-determining ions or peaks), `evalue` (the tag's); then (1.16b) the provenance: `delta_full` (unrounded), `tag`, `protein`, `pos` (1-based tag start in `peptide`), `orientation` (`forward` y-read / `reversed` b-read), `gap_side` (`N`, `C`, `-` exact), `flank` (`precursor`: the flank is the precursor less a fragment, where a precursor isotope or charge error lands; `fragment`), `region` (1-based residues the gap may sit on), `charge` and `charge_source` (`given`, `inferred`, or `assumed` 2+ when the precursor has none), `precursor_isotope` (k of the tagged hypothesis), `loc_class` (`fragment`, `sequence`, `ambiguous`, `unlocalized`, `-`), `loc_score`, `loc_ties`, `loc_excluded` (loss satellites not counted, `strict`), `null_class` / `null_evidence` (`-delta_loc_null`), `obs_class` / `obs_detail` (the observation class, see Mass-shift survey), and the selected tag's competing placements: `n_placements`, `n_exact`, `n_gapped`, `n_peptides` (distinct, I/L folded), `tag_support` (placed tags of the spectrum agreeing with the sample: same peptide, gap within 0.05 Da), `tags_placed`, `placements` (`protein\|peptide\|pos\|f/r\|delta;...`). Candidates, NOT identifications. Requires `-delta_out` |
| `-delta_loc_min_evidence <n>` | 2 | Advanced: the lead over the best rival site (in peaks) a gap needs to be fragment-localized; below it and above 0 it is ambiguous. `1` = 1.16a |
| `-delta_loc_null <Th>` | 0 | Advanced: `-delta_spectra_out`'s `null_class`/`null_evidence`: each gapped sample is also localized on its spectrum's peaks moved by this many Th (the same peak density, no ladder), the false-localization null. `0` = off |
| `-delta_counts_out <file>` | none | Advanced: the run's survey reconciliation as `key value` TSV: MS2 read, tagged (a selected-hypothesis tag reached placement), placed, clamped, samples (exact, gapped, terminal gap), the gaps' evidence classes, precursor-flank and charge-assumed counts, observation classes, rows and their spectra, and `check_*` rows (`ok`/`FAIL`) for the sums that must hold; since 1.21.6 also the shifted samples, the run's label, composition and isotope-variant counts with the isotope parent minimum and its chance pairing, and per family and modification the spectra with that shift (`family_<name>_spectra`, `_sited`, `_n<k>`; `credit_<name>_spectra`, `_sited`), see Mass-shift survey. Requires `-delta_out` |
| `-digest_out <file>` | none | Terminal residues of the tags (ungapped, E-value ≤ 1) at P4..P1 and P1'..P4', and the protease call they support with its margin, or `no_call` with the reason (see Digest, label and mass-gap reports) |
| `-label_out <file>` | none | TMT, TMTpro and iTRAQ4 gaps at either tag end (N- and C-terminal counts pooled, each given in the description), the heavy Lys8/Arg10 shares and a label call (TMT, TMTpro/iTRAQ8, iTRAQ4, SILAC, label-free or `no_call`) |
| `-massgap_out <file>` | none | The `-delta_out` gap distribution with Cys alkylation counts, gap peaks explained as combinations of up to 3 Unimod modifications, and SILAC labels among them. Requires placements: `-recon_out`, or a shortlist output (`-shortlist_out`, `-fasta_out` or `-search_config_out`) |
| `-digest_models <file>` | shipped | Protease model table for `-digest_out` (columns `model`, `class`, `end`, `residue`, `freq`); its `background` rows win over a FASTA |
| `-digest_quality <enzyme\|auto>` | none | Experimental (1.13): append missed-cleavage and non-specific-end measurements (section `quality`) to `-digest_out` for a model of the protease table (e.g. `Trypsin`) or for the report's own call (`auto`); see doc/DESIGN-digest.md, "Digestion quality" |
| `-alkylation_out <file>` | none | Experimental: which reagent alkylated the cysteines, or none. **Needs no database**: the call is read off the C residues in the tags (the tag-only call), with the counts per C form, and `no_call` with the reason when too few spectra vote. A reagent whose C has the mass of two residues (Carbamidomethyl = C + G, Propionamide = A + C) is called from the tags when its readings exceed what the run's unmodified cysteines can give as aliases (the alias budget, default since 1.21.3); else, and always with `-alkylation_alias_needs_database`, it is only a candidate from the tags (`no_call` `alias_needs_database`, row `candidate`) and is called when the placements on a database agree. Give `-extension` for more votes (tested with `-tag_length 4 -extension 6`). With `-recon_fasta`, `-fasta` or an explicit `-alkylation_proteome` it also places single-Cys peptides on that database as a check (see Digest, label and mass-gap reports; format 2 in doc/ALKYLATION-REPORT.md) |
| `-alkylation_proteome <name\|file>` | auto | Database `-alkylation_out` checks its tag call on, when nothing else places. `auto`: `-recon_fasta` or `-fasta` when given, else **no database** (before, `auto` meant the shipped human proteome). `human`, `mouse`, `yeast`, `ecoli` name the shipped UniProt reference proteomes (release 2026_04, reviewed entries, `share/FASTag/alkylation/<name>.fasta.gz`, CC BY 4.0), or give a FASTA file (`.gz` allowed); ignored with `-recon_fasta`. The shipped proteomes need `-tag_length 8` (human, mouse) or `-tag_length 7` (yeast, ecoli): shorter tags do not place on them, and the placement call is then `no_call` with reason `tags_too_short` (the tag call is unaffected). The report's `database_release` row names the release and the FASTA's sha256, which FASTag checks the file against (doc/ALKYLATION-REPORT.md, Shipped proteomes) |
| `-alkylation_alias_needs_database` | off | Leave Carbamidomethyl and Propionamide to a database in the database-free call, as 1.21 and earlier did (`no_call` `alias_needs_database`). Without it (the default since 1.21.3) the alias budget lets the call name them: their exact aliases (C + G, A + C) need unmodified cysteines, so only the readings above 0.5 times the unmodified-C votes over the background count (preregistered held-out test passed 2026-12-05: 47 of 49 calls right; doc/ALKYLATION-REPORT.md). Changes only the `-alkylation_out` report and its log line. `-alkylation_alias_budget <kappa>` (opt-in until 1.21) was removed in 1.21.3 |
| `-alkylation_immonium_gate <rho>` | 0 (off) | Experimental, advanced, opt-in (held-out: no right call lost, one wrong call removed): a database-free reagent call needs at least rho of the form's readings whose spectrum could hold its C immonium ion to hold it (from 20 such readings; with fewer the call stands); else `no_call immonium_absent` |
| `-shortlist_out <file>` | none | Experimental (1.12): ranked protein shortlist from the tag placements on `-recon_fasta` (or `-fasta`), one row per protein with evidence (see Protein shortlist and search hand-off). A search-space reduction, NOT FDR-controlled |
| `-fasta_out <file>` | none | Experimental: reduced FASTA of the kept proteins (never decoys), then `-shortlist_background`. When it would hold no protein, neither it nor `-search_config_out` is written and FASTag exits with code 13 (1.14; before, an empty file and exit code 0) |
| `-shortlist_background <file>` | none | Proteins always written to `-fasta_out` (host proteome, contaminants), decoys left out; an entry identical to a database entry is written once, as that entry (kept even below the shortlist cut, reason `background`) |
| `-shortlist_max_evalue <f>` / `-shortlist_min_spectra <n>` | 0.1 / 2 | Advanced, provisional: E-value a tag needs for its placements to count ; spectra a protein needs to be kept. 100 / 1 under `-preset db_reduction`. For a metaproteome database use `-shortlist_max_evalue 100` (held-out PASS, doc/SHORTLIST.md) |
| `-shortlist_gapped <recipe\|on\|off>` | recipe | Let placements with a mass gap count (`on`; a gap equal to a fixed terminal label always counts as exact) or only exact ones (`off`); `recipe` is on under `-preset db_reduction`, off otherwise (a flag until 1.20) |
| `-shortlist_parsimony <none\|subset\|greedy>` | none | Drop proteins whose spectra a higher-ranked kept one has (`subset`), or keep a greedy set cover (`greedy`) |
| `-shortlist_top <n>` | 0 | Advanced: keep at most this many proteins, ties at the cut kept; 0 = no cap |
| `-shortlist_decoy_affix <list>` | `DECOY_ decoy_ rev_ REV_ reverse_ XXX_ shuffled_ random_ _DECOY _rev` | Advanced: accession prefixes and suffixes that mark a decoy entry |
| `-shortlist_force` | off | Advanced: write `-fasta_out` and `-search_config_out` although the tag ends call a non-tryptic protease |
| `-shortlist_protease <trypsin\|auto\|unspecific\|lys-c\|arg-c\|asp-n\|glu-c\|chymotrypsin\|lys-n>` | trypsin | Experimental (1.13), advanced; `auto` **passed** its held-out test (see Held-out acceptance), a named rule and `unspecific` have none: cleavage rule of the shortlist's placements and of `-search_config_out` (Sage, Comet or MSFragger). `trypsin` is 1.12 (tryptic windows, a non-tryptic run refused); `auto` takes the protease the tag ends call (trypsin when inconclusive; after 1.13.1 Asp-N is called from 21 % D at the N-terminal tag ends and an Asp-N call is exported semi-specific unless `-shortlist_specificity` is given, **not validated**: their held-out test failed on one criterion only, an empty trypsin comparison export, see Held-out acceptance; a WARN when the call is `unspecific`, whose exported search can be slower than a full search); a name or `unspecific` takes that rule. Otherwise windows are found by flank mass, only exact placements count, and a named rule the run's call contradicts is refused unless `-shortlist_force` (see doc/SHORTLIST.md) |
| `-shortlist_specificity <full\|semi\|none>` | full | Experimental (1.13), advanced; `semi` and `none` have no held-out test (the test of `-shortlist_protease auto` ran at `full`): with a `-shortlist_protease` other than trypsin, both window ends at a cleavage site (`full`), at least one (`semi`, Sage `semi_enzymatic`, Comet `num_enzyme_termini = 1`) or none; missed cleavages up to `-recon_missed_cleavages`. Not given, an Asp-N call of `-shortlist_protease auto` uses `semi` (after 1.13.1; not validated, its held-out test failed, see Held-out acceptance; on three development Asp-N runs the shortlist keeps 0.25, 0.29, 0.64 of the full search's proteins, Sage 27, 26, 5 s and 1.7, 1.7, 0.2 GB, against 0.18, 0.19, 0.57, 13, 12, 6 s and 0.3, 0.3, 0.1 GB at `full` and 0.25, 0.34, 0.66, 162, 181, 7 s and 17.9, 20.8, 0.8 GB for the unspecific export of 1.13.1); a named `asp-n` stays `full` |
| `-search_config_out <file>` | none | Experimental: a Sage configuration (JSON), Comet parameters or a complete MSFragger `fragger.params` for `-fasta_out`, or for the input database without it |
| `-search_engine <sage\|comet\|msfragger>` | sage | Engine of `-search_config_out`; `comet` is unverified against the Comet binary; `msfragger` (experimental, 1.13; first held-out test **FAILED**, second test with the shortlist recipe of doc/SHORTLIST.md **PASSED**, third test with the same recipe on 8 new runs **FAILED**, see Held-out acceptance; that recipe, with `-shortlist_max_evalue 100`, is `-preset db_reduction`, but it is not validated; until 1.20 it applied by default to every tryptic shortlist run, since 1.21 only under the preset) is checked against MSFragger 4.4.1 and needs decoys in the database: with `-fasta_out` FASTag appends reversed `rev_` decoys, without it the input database must be a target-decoy database; its `num_threads` is `-threads` (0 = every CPU) (see doc/SHORTLIST.md) |
| `-search_config_template <file>` | none | Comet only (Sage and MSFragger files are written complete): a `comet -p` file the managed keys are merged into; without it a fragment is written |
| `-search_precursor_tolerance <f>` / `-search_precursor_unit <ppm\|Da>` | -1 / ppm | Precursor tolerance written to the configuration; -1 = by engine: 10, or 20 ppm (MSFragger's own default) for msfragger (held-out test passed together with the shortlist recipe, see Held-out acceptance) |
| `-search_missed_cleavages <n>` | -1 | Missed cleavages the engine searches; -1 = by engine: `-recon_missed_cleavages` for Sage and Comet and with `-shortlist_protease` other than trypsin, 2 (MSFragger's own default) for msfragger (held-out test passed together with the shortlist recipe, see Held-out acceptance) |
| `-search_nterm_acetyl <engine\|yes\|no>` | engine | Add `Acetyl (Protein N-term)` to the variable modifications of the configuration; `engine` = only for msfragger, as in its own defaults (held-out test passed together with the shortlist recipe, see Held-out acceptance) |
| `-search_isotope_errors <n>` | -1 | Precursor isotope errors 0..n (at most 3); 0 = none; -1 = by engine: none for Sage and Comet, 0..3 for MSFragger (held-out test passed together with the shortlist recipe, see Held-out acceptance) |
| `-search_decoy_prefix <s>` | `rev_` (Sage, MSFragger) / `DECOY_` (Comet) | Prefix of the decoys the engine generates (MSFragger: the decoys FASTag appends to `-fasta_out`, or the ones the input database holds) |
| `-entrapment_fasta <file>` | none | Entrapment database (foreign species) calibrating a `q_db` column: the estimated false-match rate of the `-fasta` filter at each E-value (see q_db). Requires `-fasta` |
| `-fasta_proteins <n>` | 0 | Name up to n of the `-fasta` proteins each written tag occurs in: appends `db_proteins` (`identifier@start-end`, 1-based, `;`-separated), `db_genes` (the `GN=` of each, `-` without one) and `db_protein_count` (all proteins), in the orientation of `fasta_hit`, targets before decoys; `efwd`/`erev` rows name `-entrapment_fasta` proteins. 0 writes none. Requires `-fasta` |
| `-glyco_out <file\|auto>` | none | Flag oxonium-bearing MS2 spectra (see Glyco flag): per-spectrum oxonium report; `auto` is `<out>` with its extension replaced by `.glyco.tsv` (`-glyco` until 1.20) |
| `-glyco_min_fraction <f>` | 0.10 | With `-glyco_out`: summed oxonium intensity over base peak, the literature threshold |
| `-census_out <file\|auto>` | none | Per-spectrum census: one row per MS2 spectrum read, tagged or not, plus a run summary (see Census); `auto` is `<out>` with its extension replaced by `.census.tsv` (`-census` until 1.20) |
| `-census_summary_out <file\|auto>` | with the census: `<out>` with its extension replaced by `.census_summary.tsv` | The census run summary; it switches the census on too |
| `-census_ids <file>` | none | With the census (`-census_out`): identifications of `-in` (idXML or mzid with q-values, or see `-census_ids_accept`); adds the columns `identified` and `triage` and a `census_ids` summary section (see Census) |
| `-census_ids_fdr <f>` | 0.01 | With `-census_ids`: the q-value a target hit needs to identify its spectrum (advanced) |
| `-census_ids_accept <qvalue\|threshold\|all>` | qvalue | With `-census_ids`: which hits identify their spectrum: a target hit with a q-value at most `-census_ids_fdr`, a target hit the file marks as passing its own threshold (mzid `passThreshold`; Mascot's homology or identity threshold), or every target hit. `threshold` and `all` estimate no FDR; the summary row `ids_accept` names the rule (advanced; see Census) |
| `-census_triage_evalue <f>` | 0.01 | With `-census_ids`: the best E-value at or below which an unidentified tagged or placed spectrum is a triage candidate (advanced) |
| `-qc_monitor` | off | Append time-resolved tagging, MS2 intensity, MS1 TIC dips, acquisition gaps and reference-ion mass errors to a full QC TSV. Add `-qc_dips_out events.tsv` for TIC events with local tag yield and `-qc_dip_refs` for same-method transition filtering. The monitor sets `tic_drop_alert` for two or more retained drops or one lasting at least 120 seconds. See [QC monitoring](doc/QC-MONITOR.md) for `-qc_ms1_ref` and `-qc_ms2_ref`. |
| `-qc_no_silac` | off | Leave out the experimental SILAC call of `-qc_out`: its rows `silac` and `silac_unconfirmed` read n/a, and the second pass over the MS1 spectra it needs does not run (about 1 s per Orbitrap RAW file at 3 threads) (advanced) |
| `-qc_ms1_ref <mz>` | 0 | With `-qc_monitor`: MS1 reference m/z for the mass-error rows, for an ion expected in the run (e.g. 445.120025); 0 disables it. Without `-out` (QC-only mode) the default is 445.120025. See [QC monitoring](doc/QC-MONITOR.md) |
| `-qc_ms2_ref <mz>` | 147.112804 | With `-qc_monitor`: MS2 reference m/z for the mass-error rows (default: singly charged lysine y1); 0 disables it |
| `-qc_dips_out <file>` | none | With `-qc_monitor`: write the filtered MS1 TIC events to this TSV, one line per event with its duration, loss and the tag yield beside it (see [Filtered TIC events](doc/QC-MONITOR.md#filtered-tic-events)) |
| `-qc_dip_min_s <seconds>` | 2 | With `-qc_monitor`: the shortest TIC event kept |
| `-qc_dip_trim_pct <percent>` | 5 | With `-qc_monitor`: the share of the MS1 time span left out of event detection at each end (0 to below 50), a stand-in for the gradient's start and end |
| `-qc_dip_refs <files>` | none | With `-qc_monitor`: event TSVs (`-qc_dips_out`) of other runs on the same instrument and method, one per run, those without events included. A sustained event that recurs in them is marked as a shared transition and left out of `dip_alerts` and `tic_drop_alert` (see [Peer transitions and run alerts](doc/QC-MONITOR.md#peer-transitions-and-run-alerts)) |
| `-qc_out <file>` | none | Use `FASTag -in run.raw -qc_out run.mzQC` for [full monitoring without a tag file](doc/QC-MONITOR.md#qc-only-mode). With `-out`, the QC report covers spectra per MS level and analyser class, stated and measured resolution, precursor charges, isobaric reporter kits, tag yield and MS2 redundancy (see Run QC report). A name ending in `.mzQC` (any case) writes the metrics that have a PSI-MS term as mzQC 1.0.0 instead (see Run QC as mzQC); with an `-out_spectra` mzPeak archive in the same run the mzQC is also embedded in it as `run.mzQC` |
| `-params_out <file>` | none | Advanced (1.20.1): write the parameters this run used as an INI (TOPP ParamXML, with the FASTag version): every option's value, with the values of `-preset` filled in (and `-preset` left empty), and the data files found by default named, so that `-ini <file>` repeats the run's results. The tag table and every other output are unchanged. An INI cannot mark a value equal to the default as given: where FASTag decides by that (the automatic complement window, `-shortlist_specificity` with `-shortlist_protease auto`), give that option on the command line too. Refused with `-stream` and with the modes that tag nothing (`-probe_input`, `-dump_spectrum`, `-data_paths`, `-qc_read`, `-qc_merge`) |
| `-qc_merge <files>` | none | Combine the run QC of several runs: read these mzQC files and write `-qc_merge_out` and/or `-qc_merge_tsv`; tags nothing, needs no `-in`/`-out`; at least two runs, each once (see Reading mzQC) |
| `-qc_merge_out <file>` | none | With `-qc_merge`: one mzQC file with every run's runQuality and a setQuality with the five-number summary (min, Q1, median, Q3, max) of each single-number PSI-MS metric across the runs |
| `-qc_merge_tsv <file>` | none | With `-qc_merge`: a comparison table, one row per summarised metric, one column per run, then n, min, q1, median, q3, max |
| `-qc_read <file>` | (none) | Print the run QC of an mzQC file of one run as the `-qc_out` TSV rows its metrics give back, and exit; needs no `-in`/`-out` (advanced; the desktop app's reader for `.mzQC` reports; see Reading mzQC) |
| `-qc_psm_calibration <file>` | none | With `-qc_out`: estimate the identified MS2 from this calibration table (a table with `p_sparse` gives v2), made by `tools/psm_anchor.py` from a few searched runs of the same lab and instrument (see PSM estimate). The shipped development calibrations (`-qc_psm_estimate`, `_v2`) were removed in 1.21 |
| `-census_ids_exact` | off | 1.15.2, with `-census_ids`: a one-to-one join (native ids only, no scan fallback; refused when any reference names no MS2 spectrum of `-in`, a spectrum has two identifications, a hit has no target/decoy annotation, or the file names no run or another run). Adds `ids_exact`, `unidentified_with_psm`, `unidentified_no_psm` to the summary (advanced; see Census) |
| `-census_score` | off | 1.15.2, with the census (`-census_out`): the columns `pre_best_evalue`, `pre_best_len`, `pre_best_mean_conf`, `pre_tag_cover` (the best tag before any database filter) and `ident_score`, a frozen ranking of how likely a standard database search identifies each MS2 spectrum; every status is scored (see Census, doc/CENSUS-IDENT.md). Experimental, not validated on held-out data |
| `-census_sorted_out <file>` | none | With `-census_score`: the census rows ordered by `ident_score`, highest first (ties in input order), with a leading `ident_rank` column |
| `-census_mirror_check` | off | With the census (`-census_out`) and `-fasta`: fold a spectrum whose database-oriented tags place the same residues as mirror images (a near-palindromic stretch read as y and as b), so `res_cover` is a lower bound (`res_cover_exact` 0); the summary counts them (`mirror_folded`). Experimental, not validated on held-out data (see Census) |
| `-stream` | off | Resident single-spectrum mode: spectrum blocks on stdin, TSV rows + `#end` sentinels on stdout (see Streaming) |
| `-progress_events` | off | Emit `FASTAG_PROGRESS done=<n> total=<n>` on stderr for a progress bar |
| `-taxdb / -taxonomy_nodes / -taxonomy_names <file>` | bundled | The k-mer index and NCBI dumps for the species report (`-species_out`); give all three or none |
| `-species_out <file\|auto>` | none | Infer taxa from the tags (see Species detection): the ranked-taxa report; `auto` is `<out>` with its extension replaced by `.species.tsv` (`-species` until 1.20) |
| `-species_rank <rank>` | genus | NCBI rank to report (genus, family, …) |
| `-species_min_length <n>` | 0 | Ignore tags shorter than this for taxonomy; values below the index k (including 0) use k |
| `-species_use_gapped` | off | Let gapped tags contribute taxonomic evidence (see Species detection) |
| `-species_deconvolve` | off | Correct taxon counts for sequence shared between taxa |
| `-species_call <mode>` | none | `decoy`: call each reported taxon present, no_call or not_detected on the spectra it explains alone, against a decoy-tag null; appends 7 columns (see Species detection). |
| `-species_call_params <file>` | `species_call.tsv` in the taxonomy dir | With `-species_call decoy`: the decision parameters (alpha, tau, n_min) |
| `-species_orientation <mode>` | forward | `both`: also look each tag up reversed (a tag read from b ions is written reversed); one informative reading is used as it is, two are intersected, two without a common taxon skip the tag. Independent of `-db_orientation` (which applies to `-fasta` and `-recon_fasta`). The analytic `log_pvalue` and `qvalue` columns are NA under `both`, also with `-species_call decoy`; the decoy-based value is its `decoy_qvalue` (not calibrated in 1.12.0; see `-species_call`) |
| `-subsample <n\|N%>` | all | Tag only a random subset: a count of spectra (`5000`) or a share (`10%`, at most `100%`); empty or 0 = all (`-subsample_spectra` and `-subsample_fraction` until 1.20) |
| `-subsample_seed <n>` | 1 | Seed for the `-subsample` selection |
| `-acquisition_check <refuse\|warn\|off>` | refuse | Refuse raw DIA input with exit code 11, tag it anyway with a warning, or skip the check. The 1.12 rule failed its release test E7-03 (8 of 202 DDA-labelled files refused, all Astral DIA runs filed as DDA; Orbitrap DIA refused 7/12); the revised 1.13 rule passed a second held-out test on Thermo files: 0 of 58 non-DIA and 35 of 37 DIA files refused; a third test on Astral, timsTOF and SCIEX files refused 0 of 75 non-DIA and 60 of 60 DIA files, inconclusive with no criterion failed (only 3 Astral DDA files, no closed-window DIA file); a fourth refused 0 of 86 non-DIA (12 Astral DDA) and 70 of 71 DIA files, inconclusive with no criterion failed (1 closed-window DIA file, minimum 5; see Raw DIA input is refused) |
| `-acquisition_probe_spectra <n>` | 4000 | MS2 spectra the acquisition check reads, metadata only, reading at most ten times as many spectra in all (advanced) |
| `-pick_profile <legacy\|off>` | legacy | Centroid profile MS2 (MS:1000128) with OpenMS `PeakPickerHiRes` before tagging: `legacy` on mzPeak input only (as 1.11), `off` never. Centroided MS2 are never re-picked. `-out_spectra` writes the spectra as they were tagged. Not with `-stream`. |
| `-ion_series <by\|cz\|auto>` | by | Ion series the MS2 spectra are read as: `by` (b/y ions, as 1.11), `cz` (c/z• ions of ETD/ECD, every spectrum), `auto` (c/z• for spectra whose activation is ETD or ECD, b/y for all others, hybrid EThcD/ETciD included, with a warning). Under `cz`, and under `auto` when the run has electron-activated spectra, the tag TSV gains a last `ion_series` column and the census a `best_ion_series` column (see Ion series). Not with `-stream`. Opt-in: on held-out Orbitrap ETD spectra `auto` gave 82.2% correct rank-1 tags against 0.9% under `by` (verdict inconclusive, see Validation) |
| `-ion_series_hybrid <by\|both>` | by | 1.13, under `-ion_series auto` only: how hybrid EThcD/ETciD spectra are read. `by` is `auto` as in 1.12 (b/y ions, with the `Hybrid activation:` warning); `both` tags each hybrid spectrum of an mzML or Thermo .raw input twice, as b/y and as c/z• ions, multiplies every E-value by 2 and merges the two passes' rows by E-value under one `-max_tags` cap; each row keeps its `ion_series` and every per-row consumer reads its offsets from it; the species report and `-alkylation_out` count b/y rows only. The precursor hypotheses, `-check_header_charge`, the `-complement_window auto` probe and the census diagnostics (`n_kept`, `n_edges`, `n_compl`) still read a hybrid spectrum as b/y; `-dump_spectrum` takes the union of its b/y and c/z• preparations (doc/HYBRID-IONS.md). Ignored with a warning under other modes; not with `-stream`. Experimental; **passed** its held-out test (see Held-out acceptance) |
| `-complement_window <w>` | context | The complement partner's window (`-complement_tolerance`, `-complement_tol_factor` and `-complement_tolerance_unit` until 1.20): `<x>Da` a fixed window (0.02 Da, as 1.11); `<k>fragment` is k x (the fragment tolerance at the peak + at its partner); `auto[:<x>Da]` measures it on the run from the complement pairs of high-confidence tags (see doc/COMPLEMENT-TOLERANCE.md) and never sets a window narrower than `<x>` (default 0.02 Da), which is also the fallback when the probe finds too few pairs. The window in force is logged and recorded in `-out_spectra` (mzML) and the `-census_out`/`-alkylation_out` run rows. `auto` is **validated**: its third held-out test passed (+3.31 points of correct rank-1 tags on ion trap, timsTOF not worse; see Validation); the first, with an earlier estimator, failed and the second was inconclusive. Empty (the default): 0.02 Da, `auto` when `-fragment_tolerance_unit Da` (since 1.15.5; not under `-stream` or with mzPeak input), and under the per-analyser tolerance the ion-trap window measured on the ion-trap probe. `auto` not with `-stream` or mzPeak input |
| `-unknown_charge <assume2\|enumerate>` | assume2 | How a precursor without a charge is tagged: `assume2` as 2+ (as 1.11); `enumerate` at each listed possible charge (MS:1000633, MGF `2+ and 3+`), else at every charge `-charge_min`..`-charge_max`. Every charge tagged is a listed possible charge, else one of `-charge_min`..`-charge_max`. A header charge is never replaced (`-check_header_charge both`, 1.13, can add a second charge). A spectrum tagged under H hypotheses has every E-value multiplied by H before `-max_evalue` and `-max_tags`; its rows are merged by E-value. The reports that aggregate over spectra (digest, label, massgap, delta, species, shortlist, census) read the rows of one selected hypothesis, chosen from the charge evidence, never from the E-values. `infer` failed its held-out test and was removed in 1.21 (its call stays in `-check_header_charge`); not with `-stream` |
| `-charge_min <n>` / `-charge_max <n>` | 2 / 4 | The charges `enumerate` and `-check_header_charge` try (1-8); `-charge_min 1` enables the header check's 1+ test |
| `-precursor_isotope_errors <k> ...` | 0 | Precursor isotope offsets (-1..3) to consider, for every precursor: the neutral mass is lowered by k x 1.00336 Da, and each charge is tagged at the offset its complement pairs support best. Needs a fragment tolerance below 0.05 Da (or the ppm equivalent at m/z 1000); refused otherwise (advanced) |
| `-check_header_charge <off\|warn\|both>` | off | 1.13, experimental (held-out test passed, about one flag in three wrong; see Validation). Check every precursor charge the file gives. The evidence is the isotope spacing of the precursor in the preceding MS1 scan (mzML only) and, where that gives no charge, the complement pairs (the charge-inference call over `-charge_min`..`-charge_max` plus the header charge, with 1+/(z-1)+ pairs for z >= 3). `warn` counts and reports agreements and disagreements and tags as before (every other output unchanged); `both` tags a disagreeing spectrum under its header charge and under the charge the check found (TSV `charge_src` `check_call`, with the four hypothesis columns; the header charge stays the selected one, and the E-values of such a spectrum are doubled). A disagreement needs evidence against the header: the MS1 spacing gives another charge and the header's own isotope peak is missing, the call's complement-pair excess beats the header's by 6 (fixed since 1.21), or the 1+ test. One summary line per run; the census summary gains `check_header_charge` and `header_charge_*` run rows. Not with `-stream` (see doc/HEADER-CHARGE-CHECK.md) |
| `-check_header_out <file>` | (none) | With `-check_header_charge`: one row per header-charged MS2 spectrum (header charge, call, evidence, verdict, the charge tagged) |
| `-probe_input <file>` | (none) | Print the metadata of a spectra file (or a FASTA alone) as JSON lines and exit; writes no file, needs no `-in`/`-out`; a `.mzML.gz` or `.mgf.gz` is decompressed only as far as the spectra it reads; a Thermo `.raw` or timsTOF `.d` is answered `"status":"not_probed"`, one that is no such run exits 3, one this build cannot read exits 6 (advanced; see Probe and spectrum dump) |
| `-dump_spectrum <nativeId>` | (none) | Print the peaks FASTag tags of one spectrum of `-in` as JSON lines and exit; writes no file (advanced; see Probe and spectrum dump) |
| `-data_paths` | off | Print the folders this FASTag reads its shipped data from, the shipped proteomes present and what `-alkylation_proteome auto` reads without a database, as one JSON line, and exit; needs no `-in`/`-out` (advanced; the desktop app's capability check; see Probe and spectrum dump) |

A report is on when its path is given (since 1.21; until 1.20 the flags `-glyco`, `-species` and `-census`
switched them on): the `-glyco_*` options are read only with `-glyco_out`, the `-census_*` options only with
`-census_out` or `-census_summary_out`, and the `-taxdb`, `-taxonomy_*` and `-species_*` options only with
`-species_out`; otherwise they are ignored with a warning. `auto` names the default path, which replaces the
extension of `-out`:
`-out run.tags.tsv` gives `run.tags.species.tsv` and `run.tags.glyco.tsv` (a dot
in a directory name is not an extension; without one, the suffix is appended).

Plus the standard OpenMS TOPP options: `-threads <n>` (parallelism — the
core performance lever; **defaults to 0, which means half the logical cores**,
so a run leaves the machine usable — pass `-threads <n>` to choose), `-ini
<file>` / `-write_ini <file>` (parameter files), `-log <file>`, `-no_progress`,
`--help` / `--helphelp`. With `-ini`, the file's `threads` value applies (1 if it
has none) unless `-threads` is also given on the command line. `--help` shows
OpenMS's generic text for `-threads` ("0 = all available cores"); FASTag uses
half.

### Removed options

An option or value that a release removed stops the run before anything is read or written, with exit code 6 and
one line per removed name, on the command line and in an `-ini` file (INI, CTD or JSON):

```
Error: -label_discovery_out was removed in 1.21 (no effect since 1.14: failed its held-out test); no replacement.
Error: -ion_series ax was removed in 1.21 (no effect since 1.14: failed its held-out test); use -ion_series by.
Error: 2 options were removed; see the CHANGELOG, "Removed". Nothing was run.
```

Every removed name of the file is listed at once, so an old INI is fixed in one pass: delete the lines named, or
replace them as the message says. The exceptions: `-alkylation_alias_budget` at its 1.21 default `0.0` (1.21.3),
`-gap_groups` at `false` (1.22.0), and `-delta_loc_model` at `strict` (1.29.0) in an INI or CTD file are ignored with a one-line warning each
instead (column `ini_at_default` of the list), so an INI written by 1.21 or later still loads; any other value, a JSON INI
and the command line still stop the run. FASTag never rewrites a file or a command line. The list is
`data/cli/removed-options.tsv` (name, removed value, replacement, release, reason); the app maps saved settings,
presets, imported INI files and History re-runs by the same list and says in one line what it changed. The
CHANGELOG's "Removed" sections list the same names.

### Exit codes

| Code | Name | When FASTag returns it |
|---|---|---|
| 0 | EXECUTION_OK | Success |
| 2 | INPUT_FILE_NOT_READABLE | The input cannot be opened or read, or (1.26) it changed while FASTag read it: another file took its name, or it was written to ("Input '...' changed while FASTag was reading it") |
| 3 | INPUT_FILE_CORRUPT | The input cannot be decoded (a `.raw` also when the .NET runtime fails to start; a truncated or damaged `.mzML.gz` or `.mgf.gz`; for `-probe_input`, a `.raw` or `.d` that is no Thermo or timsTOF run), the `-digest_models` table or a shipped digest table is invalid, or the species index or taxonomy cannot be loaded |
| 4 | INPUT_FILE_EMPTY | The `-fasta` or `-entrapment_fasta` file has no usable sequence, or an MGF input has no `BEGIN IONS` block |
| 5 | CANNOT_WRITE_OUTPUT_FILE | An output cannot be written, for example because the disk is full |
| 6 | ILLEGAL_PARAMETERS | A removed option or value is given (see Removed options), options conflict, a value is out of range, or the input is not mzML, mzPeak or MGF (or is compressed other than as `.mzML.gz` or `.mgf.gz`), or is a `.raw` and the build has no Thermo support, or (1.24) its Thermo reader's managed files or .NET runtime are missing ("this build cannot read Thermo .raw files: ..."); `-probe_input` on a `.raw` or `.d` the build cannot read |
| 11 | INCOMPATIBLE_INPUT_DATA | The input is raw DIA (see Raw DIA input is refused; stderr carries a `FASTAG_REFUSED` line); `-out_spectra` is `.mzpeak` but the MS2 spectra carry ion mobility per peak (write `.mzML` instead); or the `-census_ids` file cannot be joined to the run (see below) |
| 13 | UNEXPECTED_RESULT | See below |

The OpenMS framework returns its own codes before FASTag starts, for example 1
for an input file that does not exist.

Outputs are renamed onto their names only on exit code 0 (see Output). Since
1.16.6 every other exit code keeps none of the run's files and leaves the
earlier ones as they were, including the runs below that used to keep the
files they wrote (13, 11 after the run, 6 for a refused hand-off) or to remove
a stale `-out_spectra`, `-fasta_out` or `-search_config_out`.

Code 11 from `-census_ids` (see Census) has two paths. Before any output, when the
file cannot be read, when no hit in the identification file carries a q-value, when identifications with hits
have no `spectrum_reference`, or when the file names more than one run. After the
run, when more than 50 % of the file's spectrum references match no spectrum
read (up to 1.16.5 every other output was kept).

Code 13 covers four runs that fail after the spectra were read:

- `-fasta_out` when the reduced FASTA would hold no protein (no protein
  reaches `-shortlist_min_spectra` and there is no `-shortlist_background`).
  Neither it nor `-search_config_out` is written (1.14; before, an empty
  FASTA and exit code 0); 1.14 to 1.16.5 also removed the files an earlier run
  left there and kept the other outputs.
- `-out_spectra` when no spectrum carried a reported tag. The spectra file is
  not written (up to 1.16.5 the tag TSV and the reports were kept and a stale
  spectra file removed).
- An input with spectra but no MS2 spectrum FASTag can tag, although some of
  them are MS2 (without peaks or a precursor) or carry a precursor: the run's
  MS/MS was not read (before 1.16 every SCIEX MS Data Converter mzML read as
  MS1 this way, with exit code 0). The error names the counts (up to 1.16.5
  the outputs, without tags, were kept). A run with no MS2 level and no precursor at all
  is MS1-only: FASTag warns and exits with 0.
- `-entrapment_fasta` whose key space lies entirely inside the target's (up
  to 1.16.5 the tag TSV, `-recon_out` and `-glyco_out` were kept, the tag TSV
  without a `q_db` column). Choose a more distant entrapment proteome (see
  q_db).

## Output

**How outputs are written (1.16.6).** A run writes every output to a hidden
temporary file in the output's folder, `.<name>.fastag-tmp-<pid>-<random><ext>`,
and renames it onto its name only when the whole run has succeeded (exit code
0). Until then the files an earlier run left at those names are not touched,
so a run that fails (any non-zero exit code), is interrupted (Ctrl-C, SIGTERM,
SIGHUP; on Windows Ctrl-C, Ctrl-Break or closing the console) or crashes
leaves the earlier results as they were and removes its temporary files. At
the end the files are flushed to the disk and renamed in a fixed order, the
tag table (`-out`) last; each earlier file is kept as a hard-link backup
(`.<name>.fastag-bak-…`) until every rename has succeeded. When one fails, or
a signal arrives meanwhile, the outputs already renamed are put back, and
FASTag exits with 5 (or ends by the signal). This covers every file option,
the census files, `-write_ini` and the tool descriptions; a file that names
another output names its final path (`-search_config_out` names `-fasta_out`).
The log explains a failure. Limits: a rename gives the name a new file, so its
permission bits are kept but not its owner, and another hard link to the earlier
file keeps the old content; a device or FIFO (`/dev/null`) is written
directly; in a folder that takes no new file (read-only, with a writable
output in it) the output cannot be written and the run fails with 5;
`-stream` writes stdout and is not affected; `-log` is appended to as it goes
(a log of a failed run is kept on purpose). The desktop app's Cancel and
"Cancel run and quit" send SIGTERM first on macOS and Linux, so the run rolls
back as above, and kill it only when it has not ended after 10 s. On Windows
(1.16.8), where no SIGTERM can be sent, the app sets a stop event of the run's
own instead (named in `FASTAG_STOP_EVENT`), on which FASTag does what it does
on SIGTERM: before its renames it stops at once with exit code 143 ("Stopped
on request" in the log); during them it puts the earlier files back and ends
with 143 (or, past its commit's last check, finishes); a run whose commit has
completed ends with 0 (unless its teardown outlasts the app's limits below,
when the app's kill records it as cancelled). The app ends it only when it has not ended after 10 s,
or 60 s once FASTag has said it is stopping (a rollback on a slow share), and
at once a FASTag that does not watch the event yet (it is still loading, long
before any commit). The app runs only the FASTag of its own version. A kill that
cannot be caught (SIGKILL, `TerminateProcess`) leaves the hidden
temporary files but no changed earlier output, unless it lands inside the
final renames (milliseconds), when some outputs may be new and the backups of
the others remain. The temporary files can be removed once no FASTag process
with that pid runs. On Windows, a temporary file still open when Ctrl-C
arrives cannot be deleted (Windows deletes no open file) and is left the same
way.

**TMT6/10 artifact filtering** (`-tmt_pseudo_filter`, `-tmt_reporter_filter`; experimental since 1.13.2) was
removed in 1.21: it was never held-out tested (on two TMT projects rank-1 accuracy rose from 82.20 % to 82.72 %;
[benchmark](bench/results/tmt-ga-2026-11-11/report.html)).

One TSV row per tag: `spectrum` (native ID; `index=<k>`, the 0-based block,
for MGF), `tag` (sequence), `length`,
`charge` (fragment charge), `nterm_mass` / `cterm_mass` (flanking masses,
4-decimal precision), `extended` / `gapped` (flags), `evalue`, `min_conf` /
`mean_conf` (per-residue confidence, see below), and `fasta_hit`. The
`fasta_hit` column is always written: `-` without `-fasta`; with `-fasta`, only
matching tags are written, as `fwd` / `rev`, plus `efwd` / `erev` for
entrapment-only matches under `-entrapment_fasta`. The `evalue` of a gapped row
is the ranking value, E × `-gap_penalty`, so it can exceed `-max_evalue`; divide
by the penalty for the raw E-value.

**Database proteins** (`-fasta_proteins <n>`, 1.16). Three columns after the
other optional ones (`q_db` stays last) say where each written tag lies in the
`-fasta` database: `db_proteins`, the first n proteins as
`identifier@start-end` (1-based residue positions of the database match,
`;`-separated; a match through an isobaric respelling such as N for GG spans
one residue more), `db_genes`, the `GN=` value of each (`-` where the header has
none), and `db_protein_count`, the number of distinct proteins in all. Only
occurrences in the orientation `fasta_hit` names count: a `fwd` row lists
proteins holding the tag as written, a `rev` row proteins holding it reversed.
Each protein is listed once, at its first occurrence; target proteins come
before decoys (`rev_`, `DECOY_` and the other `-shortlist_decoy_affix`
defaults), each in database order. `efwd`/`erev` rows name proteins of the
`-entrapment_fasta`. The positions come from a suffix-array index over the
database (about 6.25 bytes per residue, shared with `-recon_out` when it reads the
same `-fasta`). Without the option `-out` is unchanged; the FASTag GUI sets it to
3 whenever a FASTA is given. A protein is named by its identifier only: when
entries of the database repeat an identifier, the run warns once (the count and
the first one), and a position in such an identifier may be in any of its
entries (the GUI does not align it).

With a non-default `-unknown_charge` or `-precursor_isotope_errors` (1.12), or `-check_header_charge both` (1.13), four columns
follow the optional ones: `prec_charge` (the precursor charge the row was
tagged at), `charge_src` (`header`, `possible`, `inferred`, `ambiguous`,
`assumed`, `enumerated`, or `check_call` under `-check_header_charge both`), `iso_offset` (k) and `selected` (1 when the row's
hypothesis feeds the aggregating reports). `-recon_out` and `-recon_id_out`
keep every row at its hypothesis' charge.

**Ion series** (`-ion_series`, 1.12). Under the default `by` the flanks follow
the y-ion convention above: `nterm_mass` + tag residues + `cterm_mass` + H2O =
the precursor's neutral mass, and a tag read off the b ions appears reversed
with one water moved between its flanks. A tag read as c/z• ions (`cz`, or
`auto` on ETD/ECD spectra; `ion_series` = `cz`) uses the same residue-sum
convention for forward reads (the low peak a z• ion), and a reversed read (the
low peak a c ion) carries the offset offC - offN = (H2O - NH2) - NH3 =
-15.0347 Da instead of +H2O: N-side residues = `cterm_mass` - 15.0347, C-side
residues = `nterm_mass` + 15.0347. Under c/z• the complement partner of a peak
is the one whose neutral masses sum to M + H, and peaks at the unreacted
precursor and its charge-reduced species (with their isotope and
hydrogen-transfer forms) are dropped before tagging. Under c/z• a peak that
deisotoping moves to the 1+ scale above the precursor cut (neutral mass +
proton + 1.5 Da) is dropped as well (1.13, issue T25): it cannot be a fragment
of this precursor (doc/CZ-PRECURSOR-CUT.md). b/y tagging keeps the 1.12
behaviour. `-recon_*`, `-digest_out`,
`-label_out`, `-massgap_out`, `-delta_out` and the census take the offset from
each tag; the species report counts b/y tags only and reports how many c/z• rows it
left out. Hybrid EThcD/ETciD spectra are read as b/y under `auto`; with
`-ion_series_hybrid both` (1.13, experimental; passed its held-out test, see Held-out acceptance) they are tagged twice, as b/y
and as c/z•, and the rows of both passes are merged by E-value, each with its
own `ion_series`; the precursor hypotheses, `-check_header_charge`, the complement-tolerance probe
and the census diagnostics still read them as b/y, `-dump_spectrum` takes the union of
both preparations (doc/HYBRID-IONS.md). The a/x reading
(1.13, `-ion_series ax` and `-ion_series_photo`) was removed in 1.14: it failed its held-out test (see
Held-out acceptance).
`-ion_series auto` on a run without electron activation writes exactly what
`by` writes. `auto` reads the activation of mzML and Thermo .raw input (the
precursor's activation methods, else the Thermo filter string), not of MGF or
mzPeak input: MGF and mzPeak
spectra are read as b/y (an electron-activated spectrum such a reader delivers
is counted in a warning), so a c/z row always comes with the `ion_series`
column. With `-unknown_charge enumerate` a spectrum read as c/z• takes
its charge and isotope evidence from c/z• pairs, and its charge-reduced
precursor species do not count as fragments.

**Tag confidence.** The `evalue` is the primary, validated confidence — lower is
better, and on real identifications (PXD000001) it separates correct from
incorrect tags by roughly 400x in the median, with the best-E-value tag per
spectrum correct ~88% of the time. `min_conf` and `mean_conf` (both in [0,1],
higher better) score each residue's own support — m/z fit times endpoint peak
intensity — so `min_conf` localises the residue most likely wrong, which the
single E-value cannot; correct tags carry a markedly higher `min_conf` than
incorrect ones (~0.45 vs ~0.17 median). A calibrated per-tag *q-value/FDR* is
deliberately **not** emitted: a defensible null has to reproduce the chimeric
false tags real spectra generate, which a single-spectrum decoy does not.

**ProForma.** `-columns proforma` appends a
[ProForma 2.0](https://github.com/HUPO-PSI/ProForma) column so downstream tools
can consume a tag without a bespoke parser. Each tag renders as
`<[fixed-mods]>[+nterm]-RESIDUES-[+cterm]`: the flanks as terminal mass tags
(ProForma has no dedicated "mass gap of unknown sequence at a terminus"), fixed
residue modifications as a global prefix (`<[Carbamidomethyl]@C>`; a terminal
fixed modification is in the flanking masses and not in the prefix), and the I/L residue
as `J` because FASTag folds I onto L and cannot tell them apart. Off by default;
the TSV schema is unchanged unless asked for.

**USI.** `-usi_collection <id>` appends a `usi` column,
`mzspec:<id>:<run>:<indexType>:<indexNumber>`
([HUPO-PSI USI 1.0](https://github.com/HUPO-PSI/usi)), with `<run>` the input
file name without its extension, or, for MGF, **with** it (`run.mgf`: USI lets
the msRun carry the extension, and an MGF index points into the peak list, not
the raw run). `<id>` is one of the identifiers USI permits
(`PXDnnnnnn`, `MSVnnnnnnnnn`, `RPXDnnnnnn`, `RMSVnnnnnnnnn`, `PXLnnnnnn`), or
`USI000000` until the dataset has one. The spectrum is named by `scan:<n>` for
Thermo and scan-number IDs, `nativeId:<a,b,…>` for the other vendor formats,
and otherwise `index:<n>`, its 0-based position in the input. An MGF block is
`scan:<n>` when its `SCANS=` is one number, and otherwise `index:<k>`.

### Report schemas

Tab-separated, one header line. The reports not listed here document their format
where they are described (Census, Species detection, Digest, label and mass-gap
reports, doc/SHORTLIST.md, doc/ALKYLATION-REPORT.md).

**`-recon_out`** (see Reconciliation and mass shifts): one row per placement of a
reported tag on the database.

| Column | Meaning |
|---|---|
| `spectrum` | native ID, as in the tag TSV |
| `tag` | the tag, as in the tag TSV |
| `protein` | identifier of the database entry: the first word of its FASTA header (tabs replaced by spaces) |
| `peptide` | the tryptic window the tag lies in, in the database's spelling |
| `pos` | 0-based index in `peptide` where the tag starts |
| `reversed` | 1 when the tag matched read C to N (a b-ion reading), else 0 |
| `nterm_match` / `cterm_match` | 1 when that flanking mass agrees with the window; both 1 = exact placement |
| `delta_mass` | spectrum flank minus database flank on the side that disagrees, Da, 4 decimals; `0.0000` when exact |
| `region` | `lo-hi`, the 0-based inclusive residue range of `peptide` the gap lies in; empty when exact |
| `delta_interp` | `mod:Name@X`, `sub:X->Y` or `?`; empty when exact. A modification is judged at the fragment tolerance in ppm of the flank the gap is on, a substitution at 5 ppm of that flank |
| `loc_site`, `loc_score`, `loc_ties` | only with `-recon_localize`: best site (residue + 1-based protein position), its b/y ion matches, sites sharing that score; empty when not localized |
| `loc_evidence`, `loc_sites` | only with `-recon_loc_detail`: the best site's lead over the best other site of the region in b/y ion matches (the site-determining evidence; 0 on a tie or when the region is one residue), and every site sharing `loc_score` (residue + 1-based protein position, `;`-separated, `loc_site` first); empty when not localized. With `-recon_loc_neutral_loss` a phosphorylation gap's counts include its H3PO4-loss ions |
| `pep_start` | only with `-recon_loc_detail` (after `loc_sites`, every row): 1-based position of the peptide's first residue in the protein; `loc_site` less `pep_start` is the site's 0-based index in `peptide`, the scale of `pos` and `region`. Like `loc_site` it counts the protein's letters only (a `*` or other non-letter in the FASTA sequence is skipped). A peptide that lies in several proteins, or twice in one, gives one row per occurrence, each with that occurrence's `protein`, `peptide` spelling (I/L as in that protein) and `pep_start` |

**`-delta_out`**: one row per mass-gap peak, in increasing `delta`.

| Column | Meaning |
|---|---|
| `delta` | the row's most populated 0.0005 Da bin, Da, 4 decimals; the row holds the bins within 0.004 Da of it not taken by a more populated row |
| `spectra` | spectra in the row (each spectrum counts once, by its best tag's smallest-\|delta\| placement; the rows sum to the sampled spectra) |
| `top_interps` | up to three `interpretation:count` pairs separated by `;`, most frequent first; `-` when none |
| `localized` | spectra whose gap the fragments place on one site class (the sum of `residues`) |
| `residues` | `site:count` pairs separated by `,`, most frequent first (ties by name), localized spectra only: a residue (`K`), or a terminal-ambiguous site (`N-term\|K`, `C-term\|R`, `Protein N-term\|M`, `Protein C-term\|L`); `-` when none |
| `unlocalized` | spectra with a gap and no site-determining evidence (no fragment tells the chosen site from another, or a tie); exact placements count in neither column |
| `unimod` | Unimod entries within 10 ppm (of the row's median peptide mass) of `delta` on a site of `residues`, at most 5, by the localized spectra on their sites (most first), then by mass error: `Name@Site/Site(error)`, sites most-supported first, e.g. `Oxidation@M/W(+0.4ppm)`, `Acetyl@Protein N-term/K(-1.2ppm)`, `Gln->pyro-Glu@N-term Q(…)`; `[-Fixed]` marks an entry that replaces the residue's fixed modification (below); `-` when none. Since 1.15.5 a two-modification reading that fits the localized site comes first when the best Unimod name does not explain the site's residue (on a protein N-terminal Met, `Oxidation+Acetyl@…` before `Carboxymethyl@N-term`) |
| `psimod` | the same for PSI-MOD terms, ranked the same way: `MOD:accession name@Site(error)`; generic and abstract terms left out (see Mass-shift survey) |
| `isotope_error` | `13C+1(error)` or `13C+2(error)` when `delta` is within 10 ppm of 1 or 2 x 1.00336 Da, at least half of the row's gaps are on the precursor-derived flank and no better residue-specific name fits (below); `-` otherwise |
| `fragment_localized` | (1.16b) localized spectra whose site the fragments chose with at least `-delta_loc_min_evidence` site-determining evidence |
| `sequence_constrained` | localized spectra whose gap region is one residue: the placement, not a fragment, puts the gap there (`fragment_localized` + `sequence_constrained` = `localized`) |
| `ambiguous` | unlocalized spectra with some site-determining evidence, below `-delta_loc_min_evidence` |
| `precursor_flank` | spectra whose gap is on the precursor-derived flank (where a precursor isotope or charge error lands) |
| `charge_assumed` | spectra whose precursor had no charge and was tagged as 2+; report rows with and without them |
| `class` | the observation classes of the row's gaps, `class:count`, most frequent first (three at most): `extension`, `truncation`, `adduct`, `isotope`, `loss`, `fixed_loss`, `fixed_replacement`, `terminal`, `residue`, `substitution`, `unknown` (see Mass-shift survey) |
| `isobars` | the exact isobars of the row's best name, `=`-separated (`Oxidation=Ala->Ser=Phe->Tyr`); `-` when it has none. Mass cannot choose among them |
| `composition` | (1.21.6) the modifications of `-massgap_out`'s list, with the run's label, whose summed mass is within the name tolerance of `delta`, written as `-massgap_out` writes them (`Phospho + Phospho + TMT6plex`); mass only, sites not checked. Several readings separated by `;` are ambiguous (a reading with other modifications fits better than the one the priors prefer: `Phospho + TMT6plex;Sulfo + TMT6plex`). `-` for an isotope-variant row, under 0.5 Da, or when none fits (see Combined shifts) |
| `composition_error` | (1.21.6) `delta` less the composition's mass, in ppm of the row's median peptide mass; `-` without a composition |
| `family` | (1.21.6) the family the row's spectra count in: the one modification of the composition, taken n times (`Phospho` for Phospho, 2 x Phospho, TMT6plex + Phospho ...), or the label for a label-only row (`TMT6plex`); an isotope variant carries its parent's; `-` for an ambiguous or mixed composition (two different modifications) or none |
| `isotope_of` | (1.21.6) a 13C isotope variant: its parent row and the number of 13C, `309.1320:13C+1`; `-` otherwise |
| `isotope_spectra` | (1.21.6) the spectra of the row's isotope variants, which count with it; `0` otherwise |

These columns are candidates, not identifications: nothing in them is
FDR-controlled. See Mass-shift survey.

**`-glyco_out`** (see Glyco flag): one row per processed MS2 spectrum.

| Column | Meaning |
|---|---|
| `spectrum` | native ID |
| `n_oxonium` | distinct oxonium ions matched; a HexNAc fragment (126.055 to 186.076) only with HexNAc 204.087 |
| `oxonium_frac` | their summed intensity over the base peak, 3 decimals |
| `glyco` | 1 when `n_oxonium` >= 2 and `oxonium_frac` >= `-glyco_min_fraction`, else 0 |
| `ions` | names of the counted ions, separated by `;` (e.g. `HexNAc;NeuAc-H2O`) |

**`-check_header_out`**: one row per MS2 spectrum with a header charge, in input
order; the 18 columns are described in
[doc/HEADER-CHARGE-CHECK.md](doc/HEADER-CHARGE-CHECK.md): `index`, `native_id`,
`precursor_mz`, `header_charge`, `call_charge`, `call_src`, `basis`, `runner_up`,
`header_excess`, `call_excess`, `header_ruled_out`, `header_peaks_above`,
`ms1_charge`, `ms1_peaks`, `flag_basis`, `flag_charge`, `verdict` (`agree`,
`disagree`, `ambiguous`, `nocall`) and `tagged_charge`.

## Reconciliation and mass shifts

`-recon_out` places every reported tag onto tryptic windows of a protein
database by its flanking masses and interprets the mass gap as a modification or
substitution (after TagRecon, Dasari 2010), running on a
per-run suffix-array index over the whole proteome (~6.25 bytes per database
residue: ~75 MB and ~1.4 s to build on one thread for the human reference
proteome, ~0.15 s on 64; isobaric collapse and I/L folding applied identically
to the membership filter). Each row carries the protein, the
peptide window in its original database spelling, the position, which flank
matched, and — when exactly one flank disagrees — the localized mass gap with
a best-effort interpretation (`mod:Name@X`, `sub:X->Y`, or `?`).

A database above 4 GiB of text (its residues plus one separator per protein:
4,294,967,295 characters) is indexed in parts of whole proteins, with the same
results as one index while that index stays within its per-tag search budget
(only a pathological set of collapse rules exhausts it; then the parts can
find more occurrences); below that it is one index, as before. Memory grows with
the database: on Linux a run on the UniProt bacteria database of 2016 (3.38
billion residues, one part) peaked at 29.5 GB (27.5 GiB), the database read
included. Give such a database as `-recon_fasta`: the membership filter of
`-fasta` refuses it (about 4 GB projected). Every mass taken from the database
(flanks, peptide masses, fragment ladders) is summed from the residues of its
own window, so it does not depend on where the protein lies in the database:
the same placement gives the same masses, to the last bit, in a small database
and at the end of a large one.

`-recon_id_out` writes the same placements through OpenMS's idXML, mzIdentML
or mzTab writer (by extension), so identification tooling can read them. A
hit is one placement: the unmodified database window (fixed residue
modifications only; a terminal one stays in the mass gap) with every protein
and position it occurs at (rows differing only in protein are one hit), the
spectrum's native ID, precursor m/z and charge, and the tag's E-value as
score (lower is better). The mass gap and the other row fields travel as
metadata, never as a localized modification. The run names FASTag as search
engine and is marked `FDR_controlled = false`. An mzid needs at least one
placement; without any, the file is written empty (0 bytes).

`-delta_out` aggregates those gaps into a histogram, counting each spectrum
once (its best tag's smallest-|delta| placement) so fifty correlated tags
cannot flood a bin; placements whose mismatched-side flank was clamped to zero
are excluded and counted. **Read the histogram as candidates**: localization is
region-level, nothing here is FDR-controlled, and `delta_interp` names a
hypothesis, not an identification. On a human Astral run the zero bin
dominates, the +1.003 isotope-error peak and a +128.095 missed-K peak appear
where chemistry predicts them.

### Mass-shift survey

`-delta_out` also says where each row's gaps sit and what they could be
(1.15.2; experimental. "1.16a" and "1.16b" below and in the option help name
the survey's two development passes, first pass and hardening, both released
in 1.15.2; options marked "= 1.16a" reproduce the first pass). For every spectrum the placement selected for the histogram (above) is
localized on the spectrum's own peaks, as `-recon_localize` does: each residue
of the gap's region is scored by the b/y ions (at fragment charges up to the
precursor's less one) it explains carrying the gap.

- **Site-determining evidence only.** Ions that put every candidate site in the
  same state add the same to every score; what tells the chosen site from the
  others is its score less the best other site's. The `residues` column counts
  localized spectra only.
- **Evidence classes (1.16b).** A gap is **fragment-localized** when that lead
  is at least `-delta_loc_min_evidence` (2), **ambiguous** when it is 1 to
  that less one, **unlocalized** on a tie, and **sequence-constrained** when
  its region is a single residue: then the placement puts it there and no
  fragment chose it, however many ions match. Localized = fragment-localized
  + sequence-constrained (both name rows). A site scores its distinct
  matched peaks (a peak
  supports one ion of a site's hypothesis at most), and a shifted ion's peak
  that is an H2O or NH3 loss satellite of an observed unshifted ion does not
  count: in HCD those peaks sit exactly where a -18.011 or -17.027 shift puts
  every ion. On the six PXD045734 development runs, fragment-localized sites
  at evidence 2 agreed with MSFragger's localized residues for 0.88 (95% CI
  0.86-0.90) of 731 checkable spectra, against 0.73 (0.72-0.75) at 1; the same
  placements on spectra moved by 7.3 Th localized 2 of 15,405 gaps at
  evidence 2 (268 at 1). The rule is fixed: `-delta_loc_model` was removed in
  1.29.0 (its values `count` in 1.21, `unique` in 1.29.0). `-recon_out`'s
  localization is unchanged.
- **Terminal-ambiguous sites.** No b/y ion tells the peptide's first residue
  from its N-terminus (or the last from the C-terminus), so a gap on the
  N-side placed on the first residue is `N-term|X`, on the C-side placed on the
  last residue `C-term|X`, with `Protein` in front when the peptide starts
  (position 0, or 1 after an initiator Met) or ends its protein. A one-residue
  region has no rival and is always terminal-ambiguous.
- **Names.** Unimod entries come from OpenMS's `unimod.xml` (read as
  ModificationsDB reads it, without `custom_mods.xml`'s CUSTOM entries), one
  per site specificity; PSI-MOD terms are read from `PSI-MOD.obo` itself
  with their own residue and terminus, since ModificationsDB keeps a PSI-MOD
  term that cross-references Unimod only as an alias of the Unimod entry.
  Cross-link terms (two origins), obsolete terms and terms on any residue (`X`)
  without a terminus are left out, and so are generic and abstract terms: the
  children of MOD:00008 "common" (placeholders "from UniMod representing one
  or more entries in RESID", named after a Unimod site classification:
  MOD:00565 "glycosylated asparagine" is Unimod 7 Deamidated's
  N-glycosylation site, +0.984) and residue-generic classes (an origin-`X`
  term other terms are `is_a` of, e.g. MOD:00400 "deamidated residue").
  Deamidation on N is therefore MOD:00684 "deamidated L-asparagine". A residue site takes the entries on that
  residue; a terminal-ambiguous site also takes the entries of its terminus
  (`N-term`/`C-term`, the `Protein` ones only at the protein's terminus), never
  an entry on another residue. One entry per accession with the sites it fits
  (most localized spectra first); Unimod and PSI-MOD alike sorted by those
  spectra (the entry that explains more of the row comes first), then by mass
  error, at most five per column.
  The tolerance is 10 ppm of the row's median peptide mass (fixed since 1.21);
  the error is written in ppm of that mass.
- **Fixed modifications.** Database residues carry the fixed modifications,
  so a gap on such a residue is measured against the modified residue, and
  Unimod masses are relative to the unmodified one. Each entry on that residue
  is tried both ways: on top of the fixed modification (gap = entry mass) and
  instead of it (gap = entry mass − fixed mass, written `[-Carbamidomethyl]`).
  Dehydroalanine from Cys (Unimod `Cys->Dha`, −33.988 Da against Cys) is
  therefore a row at −91.009 with `Cys->Dha@C[-Carbamidomethyl]` when
  Carbamidomethyl (C) is fixed, and a row at −33.988 with `Cys->Dha@C` when it
  is not. Fixed terminal labels (TMT, iTRAQ) are not undone.
- **Isotope errors.** A gap on the N-side of a forward (y-read) placement is
  the precursor mass less the top fragment, so a wrongly picked monoisotopic
  precursor peak enters it: a +1.003 row is a 13C error candidate, and a
  +0.984 row (deamidation) should be read next to it. Gaps on the other side
  come from fragments only. The `isotope_error` column marks a row within the
  name tolerance of 13C+1 (+1.00336) or 13C+2 (+2.00671) unless a
  residue-specific name explains it better: a Unimod entry that is not an
  isotopic label (`Label:15N(1)` and the like are the same mass coincidence,
  not a better reading), sits on a residue, fits with a smaller error and
  covers at least half of the row's localized spectra. A deamidation row
  (+0.984, 19 mDa below 13C+1, localized on N/Q) keeps its name and gets no
  isotope reading; the 0.5 mDa bins and ppm name errors keep the two apart.
- **Rows.** One shift spread over neighbouring bins (deamidation over
  0.981-0.997 on a Q Exactive run, the gap's error being on the peptide's
  mass scale) is one row by default: rows are grouped around the most
  populated bins within 0.004 Da, without chaining, so two
  shifts more than twice that apart (0.984 and 1.003) never merge, and every
  spectrum counts once.
  `-delta_spectra_out` lists each spectrum's sample and row, for checking
  rows against a search engine spectrum by spectrum.

- **Provenance and counts (1.16b).** `-delta_spectra_out` gives each
  sample's tag, placement, orientation, gap side and whether that flank comes
  from the precursor, charge and its source, the unrounded gap and the
  selected tag's competing placements; `-delta_counts_out` reconciles the run
  from MS2 to rows with sum checks. Tagging, selection and rows are
  thread-independent.
- **Observation classes (1.16b).** Each gap is classed before any name, the
  first that fits within the name tolerance: `extension` (the 1-3 protein
  residues beyond the peptide on the gap's side: a missed cleavage, +156.101
  for Arg), `truncation` (minus the 1-3 region residues at that terminus),
  `adduct` (the nearest of Na+, Mg2+, K+, Ca2+, Fe3+, Fe2+ for protons, or
  NH3), `isotope` (1 or 2 x 13C on a precursor-derived flank, nearer 13C than
  deamidation), `loss` (H2O, NH3, CH4SO, H3PO4), `fixed_loss` (minus a fixed
  modification on a residue carrying it: -57.021 on carbamidomethyl-Cys is an
  unalkylated Cys; tried first when the gap is localized on that residue),
  `fixed_replacement` / `terminal` / `residue` (a non-label Unimod entry fits
  instead of a fixed modification, on a terminus, on a residue),
  `substitution` (the placement's `sub:X->Y`), else `unknown`. A class says
  what kind of observation the mass is, not that the chemistry is proven.
- **Exact isobars (1.16b).** Oxidation = Ala->Ser = Phe->Tyr, dioxidation =
  Pro->Glu = 2 x oxidation, acetyl = Ser->Glu, deamidation = Asn->Asp =
  Gln->Glu, carbamidomethyl = Gly->Asn, carboxymethyl = acetyl + oxidation
  share one elemental composition: the `isobars` column lists the class of
  the row's best name (catalogue names, substitutions of the row's localized
  residues, sums of two common modifications within 0.001 Da), so a row is not read as its first name alone.
- **Charge.** A precursor without a charge is tagged and localized as 2+
  (`charge_source` `assumed`); a 3+ precursor then gives a wrong
  precursor-derived flank. `charge_assumed` counts them per row. On the
  PXD045734 development runs they were 7.6% of the samples, and 10% of their
  gaps agreed with an open search (73% of the others').
- **The database (1.24).** Tags place on every entry of `-recon_fasta` (or
  `-fasta`), decoys included: in a target-decoy FASTA, decoys are placed like
  targets in `-recon_out`, `-delta_out` and the reports built on them. Without
  a search hand-off (`-shortlist_out`, `-search_config_out`), a warning gives
  the number of decoys (by `-shortlist_decoy_affix`) and the shortest placed
  tag derived from the database size with and without them; give a
  target-only FASTA to place on targets alone. The derived length grows with
  the database (`-recon_min_length 0`): 7 residues on the E. coli proteome,
  8 on the human one and up to 54.5 M residues, 9 up to 801 M, 10 above.
  Above 8, fewer tags are long enough to place, and a warning says so;
  `-recon_min_length` sets the floor.

- **Combined shifts, isotope variants and families (1.21.6).** A shift is often
  several modifications at once: on a TMT-labelled phosphopeptide sample
  searched without TMT, the N-terminal label rides in the gap with the
  phosphates (TMT6plex + Phospho, +309.129; + 2 x Phospho, +389.096). The
  `composition` column reads a row as up to three modifications of
  `-massgap_out`'s list (`data/digest/massgap_mods.tsv`, 38 Unimod entries) plus
  up to two units of the run's label, within the name tolerance. The label is
  TMT6plex, TMTpro (written `TMTpro/iTRAQ8plex`: 1.8 mDa apart) or iTRAQ4plex
  when the rows at its mass hold at least 20 spectra and 2% of the shifted
  ones (extension and truncation gaps left out). A reading with one
  modification is always allowed; one with two or more (2 x Phospho, Oxidation
  + Phospho) only when each of them is *seen*: the sole modification of
  unambiguous rows holding at least 20 spectra (0.5% of the samples when more),
  so chance sums of three modifications do not name a row. Among the readings
  that fit, the fewest modifications, then label units, then the highest
  prior product (as `-massgap_out`) win, unless a reading of the same size with
  other modifications fits closer: then the row is ambiguous and counts in no
  family (an exact Sulfo row is not credited to Phospho). A row at a parent
  row + 1 or 2 x 1.00336 Da is that parent's **isotope variant** (a precursor
  picked on its 13C peak) when all its gaps are on the precursor-derived flank,
  its offset is within 9.67 mDa of the 13C step (half the 19.3 mDa to
  deamidation's +0.984, whatever the tolerance) and nearer to it than to the
  deamidation steps, no better localized Unimod name fits it, and the parent
  has at least as many spectra as the variant (a row is never absorbed by a
  smaller one, so an M+1 pick that outnumbers M stays a row of its own) and at
  least the run's parent minimum. Each run checks its own chance pairing: the
  same rule with the 13C step replaced by 0.90, 0.95, 1.05 and 1.10 Da (no
  chemistry) pairs rows by chance, and the parent minimum is the first of 3, 5,
  10, 20 spectra at which no such fake step groups more than a tenth of what
  13C groups; when none does, the run groups no isotope variants
  (`isotope_parent_min` 0 in `-delta_counts_out`, with `isotope_chance_spectra`
  the fake pairing at the minimum chosen). Variants count with the parent
  (`isotope_spectra`) and get no composition of their own. Catalogue entries that are themselves sums keep
  their name (Dioxidation, Dimethyl, Met-loss+Acetyl are families of their own).
  `-delta_counts_out` sums the rows by family (`family_Phospho_spectra`, by
  units `_n1`, `_n2`, ...) and credits each spectrum once to every modification
  of its composition (`credit_TMT6plex_spectra`), each also as `_sited`: the
  spectra whose gap region has a shown Unimod site (Phospho: S, T, Y; TMT6plex:
  K or the peptide's N-terminus) for every unit. These are **counts of spectra
  with such a shift, not a share of the sample**: a modification is seen only
  where the placed tag leaves the modified residues in the gap, so most
  modified peptides of a run are placed exactly elsewhere or not at all. On
  PXD000865 0267 C05 (phospho-enriched, TMT, 919 samples) 126 spectra carry a
  Phospho-family shift (73 x 1, 35 x 2, 18 x 3), against 0 rows the `unimod`
  column names Phospho; the authors' identifications call 67% of that run's
  PSMs phospho.

What the columns are not: a placement is a peptide window chosen by tag
E-value and the smallest gap, not a validated peptide; a localized site is the
best-supported residue of that window; a name is a catalogue entry that fits
the mass on that residue. Frequencies of modifications need validated
placements and sites; these are candidates to check.

## Protein shortlist and search hand-off

Experimental in 1.12, opt-in, and NOT FDR-controlled: `-shortlist_out`,
`-fasta_out` and `-search_config_out` turn the placements `-recon_out` would
write (whether or not it is written) into a ranked protein shortlist, a reduced
FASTA for a database search, and a configuration for Sage or Comet. This is a
search-space reduction, not an identification and not protein inference; the
search engine controls the FDR over the reduced database. Every reported tag
with E ≤ `-shortlist_max_evalue` counts each of its exact placements (both
flanks agree, or one is off by exactly a fixed terminal label); a spectrum
counts once per protein. Proteins are ranked by spectra, peptides, a
shared-spectrum weight, best E-value and accession; decoys (by accession
affix) are listed but never kept or written, and FASTag adds no decoys of its
own: the configuration lets the engine generate them. Placement windows are
tryptic, so the run's tag ends are checked first: a confidently non-tryptic
protease call (the PXD040407 chymotrypsin run calls `unspecific`) exits with
`ILLEGAL_PARAMETERS` and, as every failed run since 1.16.6, writes nothing (up
to 1.16.5 the shortlist with the call in its header, but no FASTA and no
configuration), unless `-shortlist_force` (a run asking for
`-shortlist_out` alone withholds nothing: WARN, exit 0). Experimental in 1.13
(`auto` passed its held-out test, see Held-out acceptance; a named rule and
`unspecific` have none): `-shortlist_protease auto` (or a protease name, or `unspecific`) places the
shortlist's tags on windows found by flank mass and keeps those that fit the
called (or named) cleavage rule at `-shortlist_specificity`, and writes that
rule into the engine configuration, so non-tryptic runs get their FASTA and
configuration instead of being refused. After 1.13.1 an Asp-N call of `auto`
is placed and exported semi-specific unless `-shortlist_specificity` is
given (development runs only, no held-out test). Only tags at or
above the placement floor place (`-recon_min_length`, derived as 8 residues on
the human proteome), so give `-extension` (3 on the gate runs). See [doc/SHORTLIST.md](doc/SHORTLIST.md).

### Mass shifts as search configuration

`-search_shifts` (1.12, experimental) added the run's mass-gap peaks to
`-search_config_out` as variable modifications or mass offsets. It failed
both held-out tests and was removed in 1.14, with `-search_shifts_out`,
`-shift_max_variable`, `-shift_max_offsets`, `-shift_expand_sites` and
`-shift_site_min_*` (refused since 1.21, see Removed options). First test (acceptance/1.13 RESULT-item17.md, four runs): more PSMs
at 1 % FDR, but an open search's top mass shifts were not recovered and
Sage's entrapment FDP exceeded 1.5 %. Second test (`acc113r/shifts`,
RESULT-item17r.md, four new runs): more PSMs on 4 of 4 runs (Comet +7.7 to
+36.8 %, Sage +6.5 to +25.2 %), but Comet's entrapment FDP rose on the TMT
run PXD037999 (0.88 -> 1.28 %, limit +0.30 points), and the option recovered
only 5 of 32 (Comet) and 3 of 11 (Sage) admissible peaks of an MSFragger
open search. See
[doc/SHORTLIST.md](doc/SHORTLIST.md#mass-shifts-as-engine-configuration-112-17-removed-in-114).

## Digest, label and mass-gap reports

`-digest_out`, `-label_out` and `-massgap_out` describe how a run was digested
and labelled, from the tags the run reports. With `-fasta` those are only the
tags written, that is the database matches (plus the `efwd`/`erev` rows under
`-entrapment_fasta`), so for an unbiased picture write these reports in a run
without `-fasta`. Each is a long-form TSV with the
columns `section`, `key`, `value`, `n` (the tags or spectra a value rests on)
and `description` (one sentence with the numbers). They report measurements;
how much to trust them is for the reader to decide. The tag TSV, `-recon_out`,
`-delta_out` and the species report are byte-identical with and without these
options; `-out_spectra` mzML records every parameter, so it lists the new
options and their values.

- **`-digest_out`** counts the residue one mass step beyond each ungapped tag
  with an E-value ≤ 1: a `cterm_mass` equal to a residue (y tags), an
  `nterm_mass` equal to a residue plus water (reversed b tags), and an
  `nterm_mass` equal to a residue (the N-terminal P1'), within 0.008 Da. Residue
  masses are fixed and ignore `-fixed_modifications`: C counts at its
  carbamidomethyl mass (160.03065 Da, as in prose-auto 0.1.3), so with another Cys
  modification (e.g. `Methylthio (C)`) tag ends at C are not counted. Labelled
  K (TMT, TMTpro, iTRAQ4, Lys8) counts as K. Each protease model, mixed with 5 %
  background, is scored by the multinomial log-likelihood of these counts; the
  call is the best model and the margin its lead per tag over the best model of
  another class. The shipped models are cleavage rules (Trypsin, Lys-C, Arg-C,
  Glu-C, Chymotrypsin, Asp-N, Lys-N) and `unspecific`, over the human
  reference proteome composition, or over the composition of `-recon_fasta` /
  `-fasta` when given. HLA or proteasome models need a `-digest_models` table.
  No call is made, and the reason is written, on Da tolerances (also on a
  ppm run when most counted tags come from ion-trap MS2 tagged at 0.5 Da
  under the per-analyser tolerance, 1.16.3), timsTOF input,
  a median MS2 scan window or a median first MS2 peak above y1 of K plus 0.1
  (147.21), ion-count intensities without instrument metadata, fewer than 100
  tag ends, a residue at probability 0 under the call or the runner-up, or an
  exact tie between models of different classes. The timsTOF and scan-window
  rules read instrument, native-ID and scan-window metadata; without it they
  read `unknown` and do not block the call (converted pseudo-spectra carry
  none, and neither does an MGF, whose `ion_mobility` row reads `absent`). The
  first-peak rule needs no metadata, and neither does `ion_counts`: when the
  input names no instrument and no native-ID format, and at least half of the
  MS2 peak intensities above 0 are whole numbers (ion counts, as timsTOF data
  have; Orbitrap intensities are not), no call is made. Native-ID formats that
  name no vendor (peak list MS:1000774/MS:1000775, scan number only
  MS:1000776, the generic MS:1000777 that OpenMS writes into an mzML converted
  from an MGF, and MS:1000824) count as no format. So an MGF gets no call where
  its mzML gets `no_call` for timsTOF or the scan window: on public runs the
  first-peak rule caught every narrow-scan-window run, and `ion_counts` the
  timsTOF ddaPASEF MGF it missed (PXD054073's AlphaTims MGF), while Orbitrap
  MGFs kept every call their mzML made. Other TOF instruments that write ion
  counts are withheld the same way when their metadata is missing, and so is
  an Orbitrap MGF whose writer rounds intensities to integers; a timsTOF MGF
  with scaled or averaged intensities is not caught.
- **`-label_out`** counts tag ends that are a bare TMT, TMTpro or iTRAQ4 mass,
  against the same count 0.5 Da higher, and the Lys8 and Arg10 shares of the
  C-terminal K and R. Its last five rows (section `label_call`) give a label
  call from these counts with prose-auto's thresholds: TMT, TMTpro/iTRAQ8,
  iTRAQ4, SILAC or label-free, or no call on a Da tolerance or below 175
  C-terminal tag ends. A run whose tags mostly come from ion-trap MS2 tagged
  at 0.5 Da (the per-analyser tolerance, the default) counts as a Da tolerance
  (1.16.3): its tag-end masses are as coarse as on a Da run, so it gets no
  call (`low_resolution`), and the `run` row `low_resolution` gives the
  number of Da-tagged tags. The 304.2 Da mass is written `TMTpro/iTRAQ8`
  (1.16.3; before, `TMTpro`): iTRAQ8plex (304.2054 Da) lies 1.8 mDa from
  TMTpro (304.2071 Da), inside the 0.008 Da label window, so the tag ends
  cannot tell them apart; `-qc_out`'s `reporter_kit` decides from the
  reporter ions. The experimental `-label_call_min_tags 0` (1.13), which called
  every ppm run, failed its held-out test (149/172, 0.866, against the
  threshold 0.922) and was removed in 1.14 (doc/DESIGN-digest.md, "Label call
  minimum"). The SILAC formats of `-label_format` (2, 3 and 4, 1.17-1.20) each
  failed their held-out test and were removed in 1.21.
- **`-label_discovery_out`** (1.13) was removed in 1.14: it failed its
  held-out tests (see Held-out acceptance).
- **`-massgap_out`** reads the `-delta_out` histogram (built even when
  `-delta_out` is not written; run it without fixed modifications to see the
  Cys alkylation): spectra near each Cys alkylation mass, and gap peaks
  explained as the smallest combination of up to three of 38 Unimod
  modifications.
- **`-alkylation_out`** (experimental) calls the Cys alkylation reagent
  (Carbamidomethyl, Propionamide, Nethylmaleimide, Methylthio, Carboxymethyl)
  or `none`. It needs no protein database: the call is read off the C residues
  the tags read in each form (below).
  A C form whose mass one other step reads (another C form or a residue of
  the run, fixed and variable modifications included) is a twin, and the run
  then gets no call (`unresolved_forms`; in ppm the guard is per vote, at
  the C edge's own m/z). Two-step readings (C + G for Carbamidomethyl, an
  edge over a missing peak) and 13C-shifted ones are checked against the
  spectrum: a vote whose edge the spectrum explains so is a conflict, and
  conflicts count against the share. A reagent whose C has the mass of two
  residues to within the tolerance at its immonium ion (Carbamidomethyl =
  C + G and Propionamide = A + C at any tolerance; also Nethylmaleimide and
  Carboxymethyl at 0.02 Da, not at 20 ppm; `alkt_form needs_database.<form>`)
  is not called from the tags by default, since no ion tells the readings
  apart: the call is `no_call` `alias_needs_database` with the row
  `candidate` naming it, and the placements on a database confirm it. Since
  1.21.3 the alias budget is the exception: an alias of Carbamidomethyl (C +
  G) or Propionamide (A + C) pairs a residue with an unmodified C, which
  votes for itself, so the form's readings above 0.5 times the run's
  unmodified-C votes (over the background of the other forms) count as
  votes and the form can be called (`alkt_form alias_budget` and the
  `budget.*` rows; at 0.02 Da both forms have another alias and keep the
  guard). `-alkylation_alias_needs_database` turns the budget off, as 1.21
  and earlier. Methylthio has no
  such reading. The counts are in the report whether or not it calls. With a
  database (`-recon_fasta`, `-fasta`, an
  explicit `-alkylation_proteome`, or another report that places tags) it
  also makes the 1.12 placement call: each MS2 spectrum votes once with its
  best tag placed on a peptide with exactly one C on the gap side, and the
  reagent mass is the gap plus the fixed C modification (on a labelled run
  the fixed terminal label is first taken off a gap on its side). The report's
  call combines the two: one call alone is taken, two that agree are taken
  (also a tag candidate the placements call), two that differ are `no_call`
  `disagree`. Every other output is the same
  with and without it. Format 4: sections `alk_run`, `alk_cys` and
  `alkylation_placement_call` (with a database), `alkt_run`, `alkt_form`,
  `alkylation_tags_call` and `alkylation_call`; documented and versioned in
  doc/ALKYLATION-REPORT.md. Until this version the default `auto` placed on the
  shipped human proteome and the call needed tags of 8 residues; it now reads
  no proteome.
- **The tag-only call** (1.13 `-alkylation_tags_out`, experimental; held-out test passed at the
  margin; since 1.21 written by `-alkylation_out` only, with or without a database). A second tagging pass, whose
  tags are not written, drops the run's C modifications. It spells C as
  unmodified or as `C[<reagent>]` for the five reagents. Each MS2 spectrum
  votes once with its best ungapped 1+ tag (E <= 1) that holds a C; tied
  tags of two forms are a conflict. A tolerance that cannot separate
  Carbamidomethyl from Carboxymethyl (0.984 Da apart, so 0.5 Da) gives no
  call (`unresolved_forms`); in ppm a vote is set aside only where the edge
  windows at its own m/z overlap. There are known confounds:
  C[Carbamidomethyl] = G + C and C[Propionamide] = A + C when the peak
  between them is missing, and an edge ending on a 13C peak reads as another
  form. Since format 3 each voting C edge is checked against the spectrum for
  them (the middle peak in either series, the monoisotopic peak); only a pair
  that lost its middle peak in both series still votes, and since format 4
  only when the spectrum holds the C immonium ion of its form and none of the
  immonium ions of the pair's residues where it could hold them (the pair's
  internal a-type ion has the form's immonium m/z: 133.043 for GC and CAM);
  otherwise it abstains (`alias_unconfirmed`), and the abstentions count in
  the share's denominator. The pass costs about
  one more tagging run. The held-out result below was measured before these
  checks. On 57 held-out runs
  from 57 PRIDE projects it called 40, 37 of them right (0.925, Wilson 95%
  interval 0.801-0.974). It abstains on samples that are not alkylated (2 of
  12 called) and does not confirm the absence of alkylation
  (doc/ALKYLATION-REPORT.md).
  Sections `alkt_run`, `alkt_form` and `alkylation_tags_call`.

The `-digest_out` experiments of 1.12 (`-digest_models_version v2`,
`-digest_detection`, `-digest_flank2`, `-digest_min_confidence`,
`-digest_calibration`) were never validated on held-out data and were removed
in 1.21; the report is the FASTag 1.11 one.

`-digest_quality <enzyme|auto>` (1.13, experimental, off by default) appends a
`quality` section after every other `-digest_out` row, so the report without
it is unchanged. For each cleaving end of the enzyme's model it gives the
share of tag ends outside the cleaving residues (`nonspecific_share`), the
background share that fits the P1 counts best (`nonspecific_mle`), and a
missed-cleavage odds ratio: how often the cleaving residues occur at P2..P4
of the tags with a specific end, against the background (`mc_retention`; 0 =
every site cut, 1 = as often as in the proteome). An end is measured with at
least 100 tag ends, and its missed-cleavage ratios need that
many specific ends as well (else `mc_measured no`, `mc_reason
mc_few_specific`, ratios `-`). On a Da fragment tolerance nothing is measured
(`status not_measured`, `reason low_resolution`), as for the protease call.
Measured from the tags alone; doc/DESIGN-digest.md has the definitions and a
descriptive comparison with Sage.

`-digest_out` also writes the background in use and each model's residue
distribution before mixing, from which the Desktop GUI draws its logos. The
counting reproduces prose-auto 0.1.3's detectors. `FASTAG_FULL_PRECISION=1`
in the environment writes the tag TSV's masses and E-values in full precision,
for comparing against a reader of that file. The shipped tables are read from
`share/FASTag/digest` next to the binary (`share-FASTag-digest` in the flat
release folder and in a build tree, which links `data/digest` there). A copy of
the binary on its own needs `FASTAG_DIGEST_DIR` set to a folder that holds them
(`data/digest` in the sources); a `FASTAG_DIGEST_DIR` that names no folder finds
nothing. When a table is missing, FASTag stops with exit 6 before any output and
says which option needs which file, where it looked and what to do:
`-massgap_out` needs `massgap_mods.tsv`; `-digest_out` needs `digest_models.tsv`
(or none with `-digest_models`); `-shortlist_out`, `-fasta_out` and `-search_config_out`
need `digest_models.tsv` for their protease check (unless `-digest_out` has
`-digest_models`); `-alkylation_out` needs no data file, except with
`-alkylation_proteome human|mouse|yeast|ecoli`, which needs
`<name>.fasta.gz` from `share/FASTag/alkylation` (or `FASTAG_ALKYLATION_DIR`).

## q_db: entrapment-calibrated filter confidence

`-entrapment_fasta` builds a second membership filter over sequences the
sample cannot contain (use phylogenetically distant proteomes — archaea for a
mammalian sample) and appends a `q_db` column: the estimated **false-match
rate** of accepting every tag at or below that row's E-value against `-fasta`.
Entrapment-only matches are marked `efwd`/`erev` with an empty `q_db` — they
are calibration material, not discoveries — and are excluded from
`-out_spectra`. Ratios are computed per tag length in collapsed k-mer space,
orientation-closed. Requires `-fasta`; cannot be combined with `-species_out`.

**Use tight thresholds.** Measured on human Astral data with archaeal
entrapment, `q_db` is conservative at `<= 0.02` but **underestimates the true
false-match rate ~1.6x at 0.05–0.1**, and is sensitive to the entrapment
database chosen. Read the column for what it is: `q_db` says how often a tag
this good matches the database by chance — it says NOTHING about whether the
tag correctly reads its precursor (on PXD000001 ground truth, rows at
`q_db <= 0.01` were correct reads 100% of the time, rows in the 0.05–0.2 bin
only 52.9%).

## Streaming mode

`-stream` turns FASTag into a resident process for instrument-control loops:
spectrum blocks in on stdin (`spectrum <id> <precursor_mz> <charge>`, one
`<mz> <intensity>` per line, blank line to finish), TSV rows plus a
`#end <id> <n_tags>` sentinel out on stdout, flushed per block; malformed
input yields `#error` and a resync, never an exit. All fixed costs are paid
once; measured steady state on real Astral spectra is **0.3–0.6 ms mean,
p99 <= 1.6 ms** per spectrum even with extension and gaps. Rows are
byte-identical to file mode. `<id>` is one token without spaces (it is echoed
in the rows and in `#end`); a header with a space in the ID or a missing field
gets `#error <id> bad header`. A `<charge>` of 0 or less is tagged as 2+, like
an mzML precursor without a charge (a negative charge does not mean negative
polarity here, unlike MGF). Core tagging only: the options `-glyco_out`, `-fasta`, `-entrapment_fasta`, `-taxdb`, `-usi_collection`,
`-out_spectra`, `-recon_out`, `-recon_id_out`, `-delta_out`, `-species_out`,
`-digest_out`, `-label_out` and `-massgap_out` are refused; parameter changes
need a restart.

## Probe and spectrum dump

Two machine interfaces, used by the desktop GUI (1.12). Both print JSON lines
to stdout only, write no file, exit without tagging, and are refused with
`-stream`. Every line is an object with a `record` key; the first is the
format record (`"format":1`), the last is `{"record":"end"}`, so a cut stream
is detectable. Readers ignore records and fields they do not know. Both are
listed in `--helphelp`, which is how the GUI detects them.

- `-probe_input <file>` reads metadata only (mzML, mzPeak or MGF, also
  gzip-compressed `.mzML.gz` and `.mgf.gz`, which it decompresses only as far
  as the spectra it reads; see Compressed input) and prints the
  records `probe` (format, version, input, file_format, and `"compression":"gzip"`
  for a compressed file), `instrument` (name,
  model, ms2_analyzer, ms2_analyzer_from, ion_mobility, and (1.16.4) ms2_filter_itms and ms2_filter_ftms, the probed MS2 whose filter string names ITMS or FTMS), `spectra` (MS1 and MS2 counts, the
  centroid/profile verdict of the probed MS2 and `will_pick`, whether
  `-pick_profile` as given would centroid them; for a `.gz` probe that stopped
  early, 1.24, the counts are null, with `"whole_file":false` and
  `"spectra_read"`), `activation` (collisional,
  electron, hybrid, unknown), `index` (ok, stale, absent, not_applicable; 1.24:
  not_checked, a `.gz` probe that stopped early) and
  `acquisition` (the raw-DIA check's call and whether `-acquisition_check` as
  given would refuse the run). With `-fasta` it adds a `fasta` record (proteins,
  decoys by `-shortlist_decoy_affix`). A FASTA file (`.fasta`, `.fa`, `.faa`,
  `.fas`) given alone prints only `probe`, `fasta` and `end`. The exit code is 0
  whenever the file could be read, also for raw DIA.

  **Vendor input** (1.24). The probe does not read the spectra of a Thermo
  `.raw` or a Bruker `.d` / `.d.zip`. When this build can read the format
  (`-in` tags it), the probe checks what the name promises, by the layout
  alone: a `.raw` must start with the Thermo RAW header (a Waters `.raw`
  folder does not), a `.d` folder or `.d.zip` must hold an `analysis.tdf` (an
  Agilent `.d` does not). If it does, the probe exits 0 and prints `probe`
  with `file_format` `Thermo RAW` or `Bruker TDF`, `"status":"not_probed"`
  and a `reason`, then `fasta` (with `-fasta`) and `end`, and the run's own
  reports give the instrument, the spectra and the acquisition check; if it
  does not, it exits 3 (INPUT_FILE_CORRUPT) with the reason on stderr, as the
  run would. Whether the file is complete, the run finds out. A build that
  cannot read the format (no Thermo reader or no timsTOF support; 1.24: the
  Thermo reader's managed files or its .NET runtime missing) exits 6
  (ILLEGAL_PARAMETERS) with a message on stderr that starts "this build
  cannot read", the run's message, and nothing on stdout. Before 1.24 every `.raw`
  and `.d` exited 6.
- `-dump_spectrum <nativeId>` prints one `spectrum` record for the spectrum of
  `-in` with that native ID (MGF: `index=<i>`): `mz` and `int`, the peaks
  after the reader's centroiding (`-pick_profile`), the precursor cut, the m/z
  collapse, deisotoping and the peak budget, exactly as the tagger prepares
  them under the options given; plus `precursor`, `charge` (as tagged; an
  uncharged precursor is tagged as 2+), `charge_given`, `native_id`, `index`,
  `tolerance` and `tolerance_unit`. Under `-ion_series cz`, or `auto` on an
  electron-activated mzML spectrum, the peaks are prepared as c/z-dot ions,
  as the tagger reads that spectrum (the ETD precursor-window cut included).
  An unknown ID exits 6 with the ID on stderr
  and nothing on stdout. The dump prepares the given precursor at its charge
  (or 2+) only; with `-unknown_charge` or `-precursor_isotope_errors` away from their
  defaults it exits 6 rather than print peaks that were not tagged.

A third, `-data_paths` (1.16), prints one JSON object on one line and exits 0:
`digest_dir` and `alkylation_dir`, the folders a run reads its shipped digest
data and alkylation proteomes from with the same environment (`null` when there
is none; `FASTAG_DIGEST_DIR` and `FASTAG_ALKYLATION_DIR` first, a value that
names no folder finds nothing), `digest_from_env`, `digest_searched` (that
variable as given, or the three folders beside the executable), `proteomes`
(the shipped ones whose file is there) and `alkylation_auto` (`none`: auto
without `-recon_fasta` or `-fasta` reads no database; before 1.16 it read the
human proteome). The desktop app's check before a run reads it, and a FASTag
whose `--helphelp` does not list it is taken to read auto as the human proteome.

## Glyco flag

`-glyco_out auto` writes `<out>` with its extension replaced by `.glyco.tsv`
(`-out run.tags.tsv` gives `run.tags.glyco.tsv`): one row per processed MS2 spectrum with the
count of matched oxonium ions, their summed intensity over the base peak, a
0/1 flag (>= 2 distinct ions AND fraction >= `-glyco_min_fraction`, the
GPQuest / MSFragger-Glyco heuristics with their literature thresholds), and
the ion names. The HexNAc fragments (126.055, 138.055, 144.066, 168.066,
186.076) count only with HexNAc 204.087 itself: they are evidence of that one
HexNAc, not of a second species (before 1.16, 126.055 + 144.066 without 204.087
flagged a spectrum). The flag means "a glycan fragmented here" — glycopeptide, free
glycan, or O-GlcNAc — never an identification. It lives in its own file
because glyco spectra are precisely the tag-poor ones a tag-TSV column would
miss; expect more rows than "MS2 tagged". Matching runs on the raw peak list
at the run's fragment tolerance. At 0.3 Da the TMT reporter 126.128 collides
with the HexNAc fragment 126.055, so glyco flags on labeled ion-trap data are
unreliable; on high-resolution MS2 use a ppm tolerance.
Measured specificity on non-enriched runs: 0.6% (Astral, ppm) flagged.
A high count is not by itself a false flag: on PXD003531 (TiO2
phospho-enriched, which co-enriches sialylated glycopeptides) 12,533 of 27,345
MS2 are flagged and on PXD020401 (mouse phagosomes, rich in lysosomal
glycoproteins) 12,707 of 49,964; there the matched ions sit within 1-3 ppm of
their masses (decoy masses 0.25 Th off match HexNAc over 1,000 times less often),
HexNAc 204.087 is the base peak of 289 and 4,098 spectra, respectively.
At 1% spectrum-level q, the PXD003531 Sage search with variable phosphorylation
on S/T/Y identifies 6.9% (20 of 289) of the base-peak spectra and 37.0%
(4,094 of 11,072) of the spectra without 204.087. The corresponding shares
for PXD020401 are 1% and 48%. PXD020401's cysteines were blocked with
N-ethylmaleimide and then carbamidomethylated. When Sage searches these forms
as variable rather than fixing Carbamidomethyl, the shares are 2% and 53%.
Co-isolated glycopeptides flag spectra
of other peptides too: the flag says a glycan fragmented in the isolation
window.

## Census

`-census_out auto` writes `<out>` with its extension replaced by `.census.tsv`: one row
per MS2 spectrum read (the sampled ones with `-subsample`), including the
spectra that give no tag, in input order. Every other output is the same with
or without it. Columns: `index` (input position), `spectrum`, `rt`,
`precursor_mz`, `charge_given` (0 = none), `charge_used` (2 when none was
given), `n_peaks` (positive, finite), `n_peaks_kept` (after the precursor cut,
m/z collapse, deisotoping and the peak budget), `n_edges` (residue edges over
all fragment charges), `n_compl` (kept peaks with a 1+ complement), `int_gini`
(Gini coefficient of the intensities, zero peaks included), `status`,
`n_found` (tags before `-fasta`), `n_reported` (rows in the tag TSV), and from
the reported tag with the lowest E-value (not necessarily the first row with
`-tag_length`): `best_evalue`, `best_len`, `best_min_conf`,
`best_mean_conf`, `best_tic` (summed intensity of its peaks), plus
`tag_cover` (m/z covered by the union of the reported tags), `max_len`,
`res_cover` and `res_cover_exact` (census formats 2 and 3, see below), then `tic` and `xrea` (census
format 4). Fields that were not computed for a spectrum are empty.

`tic` is the summed intensity of the `n_peaks` peaks (positive, finite intensity), as read, before any
preprocessing; 0 for a spectrum without such a peak. `xrea` is Xrea (Na & Paek, J Proteome Res 2006,
doi:10.1021/pr0603248) over the same peaks: sorted by intensity, ascending, the cumulative intensity divided by
`tic` is plotted against the peak's rank divided by `n_peaks`; XX is the area between the diagonal and that
curve (trapezoids from the origin) and alpha the share of `tic` in the most intense peak; `xrea` = XX / (1/2 +
alpha), four decimals. It is 0 for equal intensities and for a single peak, and below 1; a few strong peaks
of similar height over many weak ones give high values. Empty when `n_peaks` is 0. `int_gini` (zero intensities included) is
our own signal; for peaks without zeros it equals 2 XX, so `xrea` adds the alpha term. In formats before 4 the
two columns are missing; the columns before them keep their positions, the optional `best_ion_series` and
`pre_*` columns (and `identified`, `triage`, `ident_score`) come after them.

`max_len` is the length of the longest reported tag, which differs from
`best_len` under several `-tag_length` lengths or `-extension`. `res_cover` counts the
residues of the peptide that the reported tags cover together. Each tag is
first placed on the peptide as the tag TSV writes it (its low peak a y ion, or
a z• ion under c/z): it starts `nterm_mass` from the N-terminus, so the
precursor mass of the selected hypothesis maps the y ladder onto b positions,
and each path step of one residue gives that residue (a gap does not say where
its residues meet, so they are left out; below). A
tag read on the b (or c) ions lands so at its mirror image about
S = M − H2O + (offC − offN) (M for b/y), and census format 3 corrects for it:
a tag that matches `-fasta` (or `-entrapment_fasta`) in one orientation only is
placed by it (a reverse-only match is a b or c read and is mirrored back to its
true residues); any other tag, without `-fasta` or matching both ways, is
folded onto the lower half residue by residue (a residue is mirrored when its
midpoint is above S/2), so a stretch read on both series lands on one
interval and a residue has one image in every tag that holds it, also in
overlapping tags on either side of the centre. When any tag of a spectrum is
folded, its tags placed by their orientation are folded too, after that
placement, so a placed read and a folded read of the same residues also
count once.
`res_cover_exact` is 1 when every reported tag was placed by its orientation
and every residue on its own, and 0 when one was folded or a tag has a gap:
`res_cover` is then a lower bound (residues that mirror each other about the
centre count once; a gap's residues are not counted, since splitting its mass
evenly would make up a boundary that other tags' residues straddle), and never
below `max_len`. Residues of different tags are
one residue when the midpoint of one lies inside the other; a residue counts
once. Unlike `tag_cover`, which adds m/z over fragment charges and series,
`res_cover` is in residues and can be compared with the peptide length.
`res_cover` is at least `max_len`, and `max_len` is at least `best_len`.
A database orientation can be wrong on a near-palindromic stretch: in
PXD000001 scan 5647 (AALESTLAAITESLK) the b read of residues 1-10 matches in
reverse and is placed right, while a read of the same b peaks with two middle
peaks taken from elsewhere spells AALESTLAA, matches forward and is placed as a
y read at the mirror image, so `res_cover` is 16 for 15 residues.
`-census_mirror_check` (off by default, experimental) folds a spectrum, as
above, when two tags with a database orientation share at least two residues
once one of them is mirrored, and more than they share as placed (residue ends
within twice the fragment tolerance); `res_cover_exact` is then 0, `res_cover`
is the smaller of the folded and the placed count (the switch never raises it),
and the census summary counts these spectra (`mirror_folded`).

`status` is the first that applies: `empty` (no peaks), `no_precursor`,
`no_signal` (no positive intensity), `bad_precursor` (m/z not finite or <= 0),
`too_few_peaks`, `no_tags`, `filtered` (every tag rejected by `-fasta`),
`placed` (a `-recon_out` placement; only with `-recon_out`), `tagged`. The
first two are not tagged and not in the log's "N MS2 spectra"; all others are.
A status is not a quality call: `tagged` says a tag passed `-max_evalue`, not
that it is right, and acquisition (DIA or DDA) is never a census status.

The summary (`.census_summary.tsv`, the long form of the digest reports)
starts with the `run` rows, then the run row `max_tags` (the `-max_tags`
cap that `n_found` and `n_reported` stop at, per seed length; 0 = no cap),
and adds section `census`: `census_version` (4 after 1.16.4, with `tic` and `xrea`; 3 after 1.15.7 had
neither; 2 had no
`res_cover_exact` and placed every tag as a y read; 1 had no `max_len`,
`res_cover` or `max_tags`),
`input_spectra` (all MS levels), `ms2_seen`, `ms2_processed`, `ms2_total`
(empty when subsampling, because masked spectra are never read),
`subsampled`, `subsample_basis`, `count_` and `share_` per status,
`no_charge`, and p10/p50/p90 of the best E-value (tagged and placed spectra),
of `n_peaks_kept` and of `int_gini`. Subsampling draws from the input spectra
of all MS levels, so `-subsample 1000` on a run with MS1 scans reads
fewer than 1000 MS2 spectra. Both files are written to temporary files and
renamed when the run finishes, like every output (see Output); the census cannot
be combined with `-stream`.

`-census_ids <idXML|mzid>` joins the identifications of the same run to the
census. The table gains two columns: `identified` (1, 0, or empty when the
spectrum cannot be matched unambiguously) and `triage` (1 for spectra with
`identified` 0, status `tagged` or `placed` and `best_evalue` at or below
`-census_triage_evalue`, as written in the row; empty when `identified` is
empty). Without `-census_ids` the census is unchanged. A spectrum is
identified when one of its identifications holds a target hit whose q-value
is at most `-census_ids_fdr`: the hit's score when the score type is a
q-value (lower is better), otherwise its `q-value` or `MS:1002354` meta
value. Decoy hits are ignored (target+decoy counts as a target), an empty hit
list is not an identification, and a spectrum no identification names is 0.
A file in which no hit carries a q-value is refused: filter it with
FalseDiscoveryRate and IDFilter first, or choose another rule with
`-census_ids_accept`. `-census_ids_accept threshold` identifies a spectrum by a
target hit the file itself marks as passing its threshold (mzid
`passThreshold="true"`, which OpenMS keeps as the hit's `pass_threshold` meta
value, also in an idXML converted from it; a file without that flag is
refused), and `-census_ids_accept all` by any target hit the file contains.
Both are for files without q-values, such as a Mascot mzid export without
decoys (homology threshold): they estimate no FDR, the identifications are
only as reliable as the search engine's own threshold, and the summary says so
(`ids_accept`; `ids_fdr` then reads "Not used"). Decoy hits are ignored under
every rule, hits without a target/decoy annotation count as targets, and
`-census_ids_exact` still refuses those. When an identification's reference is
empty or `index=<n>` (a search on an MGF, which numbers its spectra) and its
spectrum title (MS:1000796) holds `NativeID:"<id>"`, as in msconvert and
Mascot exports, that native id is the reference (summary row `id_ref_title`).
So is a file with identifications
(with hits) that carry no `spectrum_reference`, as pepXML converted without
`-mz_file` and older idXML may: add the references with IDFileConverter
`-mz_file`. References are matched to native ids
exactly; a scan number is used only when it is unique among the references
and the spectra read. A file naming another run warns, one naming several
runs is refused, and when more than 1% of the references match no spectrum
FASTag warns, above 50% the run fails (exit code
INCOMPATIBLE_INPUT_DATA) and, as every failed run since 1.16.6, writes nothing
(up to 1.16.5 the other outputs were complete). Under subsampling
that count is not known and is left empty. The summary adds section
`census_ids`: the file name, the thresholds, `run_check`, `id_no_ref`, the reference
counts (`refs`, `refs_exact`, `refs_scan`, `refs_ambiguous`,
`refs_unmatched`), `identified_1/0/unknown`, the cross-tab
`<status>_identified_<1|0|unknown>` and `triage_candidates`. Triage is an
E-value threshold, not a quality call. Whether the candidates are the
unidentified spectra a second (semi-specific or open) search identifies was
tested on held-out runs (second test PASS for a semi-enzymatic search; not shown for an open search): [doc/CENSUS-TRIAGE-EVAL.md](doc/CENSUS-TRIAGE-EVAL.md),
which also describes `tools/census_triage_eval.py`, the scorer.

`-census_score` (1.15.2, experimental) adds four columns before any database filter
(`pre_best_evalue`, `pre_best_len`, `pre_best_mean_conf`, `pre_tag_cover`: the
best of all tags of the selected precursor hypothesis, so they do not change
with `-fasta`) and, after the run, `ident_score` (before `identified` and
`triage`, which stay last). The score is a frozen logistic model on the
per-run mid-ranks of twelve census features, fitted once on development runs
of PXD000561 against a pinned Sage search; it is defined for every status and
orders spectra for review, it is not a probability or a quality call, and with
per-run ranks it depends on the whole run (and on subsampling). The summary
gains section `census_score` (model, features, rows). `-census_sorted_out`
writes the rows ordered by it. `-census_ids_exact` makes the ids join
one-to-one for label joins (see the options table). Method, label join and the
development result: [doc/CENSUS-IDENT.md](doc/CENSUS-IDENT.md),
`tools/census_ident.py`.

For front ends that list a run's outputs by option name (the GUI's resolved
outputs): the census files are `census_out` and `census_summary_out`. With
one of them given and no path of the other, or `auto`, they are `<out>` with its extension
replaced by `.census.tsv` and `.census_summary.tsv` (the rule of
`-glyco_out` and `-species_out`); without either neither is written, and a
`-census_ids` run refused for foreign references writes neither. The log
names both paths (`Census: ... -> <census_out>, summary ->
<census_summary_out>`).

## Run QC report

`-qc_out <file>` writes a key/value report on the run in the five-column
format of the census summary (section, key, value, n, description): the `run`
rows, then section `qc` (a name ending in `.mzQC` writes mzQC instead; see
Run QC as mzQC). Every other output is the same with or without it.
It reads the spectra the tagging pass reads anyway, the intensities of every
MS1 scan for the ion current (since `qc_version` 4; of an mzML only the
intensity array is decoded, since 1.18, so a damaged m/z stream of such a
spectrum no longer fails a `-qc_out` run: its intensities still count), the injection times and MS2 peak
counts for the run-level rows (5), and at most 32 profile spectra per
analyser class and MS level for the measured resolution. The MS1 peaks are
what costs: the tagging pass itself skips them, so a run with `-qc_out` reads
them again. Measured on dax (idle, threads pinned, 1.18): an
Orbitrap Velos mzML whose 1431 MS1 are profile (PXD000001) took 1.65 s
without `-qc_out` and 3.24 s with it at one thread, 0.42 and
0.83 s at six; a Q Exactive mzML of centroided MS1
(PXD003531) 12.9 and 15.5 s at one thread, 2.46 and 2.94 s at six; the
PXD000001 Thermo `.raw` (vendor centroids, whole spectra) 2.46 and 3.43 s at
one thread. The SILAC call (`qc_version` 7) reads the MS1 peaks a second time:
on 16 threads the whole run took 2.5 to 4.3 s in place of 1.7 to 2.9 s on three
Orbitrap `.raw` files, and 52 s in place of 16 s on a timsTOF run (130,000
precursors), where peak memory rose from 2.0 to 3.7 GB. A run without `-qc_out` reads
and writes exactly what it did before. With `-subsample` every count covers
the spectra read (`spectra_read`, `subsampled`). It cannot be combined with
`-stream`. `qc_version` (now 7) changes when a key, its meaning or its order
changes; 4 added the ion current rows at the end, 5 the run-level rows after
them, 6 `tag_end_kr_share` after those, 7 `silac` and `silac_unconfirmed` after that. The optional PSM estimate rows, when
written, come last.

- **Instrument and acquisition**, from the input's run metadata, for
  large-scale QC across runs. `instrument_model`: the PSI-MS model name
  (e.g. `Q Exactive`, from the mzML instrumentConfiguration or its
  referenceableParamGroup, or the model a Thermo `.raw` or Bruker `.d` names);
  the vendor's model string instead when the name is only a vendor parent term
  such as `Thermo Fisher Scientific instrument model` (an mzML with only such a
  term reports the term, e.g. `Agilent instrument model`). `instrument_serial_number`: MS:1000529
  (mzML) or the serial number the `.raw` or `.d` stores.
  `start_timestamp`: the acquisition start in ISO 8601 as the file states it
  (the mzML `<run startTimeStamp>`, the `.raw` creation date, the `.d`
  AcquisitionDateTime), with fractions and time zone when given. A field the
  input does not state is `n/a`, and its description says why; MGF has none
  of them. The rows follow `qc_version`.
- **Counts.** `count_ms<L>` and `count_ms<L>_<class>` per MS level and
  analyser class `ITMS`, `FTMS`, `TOF` (Astral included), `other` or
  `unknown`. The class comes from the Thermo filter string, else from the
  instrument configuration the scan references, else from the run's default
  configuration (`analyzer_source_filter/config/run/none` count which). Only
  metadata is read: MS1 scans are counted although the tagging pass never
  decodes their peaks (the ion current below reads them). `sps_ms3` counts
  MS3 scans with several precursors.
  MGF carries no analyser (class `unknown`).
- **Resolution**, per class and MS level. `resolution_stated_<class>_ms<L>`
  is the median value the file states (mass resolving power MS:1000800 or
  mass resolution MS:1000011, as OpenMS's readers give them; vendors usually
  state it at a reference m/z). `resolution_measured_<class>_ms<L>_mz<lo>-<hi>`
  is the median m/z / FWHM measured on profile spectra before any
  centroiding (OpenMS PeakPickerHiRes, `report_FWHM`), by m/z band (0-400,
  400-800, 800-1200, 1200-2000, 2000+), with n = peaks. A peak counts only if
  its apex is at least 10x the median positive intensity, at least 3 raw
  points with signal lie inside its FWHM, and no other peak of 10% of its
  height or more lies within 3 FWHM; the 20 most intense per spectrum are
  kept. Up to 32 spectra per class are sampled evenly over the run. A class
  with centroided spectra only is `n/a` (`centroid_only`); so is every class
  of an mzPeak input (`mzpeak_input`: its MS1 peaks are not kept and its
  profile MS2 are centroided as they are read). A Thermo `.raw` input is
  tagged on vendor-centroided scans, which state their resolving power; for
  the measured value the sampled scans are read again as acquired (the
  reader's profile representation), so profile scans are measured
  (`thermo_profile_unavailable` when that reread fails). A Bruker `.d` input
  is read centroided, so its classes are `n/a`. `resolution_<class>_ms<L>` is
  the stated value, else the measured median over all bands
  (`resolution_source_*` says which).
- **Precursor charge.** `precursor_charge_<z>` and its `_share` over the MS2
  spectra; 0 = no charge given (Bruker writes 0 when it found none).
- **Isobaric reporters**, from OpenMS's channel tables of TMT 6/10/11/16/18
  and iTRAQ 4/8. A channel is seen in an MS2 spectrum when a peak lies within
  20 ppm of it (the closest TMT channels are 6.3 mDa apart) at 3x the
  spectrum's median peak intensity or more, and observed in the run when seen
  in 20% of the assessable MS2. An MS2 spectrum is not assessable for a
  family when its scan window (without one: its lowest peak) starts above the
  family's lowest channel (`low_mass_cutoff`, e.g. ion-trap CID), when it was
  read out in an ion trap (`ion_trap_ms2`), or when it is empty. A family
  with 3 or more observed channels is present; then each kit is `present`
  when every observed channel is one of its channels and `absent` otherwise.
  TMT 6-plex has two reagent generations and both count as `tmt6plex`: the
  current 126/127N/128C/129N/130C/131 (OpenMS's table, MSnbase TMT6b) and
  the original 126/127C/128C/129C/130C/131 (Dayon et al. 2008, MSnbase TMT6;
  127C/129C at OpenMS's TMT10 m/z), which PXD000001 shows.
  `reporter_compatible_kits` lists the present kits, smallest first (TMT6
  channels alone fit all five TMT kits; TMTpro shares TMT's masses). With
  fewer than 20 assessable MS2 a kit is `not_assessable` with the most
  frequent reason, and when the run has MS3 scans and no reporters in MS2 it
  is `not_assessable` (`sps_ms3_not_read`: an SPS-MS3 design puts the
  reporters in MS3, which FASTag does not read).
- **Isobaric kit call.** `reporter_kit` names one kit: what was seen, not
  what it could be. The label mass on the tag ends decides the family: TMT
  (229.162932 Da, TMT 6/10/11) or TMTpro (304.207146 Da, TMTpro 16/18; for
  iTRAQ reporters the same mass is iTRAQ8, 144.102063 Da iTRAQ4), by the
  `-label_out` label call over the tags of the run (the tag ends are counted
  for `-qc_out` too; the call needs a ppm fragment tolerance, most tags
  tagged at it, and 175 C-terminal tag ends). The kit is then the smallest kit of that label that
  holds every observed channel: TMT channels without 131C are `tmt10plex`
  (with both channels of an N/C pair, such as 127N and 127C; `tmt6plex`
  when they are one 6-plex generation's), with 131C
  `tmt11plex`; TMTpro without 134C/135N is `tmt16plex`. A larger kit whose
  extra channels were not seen is never named, nor a kit of the other label.
  `reporter_family_evidence` is `label_mass` (n = tag ends with the label;
  `reporter_label_delta` gives the mass, n = filtered tags) or
  `reporters_only` when the label does not decide (Da tolerance, too few
  tags, no or two labels):
  `reporter_kit_candidates` then lists the smallest kit per label the
  channels allow (e.g. `tmt10plex,tmt16plex`) and `reporter_kit` is that kit
  when only one is left, else `ambiguous`. When exactly one label passed but
  none of its kits holds the observed channels (the TMT label with 134N
  seen, say), the label mass and the channels disagree and no kit is called:
  `reporter_kit` is `conflict`, `reporter_family_evidence` is
  `label_conflict` (n = tag ends with the label; the description states both
  pieces of evidence), `reporter_label_delta` gives the label's mass and
  `reporter_kit_candidates` the kits the channels allow (e.g. `tmt18plex`).
  The GUI shows "Conflict: TMT label, reporters fit TMTpro 18-plex" and
  leaves the run out of the batch majority. Without a present family it is
  `none`, or `not_assessable` when no family could be assessed.
  `reporter_compatible_kits` is kept as before.
- **Reporter channel counts.** `reporter_channel_<label>` (e.g.
  `reporter_channel_127N`) counts the assessable MS2 of the family in which
  the reporter is seen (within 20 ppm, at 3x the spectrum's median peak
  intensity or more), n = the assessable MS2; `_share` is that count over
  n, and the description gives the channel m/z. Every channel of the
  decided label's kits is listed (TMT: the 11 of TMT 6/10/11, so unused
  channels show 0); without a label decision every channel of each present
  family (TMT and TMTpro: 18). No rows when no family is present.
- **Tag yield.** `tag_yield`: the share of the MS2 spectra read whose best
  reported tag has E <= 0.01 (the census's best tag: after `-fasta` when it is
  given). It is the yield of the run as tagged: profile MS2 in an mzML are
  tagged as read and give far fewer tags (PXD000561/PXD000865 profile vs
  centroided conversions: 0.7-10% vs 25-78%), so give centroided input or
  `-pick_profile` for this number and profile input for the measured
  resolution.
- **Redundancy.** `redundancy_share`: the share of the MS2 spectra with peaks
  and a precursor that fall into clusters of size > 1. Two spectra may share
  a cluster when they have the same precursor charge (0 matches 0 only),
  precursor m/z within 10 ppm, 1/K0 within 0.02 when both have one, and a
  binned cosine >= 0.8 over at least 6 shared bins (1.0005 Th bins, square
  root intensities, the 50 most intense peaks after the reporter channels,
  immonium ions and the precursor with its water/ammonia losses and charge
  states are removed). Clusters are complete linkage (every pair linked, the
  most similar merged first) with an RT span of at most 60 s, so a chain of
  spectra cannot stretch a cluster. `redundancy_tag_*` is the same with "the
  same best tag at E <= 0.01" instead of the cosine. The result does not
  depend on `-threads` or on input order; linked groups larger than 300
  spectra are clustered in RT chunks of 300 (`redundancy_components_split`),
  which bounds time (O(300^3) per chunk) and memory (about 0.5 KB per MS2).

- **Ion current** (qc_version 4), from the peaks of every spectrum read (MS1,
  MS2 and MSn; a Thermo `.raw`: the vendor's centroids): a spectrum's TIC is
  its summed finite intensity, its base peak the highest. `tic_area_ms1`,
  `tic_area_ms2` and `tic_area` (every level as one chromatogram, the way an
  instrument's TIC trace shows them) are the areas under the TIC against time
  (trapezoids, intensity x s; n = spectra with a time);
  `base_peak_intensity_max` is the highest base peak of every spectrum (with or
  without a time); `half_tic_median_ms1`
  and `_ms2` are the median half-TIC per level (the fewest peaks, most
  intense first, holding half the TIC, over all the spectrum's peaks; small
  when a few peaks dominate, larger for spread-out signal; the mzQC file
  lists it per spectrum, MS:4000068). Each is `n/a` with the reason in its description when
  it cannot be given: subsampled (it would be the sample's), an mzPeak input
  (it keeps no MS1 peaks) or a Bruker `.d` (read for its MS2 frames only):
  the MS1 and every-spectrum rows, a spectrum whose peaks could not be read
  (the every-spectrum rows are then `n/a` rather than partial, and for an MS1
  the MS1 rows too), a run without MS1 (the MS1 rows only), fewer than two
  spectra with a time.

- **Run-level times and rates** (qc_version 5), the values the mzQC file
  holds too: `run_duration` (first to last spectrum read, s; MS:4000067),
  `ms2_rate` (MS2 with a time per second of `run_duration`, Hz; the mean of
  MS:4000107's quarters), `empty_ms2` (MS2 without a peak of intensity > 0;
  MS:4000100), `peak_density_median_ms2` (median peaks per MS2 as read),
  `injection_time_median_ms1` and `_ms2` (ms, where the input states it:
  mzML MS:1000927, the Thermo trailer) and `cycle_time_median_ms1` (median
  time between consecutive MS1, s; MS:4000192). The medians are true medians
  (the mean of the two middle values for an even count; the mzQC file's
  quartiles are nearest-rank). `n/a` with the reason when there is no value;
  with `-subsample` the run-wide ones (duration, rate, empty MS2, cycle
  time) are `n/a`, the medians cover the spectra read.

- **Tag-end K/R share** (qc_version 6; in the TSV only: PSI-MS has no term
  for it, so an `.mzQC` report does not hold it). `tag_end_kr_share`: of the
  tag ends that match a residue (ungapped tags with E <= 1 that stop one
  residue before the peptide's C-terminus), the share that are K or R,
  labelled K and Arg10 included: `share.kr` of `-digest_out`, with four
  decimals like the other shares (n = those ends). It is a
  tag-based cleavage specificity: about 0.11 when the ends fall on random
  residues, higher after a K/R-specific digest (0.89-0.97 on 22 tryptic
  PXD000561 runs). It is `n/a` with a Da fragment tolerance and when most
  tags come from MS2 tagged at a Da tolerance (ion-trap MS2 are, unless
  `-uniform_tolerance` is given), where the 0.008 Da residue windows do not
  hold. It is not an identification metric and was not tested against
  identification rates.

- **SILAC labels** (qc_version 7; experimental; in the TSV only, and in the
  full table of a QC-only `.mzQC`). `silac`: the labels found, joined by `+`
  (`Lys4`, `Arg6`, `Lys6`, `Lys8`, `Arg10`), or `none`. A label needs pairs of
  light and heavy isotope envelopes that elute together in MS1, more than
  chance gives, and a confirmation from the MS2 of the heavy forms: the heavy
  y1 ion or tags ending in the heavy residue. `silac_unconfirmed`: labels whose
  pairs nothing confirms. Dimethyl and mTRAQ labels have mass differences of
  the same size: of 21 such runs none had a label in `silac`, 10 had one here.
  The descriptions give the pairs and those expected by chance; n is the number
  of precursors with an isotope envelope in MS1. A run with only heavy or only light peptides reads `none`. Pairs of
  the 6 Da shift that look like heavy proline made from Arg10 are never a
  label; the descriptions say so, and without a called Arg10 `Arg6 or Lys6` is
  listed as not confirmed. Both rows are `n/a`, with the reason, for MGF and
  mzPeak input, without MS1 spectra, with `-subsample`, and below 200 such
  precursors. No other output depends on the call. The rules were set on 358 development runs and have not been tested on independent
  runs (doc/DESIGN-digest.md, "Experimental SILAC, reduced").

- **PSM estimate** (only with `-qc_psm_calibration <your lab's table>`; appended at the end, after
  `silac_unconfirmed`; optional rows, so `qc_version` does not count them): how many of the MS2 a database search would
  identify (1 % PSM FDR), estimated from the tag yield as
  `n_tagged x P(id | tagged) + (n - n_tagged) x P(id | untagged)`, n = the
  MS2 read and n_tagged = those with a tag at E <= 0.01 (`ms2_tagged_e001`).
  The two rates and the 90 % interval factor come per analyser class from
  the table (`tools/psm_anchor.py` makes one from a few searched runs; the
  development calibrations FASTag shipped, `-qc_psm_estimate` and
  `-qc_psm_estimate_v2`, were removed in 1.21 because their level does not
  carry over between labs). Rows:
  `psm_estimate_class` (the class of >= 90 % of the MS2; a TOF counts as
  timsTOF only for a Bruker `.d` or a model naming timsTOF), `psm_estimate`,
  `psm_estimate_low`, `psm_estimate_high`, `psm_estimate_fraction` (of the
  MS2 read), `psm_estimate_calibration` (the table's version) and
  `psm_estimate_validated` (0 for every class until one passes the
  preregistered held-out test). Astral, other TOF, mixed or unknown
  analysers (MGF), a run without MS2 or an unreadable table give `n/a` with
  the reason; an interval end that is not a finite number (a class factor
  near the largest double) is `n/a` too. The table may start with a UTF-8
  byte-order mark and hold empty lines or lines of only spaces or tabs;
  they are skipped. The interval is wide (a factor of about 8 either way): a
  planning figure, not a count of identifications. Never written to the mzQC
  file (no PSI-MS term means an estimate).

- **What the PSM estimate is worth.** The preregistered held-out test of the
  v1 estimate (`output/mzqc/RESULT-qc-validation.md` in the project notes,
  2026-12-02) failed: on new projects it ranked runs of one analyser class
  well (Orbitrap Spearman 0.86, ion trap 0.83; not timsTOF, 0.20) but
  overestimated their level by 40 to 160 %, an offset per project (model,
  serial and project explain 52-98 % of the residual variance). Within a
  series of one lab, tag yield ranked runs with Spearman 0.90-0.95. So use
  the number to compare runs of one lab and instrument (relative, over time),
  not as a count for a run of another lab; for absolute numbers anchor it on
  a few runs of your own (below). No class is marked validated.

- **PSM estimate v2** (a `-qc_psm_calibration` table with `p_sparse`). Three bins: MS2 with fewer than 15 peaks of positive intensity
  (near-empty; Sage and MSFragger score none of them by default, and none of
  about 900,000 such development MS2 was identified) x `p_sparse` (0), the
  other tagged MS2 x P(id | tagged), the other untagged MS2 x
  P(id | untagged). Then a QC check: the tag yield of the MS2 that are not
  near-empty below the class's `min_tag_yield` (an acquisition without
  fragment signal) makes the run a QC failure. The shipped table sets only
  this limit; a table may also set `min_median_peaks`, `min_ms2_time_span`
  (last minus first MS2), `min_ms2` and `max_ms1_ms2` (count and ratio are
  not checked when subsampled). The shipped one leaves them out: on
  development data the peak count flagged good runs of labs with sparse
  spectra, the time span ordinary short gradients, and MS2 count and MS1/MS2
  did not mark failed estimates. A run beyond a limit is a QC failure: `psm_estimate`, `_low`, `_high` and
  `_fraction` read `qc_failure` (the description names the values and
  limits). The same seven rows as v1, then `psm_estimate_model` (`v2`),
  `psm_estimate_sparse_ms2` (the near-empty MS2), `psm_estimate_qc` (`pass`
  or `qc_failure`), `psm_estimate_qc_reasons` (`none`, or a comma list of
  `low_tag_yield`, `low_peak_density`, `short_ms2_time_span`,
  `low_ms2_count`, `high_ms1_ms2_ratio`) and `psm_estimate_unflagged` (the
  number either way). A truncated run (acquisition stopped early) is not
  flagged. The desktop app shows a withheld number as n/a
  with where the run lies, not as a verdict.

- **Your own calibration (anchor).** `tools/psm_anchor.py` (FASTag sources;
  Python 3, standard library) refits the three rates on a few runs of your
  lab that a search engine identified: their `-census_out` files and, per run,
  a Sage `results.sage.tsv` or a TSV listing the identified scans.
  `-qc_psm_calibration <table>` then uses it. On the v1 study's test runs
  (development data for v2; leave one run out within a project, 34 runs of
  12 projects) the anchored estimate was off by a median 18 % (the shipped
  table: 82 % on the same runs), 90 % within x/÷ 2.8 (the table's factor);
  the worst cases were projects whose anchor or predicted run had failed.

None of these is a quality call, and none has been validated as one: the
resolution measurement was tested on synthetic profiles of known width, the
counts against ThermoRawFileParser's metadata on 8 Orbitrap runs, and
redundancy purity on identified spectra is still open.

### Run QC as mzQC

When the `-qc_out` name ends in `.mzQC` (in any case: `run.mzQC`,
`run.MZQC`), FASTag writes the run QC as an
[mzQC 1.0.0](https://github.com/HUPO-PSI/mzQC) file instead of the TSV, for
QC pipelines that read mzQC (pymzqc, rmzqc, PTXQC, QCloud). Any other name
writes the TSV above, unchanged. Every other output is the same either way,
and the file is written like every other output: to a temporary file,
renamed when the run succeeds, nothing kept when it fails.

The file holds one `runQuality` for the input. Its values are the TSV's,
taken from the same rows; only metrics with a PSI-MS QC term are written
(PSI-MS CV 4.2.18, the only vocabulary listed: its release holds the UO
units used):

| mzQC metric | From the TSV |
|---|---|
| MS:4000059 number of MS1 spectra (UO:0000189 count unit) | `count_ms1` |
| MS:4000060 number of MS2 spectra (UO:0000189) | `count_ms2` |
| MS:4000063 MS2 known precursor charges fractions: table of MS:1000041 charge state and UO:0000191 fraction | `precursor_charge_<z>` / `count_ms2`, rows 1 to the highest charge seen, at most 6; the row of 6 holds 6 and every higher charge (the CV: the highest row is that charge or higher) |
| MS:4000064 MS2 unknown and likely precursor charges fractions: the same table, charge 0 | `precursor_charge_0` / `count_ms2` |
| MS:4000175 median, MS:4000173 mean MS2 precursor charge in all spectra | over the MS2 with a charge |
| MS:4000169 ratio of 3+ over 2+ of all MS2 known precursor charges | `precursor_charge_3` / `precursor_charge_2` |

Tag yield, MS2 redundancy, the counts per analyser class, the resolution and
the isobaric kit call have no PSI-MS term yet; they stay in the TSV (terms
for tag yield and MS2 redundancy are to be requested). No custom accessions
are written. A metric whose denominator is 0 is left out (no MS2: no charge
metric; no 2+: no ratio). With `-subsample` the spectrum counts are left
out (they would be the sample's, not the run's) and the file's `description`
says the charge metrics cover the spectra read; a subsampled run with no
MS2 read and no MS1 injection time has nothing to write and fails (exit 5).

The `metadata` names FASTag (MS:1003399 quality control software, value
FASTag, with its version and https://github.com/okohlbacher/FASTag) and the
input: its base name, a `file:` URI of its absolute path, its format (mzML
MS:1000584, MGF MS:1001062, mzPeak MS:1003610, Thermo RAW MS:1000563, Bruker
TDF MS:1002817) and, where the input states them, the instrument model
MS:1000031 and serial number MS:1000529 (MGF states neither), and
centroid MS:1000127 or profile MS:1000128 when every spectrum of an mzML
states the same one (never for MGF or vendor files, whose readers choose the
representation). `creationDate` is the time of writing in UTC, or
`SOURCE_DATE_EPOCH` when that is set, for reproducible files. Every file
FASTag writes in its tests passes pymzqc 1.0.3's syntax check against the
mzQC schema v1.0.0 and its semantic check, and each value read back equals
the TSV's (`test/mzqc_cli_test.sh`).

**ID-free metrics from the spectra read** (only in the mzQC file). With a
`.mzQC` name FASTag also keeps, for every spectrum the tagging pass reads, its
precursor intensity and isolation window, its ion injection time, and for
every MS2 the number of peaks, their summed intensity (TIC) and a
signal-to-noise ratio; a TSV name does not read the injection times. The file
then also holds:

| mzQC metric | Value |
|---|---|
| MS:4000100 number of empty MS2 scans (count) | MS2 without a peak or with every intensity 0 |
| MS:4000067 MS run duration (s) | last minus first scan time read (times the input states) |
| MS:4000225 number of distinct precursor m/z values (count) | every selected ion m/z (MS:1000744) the MS2 state, rounded to 2 decimals (the tolerance the CV term fixes); an isolation target that stands in for a missing one does not count |
| MS:4000224 MS2 precursor isolation window median width (m/z) | lower + upper isolation offset of each MS2's first precursor |
| MS:4000062 MS2 density quantiles (count); MS:4000112-4000115 mean, sigma, low and high outliers | peaks per MS2 as read |
| MS:4000116 MS2 precursor intensity distribution (intensity unit); MS:4000117-4000120 mean, sigma, outliers; MS:4000160 range | first precursor's intensity > 0 as the input states it (mzML MS:1000042, MGF `PEPMASS`) |
| MS:4000126 MS2 signal-to-noise ratio quantiles; MS:4000127-4000130 mean, sigma, outliers | per MS2: its highest intensity over the median of its intensities > 0 (the median is the noise estimate) |
| MS:4000107 MS2 frequency in equal parts of subsequent RT (Hz) | MS2 per second in each of four equal parts of the run's time span (the term's name; its definition's "retention time quantiles" read as those parts) |
| MS:4000185 MS2 quantile RT fraction | the time from the first MS2 to the quartile MS2 and on to the last, each over the run duration |
| MS:4000212 MS2 total ion current (table: MS:1000285, UO:0000010) | TIC and time of every MS2 |
| MS:4000030 area under TIC in MS2; MS:4000029 in MS1; MS:4000155 area under TIC (every level) | the TSV's `tic_area_ms2`, `tic_area_ms1`, `tic_area` |
| MS:4000156 area under TIC RT quantiles | the area of the TIC curve of every spectrum (linear between spectra) in each of the four equal parts of the run's span |
| MS:4000202 base peak intensity maximum (intensity unit) | the TSV's `base_peak_intensity_max` |
| MS:4000203 base peak intensity maxima per time ranges (table: MS:1000505, UO:0000010 start, NCIT:C25330 duration) | the highest base peak in each of those four parts that has a spectrum |
| MS:4000068 spectra half-TIC (table: UO:0000191 fraction, MS:1000767 native id) | every spectrum with a TIC > 0 |
| MS:4000105 ion injection parameters (table: MS:1000767 native id, MS:1000927 ms, MS:1000511 MS level) | every spectrum whose (first) scan states an injection time |
| MS:4000131-4000135 MS1, MS:4000136-4000140 MS2 ion collection time quartiles, mean, sigma, outliers (ms) | mzML MS:1000927 (also through a param group; a value in seconds is converted), the Thermo trailer's "Ion Injection Time (ms)" |
| MS:4000192 MS1 median cycle time (s) | median time between consecutive MS1 scans |

Quantiles are by nearest rank (Q_k is the sorted value at rank ceil(k n /
4), always an observed value: MS:4000062 holds counts), sigma is the sample
standard deviation, and outliers are the values below Q1 - 1.5 IQR or above
Q3 + 1.5 IQR (Tukey), listed in ascending order; the file's `description`
states these definitions, as the CV terms ask ("an in-file defined
threshold"). A metric without data is left out (no injection time, no
precursor intensity: MGF and the fixtures rarely state them; a Bruker `.d`
states no injection time). With `-subsample` the run-wide counts, times,
rates and per-scan tables (MS:4000100, 4000067, 4000225, 4000107, 4000185,
4000212, 4000030, 4000105, 4000192 and the ion current, MS:4000029, 4000155,
4000156, 4000202, 4000203, 4000068) are left out and the distributions cover
the spectra read. Known limits: a precursor intensity of 0 counts as not
stated (OpenMS's readers cannot tell the two apart); only the first scan of a
multi-scan spectrum gives an injection time; on OpenMS's mzML reader (used
with `-out_spectra`) a selected ion without an m/z takes the isolation
target and counts for MS:4000225, and only the first selected ion of each
precursor is read. The ion-current metrics equal the TSV's rows (see Run QC
report; their run-time cost is stated there). The
test reads every mzML and MGF fixture independently in Python (cvParams,
param groups, binary arrays) and requires the same values; that checks
FASTag's reading and arithmetic against the definitions above, not the
definitions themselves.

**In an mzPeak archive.** When the same run also writes `-out_spectra
<name>.mzpeak`, the mzQC document is added to that archive as the member
`run.mzQC` (at the root, stored uncompressed like every member, byte for
byte the `-qc_out` file), listed in `mzpeak_index.json` with `entity_type`
and `data_kind` "other", its SHA-512 `checksum` and `parameters`
[MS:1003160 mzQC format]; the index stays the last member. Readers that do
not know "other" members read the spectra as before (FASTag tags the archive
exactly as one without the member; mzPeakValidator reports nothing new for it). Only the
archive this run writes is changed, before it is renamed into place; an
input archive is never modified. With a TSV `-qc_out` name nothing is
embedded. A build without libzip refuses the combination (exit 5) rather than
write an archive without the member.

### Reading mzQC: comparing runs (-qc_merge) and the app's reader (-qc_read)

FASTag reads mzQC 1.0 files with OpenMS's reader (`MzQCFile::load`, OpenMS/OpenMS#11039), which checks each
file against the mzQC 1.0.0 schema rules; a file it refuses is named with the reason. Both modes tag nothing and
take no `-in` or `-out`.

**`-qc_merge <a.mzQC> <b.mzQC> ...`** combines the run QC of several runs (FASTag's `-qc_out <name>.mzQC` files,
or any mzQC file with runQualities):

```bash
FASTag -qc_merge runs/*.mzQC -qc_merge_out batch.mzQC -qc_merge_tsv batch.qc.tsv
```

- `-qc_merge_out`: one mzQC file with every input's runQualities as read, each naming its inputFile, and one
  setQuality ("set of N runs") listing all their inputFiles, FASTag as analysisSoftware, and for every PSI-MS
  (MS:) metric that is a single number in at least one run, the **five-number summary** across the runs that state
  it: minimum, first quartile, median, third quartile and maximum as an n-tuple under the metric's own accession,
  name, definition and unit (quartiles by linear interpolation between order statistics, R type 7, numpy's
  default). The file's description says so. Tables, tuples, strings and terms of other vocabularies (e.g. the
  legacy QC: terms of OpenMS QCCalculator) are not summarised. The mzQC term definitions are written per run;
  using a run metric's term for its summary across a set is FASTag's choice (the PSI-MS CV has no set terms for
  these metrics yet).
- `-qc_merge_tsv`: a comparison table, one row per summarised metric (`accession`, `name`, `unit`), one column per
  run (its label), then `n` (the runs that state it), `min`, `q1`, `median`, `q3`, `max`.

Refused (exit code, nothing written): a file that is not valid mzQC 1.0 (3), a missing file (1), a file without
runQuality (11), fewer than two runs (11), the same run twice, i.e. two runs naming the same inputFile location
(compared percent-decoded; 11), no `-qc_merge_out` and no `-qc_merge_tsv` (6). mzQC requires labels to be unique within a file, and an
inputFile name to stand for one location. Runs whose labels or inputFile names clash, such as `run.mzML` in two
folders, get the shortest names their folders make distinct (`a/run.mzML`, label `a/run`), else (when that name is
taken too) a ` [k]` suffix, and a warning lists each. A setQuality of an input is not carried over (a warning says
so); the set is made again from all runs. Inputs that list two releases of a controlled vocabulary are refused
(exit 11): the runs keep the term definitions of their own release, and a file names one release. The merged file passes pymzqc's schema and
semantic checks; the set metrics and the table are recomputed independently in the tests
(`test/mzqc_read_cli_test.sh`, `test/mzqc_set_check.py`).

**`-qc_read <file.mzQC>`** prints, on stdout, the run QC of an mzQC file of one run as the rows of the `-qc_out`
TSV that its metrics give back. The desktop app shows a run that wrote its QC as `.mzQC` through it. A FASTag
run's values are the TSV report's, byte for byte (checked on every test fixture):

| TSV rows | from |
|---|---|
| `run version`, `run input` | analysisSoftware FASTag's version, the inputFile name |
| `run qc_source` | `mzQC` (the report was read from an mzQC file) |
| `instrument_model`, `instrument_serial_number` | fileProperties MS:1000031, MS:1000529 |
| `count_ms1`, `count_ms2` | MS:4000059, MS:4000060 |
| `precursor_charge_<z>`, `precursor_charge_<z>_share` | MS:4000063/64 fractions x `count_ms2` (shares only for a subsampled run, or when the product is not a whole number); FASTag's row of 6 holds 6 and higher and is given back as `precursor_charge_6plus` |
| `tic_area_ms1`, `tic_area_ms2`, `tic_area`, `base_peak_intensity_max` | MS:4000029, 4000030, 4000155, 4000202 |
| `run_duration`, `empty_ms2`, `cycle_time_median_ms1` | MS:4000067, 4000100, 4000192 |
| `ms2_rate` | the MS2 of MS:4000107's quarters over MS:4000067 |
| `injection_time_median_ms1`, `_ms2` | the median of MS:4000105's injection times of that MS level |

Everything without a PSI-MS term (tag yield, redundancy, the kit call, resolution, the counts per analyser
class) is in the TSV only; `peak_density_median_ms2` and the half-TIC medians are not given back (the file
holds the peak-count quartiles by nearest rank, and no MS level per half-TIC value).

## Subsumed tags

Under `-tag_length` with several lengths, or with `-extension`, a spectrum's
rows include shorter tags read off part of a longer tag's ladder. By default
(by default) FASTag leaves such a tag out of `-out`: a row is
subsumed by another row of the same spectrum when both have the same
fragment charge, ion series and precursor hypothesis, its path peaks are a
contiguous run of the other's (m/z compared exactly) and on those peaks the
other row reads exactly its residues, step by step (a gap step carries two;
inline modifications as written; the same residues elsewhere in the other
row do not count), and the other row is at least as significant: its E-value is at most the row's
own. A longer tag with a worse E-value therefore keeps the shorter one. Of
two rows on the same peaks with the same sequence the one with the lower
E-value is kept (ties: the earlier row). An unscored E-value (NaN) counts as
+infinity: such a row gives way to any row it lies in and makes only other
unscored rows give way. The rule is transitive (A in B in C with E(C) <=
E(B) <= E(A)), so every row left out lies in a written row whose E-value is
at most its own. Measured on PXD003531 (Sage PSMs at 1% q, `-tag_length 3 4
5`): the rule drops 41.3% of the rows and 1.30% of the PSM spectra lose their
only correct tag; leaving out every contained tag regardless of E-value would
drop 47.6% and lose 3.2%, because a correct short tag often lies in a longer
one extended past its correct part. Held out on PXD020401 (same settings) it
drops 45.1% of the rows and 0.85% of the PSM spectra lose their only correct
tag (41 of the 4,798 with a correct tag, in a 5,000-spectrum sample). (PXD003531 is TiO2
phospho-enriched, and its search had Phospho variable. PXD020401 was blocked
with N-ethylmaleimide and then carbamidomethylated, but its search had
Carbamidomethyl fixed and missed the NEM peptides. Measured again with 1.22.0
on all its PSM spectra instead of the sample, 0.95% lose their only correct tag
with Carbamidomethyl fixed and 0.98% with the C forms variable.) A gapped tag lies only in a tag with
the same gap; the same peaks read as b/y and as c/z• are two readings, not one.
The test runs on the final rows of the spectrum, after every merge and cap, so
a dropped row frees no slot; the remaining rows keep their order. Only `-out`
and what follows its rows (`q_db`, the reported counts and the census
`n_reported`) lose them; the digest, label and alkylation reports, the census
tag statistics, the species evidence, `-recon_out`, `-recon_id_out`,
`-delta_out`, `-qc_out` and the `-out_spectra` choice of spectra with a target
tag count every row, so they do not depend on the option. With `-fasta`, rows
the filter drops neither subsume nor are subsumed, and a row is only subsumed
by a row of its own hit class: a target row never gives way to an
entrapment-only (`efwd`/`erev`) row, nor the other way round. The run summary prints `Subsumed tags dropped: n`. At a single seed
length without extension every row has the same length and none lies in
another, so the defaults write what `off` writes. `-keep_subsumed_tags` keeps
every row. For tests, `FASTAG_PATH_PEAKS=1` adds a last column `path_mz` with
each row's path peaks (`;`-separated, the two peaks of a gap step joined by
`:`), the peaks and steps the rule compares.

## Terminal anchors

A tag's flanks assume its low peak is a C-terminal ion (y, or z• under c/z);
read reversed, the low peak is an N-terminal ion (b, or c) and the flanks
carry the series' reversed offset (+H2O for b/y, −15.0347 Da for c/z•).
`-columns terminus` tests both readings for a peptide terminus and appends two
columns after all other optional ones (`q_db` aside): `series` and
`terminus`. For each reading the unclamped flanks are taken from the low
peak, the tag's residue masses and the precursor of the row's hypothesis, as
`nterm_mass` and `cterm_mass` are (reading y/z: N = M − (low + residues) −
(H2O − offC), C = low − offC; reading b/c: N = C(y/z) + reversed offset,
C = N(y/z) − reversed offset, with low as a neutral mass at the tag's
charge). Each side is tested on its own: the
one read from the peaks (C for y/z, N for b/c) within the fragment tolerance
at the low peak times the fragment charge, the one from the precursor within
that plus the fragment tolerance at the precursor m/z times the precursor
charge, also at the `-precursor_isotope_errors` offsets relative to the row's (k ×
1.00336 Da); without a precursor only the peak side is tested. A side within
its tolerance of 0 or of a terminal modification of the run (N-term or
protein N-term, C-term or protein C-term, fixed or variable) is `N` or `C`;
one residue away (the tagger's residues with the run's modifications) is
`N+K`, several `N+[KQ]` (I and L give `[IL]`); never two residues. Tokens N
side first, comma-separated. A reading is anchored when it has a token.

`terminus` lists every token found: the anchored reading's tokens (`C+K`:
the low peak is y1 of a C-terminal K; `N`; `N+M[Oxidation],C`), both lists as
`y:<tokens>;b:<tokens>` (`z:`/`c:` under c/z) when both readings are
anchored, `-` when neither is. Only some kinds of token decide `series`, the
ones that held when measured at 20 ppm on PXD003531 (development) and
PXD020401 (held out), the decision rule fixed before the held-out set was
read:

- used: any N-side token (`N`, b1 = `N+X` from the peaks, y(n−1) = `N+X`
  from the precursor); the C terminus itself (`C`); y1 of a C-terminal K or
  R (`C+K`, `C+R` on the peak side of a y/z reading; the run's K and R with
  their fixed modifications, not a variably modified `K[…]`); a C-terminal
  set holding a bare K or R, such as `C+[KQ]`, on either side;
- not used: a C-terminal K or R alone on the precursor side (b(n−1), 87% /
  94% right), and any other C-terminal residue on either side (86% / 23%:
  W read off the isobaric dipeptides GE, AD, SV, or b2 of FG; E after an
  N-terminal Met oxidation).

Tokens with one used side are used. `series` is the one reading anchored
through a used token (`b` or `y`), and `-` when none or both are;
called that way it was right for 99.8% of the correct tags it called on
PXD003531 and 99.9% on PXD020401 (6,532 of 6,547 and 4,612 of 4,615, about
12% and 16% of the correct tags; taking every token, 99.5% and 99.3%). The
PXD020401 truth had Carbamidomethyl fixed, although the run was blocked with
N-ethylmaleimide and then carbamidomethylated; on all its PSM spectra, with the
C forms variable, the call is right for 99.95% (19,667 of 19,677) as with
Carbamidomethyl fixed, and covers 15% of the correct tags instead of 16%. The
c/z kinds were not measured, so a c/z row's `series` is always `-`; its
`terminus` still lists the tokens (`z:`/`c:` when both readings have some;
the GUI shows a c/z anchor as likely at most). Above 25 ppm or 0.02 Da fragment tolerance (an
ion trap, a Da run; under the per-analyser tolerance the spectrum's own
tolerance) `series` is `-`: the precursor-side window then meets a residue
by chance; `terminus` is still filled. A fixed modification on K or R (TMT)
is in the residue mass, and a fixed N-terminal label is a terminal target, so
b1 of a labelled peptide reads `N+A`. The desktop GUI uses the same kinds and
the same tolerance gate for its terminal anchor. Not with `-stream`.

## Assembly export

`-columns res_conf` appends per-residue confidences (0–100, N→C, one per residue; a
gap's two residues share their single pair score — the mass evidence supports
the pair, not either identity). `tools/tags_to_denovo.py` converts a
`-columns res_conf` TSV into the read formats antibody-assembly tools consume (Stitch
PEAKS-style CSV, ALPS), thinning to the best tag per spectrum by default —
FASTag's per-spectrum tags are correlated re-reads of one ladder, and
exporting all of them would inflate assembly consensus ~50-fold. I and L are
reported as L throughout; contigs will show L where I may be correct,
including in CDRs.

## Species detection

`-species_out` infers which taxa a run's tags come from — a native tag→taxon
classifier, no database search. Off by default (it maps a ~1 GB k-mer index),
and a complete request on its own:

```bash
FASTag -in run.mzML -out run.tags.tsv -species_out auto -tag_length 7
```

Each tag's k-mers are looked up in a reduced reference index; the taxa carrying
the whole tag vote, votes roll up the NCBI taxonomy, and each node is tested
against its background breadth. Output is a ranked TSV
(`rank taxid name observed adjusted expected log_pvalue qvalue`), one call per
taxon at `-species_rank` (genus by default), ordered by `adjusted` and showing
at most 50 rows. A taxon needs at least 5 supporting spectra to be tested; taxa
with fewer are not listed. `adjusted` is the observed spectrum count, or with
`-species_deconvolve` the deconvolved estimate; it does not use `expected`, so
on a small or low-resolution run a large proteome that collects chance 7-mer
hits can outrank the true genus (q stays the better guide there).

**Only ungapped tags vote.** A gap spells two residues from one summed mass, and
an exact k-mer lookup cannot tell an inferred residue from an observed one — on
PXD000001, admitting gapped tags drops the true genus from rank 1 to rank 20.
`-species_use_gapped` admits them anyway.

**A spectrum counts for the taxa of its best tag.** A spectrum is one peptide,
but up to `-max_tags` tags are reported for it, most of them wrong readings.
Up to 1.9.0 a spectrum counted for every taxon that ANY of its tags supported,
so each wrong tag added the taxa its 7-mer hit by chance, and a taxon's count
grew with the number of tags reported per spectrum. Large and widely shared
proteomes collected most of those chance hits, and changes that only reorder or
admit lower-ranked tags moved the ranking. Now a spectrum counts for the taxa of
its lowest-E-value tag that maps into the index, judged by the `evalue` column
as written in the tag TSV (6 significant digits, so E-values that print alike
tie; ties are united; with `-species_use_gapped` a gapped row competes with its
`-gap_penalty`-inflated value). (`-species_evidence all`, which restored the union, was removed in 1.21.)

**With `-fasta`, only the written rows vote.** A tag that does not occur in the
FASTA is not written and does not count, so the report then ranks only the taxa
of the database matches. Run `-species_out` without `-fasta` to see what the sample
contains.

`-species_deconvolve` subtracts the evidence a taxon earns only by resembling a
stronger one, which is what makes near neighbours rank. It is opt-in: it turns
the PXD000001 tail from Oryza/Zea into Pectobacterium's real relatives
Dickeya/Yersinia, but it also suppresses genuine low-abundance taxa, and on a
human run it disperses the mammalian block without improving the margin. See
[doc/SPECIES-DETECTOR.md](doc/SPECIES-DETECTOR.md) for the numbers.

**Decoy-based calls (opt-in, experimental).** `-species_call decoy` appends `call
call_reason decoy_spectra decoy_expected decoy_qvalue share lod` to every row:
`present`, `no_call` (low_resolution, few_spectra, near_neighbour) or
`not_detected` with a detection limit, never "absent". A taxon is tested on the
spectra it explains alone, that is, without those it shares with a taxon
already called present, against decoy tags looked up like the tags;
`decoy_expected` is the count expected without the taxon (`expected` keeps its
1.10 meaning) and `share` the exclusive spectra over the run's spectra with
taxon evidence. The shipped parameters are provisional: set on development
runs, not tested on held-out data, so `call` and `decoy_qvalue` are not
calibrated. See
[doc/SPECIES-DETECTOR.md](doc/SPECIES-DETECTOR.md).

**Explain-away calls (removed in 1.14).** `-species_call explain` (1.13)
called the taxa one at a time, strongest first, each on its distinct tags in
spectra no taxon called before it explained. Its held-out test FAILED (62
public runs, `acc113r/species`): 0.50 false genus calls per run against 5.98
for the decoy call (primary, passes), but recovery 38/105 against 77/105
(guard, fails). It was removed in 1.14 with `-species_reagents`, which only it
read (both refused since 1.21, see Removed options). The default
(`none`) and the decoy call are unchanged.

**Both tag orientations (opt-in).** Tags are written N->C under a y-ion
assumption, so a tag read from b ions is written reversed, and the species report
looks up only the written reading. `-species_orientation both` looks up both
readings: one informative reading is used, two are intersected, and a tag
whose readings share no taxon is skipped (so counts can fall as well as
rise). No analytic background follows from that rule, so the analytic
`log_pvalue` and `qvalue` columns are NA under `both`, with or without
`-species_call decoy`, and a warning says so; the decoy-based value is the
`decoy_qvalue` (and `call`) of `-species_call decoy`. It is
not coupled to `-db_orientation`, whose default (both) would otherwise change
the species report.

The longest `-tag_length` plus 2 × `-extension` must reach the index k (7).
Otherwise no tag can be long enough to look up, and FASTag refuses the run up
front rather than writing an empty report. Only tags of at least k residues
after extension are looked up (or `-species_min_length` residues, if that is
larger). Pair `-species_out` with `-subsample 10%` for a fast call on a large
run.

**Get the index.** Every release bundle carries the full k-mer index, so
the species report works out of the box; only a source build needs the download:

| bundle | NCBI dumps (`nodes.dmp`, `names.dmp`) | k-mer index `tax_k7.taxdb` (~1.06 GB), or packed `tax_k7.ftz` (219 MB) | `MANIFEST.json` |
|---|---|---|---|
| CLI: Linux x64/arm64 `.tar.gz`, macOS arm64 `.dmg`, Windows x64 `.zip` (`share-FASTag-taxonomy/`) | yes | **yes** | yes |
| Desktop app: macOS `.dmg`, Linux `.deb`, `.tar.gz` and `.AppImage` (x64, arm64), Windows installer (`resources/fastag/share/FASTag/taxonomy/`) | yes | **yes** | yes |
| Homebrew casks `fastag`, `fastag-cli` (the two macOS `.dmg`) | yes | **yes** | yes |
| Index-only asset `FASTag-<version>-taxonomy-k7.tar.gz` / `.tar.xz` (+ `.sha256`) on every release | yes | **yes** | yes |
| Source tree / source archive (`data/taxonomy/`) | yes | no: download the index-only asset | `manifests/<data tag>.json` |
| CI artifacts of pull requests and pushes to main | yes | no | no |

For a source build, an upgrade of an older install or a
`FASTAG_TAXONOMY_DIR` setup, extract the index-only asset
(`FASTag-taxonomy-k7.tar.gz` up to 1.14.0) into the FASTag directory:

```bash
tar xzf FASTag-<version>-taxonomy-k7.tar.gz -C /path/to/FASTag/   # -> share-FASTag-taxonomy/
```

For a FASTag run from its build tree, run `python3 tools/fetch_taxonomy_index.py`
once instead (it downloads the pinned asset into `~/.cache/fastag` and checks
its sha256): every later `cmake --build` puts the index beside the binary with
the rest of `data/taxonomy`. `-DFASTAG_TAXONOMY_INDEX_DIR=<folder or
tax_k7.taxdb>` names a copy you already have ([BUILDING.md](BUILDING.md)).

`MANIFEST.json` names what the index was built from: the UniProt reference
proteomes, the NCBI taxdump, the build commands and the sha256 of every file.
For the index shipped since 2026-09-01 it was reconstructed afterwards and
lacks the UniProt release and the proteome checksums; see
[data/taxonomy/README.md](data/taxonomy/README.md). The index is derived from
UniProt (CC BY 4.0) and the dumps from NCBI Taxonomy (public domain); see
"Licence and provenance".

FASTag looks for the taxonomy in `FASTAG_TAXONOMY_DIR` if that is set to a
directory. Otherwise it looks beside the executable, in
`../share/FASTag/taxonomy` (an installed tree), `share-FASTag-taxonomy/` (the
release archive) or `taxonomy/`, and prefers a folder that holds the index over
one that holds only the NCBI dumps. Set `FASTAG_TAXONOMY_DIR` to use a custom or
larger reference set, or to run a binary outside its install tree; see
[data/taxonomy/README.md](data/taxonomy/README.md). `-taxdb`,
`-taxonomy_nodes` and `-taxonomy_names` override the lookup.

Index rebuilds ship as their own `taxonomy-k7-YYYYMMDD` **pre-release** — a
normal release would take GitHub's "Latest" slot, and every `releases/latest`
link above would show the index instead of the binaries.

The index is a bit-packed, memory-mapped format (`FTX2`): a 50-taxon index is
~1 GB on disk and **under 1 GB resident**, and loads instantly. Its packed form
`tax_k7.ftz` (219 MB, `buildtaxdb --pack`) loads too: the first run unpacks it
once into a per-user cache folder (`FASTAG_TAXDB_CACHE` overrides it), later runs
map that file, with the same reports. Where both are bundled the `.ftz` is used
(a `.taxdb` beside it is a leftover, and the run warns); `-taxdb` names any index
([data/taxonomy/README.md](data/taxonomy/README.md), "The packed form"). Rebuild it from
`data/taxonomy/reference-set.tsv` with `tools/fetch_reference_set.py` +
`buildtaxdb` (deterministic, so a checksum verifies a download).

**Read it as genus/family, not species.** The reference set is ~50
representative proteomes (model organisms, MS contaminants, common pathogens, gut
microbiome, archaea), one per genus. Short peptide 7-mers cannot separate close
relatives: on a human sample *Homo* ranks first but *Macaca*, *Bos*, *Sus* follow
within a few percent, because mammalian proteomes share most 7-mers. `q` is a
ranking aid, not a calibrated FDR: its background is a stand-in, and no
simple null model reproduces mixed (chimeric) spectra. Reagent
genera (*Bos*, *Sus*, *Oryctolagus*…) appear in almost any run — the GUI flags
them; in the TSV they are simply present.

## Demo data

Public runs from [ProteomeXchange](https://www.proteomexchange.org)/PRIDE,
spanning two vendors and three instruments:

| dataset | instrument | accession | file | convert with |
|---|---|---|---|---|
| HeLa, real ddaPASEF | Bruker timsTOF Pro | [PXD054073](https://www.ebi.ac.uk/pride/archive/projects/PXD054073) | `HeLa_T2_DDA_E_A_nLC_timspro_R02.d.7z` (3.17 GB) | `brfp convert -i <.d> -f 2 -o out.mzML` |
| Label-free DDA | Orbitrap Astral | [PXD076528](https://www.ebi.ac.uk/pride/archive/projects/PXD076528) | `7673_YD12_P116861_S00_R1.raw` (2.4 GB) | `ThermoRawFileParser -i in.raw -b out.mzML -f 2` |
| *Erwinia carotovora*, TMT6 | LTQ Orbitrap Velos (HCD) | [PXD000001](https://www.ebi.ac.uk/pride/archive/projects/PXD000001) | `TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210.mzML` (450 MB), with its Mascot search `F063721.dat` | already mzML |

The PXD054073 deposit also holds an AlphaTims MGF of the same run
(`HeLa_T2_DDA_E_A_nLC_timspro_R02.filtered.mgf`), which FASTag reads as is.

All three are high-resolution MS2 and want the 20 ppm default. Run PXD000001
with `-fixed_modifications "Methylthio (C)" "TMT6plex (K)" "TMT6plex (N-term)"`.
Ion-trap MS2 that the file marks as such is tagged at 0.5 Da without a setting
(the per-analyser tolerance); otherwise set `-fragment_tolerance 0.3
-fragment_tolerance_unit Da`, and read the instrument out of the file itself
before picking a tolerance: a
repository catalogue can label a deposit by its main instrument while single
files come from another. See [doc/TEST-DATA.md](doc/TEST-DATA.md) for the
provenance and what each dataset is useful for comparing.

A small example that runs in a second, `examples/Ecoli_MS2_small.mzML` (139 ion-trap MS2
spectra) with `examples/Ecoli_MS2_small.fasta` (three proteins), ships in the release
bundles and is in the source tree under `test/fixtures/`; [doc/TUTORIAL.md](doc/TUTORIAL.md)
walks through it and through PXD000001 with the expected results.

## Performance

**FASTag 1.23.1 against DirecTag 1.4.21142 on 12 public runs** (preregistered
benchmark [directag-bench-2](bench/results/directag-bench-2/RESULT.md) with its
amendments 1 to 3, measured on 2026-12-15 on one node with two AMD EPYC 9654). On 12
selected public ProteomeXchange runs from five instrument classes, tagged from
identical MGF files written before timing (conversion not timed), with DirecTag's
settings and both tools on the same 128 cores of one node, the DirecTag
1.4.21142/FASTag 1.23.1 wall-time ratio was 2.3× to 65× (median 29×), and the
DirecTag/FASTag peak-memory ratio 0.84× to 16× (median 12×). On one core the
wall-time ratio was 2.8× to 9.6× (median 4.8×). FASTag used more peak memory than
DirecTag on two small runs: O1 (PXD000001) at 32 threads and Q1 (PXD069532) at 32
and 128 threads (86.5 MiB against 84.0 MiB; 69.0 and 75.0 MiB against 63.0 MiB).

DirecTag/FASTag ratios per instrument class, median (range over the class's runs):

| class (runs) | wall time, 128 threads | wall time, 1 thread | peak memory, 128 threads |
|---|---|---|---|
| Orbitrap HCD (3) | 27× (3.2–38) | 4.1× (2.8–4.7) | 11× (1.0–14) |
| ion-trap CID (3) | 22× (8.6–39) | 8.2× (6.2–8.5) | 12× (5.6–14) |
| timsTOF ddaPASEF (3) | 33× (24–54) | 4.8× (4.5–4.9) | 12× (9.7–16) |
| Q-TOF (2) | 17× (2.3–32) | 6.6× (3.6–9.6) | 7.1× (0.84–13) |
| Orbitrap Astral (1, A2) | 65× | 5.0× | 14× |
| **all 12 runs** | **29× (2.3–65)** | **4.8× (2.8–9.6)** | **12× (0.84–16)** |
| the 11 runs without A2 | 27× (2.3–54) | 4.8× (2.8–9.6) | 12× (0.84–16) |

At 128 threads the wall-time ratio was larger on larger runs: median 8.6× on the
five small runs (under 50,000 MS2 in the MGF), 33× on the five medium runs and 46× on
the two large runs (over 150,000); on one core it was not (6.2×, 4.9× and 4.7×). A2,
the only Astral run, was picked by a fixed rule after the first session's timings
had been read (it replaced A1, a DIA run that FASTag refuses), so the figures without
it are given as well, as the amendment requires. The panel was picked by hand: these
figures describe these 12 runs, not every instrument or file. Both tools read the
same MGF because in a pilot DirecTag 1.4.21142 refused the OpenMS FileConverter
mzML of two panel runs (I1, O2) and the msconvert mzML of another ZenoTOF run from
Q2's project (PXD079630), and it is known to refuse timsTOF mzML with ion mobility
and Astral mzML; the MGF also leaves DirecTag's mzML
reading and centroiding, and FASTag's mzML reader, out of the timing. Settings: tag length 3, 50 tags, 100 peaks, no gaps,
no deisotoping, 0.02 Da (0.5 Da on the three ion-trap runs); 1, 8, 32 and 128
threads, pinned to the same cores for both tools; one uncounted warm-up, median of
3 runs; wall time and peak RSS of the whole run from `/usr/bin/time -v`. Protocol,
run list, frozen scripts and digests:
[PREREG.md](bench/results/directag-bench-2/PREREG.md) (tags `prereg/directag-bench-2`,
`prereg/directag-bench-2a`, `prereg/directag-bench-2b` and `prereg/directag-bench-2c`);
per-run rows, ratios and summaries of every session, and the staging logs:
[bench/results/directag-bench-2](bench/results/directag-bench-2/RESULT.md). During the
1.23.1 session another job ran on the node for about five minutes, contrary to the
protocol; it overlapped the last 18 s of one DirecTag run, the fastest of its three
repetitions, so no median changed (see the record).

**One large run (not part of the panel above).** FASTag 1.23.1 (measured on
2026-12-15) against DirecTag 1.4.21142 (measured on 2026-12-13), on the same node (384
hardware threads, node-local NVMe, load per core below 0.25 before every run), 128
threads, DirecTag's settings (tag length 3, 50 tags, 100 peaks, no gaps, no
deisotoping, 0.02 Da), warm page cache, one uncounted FASTag warm-up, median of 3 runs,
wall time and peak RSS from `/usr/bin/time -v`, end to end including reading the
input and writing the tags:

| data set | FASTag 1.23.1 | DirecTag 1.4.21142 |
|---|---|---|
| [PXD047793](https://www.ebi.ac.uk/pride/archive/projects/PXD047793) timsTOF, diaTracer pseudo-DDA mzML, 24.7 GB | **5.54 s, 496 MiB**, 62,347,705 tags | 658.80 s, 68.2 GiB (69,887 MiB) |
| [PXD028735](https://www.ebi.ac.uk/pride/archive/projects/PXD028735) raw diaPASEF mzML, 32.3 GB (`-acquisition_check warn`) | **4.60 s, 1.4 GiB** (1,398 MiB), 864,815 tags | 387.71 s, reads 0 spectra |

On this one 3-million-spectrum timsTOF run (PXD047793, 24.7 GB), both tools at 128
threads on the same node, DirecTag took 119 times the wall time and 141 times the
peak memory of FASTag. That ratio is for this run, not a general figure: the gap
depends on the file, the instrument and the thread count (see the 12-run panel
above). Harnesses, per-run rows, input sha256 and the release digest:
[bench/results/site-why-1.23.1](bench/results/site-why-1.23.1/RESULT.md); earlier
records: [site-why-1.23.0](bench/results/site-why-1.23.0/RESULT.md),
[site-why-1.21.3](bench/results/site-why-1.21.3/RESULT.md),
[site-why-1.15.0](bench/results/site-why-1.15.0/RESULT.md) and
[site-why-1.14.0](bench/results/site-why-1.14.0/RESULT.md).
Accuracy at these settings and at the defaults: see [Validation](#validation).

History: thread scaling at default parameters was last measured with FASTag
1.6.1 (2026-09-30, two AMD EPYC 9654) on
[PXD000865](https://www.ebi.ac.uk/pride/archive/projects/PXD000865) (Q
Exactive TMT8, 47,470 profile MS2): mzML 12.4 s / 0.46 GB at 16 threads and
7.61 s / 0.88 GB at 128; mzPeak 4.19 s / 1.15 GB and 1.28 s / 2.66 GB with
1.6's own mzPeak reader (since 1.8 mzPeak is read through OpenMS, see
[mzPeak](#mzpeak)). For FASTag 1.23.1 at the defaults on PXD064064, see
[formats-1.23.1](bench/results/formats-1.23.1/RESULT.md).

The two containers return the same tags on centroided input. On **profile**
MS2, as in that PXD000865 run, they do not, and the times are not comparable either: the
mzML path tags profile samples as they are, while the archive was centroided
when written, so FASTag reads peaks and finds more tags (2,032,961 against
1,376,019). Centroid before tagging profile mzML, or read the archive.
FASTag does not centroid profile mzML MS2 (its 1.12 `-pick_profile auto`
failed its held-out test, see below, and was removed in 1.14).

**`-pick_profile auto` failed its held-out test and was removed in 1.14**
(it is read as `legacy`; `-pick_unknown_type`, which only it read, went with
it). The 1.12 test (#9, item09-H1, scored once against Sage 1% FDR truths) failed both non-inferiority (B1) and "no fewer
tagged spectra" (B2). Measured on the ion-trap run (PXD009049): two charge-3
cells failed non-inferiority (+0.49 points, lower bound below -1.0), the
charge-4+ cells were underpowered, and `auto` tagged fewer spectra at tag
length 4 and 5. Measured on two Orbitrap runs (PXD016519, Q Exactive Plus;
PXD018024, Q Exactive HF): rank-1 correct tags rose by +10.5 to +32.0 points
in all 9 cells (tag length 3-5, charge 2, 3, 4+), but on PXD016519 `auto`
tagged 567 fewer spectra at tag length 3 (15,987 against 16,554). No Astral
or TOF run was scored.

**Peak memory on spectra with many peaks (Linux).** Each thread keeps buffers
sized by the largest spectra it has read, so on large un-centroided MS2 peak memory
grows with the thread count. Measured at the default settings with a build of commit
7c08642 (released in 1.13.2) on BinAC2 (AMD EPYC 7543): on PXD028735 (diaPASEF frames,
median 24,000 peaks per MS2) about 13 MB per thread, 2.1 GB at 128 threads; on
centroided data with at most a few hundred peaks per spectrum (PXD047793) about 1 MB
per thread. About a third of the growth is glibc allocator overhead. (The 1.4 GiB in the
table above is FASTag 1.23.1 at DirecTag-matched settings, 100 peaks per spectrum, on
another node.) Where memory is the limit, these glibc settings return freed memory
sooner and lowered PXD028735 peak memory by 18 / 14 / 9 % at 128 / 64 / 16 threads, at
10 / 7 / 6 % more run time (same build and node; no change on PXD047793; tags
identical). Record:
[bench/results/rss-pxd028735-1.13](bench/results/rss-pxd028735-1.13/RESULT-perthread.md)
(the per-run rows stayed on the cluster):

```bash
MALLOC_MMAP_THRESHOLD_=33554432 MALLOC_TRIM_THRESHOLD_=131072 MALLOC_TOP_PAD_=0 FASTag -in run.mzML -out tags.tsv -threads 64
```

Measured on these two data sets only; macOS and Windows use other allocators.

Since 1.23.0, a run on mzML or mzPeak input with more than one thread sets glibc's top
pad to 64 MiB and its mmap threshold to 32 MiB, so each thread's heap is made writable
in one step instead of page by page. A thread's heap then keeps the memory it freed, up
to 64 MiB; peak memory did not rise measurably on four data sets (PXD064064 as mzML and
mzPeak, PXD028735, PXD046192 profile mzML) at 8-128 threads. Any `MALLOC_*` variable or
`glibc.malloc` tunable in the environment, such as the line above, switches this off;
`FASTAG_TIMING=1` prints `FASTAG_ALLOC heap_pad=64MiB mmap_threshold=32MiB` when it is on.

Output is identical at every thread count (`threads_test` checks every output
on the fixture). For an `-out_spectra` `.mzML` written from an mzPeak archive
this holds because the run reads every spectrum's metadata once, in file
order, before the parallel reads: OpenMS writes a spectrum's parameters in the
order in which the process first met their names (1.25.0 and earlier could
order them other than the file does, often differently from run to run,
on an archive whose spectra carry different parameters; the content was the
same). Row memory on the mzML path
is bounded by a ring of three
blocks of 65,536 spectra, so it grows with the file up to ~196,000 MS2 spectra
and stays flat beyond; it does not depend on the thread count. Some options
keep per-run state that grows with the run: `-out_spectra` (one slot per input
spectrum), `-species_out` (every reported ungapped tag per spectrum, until the
end), `-recon_id_out` (every identification) and `-entrapment_fasta` (an
E-value and a flag per row).

**The defaults favour recall over speed.** For the fastest possible run, or to
match a tool with no equivalent of these, turn them off:
`-no_deisotope -gaps 0 -peaks_per_window 0 -max_peaks 100`.

## Validation

**Tag accuracy of FASTag 1.21.3** (2026-12-07), at DirecTag's published
settings (`matched`: tag length 3, 100 peaks, 50 tags, no gaps, no
deisotoping, 0.02 Da) and at FASTag's defaults (`default`: no options; tag
length 3, one gap with `-gap_penalty 100`, deisotoping, 400 peaks with 10 per
100 Da, 20 ppm). A tag is valid when its sequence (or its reverse) occurs in
the identified peptide (I = L) and a flanking mass agrees within 0.05 Da.
Rank-1 / top 5 / top 50: share of the identified spectra with tags whose first
/ first five / all tags include a valid one; any valid tag: share of all
identified spectra.

| data set (truth) | setting | rank-1 | top 5 | top 50 | any valid tag |
|---|---|---|---|---|---|
| [PXD000001](https://www.ebi.ac.uk/pride/archive/projects/PXD000001) LTQ Orbitrap Velos HCD, TMT6 (deposited Mascot search, 2,254 PSMs at 1% FDR) | matched | 90.91% | 97.91% | 98.62% | 98.62% |
| | default | **93.12%** | 97.96% | 98.71% | 98.71% |
| [PXD054073](https://www.ebi.ac.uk/pride/archive/projects/PXD054073) timsTOF Pro ddaPASEF, HeLa (Sage 0.14.7, 72,067 PSMs at 1% FDR) | matched | 64.85% | 80.73% | 85.90% | 84.96% |
| | default | **67.34%** | 83.07% | 90.13% | 90.09% |
| [PXD076528](https://www.ebi.ac.uk/pride/archive/projects/PXD076528) Orbitrap Astral DDA, human (Sage 0.14.7, 44,015 PSMs at 1% FDR) | matched | 47.97% | 60.87% | 67.09% | 66.50% |
| | default | **53.84%** | 67.39% | 79.65% | 79.63% |

The defaults rank a valid tag first more often on all three runs (+2.2, +2.5
and +5.9 points) and give more identified spectra a valid tag (+0.1, +5.1 and
+13.1 points). At the matched settings PXD000001 reaches the same 98.62%
ceiling as DirecTag 1.4.21142, with a valid tag first on 90.91% against
DirecTag's 88.69% ([doc/BENCHMARK-DirecTag.md](doc/BENCHMARK-DirecTag.md)).
PXD000001 is scored with `tools/pxd000001_truth.py`, the two Sage runs with
the `bench/fastag-bench` accuracy harness, whose flank rule is slightly more
lenient (either flank, modifications decoded). Commands, truth settings,
input sha256 and the full tables:
[bench/results/accuracy-1.21.3](bench/results/accuracy-1.21.3/RESULT.md). Against
1.15.0 ([accuracy-1.15.0](bench/results/accuracy-1.15.0/RESULT.md)) only one of the
nine tag files changed: PXD054073 at the matched settings (rank-1 64.70% then),
where the complement window measured since 1.15.5 is 0.024 Da instead of 0.02 Da.

Measured with FASTag releases before 1.4 (not re-measured): on PXD000001 with
`-gaps 1` at tag length 4, raising `-gap_penalty` from 1 to 100 raises rank-1
accuracy from 69.0% to 86.4%, while the share of identified spectra with any
valid tag stays at 98.05%.

The preregistrations, freezes, results and verdict files of the held-out tests
below are archived in [acceptance/archive](acceptance/archive/): one folder per test
branch, named as in the table (for example `acceptance/archive/acc113r/species/`),
and `MANIFEST.tsv` maps every file to its branch and commit.

`ctest` covers the rank-sum DP against exhaustive enumeration (small k and n),
end-to-end tag recovery from synthetic spectra, flanking-mass placement,
extension, gap ordering with a negative control, per-row mass closure,
repeat and thread-count determinism (every output, mzML and mzPeak input), the
sequence filter, that `-gap_penalty` never removes a tag at the E-value cutoff
(uncapped), and
the digest, label and mass-gap reports (`digest_test` against prose-auto
0.1.3's functions on synthetic tables, `digest_cli_test` end to end).

### Held-out acceptance of the 1.12 options

Each item below was preregistered and run on held-out public data
([acceptance/archive/acceptance/1.12](acceptance/archive/acceptance/1.12/)), scored against Sage 0.14.7 truths at 1% FDR (for
#4, the pool's peptide labels). #2, #4 and #9 were scored once. #6 was scored
twice: once on item06-H1-r2 (INCONCLUSIVE, PXD001473 without truth), then, by
a user decision recorded before the run, once on the unused high-resolution
reserve sets item06-H2/H2r (FAIL). No configuration was tuned on held-out
data.

| Item | Verdict | What it means |
|---|---|---|
| #4 tags on unidentified spectra (default tagger) | **PASS** | On 9 ProteomeTools synthetic-peptide pools, spectra the database search does not identify still get a correct rank-1 tag 27.0 points above decoy chance (95% CI 23.7-30.7; margin 5 points; tag length 5: 23.7). That tags carry the *precision* measured on identified spectra over to unidentified ones is **not** shown (precision at E <= 0.01: 0.28 unidentified, 0.55 identified), and `-diversity` showed no benefit on chimeras |
| #9 `-pick_profile auto` | **FAIL** | Ion trap (PXD009049): two charge-3 cells fail non-inferiority, 4+ underpowered, fewer tagged spectra at tag length 4 and 5. Orbitrap (PXD016519, PXD018024; no Astral or TOF run): all 9 cells +10.5 to +32.0 points, but 567 fewer tagged spectra on PXD016519 at tag length 3. Default stays `legacy`. Removed in 1.14 (with `-pick_unknown_type`); refused since 1.21 (see Performance) |
| #6 `-unknown_charge infer` | **INCONCLUSIVE** (item06-H1-r2), then **FAIL** (item06-H2/H2r, high resolution) | Charge-call accuracy 0.751 (H1-r2, descriptive) and 0.745 (H2/H2r) against a 0.90 target; on the high-resolution sets, gains on 3+ and losses on 2+ (on ion trap in H1-r2, losses at every charge). Default stays `assume2` |
| #14 `-check_header_charge` (1.13, `acceptance/1.13`) | **PASS** (item14r, revised rule); first rule **INCONCLUSIVE** (item14-hdrcharge: two Astral runs without enough truth) | First rule: On the three Q Exactive runs `warn` flags 0.31% of right header charges, and on a copy with every fifth charge changed it finds 28% of the wrong ones at precision 0.95. Overriding real header charges breaks more than it fixes: -2.2 per 1000 identified spectra, lower bound -2.9 (criterion -1.0). Q Exactive only: on Astral (PXD070049) all 9 flags as given and all 8 on the perturbed copy were false (false alarm 0.026), with no changed header found. That rule (range evidence, `override`) was replaced. The revised rule (MS1 isotope spacing, charge-aware pairs, `both`) passed its held-out test (item14r, five new runs, `warn`): it finds 26.9% of the wrong headers at precision 0.679 (95% lower bound 0.647) and flags 0.35% of the right ones (doc/HEADER-CHARGE-CHECK.md). Experimental |
| 1.13 `-species_call explain` (`acc113r/species`) | **FAIL** | On 62 public runs (PREREG-species-explain.md) against the `decoy` call: 0.50 false genus calls per run (95% interval 0.29-0.73; 31 calls) against 5.98 (371 calls), so the primary endpoint passes (upper bound <= 0.75); the guard fails, recovery of the truth genera 38/105 against 77/105 (Sus or Bos 3/68 against 41/68). The mode selects the sample organism among the 50 indexed genera (42 of 49 runs) and does not report a second organism or contaminant; for organisms outside the index the closest indexed genus is called in 6 of 13 runs (assigned post hoc, not a test result), in the others another genus or none. Removed in 1.14 (with `-species_reagents`); refused since 1.21 (doc/SPECIES-DETECTOR.md) |
| #17 `-search_shifts` (1.13, `acceptance/1.13`, `acc113r/shifts`) | **FAIL** (item17), **FAIL** (item17r, second test on four new runs) | Closed search against the same search plus the option, Comet 2026.03.0 and Sage 0.14.7, 1% FDR, shuffled entrapment. Second test: more PSMs on 4 of 4 runs (Comet +7.7 to +36.8%, Sage +6.5 to +25.2%), but Comet's entrapment FDP rises on the TMT run PXD037999 (0.88% -> 1.28%, limit +0.30 points; Sage passes), and the option recovers only 5 of 32 (Comet) and 3 of 11 (Sage) admissible peaks of an MSFragger open search. Part of the gain is the isotope error setting (base 0, option 0..1 on three runs); the gain over a base with the same setting was not measured. The option does not replace an open search. Removed in 1.14 |
| 1.13 `-search_engine msfragger` (#18, `acceptance/1.13`, `acc113r/msfragger`; second test `post1131/msfragger-heldout2`) | **FAIL** (first test); **PASS** (second test, with the shortlist recipe); **FAIL** (third test, same recipe, secondary arm) | 7 runs from 7 PRIDE projects (PREREG-msfragger.md, scored once on 2026-11-10; FASTag 1.12.2 at 9365ff1): MSFragger 4.4.1 on the exported shortlist FASTA and `fragger.params` against MSFragger's closed-search defaults on the full human proteome, 1% FDR on the hyperscore. C1 PASS: MSFragger ran on the unedited export in 7 of 7 runs. C2 FAIL: the shortlist search kept 48.6 to 73.2% of the spectra the full search identified (median 61.3%, pooled 60.9%; criterion at least 80% in every run, reached in none). G1 PASS: 2.03 to 3.91 times as fast (median 3.38). G2 FAIL: entrapment FDP 1.27% pooled (limit 1.5%), but 2.09% in one run (limit 2.0%). Most of the loss came from the exported parameters, not from the shortlist: the exported parameters on the full proteome kept 46 to 82%, the shortlist alone 81 to 95%. Since this test the export writes MSFragger's own `isotope_error 0/1/2/3` unless `-search_isotope_errors` is given: on the two development runs the kept share rose from 47.5 to 72.2% (PXD003531) and from 47.3 to 56.3% (PXD014764) at unchanged speed, entrapment FDP under 1%. After 1.13.1 the export also writes MSFragger's 2 missed cleavages, 20 ppm precursor window and variable protein N-terminal acetylation; on nine development runs (the two above and the seven of this test, now spent) the kept share is 0.678 to 0.915 with them (mean 0.831), and 0.888 or more in every run (mean 0.935) with `-shortlist_gapped -recon_min_length 6 -shortlist_max_evalue 10 -recon_missed_cleavages 2` added, entrapment FDP at most 1.43% per run. Second held-out test (10 runs from 10 new PRIDE projects, PREREG-msfragger2.md on `post1131/msfragger-heldout2`, scored once on 2026-11-11; criteria of the first test), export defaults with that recipe, unedited: **PASS**. MSFragger ran in 10 of 10 runs; in the 9 evaluable runs the kept share is 83.3 to 97.6% (median 93.4%), the search 1.64 to 4.72 times as fast (median 2.05), entrapment FDP 1.07% pooled and at most 1.88% per run (limit 2.0%; one more entrapment hit in that run would exceed it). One run had 10 identifications in the full search and is not evaluable. The test covers the recipe and the export defaults together; with the default shortlist (informational) the kept share is 52.6 to 94.6%, below 80% in 5 of 9 runs, so the recipe is needed; since then it is the default under `-search_engine msfragger` with the tryptic shortlist (each value unless given). Third held-out test (8 runs from 8 new PRIDE projects, PREREG-exactonly.md on `acc114/exactonly`, scored once on 2026-11-13; FASTag 1.13.4, 12 threads; same criteria), this default as the secondary arm: **FAIL**. Kept share 0.530 to 0.972 (median 0.937), below 0.80 in PXD003252 (0.530); 2.12 to 3.21 times as fast (median 2.57); entrapment FDP 1.02% pooled, but 2.12% in PXD045654 (17 entrapment hits among 1,603 PSMs; limit 2.0%). The default stays, but it is not validated: it passed one held-out test and failed the next. Experimental (doc/SHORTLIST.md) |
| 1.13.3 `-shortlist_exact_only` (`acc114/exactonly`) | **FAIL** | Primary arm of the third MSFragger test above: the msfragger default with gapped placement off. Kept share 0.503 to 0.963 (median 0.916), below 0.80 in PXD003252 (0.503) and PXD014823 (0.732); 2.17 to 3.47 times as fast (median 3.06); entrapment FDP 1.04% pooled, at most 1.13% per run. Removed in 1.14 |
| 1.15 candidate: `calibrate_mass 2` in the MSFragger export (`acc115/msfcalib`) | **FAIL** (one criterion: P3) | 10 runs, 9 evaluable, against the 1.14.0 export (`calibrate_mass 0`). Only P3 failed: the calibrated shortlist search was not faster than the full search in 2 of 9 runs (speed-up 0.947 and 0.974; median 1.108), because calibration about doubles MSFragger's time on the shortlist. The kept share was higher in 9 of 9 runs (median +0.025, lowest 0.919); entrapment FDP 1.10% pooled, at most 1.28%. The export keeps `calibrate_mass 0` |
| #2 `-complement_rule both` | **INCONCLUSIVE** | By rule 5: the truth of one Astral run (PXD074582) has 0 PSMs at 1% FDR. On the other runs endpoints (i)-(iii) fail descriptively. Default stays `same_charge`; the option was removed in 1.21 |
| 1.13 `-complement_tolerance_unit auto` | **FAIL** (first estimator); second test, revised estimator: **INCONCLUSIVE**; third test: **PASS** (validated) | First test: on the #2 design (`acceptance/1.13`, PREREG-compltol.md; 11 runs): ion trap at 0.5 Da +2.1 to +5.1 points rank-1 correct in every powered 2+/3+ cell, pooled L3 gain +3.05 points (ii PASS), timsTOF 4+ and time (ratio 1.027) PASS; but three Astral cells fail non-inferiority (L5 2+ -0.50 points; two 4+ cells by their bound). Measured with the first estimator (c5f96b5), whose window varied with the cell; the second test used the current cell-independent median/MAD estimator with `-complement_tolerance` as its lower bound. Second test (`acc113r/compltol`, PREREG-compltol-heldout2.md; 8 new runs: Astral 2, ion trap 3, Q Exactive 3): no criterion failed. Non-inferiority: 44 of 54 cells pass, 0 fail, 10 are uninformative (all ion trap; four of them 3+ cells, which block a PASS). Ion-trap gain at L3 +1.07 points rank-1 correct (95% interval 0.87-1.27; PASS); timsTOF not tested; run time ratio 1.010 (PASS). On all five high-resolution files the window in force was 0.02 Da, so `auto` equals the default there. Limits: one Astral project, three ion-trap files, all at 0.5 Da. Third test (`acc114/compltol3`, PREREG-compltol-heldout3.md; FASTag 1.13.4; 7 new runs: ion trap 3, older Orbitrap 1, timsTOF 3): **PASS**. Non-inferiority: 50 of 54 cells pass, 0 fail, 4 uninformative (all ion trap 4+; every 2+ and 3+ cell passes). Ion-trap gain at L3 +3.31 points rank-1 correct (95% interval 2.98-3.65); timsTOF 18 of 18 cells pass; run time ratio 1.028 (limit 1.03); one window per file, never below 0.02 Da; the one high-resolution file whose window widened (timsTOF, 0.0563 Da) passes 18 of 18 cells. The ion-trap gain comes from two files (doc/COMPLEMENT-TOLERANCE.md). Validated; the default stays `Da` |
| #7 raw-DIA check (`-acquisition_check`), release test E7-03 (`acceptance/1.13`) | **FAIL** | 8 of 202 files that had to pass were refused (upper 95% bound 7.0%), all from Astral projects labelled DDA. Raw diaPASEF and Astral DIA were refused 12/12 each, Orbitrap DIA 7/12 and SWATH 10/12 (criterion >= 90%); pseudo-DDA passed 37/37. Default stays `refuse`; override a wrong refusal with `warn` or `off` (see Raw DIA input is refused) |
| #7 raw-DIA check, revised rule (closed window set, default charge), held-out test acqcheck2 (`acc113r/acqcheck`) | **PASS** | 98 fresh public Thermo files, truth per file from scan filters and isolation windows. Refused: 0 of 58 non-DIA files (criterion 0), 35 of 37 DIA files (criterion >= 90%; the 1.12 rule 19 of 37). Misses: one DIA run with mixed charges (warned) and one non-dependent run with 5384 windows of 2 Th. No Astral, timsTOF or SCIEX file in the sample |
| #7 raw-DIA check, third held-out test acqcheck3 (`acc114/acqcheck3`) | **INCONCLUSIVE** (no criterion failed) | FASTag 1.13.4 at its defaults on 135 public files (Thermo Astral and Orbitrap, Bruker timsTOF, SCIEX), truth audited per file. Refused: 0 of 75 non-DIA files (upper 95% bound 3.9%; timsTOF 0/19, SCIEX 0/21, recurring-window or targeted 0/57) and 60 of 60 DIA files (Astral 21/21, diaPASEF 14/14, SWATH 11/11, Orbitrap window schemes 14/14), 7 of them Astral DIA runs listed as DDA. Inconclusive: Astral non-DIA has 3 files (minimum 8; 0 refused) and no closed-window DIA file was drawn (doc/ACQUISITION-RELEASE-TEST.md) |
| #7 raw-DIA check, fourth held-out test acqcheck4 (`acc115/acqcheck4`) | **INCONCLUSIVE** (no criterion failed) | FASTag 1.14.0 at its defaults on 157 public Thermo files, truth audited per file. K1: 0 of 86 non-DIA files refused (upper 95% bound 3.4%). K2: 70 of 71 DIA files refused (Astral 28/28); the miss, an Orbitrap Eclipse run with mixed precursor charges, was warned and tagged. K3: 0 of 12 Astral DDA files (5 projects) refused, which closes the Astral DDA gap of acqcheck3. K4: only 1 closed-window DIA file (an MSX run, refused; minimum 5) |
| 1.13 `-label_call_min_tags 0` | **FAIL** | 149/172 runs right (0.866) against the threshold 0.922; always label-free gives 0.872 and the 1.12 rule 83/172. Removed in 1.14; the minimum stays 175 |
| 1.13 `-label_discovery_out` | **FAIL** | `acceptance/1.13`, PREREG-labeldisc.md; 190 runs, scored once on 2026-11-10. P1 FAIL: 6 of 150 label-free runs got a label call (4.0 %; criterion 0). P2 FAIL: 96/190 runs right against 150/190 for "always label-free" (65 label-free runs got no call). P3 PASS: 96 against 91 for `label_call` (sign test p = 0.33). Removed in 1.14 |
| 1.13 `-label_discovery_out`, report formats 2 to 4, third held-out test (`acc113r/labeldisc3`) | **FAIL** | PREREG-labeldisc3.md; 163 runs from 163 new PRIDE projects (Thermo Orbitrap-family instruments only), scored once on 2026-11-10 against the stated label, with Param-Medic 0.2 as comparison. Three of nine criteria fail. PASS: no label call on 64 label-free runs; recall TMT 18/18, iTRAQ 19/19, SILAC 18/22, dimethyl 13/22; 1 of 99 labelled runs called label-free. FAIL: weighted accuracy 0.572 (criterion above 0.80); 119 runs right by label family against 149 for Param-Medic; TMTpro recall 11/18 (criterion 0.8). Both causes are ion-trap MS2: the rule makes no call there (all 31 label-free ion-trap runs, 8 dimethyl, 4 SILAC), and the 7 TMTpro runs acquired as SPS-MS3 are called TMT, because the call does not use the TMTpro-only reporter ions. With Orbitrap MS2, 95 of 96 runs are right. Removed in 1.14 |
| 1.13 `-ion_series ax` | **FAIL** | On the UVPD spectra of PXD018176 replicate 2, rank-1 tags are correct for 0.04% under `ax` against 30.87% under `by`: -30.83 points (95% interval -31.63 to -30.02; criterion +5). Tested as an a/x-only reading with even-electron flanks; an a+1/x+1 reading and a mixed b/y + a/x reading are untested. Removed in 1.14 (with `-ion_series_photo`); `ax` is read as `by` |
| 1.13 census triage (`-census_ids`) | **PASS** (second test); first test **FAIL** | Second test, 8 runs, 7 evaluable: the triage candidates are identified by a semi-enzymatic second search 5.32 times as often as the other unidentified spectra (95% CI 2.59-8.25), 0.023 above a peak-count baseline. Against an open search they are enriched but not better than that baseline (doc/CENSUS-TRIAGE-EVAL.md) |
| 1.13 `-alkylation_tags_out` | **PASS**, at the margin | 57 runs from 57 PRIDE projects: 40 called, 37 right (0.925, Wilson 95% interval 0.801-0.974; criterion: at least 30 calls and a lower end of at least 0.80). It abstains on samples that are not alkylated (2 of 12 called; doc/ALKYLATION-REPORT.md). Experimental |
| 1.13 `-ion_series_hybrid both` | **PASS** | 9 EThcD/ETciD runs from 5 PRIDE projects (Sage 0.14.7 truth with b, y, c and z ions at 1% FDR; 29,031 truth spectra): truth spectra with at least one correct tag rise by 43.2 points over `-ion_series auto` alone (macro mean over projects, 95% interval 41.3-45.1; per project +28.2 to +56.4), the precision of the reported tags rises by 14.3 points, CPU time is 1.60 times as high. 294 spectra (1.0%) lose their only correct tag, 11,895 gain one. Three of the five projects are ADP-ribosylation samples from one laboratory (the two others: +38.0 and +28.2 points); the truth search favours spectra with c/z ions (doc/HYBRID-IONS.md). Experimental, default stays `by` |
| 1.13 `-shortlist_protease auto` | **PASS** | 9 runs from 6 PRIDE projects, 5 proteases (Arg-C 1, Asp-N 1, Glu-C 3, Lys-C 3, chymotrypsin 1; `acc113r/nontryptic`, PREREG-nontryptic.md, scored once). Share of the proteins a Sage search of the full proteome with the true protease identifies that the shortlist keeps: median 0.25 (criterion 0.20); +0.116 over the trypsin shortlist (95% CI +0.035 to +0.190); protease called right in 7 of 9 runs; no aborts. The gain comes from Asp-N, Glu-C and chymotrypsin, where the trypsin shortlist keeps almost nothing; on Arg-C and Lys-C the two shortlists are about equal. Recall is 0.06-0.10 on three runs. One Asp-N run was called `unspecific`; there the export makes Sage four times slower than the full search. Tested with Sage at `-shortlist_specificity full` (doc/SHORTLIST.md). Experimental |
| Asp-N call of `-shortlist_protease auto` and its semi-specific export (after 1.13.1; `acc114/aspn`) | **FAIL** (one criterion: G1) | PREREG-aspn.md; FASTag 1.13.4, Sage; 12 Asp-N runs from 4 PRIDE projects and 9 control runs from 8. The only failure: in one run (PXD050612) the trypsin comparison arm (`-shortlist_force`) kept 0 proteins and wrote an empty reduced FASTA with exit code 0, which the frozen scorer counts as an abort (1.14 no longer writes an empty FASTA; it exits with code 13). Every other criterion passed: Asp-N called in 11 of 12 Asp-N runs and 0 of 9 controls; shortlist recall +0.369 over the trypsin shortlist (95% CI +0.318 to +0.445) and +0.047 over the full-specificity Asp-N export (+0.023 to +0.083); median Sage time 0.98 of the full search (limit 1.25); every Asp-N call exported semi-specific. Not validated; the behaviour is kept (doc/SHORTLIST.md). No retest: PRIDE had no unused eligible Asp-N project (2026-11-15); a 1.14.0 rerun of the spent set ends the empty trypsin comparison with exit 13 |
| #15 `-ion_series auto` | **INCONCLUSIVE** | On the ETD spectra of 6 Orbitrap runs (PXD024621, PXD009208; MSFragger 4.4.1 c/z• truth at 1% FDR) correct rank-1 tags rise from 0.9% under `by` to 82.2% (+81.4 points, 95% interval 79.5-83.2; 5,313 peptide clusters): the electron endpoint passes. Collisional spectra are byte-identical, but the non-inferiority cells for 3+ and 4+ collisional spectra are empty (every HCD spectrum of PXD024621 is 2+), so the verdict is inconclusive. Default stays `by`; use `auto` (or `cz`) on ETD/ECD data |

Every other 1.12 option (#1/#10 species call, #3 chemistry v2 and
alkylation, #5 shortlist and search hand-off, #7 raw-DIA check, whose
release test E7-03 failed (see Raw DIA input is refused), #11 census, except the triage candidates of `-census_ids` in the table) is experimental and not
validated on held-out data. No 1.12 option is validated on low-resolution
(ion-trap) MS2: the only ion-trap held-out results (#9 PXD009049; the
ion_trap set of #6 item06-H1-r2) are a failure and a descriptive result.
Of the 1.13 options, `-shortlist_protease` with a named rule or
`unspecific` and `-shortlist_specificity semi` and `none` (checked on
development runs only) are experimental and have no held-out test. The Asp-N
call of `auto` from 21 % D and its semi-specific export, both added after
1.13.1, failed their held-out test on one criterion (see the table) and are
not validated (no retest: no unused Asp-N project in PRIDE); the PASS of `auto` describes the 1.13.1 rule at `full`.

### Ranking, and the synthetic benchmark

Whether a correct tag exists is not the same question as whether it ranks
first, and PSM ground truth only answers the first one. `bench/benchmark.cpp`
generates synthetic spectra with exact per-tag truth, fitted to three real
acquisitions' peak count and ladder edge density (see
[doc/TEST-DATA.md](doc/TEST-DATA.md)), to answer the second.

It shows that gapped tags take **95% of rank-1 slots while being 3.6x less
likely to be correct** — enabling gaps makes the single best tag worse even as
it doubles total recall. `-gap_penalty` (default 100) fixes the ordering; it
filters nothing at the E-value cutoff, and under `-max_tags` it changes which
tags fill the slots (hence the small change in total recall):

| astral profile, TL=4 | rank-1 | top-5 | total recall |
|---|---|---|---|
| `-gaps 1 -gap_penalty 1` | 17.7% | 47.7% | 71.3% |
| `-gaps 1` (default 100) | **28.6%** | **52.2%** | 71.5% |

## Known limitations

- **I and L are not distinguished.** They are isobaric; FASTag folds I onto L
  and reports L throughout, including in `-fasta` matches and assembly exports.
- **Terminal modifications are not annotated.** A modification at either
  terminus shifts the whole precursor and is absorbed into the reported flanking
  masses; only residue-specific modifications appear in the tag.
- **MGF limits.** Of compressed MGF only gzip (`.mgf.gz`) is read
  (streamed). No ion mobility, instrument,
  scan-window or activation metadata is read, because MGF has none (or no
  common key for it); `-digest_out` withholds its call on ion-count
  intensities instead (`ion_counts`). Every run starts with one read of the whole file to find
  the blocks (an MGF has no index), and tagging starts when it ends. From RAM
  it reads about 3 GB/s per thread, up to 16 threads (27 GB: 8.6 s at 1 thread,
  0.64 s at 16, on tmpfs); on a cold, network or ZFS file system it is bound by
  the file system's read bandwidth (27 GB on ZFS: 82 s at 1 thread, 5.4 s at
  16; shared node, indicative figures). `-subsample` draws over blocks, so it
  picks different spectra than the mzML the MGF came from. A malformed block
  that `-subsample` skips goes unnoticed.
- **b/y ions by default.** Under the default `-ion_series by`, tags and flanks
  are read as b/y ions, and ETD/ECD spectra (c/z ions) and hybrid EThcD/ETciD
  spectra are tagged the same way, so their tags are unreliable. FASTag reads
  each MS2 spectrum's activation from the mzML `<activation>` terms, or from
  the Thermo filter string when there are none. When more than 1% of the MS2
  spectra are electron or hybrid activated, it writes one `Electron
  activation:` warning to stderr with the count per class (collisional,
  electron, hybrid, unknown). MGF and mzPeak input carry no activation, so
  their spectra count as unknown, and `-ion_series auto` reads them as b/y.
  `-ion_series cz` or `auto` (1.12, opt-in; on held-out Orbitrap ETD spectra
  `auto` raised correct rank-1 tags from 0.9% to 82.2%, see Validation) reads c/z• ions (see Ion series); under them one `Ion series`
  line on stderr gives the spectra per series, `auto` warns (`Hybrid
  activation:`) when more than 1% of the spectra are hybrid and were read as
  b/y (not under `-ion_series_hybrid both`, which reads them as both series),
  and `cz` warns (`Collisional activation:`) when more than 1% are
  collisional.
- **Low-resolution (ion-trap) MS2 is validated only for its tolerances.** The
  per-analyser tolerance (the per-analyser tolerance, 1.15.5: held-out PASS, correct
  rank-1 tags on ion-trap spectra up from 0.070 to 0.431; CHANGELOG) and the measured
  complement window (`-complement_window auto`) passed held-out tests on ion-trap
  data. The other validation numbers and the passing 1.12 held-out result (#4) are for
  high-resolution MS2. On ion-trap
  data `-pick_profile auto` failed (removed in 1.14), `-unknown_charge infer` scored worse
  (in the INCONCLUSIVE item06-H1-r2 scoring), and the other 1.12 options
  were not scored there.
- **A tag is not an identification.** No per-tag q-value or FDR is emitted, and
  a `-fasta` match, a species call, a `delta_out` bin and a glyco flag are all
  candidates to follow up, not results to report.

## Support and contributing

- **Questions and bug reports:** [GitHub issues](https://github.com/okohlbacher/FASTag/issues/new/choose).
  For a bug, give the FASTag version (`FASTag --version`), the platform,
  the command line, the input format and the log; the issue form asks for them.
- **Security problems:** do not open a public issue; see [SECURITY.md](SECURITY.md).
- **Contributing:** [CONTRIBUTING.md](CONTRIBUTING.md) (setup, tests, pull requests,
  the held-out-test rule for behaviour changes); building from source:
  [BUILDING.md](BUILDING.md).
- **Conduct:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) (Contributor Covenant 2.1).

## Licence and provenance

BSD 3-Clause (the licence of OpenMS) — see [LICENSE](LICENSE). Dependencies and licences are in [BOM.md](BOM.md).
The shipped `-digest_out` background is the residue composition of the UniProt
human reference proteome UP000005640 (CC BY 4.0); see
[data/digest/README.md](data/digest/README.md).

The species index (`tax_k7.taxdb`) is derived from the UniProt reference
proteomes in `data/taxonomy/reference-set.tsv` and the `-alkylation_proteome`
FASTA files are UniProt reference proteomes; UniProt data are licensed under
CC BY 4.0 (<https://creativecommons.org/licenses/by/4.0/>; The UniProt
Consortium, *Nucleic Acids Res.* 2025, 53(D1):D609-D617). The taxonomy dumps
are cut from NCBI Taxonomy (public domain). Sources, changes and checksums:
[data/taxonomy/README.md](data/taxonomy/README.md),
[data/alkylation/README.md](data/alkylation/README.md). None of these data
files is covered by FASTag's BSD 3-Clause licence.

Every binary bundle carries `LICENSE` and `THIRD-PARTY-NOTICES.txt` (the
command-line program's libraries, with their licence texts); every desktop app
also carries `GUI-THIRD-PARTY-NOTICES.txt` (the Rust crates and npm packages
built into the app, its fonts, and in the AppImage the system libraries it
bundles, with links to the Ubuntu source packages of the (L)GPL ones), next to the other two in
the app's `resources/fastag/`. The example data in `examples/` (in every
bundle) are OpenMS example files, BSD-3-Clause.

The DirecTag algorithm is reimplemented from its publication. The reference
implementation (Apache-2.0) was read to resolve semantics the paper leaves
implicit; **no code was copied**.
