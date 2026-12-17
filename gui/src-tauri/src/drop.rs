// The window-wide drop zone (GUI-DESIGN 2 "Persistent chrome", P2a PR s).
// Tauri delivers an OS file drop as WindowEvent::DragDrop with the dropped
// paths (the webview sees no HTML5 drop for files); lib.rs hands it to
// on_drag_drop, which sorts the paths by type and emits one DROP_EVENT with
// the route, so the renderer only applies it:
//
//   spectra (mzML, mzPeak, MGF)  -> the input; two or more, or a folder, a batch
//   (also .mzML.gz and .mgf.gz; other compressed spectra are listed apart)
//   .fasta / .fa / .faa          -> Database (-fasta)
//   .taxdb                       -> Taxonomy (-taxdb)
//   *.tags.tsv, any other .tsv   -> Results (the tags table)
//   *.digest / label / massgap / recon / delta / recon_id / glyco /
//   species / qc / shortlist / census* / alkylation / delta_spectra /
//   delta_counts / check_header TSVs -> their result tab
//   *.sdrf.tsv                   -> Batch
//   *.ini, *.fastag-preset.json  -> Setup (Import settings: the form)
//
// A folder adds the spectra directly inside it (not its subfolders), as a
// batch. Anything else is listed as ignored, so the renderer can say so.
// Routing is by name only: nothing is opened or read here.

use std::path::{Path, PathBuf};

use serde::Serialize;
use tauri::DragDropEvent;

/// The event the renderer applies; the payload is a DropRoute.
pub const DROP_EVENT: &str = "fastag:drop";
/// A drag with files is over the window (true) or has left it (false).
pub const HOVER_EVENT: &str = "fastag:drag";

/// What one dropped path is.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Kind {
    Spectra,
    Fasta,
    Taxdb,
    Tags,
    Sdrf,
    /// A settings file: a TOPP INI or a preset file (Import settings…).
    Settings,
    /// A report TSV of the tab named by the string (digest, label, ...).
    Report(&'static str),
    /// Spectra compressed in a way FASTag does not read (run.mzML.bz2,
    /// run.mgf.zip, run.mzpeak.gz); the renderer says to decompress them.
    Compressed,
    Other,
}

/// The report kinds and the name endings that mark them (before ".tsv").
/// A longer ending before one it ends with (census_sorted before census);
/// the renderer reads the file's header to tell what it holds.
const REPORTS: &[&str] = &[
    "digest", "label", "massgap", "recon_id", "recon", "delta_spectra", "delta_counts", "delta", "glyco", "species", "qc",
    "shortlist", "census_sorted", "census_summary", "census", "alkylation", "check_header",
];

fn lower_name(p: &Path) -> String {
    p.file_name().map(|n| n.to_string_lossy().to_lowercase()).unwrap_or_default()
}

/// The kind of @p p by its file name (case-insensitive).
pub fn classify(p: &Path) -> Kind {
    let name = lower_name(p);
    let ext = name.rsplit_once('.').map(|(_, e)| e).unwrap_or("");
    // Vendor input the bundled CLI reads (README, Input formats): a Thermo
    // .raw file and a Bruker timsTOF .d.zip archive; a .d folder is told
    // apart in is_bruker_dir.
    if name.ends_with(".d.zip") {
        return Kind::Spectra;
    }
    // 1.24: gzip-compressed mzML and MGF are read; the renderer's
    // notSpectraInput (app/paths.ts) words the others.
    if let Some((inner, outer)) = name.rsplit_once('.').and_then(|(head, outer)| head.rsplit_once('.').map(|(_, inner)| (inner, outer))) {
        if matches!(inner, "mzml" | "mgf" | "mzpeak" | "raw") && matches!(outer, "gz" | "bz2" | "zip" | "xz" | "7z" | "zst") {
            return if outer == "gz" && matches!(inner, "mzml" | "mgf") { Kind::Spectra } else { Kind::Compressed };
        }
    }
    match ext {
        "mzml" | "mzpeak" | "mgf" | "raw" => return Kind::Spectra,
        "fasta" | "fa" | "faa" => return Kind::Fasta,
        "taxdb" => return Kind::Taxdb,
        "ini" => return Kind::Settings,
        "json" if name.ends_with(".fastag-preset.json") => return Kind::Settings,
        // -recon_id_out (P4c): the Mass shifts tab reads the mzTab form and
        // lists an idXML or mzIdentML one as a file to reveal or open.
        "mztab" | "idxml" | "mzid" => return Kind::Report("recon_ids"),
        "tsv" => {}
        _ => return Kind::Other,
    }
    let stem = &name[..name.len() - ".tsv".len()];
    if stem.ends_with(".sdrf") || stem.ends_with("_sdrf") || stem == "sdrf" {
        return Kind::Sdrf;
    }
    // The tag-based alkylation report (run01.alkylation_tags.tsv) is a
    // report, not a tags table (F2's finding; the Digest tab reads it).
    if stem.ends_with(".alkylation_tags") || stem.ends_with("_alkylation_tags") {
        return Kind::Report("alkylation");
    }
    if stem.ends_with(".tags") || stem.ends_with("_tags") {
        return Kind::Tags;
    }
    for r in REPORTS {
        // run01.digest.tsv, run01_digest.tsv
        if stem.len() > r.len() {
            let (head, tail) = stem.split_at(stem.len() - r.len());
            if tail == *r && (head.ends_with('.') || head.ends_with('_')) {
                return Kind::Report(r);
            }
        }
    }
    // A tags table may carry any name (-out is free).
    Kind::Tags
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct ReportDrop {
    pub kind: &'static str,
    pub path: String,
}

/// Where the paths of one drop go.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize)]
pub struct DropRoute {
    /// Spectra files, in drop order (a folder's sorted by name).
    pub spectra: Vec<String>,
    /// The spectra go to the batch queue: two or more files, or a folder.
    pub batch: bool,
    pub fasta: Option<String>,
    pub taxdb: Option<String>,
    /// A tags table for Results.
    pub results: Option<String>,
    pub reports: Vec<ReportDrop>,
    pub sdrf: Option<String>,
    /// A settings file to import into the form (an INI or a preset file).
    pub settings: Option<String>,
    /// Spectra compressed in a way FASTag does not read (Kind::Compressed),
    /// dropped or in a dropped folder.
    pub compressed: Vec<String>,
    /// Paths of no kind the app opens (and folders without spectra).
    pub ignored: Vec<String>,
}

/// A Bruker timsTOF run folder (<name>.d): one spectra input, not a folder
/// of spectra.
fn is_bruker_dir(p: &Path) -> bool {
    p.is_dir() && lower_name(p).ends_with(".d")
}

fn text(p: &Path) -> String {
    p.to_string_lossy().into_owned()
}

/// The paths directly inside folder @p dir that @p keep takes, sorted by name.
fn folder_entries(dir: &Path, keep: impl Fn(&Path) -> bool) -> Vec<PathBuf> {
    let mut v: Vec<PathBuf> =
        std::fs::read_dir(dir).map(|rd| rd.filter_map(|e| e.ok().map(|e| e.path())).filter(|p| keep(p)).collect()).unwrap_or_default();
    v.sort();
    v
}

/// The spectra directly inside folder @p dir, sorted by name.
fn folder_spectra(dir: &Path) -> Vec<PathBuf> {
    folder_entries(dir, |p| (p.is_file() && classify(p) == Kind::Spectra) || is_bruker_dir(p))
}

/// The spectra compressed in a way FASTag does not read directly inside
/// folder @p dir, sorted by name (a dropped folder names them).
fn folder_compressed(dir: &Path) -> Vec<PathBuf> {
    folder_entries(dir, |f| f.is_file() && classify(f) == Kind::Compressed)
}

/// What "Add folder…" finds in a folder: the spectra, and the spectra
/// compressed in a way FASTag does not read, which the renderer names.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize)]
pub struct FolderSpectra {
    pub spectra: Vec<String>,
    pub compressed: Vec<String>,
}

/// The spectra directly inside folder @p dir, sorted by name: the Batch
/// view's "Add folder…" adds them as a dropped folder would, and names the
/// compressed ones it does not add as a dropped folder does. A folder
/// without spectra gives none; a path that is not a folder is refused.
pub(crate) fn folder_spectra_cmd(dir: String) -> Result<FolderSpectra, String> {
    let p = Path::new(&dir);
    if !p.is_dir() {
        return Err(format!("{dir} is not a folder"));
    }
    Ok(FolderSpectra {
        spectra: folder_spectra(p).iter().map(|f| text(f)).collect(),
        compressed: folder_compressed(p).iter().map(|f| text(f)).collect(),
    })
}

#[tauri::command]
pub fn folder_spectra_list(dir: String) -> Result<FolderSpectra, String> {
    folder_spectra_cmd(dir)
}

/// One path of path_status: whether it exists, and a file or a folder.
#[derive(Debug, Clone, PartialEq, Eq, serde::Serialize)]
pub struct PathStatus {
    pub path: String,
    pub exists: bool,
    /// "file", "dir", or None when it does not exist.
    pub kind: Option<&'static str>,
    /// Its size and mtime (ms since the epoch), so the renderer tells a file
    /// changed on disk from one that is not (batch checks, round 5).
    #[serde(skip_serializing_if = "Option::is_none")]
    pub size: Option<u64>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub mtime: Option<u64>,
}

/// Whether each of @p paths exists (Setup's step 2 says "Not found" for an
/// input file that does not): reads metadata only, never the file. An empty
/// path is reported as not existing.
pub(crate) fn path_status_cmd(paths: Vec<String>) -> Vec<PathStatus> {
    paths
        .into_iter()
        .map(|path| {
            let m = if path.trim().is_empty() { None } else { std::fs::metadata(&path).ok() };
            let kind = m.as_ref().map(|m| if m.is_dir() { "dir" } else { "file" });
            let ms = |m: &std::fs::Metadata| m.modified().ok().and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()).map(|d| d.as_millis() as u64);
            let (mut size, mut mtime) = (m.as_ref().map(|m| m.len()), m.as_ref().and_then(ms));
            // A folder input (a Bruker .d): its files' sizes and newest mtime,
            // one level down, so a changed analysis.tdf is a change (review
            // round 6); the folder's own entry changes only when one is added.
            if m.as_ref().is_some_and(|m| m.is_dir()) && path.to_ascii_lowercase().trim_end_matches(['/', '\\']).ends_with(".d") {
                if let Ok(rd) = std::fs::read_dir(&path) {
                    for e in rd.filter_map(|e| e.ok()).filter_map(|e| e.metadata().ok()) {
                        size = size.map(|s| s.wrapping_add(e.len()));
                        mtime = mtime.max(ms(&e));
                    }
                }
            }
            PathStatus { exists: kind.is_some(), kind, path, size, mtime }
        })
        .collect()
}

#[tauri::command]
pub fn path_status(paths: Vec<String>) -> Vec<PathStatus> {
    path_status_cmd(paths)
}

/// Sort the dropped @p paths by kind. The first file of a kind that takes
/// one file (FASTA, taxonomy, tags, SDRF) wins; the others are ignored.
pub fn route(paths: &[PathBuf]) -> DropRoute {
    let mut r = DropRoute::default();
    let mut folder = false;
    let one = |slot: &mut Option<String>, ignored: &mut Vec<String>, p: &Path| {
        if slot.is_none() {
            *slot = Some(text(p));
        } else {
            ignored.push(text(p));
        }
    };
    for p in paths {
        if is_bruker_dir(p) {
            r.spectra.push(text(p));
            continue;
        }
        if p.is_dir() {
            let found = folder_spectra(p);
            let packed = folder_compressed(p);
            r.compressed.extend(packed.iter().map(|f| text(f)));
            if found.is_empty() {
                if packed.is_empty() {
                    r.ignored.push(text(p));
                }
            } else {
                folder = true;
                r.spectra.extend(found.iter().map(|f| text(f)));
            }
            continue;
        }
        match classify(p) {
            Kind::Spectra => r.spectra.push(text(p)),
            Kind::Fasta => one(&mut r.fasta, &mut r.ignored, p),
            Kind::Taxdb => one(&mut r.taxdb, &mut r.ignored, p),
            Kind::Tags => one(&mut r.results, &mut r.ignored, p),
            Kind::Sdrf => one(&mut r.sdrf, &mut r.ignored, p),
            Kind::Settings => one(&mut r.settings, &mut r.ignored, p),
            Kind::Report(kind) => {
                if r.reports.iter().any(|x| x.kind == kind) {
                    r.ignored.push(text(p));
                } else {
                    r.reports.push(ReportDrop { kind, path: text(p) });
                }
            }
            Kind::Compressed => r.compressed.push(text(p)),
            Kind::Other => r.ignored.push(text(p)),
        }
    }
    let mut seen = std::collections::HashSet::new();
    r.spectra.retain(|s| seen.insert(s.clone()));
    r.batch = folder || r.spectra.len() >= 2;
    r
}

/// The dropped files the user may reveal or open from the app (reveal.rs):
/// the -recon_id_out files, which Mass shifts lists as files when it does
/// not show them (idXML, mzid). The OS named them, not the renderer.
pub fn openable(r: &DropRoute) -> Vec<PathBuf> {
    r.reports.iter().filter(|x| x.kind == "recon_ids").map(|x| PathBuf::from(&x.path)).collect()
}

/// What lib.rs does with one WindowEvent::DragDrop: @p hover tells the
/// renderer a drag is over the window or has left it, @p dropped gets the
/// route of a drop. Over (the pointer moving) sends nothing.
pub fn on_drag_drop(ev: &DragDropEvent, hover: impl FnOnce(bool), dropped: impl FnOnce(DropRoute)) {
    match ev {
        DragDropEvent::Enter { .. } => hover(true),
        DragDropEvent::Leave => hover(false),
        DragDropEvent::Drop { paths, .. } => {
            hover(false);
            dropped(route(paths));
        }
        _ => {}
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use tauri::PhysicalPosition;

    fn pb(v: &[&str]) -> Vec<PathBuf> {
        v.iter().map(PathBuf::from).collect()
    }

    #[test]
    fn classifies_by_name_case_insensitive() {
        let k = |s: &str| classify(Path::new(s));
        assert_eq!(k("/d/run01.mzML"), Kind::Spectra);
        assert_eq!(k("/d/RUN01.MZML"), Kind::Spectra);
        assert_eq!(k("/d/a.mzpeak"), Kind::Spectra);
        assert_eq!(k("/d/a.mgf"), Kind::Spectra);
        assert_eq!(k("/d/a.RAW"), Kind::Spectra);
        assert_eq!(k("/d/run.d.zip"), Kind::Spectra);
        assert_eq!(k("/d/other.zip"), Kind::Other);
        // 1.24 (D. Tabb, 2026-12-16): gzip-compressed mzML and MGF are spectra;
        // other compressed spectra are told apart from files of no kind.
        assert_eq!(k("/d/run01.mzML.gz"), Kind::Spectra);
        assert_eq!(k("/d/RUN01.MGF.GZ"), Kind::Spectra);
        assert_eq!(k("/d/run01.mzML.bz2"), Kind::Compressed);
        assert_eq!(k("/d/run01.mgf.zip"), Kind::Compressed);
        assert_eq!(k("/d/run01.mzpeak.gz"), Kind::Compressed);
        assert_eq!(k("/d/run01.raw.zip"), Kind::Compressed);
        assert_eq!(k("/d/run01.mzML.xz"), Kind::Compressed);
        assert_eq!(k("/d/human.fasta.gz"), Kind::Other);
        assert_eq!(k("/d/run01.gz"), Kind::Other);
        assert_eq!(k("/d/human.fasta"), Kind::Fasta);
        assert_eq!(k("/d/human.fa"), Kind::Fasta);
        assert_eq!(k("/d/human.faa"), Kind::Fasta);
        assert_eq!(k("/d/ncbi.taxdb"), Kind::Taxdb);
        assert_eq!(k("/d/run01.tags.tsv"), Kind::Tags);
        assert_eq!(k("/d/my-output.tsv"), Kind::Tags, "a tags table may be named anything");
        assert_eq!(k("/d/run01.digest.tsv"), Kind::Report("digest"));
        assert_eq!(k("/d/run01_digest.tsv"), Kind::Report("digest"));
        assert_eq!(k("/d/run01.label.tsv"), Kind::Report("label"));
        assert_eq!(k("/d/run01.massgap.tsv"), Kind::Report("massgap"));
        assert_eq!(k("/d/run01.recon.tsv"), Kind::Report("recon"));
        assert_eq!(k("/d/run01.recon_id.tsv"), Kind::Report("recon_id"));
        assert_eq!(k("/d/run01.delta.tsv"), Kind::Report("delta"));
        assert_eq!(k("/d/run01.glyco.tsv"), Kind::Report("glyco"));
        assert_eq!(k("/d/run01.species.tsv"), Kind::Report("species"));
        // The reports of the workflows: their own views, never the tags table.
        assert_eq!(k("/d/run01.qc.tsv"), Kind::Report("qc"));
        assert_eq!(k("/d/run01.shortlist.tsv"), Kind::Report("shortlist"));
        assert_eq!(k("/d/run01.census_sorted.tsv"), Kind::Report("census_sorted"));
        assert_eq!(k("/d/run01.tags.census.tsv"), Kind::Report("census"));
        assert_eq!(k("/d/run01.tags.census_summary.tsv"), Kind::Report("census_summary"));
        assert_eq!(k("/d/run01.alkylation.tsv"), Kind::Report("alkylation"));
        assert_eq!(k("/d/run01.delta_spectra.tsv"), Kind::Report("delta_spectra"));
        assert_eq!(k("/d/run01.delta_counts.tsv"), Kind::Report("delta_counts"));
        assert_eq!(k("/d/PXD004541.sdrf.tsv"), Kind::Sdrf);
        assert_eq!(k("/d/sdrf.tsv"), Kind::Sdrf);
        // "digest" alone is a tags table named digest.tsv, not a report.
        assert_eq!(k("/d/digest.tsv"), Kind::Tags);
        assert_eq!(k("C:\\data\\Run01.mzML"), Kind::Spectra);
        assert_eq!(k("/d/run01.recon.mzTab"), Kind::Report("recon_ids"));
        assert_eq!(k("/d/run01.recon_id.MZTAB"), Kind::Report("recon_ids"));
        assert_eq!(k("/d/run01.recon.idXML"), Kind::Report("recon_ids"));
        assert_eq!(k("/d/run01.recon.mzid"), Kind::Report("recon_ids"));
        assert_eq!(k("/d/notes.txt"), Kind::Other);
        assert_eq!(k("/d/noext"), Kind::Other);
    }

    #[test]
    fn one_spectra_file_is_the_input_two_are_a_batch() {
        let r = route(&pb(&["/d/a.mzML"]));
        assert_eq!(r.spectra, vec!["/d/a.mzML"]);
        assert!(!r.batch);
        let r = route(&pb(&["/d/a.mzML", "/d/b.mgf", "/d/a.mzML"]));
        assert_eq!(r.spectra, vec!["/d/a.mzML", "/d/b.mgf"], "a path dropped twice counts once");
        assert!(r.batch);
    }

    #[test]
    fn each_kind_goes_to_its_place() {
        let r = route(&pb(&[
            "/d/h.fasta",
            "/d/x.taxdb",
            "/d/r.tags.tsv",
            "/d/r.digest.tsv",
            "/d/r.label.tsv",
            "/d/r.glyco.tsv",
            "/d/p.sdrf.tsv",
            "/d/readme.txt",
            "/d/other.fasta",
            "/d/s.digest.tsv",
        ]));
        assert!(r.spectra.is_empty());
        assert_eq!(r.fasta.as_deref(), Some("/d/h.fasta"));
        assert_eq!(r.taxdb.as_deref(), Some("/d/x.taxdb"));
        assert_eq!(r.results.as_deref(), Some("/d/r.tags.tsv"));
        assert_eq!(r.sdrf.as_deref(), Some("/d/p.sdrf.tsv"));
        assert_eq!(
            r.reports,
            vec![
                ReportDrop { kind: "digest", path: "/d/r.digest.tsv".into() },
                ReportDrop { kind: "label", path: "/d/r.label.tsv".into() },
                ReportDrop { kind: "glyco", path: "/d/r.glyco.tsv".into() },
            ]
        );
        // The second FASTA and the second digest report are not taken.
        assert_eq!(r.ignored, vec!["/d/readme.txt", "/d/other.fasta", "/d/s.digest.tsv"]);
    }

    // P4c: an mzTab -recon_id_out goes to the reports, as Open report… takes it.
    #[test]
    fn an_mztab_recon_id_out_is_a_report() {
        let r = route(&pb(&["/d/run.recon.mzTab", "/d/run.recon.tsv", "/d/b.recon_id.mzTab"]));
        assert_eq!(
            r.reports,
            vec![
                ReportDrop { kind: "recon_ids", path: "/d/run.recon.mzTab".into() },
                ReportDrop { kind: "recon", path: "/d/run.recon.tsv".into() },
            ]
        );
        assert_eq!(r.ignored, vec!["/d/b.recon_id.mzTab"]);
    }

    // Feedback 20261124T095212Z: a dropped idXML or mzid -recon_id_out is
    // listed in Mass shifts with Reveal and Open, so the drop makes it
    // revealable; the other reports are not widened.
    #[test]
    fn a_dropped_recon_id_out_may_be_revealed() {
        let r = route(&pb(&["/d/run.recon_id.idXML", "/d/run.recon.tsv"]));
        assert_eq!(openable(&r), vec![PathBuf::from("/d/run.recon_id.idXML")]);
        assert_eq!(openable(&route(&pb(&["/d/run.mzid"]))), vec![PathBuf::from("/d/run.mzid")]);
        assert!(openable(&route(&pb(&["/d/run.recon.tsv"]))).is_empty());
    }

    #[test]
    fn a_folder_adds_its_spectra_as_a_batch() {
        let dir = std::env::temp_dir().join(format!("fastag-drop-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(dir.join("sub")).unwrap();
        for f in ["b.mzML", "a.mzML", "notes.txt", "sub/c.mzML"] {
            std::fs::write(dir.join(f), b"x").unwrap();
        }
        let empty = dir.join("sub2");
        std::fs::create_dir_all(&empty).unwrap();
        let r = route(&[dir.clone(), empty.clone()]);
        assert_eq!(r.spectra, vec![text(&dir.join("a.mzML")), text(&dir.join("b.mzML"))]);
        assert!(r.batch, "a folder is a batch, even of one file");
        assert_eq!(r.ignored, vec![text(&empty)]);
        let _ = std::fs::remove_dir_all(&dir);
    }

    // D. Tabb, 2026-12-16: a .mzML.gz is a spectra input; a .bz2 or a zipped
    // mzML is listed apart, so the renderer says to decompress it, not that
    // it is no file FASTag opens. A folder holding only those is no "no spectra".
    #[test]
    fn compressed_spectra_are_read_or_listed_apart() {
        let r = route(&pb(&["/d/a.mzML.gz", "/d/b.mzML.bz2", "/d/c.mgf.zip", "/d/notes.txt"]));
        assert_eq!(r.spectra, vec!["/d/a.mzML.gz"]);
        assert!(!r.batch);
        assert_eq!(r.compressed, vec!["/d/b.mzML.bz2", "/d/c.mgf.zip"]);
        assert_eq!(r.ignored, vec!["/d/notes.txt"]);

        let dir = std::env::temp_dir().join(format!("fastag-drop-gz-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        let (both, packed) = (dir.join("both"), dir.join("packed"));
        std::fs::create_dir_all(&both).unwrap();
        std::fs::create_dir_all(&packed).unwrap();
        for f in ["both/a.mgf.gz", "both/b.mzML", "both/c.mzML.bz2", "packed/d.mzML.zip"] {
            std::fs::write(dir.join(f), b"x").unwrap();
        }
        let r = route(&[both.clone(), packed.clone()]);
        assert_eq!(r.spectra, vec![text(&both.join("a.mgf.gz")), text(&both.join("b.mzML"))]);
        assert_eq!(r.compressed, vec![text(&both.join("c.mzML.bz2")), text(&packed.join("d.mzML.zip"))]);
        assert!(r.ignored.is_empty(), "{:?}", r.ignored);
        // Add folder… finds the same: the spectra, and the compressed ones apart.
        let got = folder_spectra_cmd(text(&both)).unwrap();
        assert_eq!(got.spectra, vec![text(&both.join("a.mgf.gz")), text(&both.join("b.mzML"))]);
        assert_eq!(got.compressed, vec![text(&both.join("c.mzML.bz2"))]);
        let got = folder_spectra_cmd(text(&packed)).unwrap();
        assert!(got.spectra.is_empty());
        assert_eq!(got.compressed, vec![text(&packed.join("d.mzML.zip"))]);
        let _ = std::fs::remove_dir_all(&dir);
    }

    // The Batch view's "Add folder…" (P2b): the same spectra a dropped
    // folder adds, through the folder_spectra command.
    #[test]
    fn the_folder_command_lists_the_spectra_directly_inside_sorted() {
        let dir = std::env::temp_dir().join(format!("fastag-folder-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(dir.join("sub")).unwrap();
        for f in ["b.MGF", "a.mzML", "c.mzpeak", "notes.txt", "run.tags.tsv", "sub/d.mzML"] {
            std::fs::write(dir.join(f), b"x").unwrap();
        }
        // A folder named like spectra is not a file to run; a timsTOF .d
        // folder is one input.
        std::fs::create_dir_all(dir.join("e.mzML")).unwrap();
        std::fs::create_dir_all(dir.join("f.d")).unwrap();
        let got = folder_spectra_cmd(text(&dir)).unwrap();
        assert_eq!(got.spectra, vec![text(&dir.join("a.mzML")), text(&dir.join("b.MGF")), text(&dir.join("c.mzpeak")), text(&dir.join("f.d"))]);
        assert!(got.compressed.is_empty());
        // A folder without spectra: none, not an error.
        assert!(folder_spectra_cmd(text(&dir.join("sub").join(".."))).unwrap().spectra.len() == 4);
        let empty = dir.join("empty");
        std::fs::create_dir_all(&empty).unwrap();
        assert_eq!(folder_spectra_cmd(text(&empty)).unwrap(), FolderSpectra::default());
        // A file or a missing path is refused, with the path named.
        let e = folder_spectra_cmd(text(&dir.join("a.mzML"))).unwrap_err();
        assert!(e.contains("a.mzML") && e.contains("not a folder"), "{e}");
        assert!(folder_spectra_cmd(text(&dir.join("missing"))).is_err());
        let _ = std::fs::remove_dir_all(&dir);
    }

    // The handler lib.rs calls, driven with the DragDrop payloads tauri
    // delivers (the OS drop itself cannot be driven in CI).
    #[test]
    fn drag_drop_events_dispatch_hover_and_route() {
        let pos = PhysicalPosition::new(10.0, 20.0);
        let mut hover = Vec::new();
        let mut routes = Vec::new();
        let enter = DragDropEvent::Enter { paths: pb(&["/d/a.mzML"]), position: pos };
        on_drag_drop(&enter, |h| hover.push(h), |r| routes.push(r));
        on_drag_drop(&DragDropEvent::Over { position: pos }, |h| hover.push(h), |r| routes.push(r));
        on_drag_drop(&DragDropEvent::Leave, |h| hover.push(h), |r| routes.push(r));
        assert_eq!(hover, vec![true, false]);
        assert!(routes.is_empty(), "no route before a drop");
        let drop = DragDropEvent::Drop { paths: pb(&["/d/a.mzML", "/d/b.mzML", "/d/h.fasta"]), position: pos };
        on_drag_drop(&drop, |h| hover.push(h), |r| routes.push(r));
        assert_eq!(hover, vec![true, false, false], "a drop ends the hover");
        assert_eq!(routes.len(), 1);
        assert_eq!(routes[0].spectra, vec!["/d/a.mzML", "/d/b.mzML"]);
        assert!(routes[0].batch);
        assert_eq!(routes[0].fasta.as_deref(), Some("/d/h.fasta"));
    }

    #[test]
    fn path_status_says_whether_each_path_exists_and_what_it_is() {
        let dir = std::env::temp_dir().join(format!("fastag-path-status-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let file = dir.join("db.fasta");
        std::fs::write(&file, ">p\nPEPTIDE\n").unwrap();
        let gone = dir.join("missing.fasta");
        let st = path_status_cmd(vec![text(&file), text(&dir), text(&gone), String::new()]);
        assert_eq!(st.iter().map(|s| (s.exists, s.kind)).collect::<Vec<_>>(), vec![(true, Some("file")), (true, Some("dir")), (false, None), (false, None)]);
        assert_eq!(st[2].path, text(&gone));
        let json = serde_json::to_value(&st[0]).unwrap();
        assert_eq!(json["kind"], "file");
        assert_eq!(json["exists"], true);
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn route_serializes_as_the_renderer_reads_it() {
        let r = route(&pb(&["/d/a.mzML", "/d/r.digest.tsv"]));
        let v = serde_json::to_value(&r).unwrap();
        assert_eq!(v["spectra"][0], "/d/a.mzML");
        assert_eq!(v["batch"], false);
        assert_eq!(v["reports"][0]["kind"], "digest");
        assert_eq!(v["fasta"], serde_json::Value::Null);
        assert_eq!(v["settings"], serde_json::Value::Null);
        assert!(v["ignored"].as_array().unwrap().is_empty());
    }

    // B-2 of the 1.16.5 UI test: a dropped INI or preset file goes to the
    // form (Import settings), one per drop; a plain .json is not one.
    #[test]
    fn a_dropped_ini_or_preset_file_is_a_settings_import() {
        assert_eq!(classify(Path::new("/d/run01.ini")), Kind::Settings);
        assert_eq!(classify(Path::new("/d/RUN01.INI")), Kind::Settings);
        assert_eq!(classify(Path::new("/d/lab.fastag-preset.json")), Kind::Settings);
        assert_eq!(classify(Path::new("/d/other.json")), Kind::Other);
        assert_eq!(classify(Path::new("/d/run01.alkylation_tags.tsv")), Kind::Report("alkylation"));
        assert_eq!(classify(Path::new("/d/run01.tags.tsv")), Kind::Tags);
        let r = route(&pb(&["/d/a.ini", "/d/b.ini", "/d/a.mzML"]));
        assert_eq!(r.settings.as_deref(), Some("/d/a.ini"));
        assert_eq!(r.ignored, vec!["/d/b.ini".to_string()]);
        assert_eq!(r.spectra, vec!["/d/a.mzML".to_string()]);
    }
}
