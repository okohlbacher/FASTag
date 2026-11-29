// The files a run writes, resolved from the argv it was given, and their
// cleanup when the run is cancelled or fails (GUI-DESIGN 6.4, P0a).
//
// The argv is not changed: the CLI writes its outputs in place, exactly as a
// cluster user's command line would. A file already at an output path is
// confirmed before the run (existing, and RunParams.overwrite), never after.
// A confirmed earlier file is not overwritten while the run goes: it is set
// aside as <name>.previous (set_aside) and goes only once the run has ended
// with exit 0 and written its own file there (settle). When a run does not
// finish (cancelled, failed), every file at its output paths, which can then
// only be the run's own, is deleted, or renamed to <name>.incomplete if it
// cannot be deleted, so no truncated file is later read as this run's
// result; then each earlier file is put back where it was (1.16.5 UI test
// M12: a cancel never costs the result of an earlier run).

use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

/// The output-file options of FASTag, from the manifest the GUI is built
/// against (gui/src/params.generated.json, generated from the CLI's own
/// -write_ini): every `output-file` parameter, so a report a new workflow
/// writes (qc_out, shortlist_out, census_*, ...) is confirmed before it is
/// overwritten, cleaned up after a failed or cancelled run, recorded and
/// revealable like the tags table.
static MANIFEST: &str = include_str!("../../src/params.generated.json");

pub fn output_options() -> &'static [String] {
    static OPTIONS: std::sync::OnceLock<Vec<String>> = std::sync::OnceLock::new();
    OPTIONS.get_or_init(|| {
        let m: serde_json::Value = serde_json::from_str(MANIFEST).expect("params.generated.json is JSON");
        m["params"]
            .as_array()
            .map(|ps| {
                ps.iter()
                    .filter(|p| p["type"] == "output-file")
                    .filter_map(|p| p["name"].as_str().map(String::from))
                    .collect()
            })
            .unwrap_or_default()
    })
}

/// The input-file options of FASTag (the manifest's `input-file` parameters,
/// -in among them): the spectra, the databases (fasta, recon_fasta,
/// shortlist_background, ...), the identification file and the taxonomy. A
/// run never writes one of them and its cleanup never removes one.
pub fn input_options() -> &'static [String] {
    static OPTIONS: std::sync::OnceLock<Vec<String>> = std::sync::OnceLock::new();
    OPTIONS.get_or_init(|| {
        let m: serde_json::Value = serde_json::from_str(MANIFEST).expect("params.generated.json is JSON");
        m["params"]
            .as_array()
            .map(|ps| {
                ps.iter()
                    .filter(|p| p["type"] == "input-file")
                    .filter_map(|p| p["name"].as_str().map(String::from))
                    .collect()
            })
            .unwrap_or_default()
    })
}

/// The names -alkylation_proteome takes for a shipped proteome; any other
/// value is the path of a FASTA the user supplies (a string option in the
/// manifest, yet a file the run reads).
pub const PROTEOME_NAMES: [&str; 5] = ["auto", "human", "mouse", "yeast", "ecoli"];

/// @p value of -alkylation_proteome names a file, not a shipped proteome.
pub fn is_proteome_file(value: &str) -> bool {
    let v = value.trim();
    !v.is_empty() && !PROTEOME_NAMES.contains(&v.to_ascii_lowercase().as_str())
}

/// Every file @p args (as build_args produced them) reads: the value of each
/// input-file option, -in included, and a FASTA given as
/// -alkylation_proteome, without empty ones.
pub fn inputs_of(args: &[String]) -> Vec<String> {
    let options = input_options();
    let mut found = Vec::new();
    let mut i = 0;
    while i < args.len() {
        if let Some(name) = args[i].strip_prefix('-') {
            let file_valued = options.iter().any(|o| o == name)
                || (name == "alkylation_proteome" && args.get(i + 1).is_some_and(|v| is_proteome_file(v)));
            if file_valued {
                if let Some(v) = args.get(i + 1).filter(|v| !v.is_empty()) {
                    found.push(v.clone());
                }
                i += 2;
                continue;
            }
        }
        i += 1;
    }
    found
}

/// The reports the CLI derives from -out when a switch is on without a path
/// of their own (FASTag.cpp defaultReportPath): (switch, option, suffix).
const DERIVED: [(&str, &str, &str); 4] = [
    ("glyco", "glyco_out", ".glyco.tsv"),
    ("species", "species_out", ".species.tsv"),
    ("census", "census_out", ".census.tsv"),
    ("census", "census_summary_out", ".census_summary.tsv"),
];

/// <out> with its final extension (a dot inside the basename) replaced by
/// @p suffix: FASTag.cpp defaultReportPath.
fn default_report_path(out: &str, suffix: &str) -> String {
    let slash = out.rfind(['/', '\\']);
    match out.rfind('.') {
        Some(dot) if slash.is_none_or(|s| dot > s) => format!("{}{suffix}", &out[..dot]),
        _ => format!("{out}{suffix}"),
    }
}

/// Every file the CLI writes for @p args (as build_args produced them, the
/// binary not included), with the option that names it: each output-file
/// option with a value, plus the reports the CLI derives from -out when
/// their switch is on without a path of their own (DERIVED: species, glyco,
/// and the census table and summary), under their own option. Paths are as
/// the child sees them; relative ones are relative to its cwd. In argv
/// order, derived reports last, without empty values.
pub fn outputs_by_option(args: &[String]) -> Vec<(&'static str, String)> {
    let options = output_options();
    let mut found: Vec<(&'static str, String)> = Vec::new();
    let mut flags: Vec<&str> = Vec::new();
    let mut i = 0;
    while i < args.len() {
        let a = args[i].as_str();
        if let Some(name) = a.strip_prefix('-') {
            if let Some(opt) = options.iter().find(|o| o.as_str() == name) {
                if let Some(v) = args.get(i + 1) {
                    found.push((opt.as_str(), v.clone()));
                }
                i += 2;
                continue;
            }
            flags.push(name);
        }
        i += 1;
    }
    let get = |opt: &str| found.iter().find(|(o, _)| *o == opt).map(|(_, v)| v.clone()).unwrap_or_default();
    let out = get("out");
    let mut derived: Vec<(&'static str, String)> = Vec::new();
    if !out.is_empty() {
        for (flag, opt, suffix) in DERIVED {
            if flags.contains(&flag) && get(opt).is_empty() {
                derived.push((opt, default_report_path(&out, suffix)));
            }
        }
    }
    found.extend(derived);
    found.retain(|(_, v)| !v.is_empty());
    found
}

/// Every file a run reads, resolved as the child sees it: -in, each input of
/// @p args (inputs_of) and @p protect, the inputs of the other jobs of its
/// batch, which no job may write either (one job's output must not be the
/// input a later job reads). The one set the clash check, the overwrite
/// check, the cleanup of a failed run and Export INI compare against.
pub fn run_inputs(input: &str, args: &[String], protect: &[String], cwd: Option<&Path>) -> Vec<PathBuf> {
    let mut all = vec![input.to_string()];
    all.extend(inputs_of(args));
    all.extend(protect.iter().filter(|p| !p.trim().is_empty()).cloned());
    resolve(&all, cwd)
}

/// Every file the CLI writes for @p args (outputs_by_option), each once.
pub fn resolved_outputs(args: &[String]) -> Vec<String> {
    let mut seen = std::collections::HashSet::new();
    outputs_by_option(args).into_iter().map(|(_, p)| p).filter(|p| seen.insert(p.clone())).collect()
}

/// Every output path as the child sees it: a relative one joined to @p cwd.
pub fn resolve(paths: &[String], cwd: Option<&Path>) -> Vec<PathBuf> {
    paths
        .iter()
        .map(|p| match cwd {
            Some(d) if Path::new(p).is_relative() => d.join(p),
            _ => PathBuf::from(p),
        })
        .collect()
}

fn is_regular_file(p: &Path) -> bool {
    std::fs::metadata(p).is_ok_and(|m| m.is_file())
}

fn same_file(a: &Path, b: &Path) -> bool {
    a == b || matches!((a.canonicalize(), b.canonicalize()), (Ok(x), Ok(y)) if x == y)
}

/// @p p as a key that two spellings of one path share even when the file
/// does not exist yet: its folder canonical (links, `..`), its name, both
/// compared without case (a case-insensitive volume; a stricter key only
/// makes a backup skip one more name). Review round 2 of the F1 fixes.
fn path_key(p: &Path) -> String {
    let dir = p.parent().map(|d| d.canonicalize().unwrap_or_else(|_| d.to_path_buf())).unwrap_or_default();
    dir.join(p.file_name().unwrap_or_default()).display().to_string().to_lowercase()
}

fn is_input(p: &Path, inputs: &[PathBuf]) -> bool {
    inputs.iter().any(|i| same_file(p, i))
}

/// The outputs that name the same file as one of @p inputs (compared as
/// canonical paths): a run that wrote one would destroy what it reads, so it
/// is refused before it starts (the CLI's OutputGuard refuses it too, and
/// the cleanup of that failed run must not then remove the input).
pub fn clashes(paths: &[PathBuf], inputs: &[PathBuf]) -> Vec<PathBuf> {
    paths.iter().filter(|p| is_input(p, inputs)).cloned().collect()
}

/// The refusal of a run with an output that is one of its inputs.
pub fn clash_reason(clash: &[PathBuf]) -> String {
    let list: Vec<String> = clash.iter().map(|p| p.display().to_string()).collect();
    format!(
        "{} {} also an input of this run; writing {} would destroy it. Choose another output name.",
        list.join(", "),
        if list.len() == 1 { "is" } else { "are" },
        if list.len() == 1 { "it" } else { "them" }
    )
}

/// The outputs that already hold a regular file before the run: the GUI asks
/// before it overwrites them (GUI-DESIGN 6.4, "a file that already exists is
/// confirmed before the run, never after"). An input is never an output.
pub fn existing(paths: &[PathBuf], inputs: &[PathBuf]) -> Vec<PathBuf> {
    paths.iter().filter(|p| is_regular_file(p) && !is_input(p, inputs)).cloned().collect()
}

/// What the cleanup did, for the done event, the log and the run record.
#[derive(Debug, Default, Clone, Serialize, Deserialize, PartialEq)]
pub struct Cleanup {
    /// Deleted.
    pub removed: Vec<String>,
    /// Could not be deleted: renamed to <name>.incomplete (the new name).
    pub renamed: Vec<String>,
    /// Neither deleted nor renamed: still at its path, possibly truncated.
    pub failed: Vec<String>,
    /// Earlier files the run was to overwrite, put back at their paths.
    /// Absent from the wire and the record when there are none (as before).
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub restored: Vec<String>,
    /// Earlier files that could not be put back (the path still holds a
    /// partial output the cleanup could not remove): where they are kept.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub kept: Vec<String>,
}

// The tests' check that a cleanup did nothing.
#[cfg(test)]
impl Cleanup {
    pub fn is_empty(&self) -> bool {
        self.removed.is_empty() && self.renamed.is_empty() && self.failed.is_empty() && self.restored.is_empty() && self.kept.is_empty()
    }
}

/// The suffix of an earlier file set aside while a run goes.
pub const PREVIOUS: &str = ".previous";

/// <path>.previous, or the first of <path>.previous-2, -3, ... that is free
/// on disk and is none of @p reserved (the run's other outputs and inputs):
/// a file kept from an earlier interrupted run is never overwritten, and the
/// backup never sits at a path the run writes or its cleanup removes.
pub fn previous_name(p: &Path, reserved: &[PathBuf]) -> PathBuf {
    let with = |suffix: String| {
        let mut s = p.as_os_str().to_owned();
        s.push(suffix);
        PathBuf::from(s)
    };
    let keys: Vec<String> = reserved.iter().map(|r| path_key(r)).collect();
    let free = |c: &PathBuf| std::fs::symlink_metadata(c).is_err() && !keys.contains(&path_key(c));
    std::iter::once(with(PREVIOUS.to_string()))
        .chain((2..).map(|n| with(format!("{PREVIOUS}-{n}"))))
        .find(free)
        .expect("a free name")
}

/// An earlier file a run was confirmed to overwrite, set aside at @p kept
/// while the run goes.
#[derive(Debug, Clone, PartialEq)]
pub struct SetAside {
    pub orig: PathBuf,
    pub kept: PathBuf,
}

/// Set @p existing (the confirmed earlier files at the run's output paths)
/// aside, each renamed to its previous_name in its own folder (one volume,
/// so a rename, never a copy). A rename that fails puts back those already
/// moved and refuses the run: it would otherwise overwrite the file in place.
/// @p reserved: every path the run writes or reads (no backup goes there).
#[cfg(test)]
pub fn set_aside(existing: &[PathBuf], reserved: &[PathBuf]) -> Result<Vec<SetAside>, String> {
    apply_aside(&plan_aside(existing, reserved), |a, b| std::fs::rename(a, b))
}

/// Where each of @p existing goes (no file is moved yet): recorded in the
/// run's marker before the moves, so a kill between two moves still finds
/// each backup (review round 2).
pub fn plan_aside(existing: &[PathBuf], reserved: &[PathBuf]) -> Vec<SetAside> {
    let mut plan: Vec<SetAside> = Vec::new();
    for orig in existing {
        let mut taken: Vec<PathBuf> = reserved.to_vec();
        taken.extend(plan.iter().map(|a| a.kept.clone()));
        plan.push(SetAside { orig: orig.clone(), kept: previous_name(orig, &taken) });
    }
    plan
}

#[cfg(test)]
pub fn set_aside_with(existing: &[PathBuf], reserved: &[PathBuf], rename: impl Fn(&Path, &Path) -> std::io::Result<()>) -> Result<Vec<SetAside>, String> {
    apply_aside(&plan_aside(existing, reserved), rename)
}

/// Move each earlier file of @p plan aside; a move that fails puts back the
/// ones done and refuses the run.
pub fn apply_aside(plan: &[SetAside], rename: impl Fn(&Path, &Path) -> std::io::Result<()>) -> Result<Vec<SetAside>, String> {
    let mut done: Vec<SetAside> = Vec::new();
    for a in plan {
        let (orig, kept) = (a.orig.clone(), a.kept.clone());
        if let Err(e) = rename(&orig, &kept) {
            let mut stranded = Vec::new();
            for a in done.iter().rev() {
                if rename(&a.kept, &a.orig).is_err() {
                    stranded.push(a.kept.display().to_string());
                }
            }
            let also = if stranded.is_empty() { String::new() } else { format!("; earlier files are kept as {}", stranded.join(", ")) };
            return Err(format!("{} could not be set aside before it is replaced ({e}); nothing was run{also}", orig.display()));
        }
        done.push(SetAside { orig: orig.clone(), kept });
    }
    Ok(done)
}

/// The end of the earlier files @p aside of a run that ended (@p ok: exit
/// 0). A finished run that wrote a file at the path replaces the earlier
/// one, which goes; one that wrote none there leaves the earlier file where
/// it was, as overwriting in place did. A run that did not finish puts every
/// earlier file back once its own partial output is gone (cleanup first),
/// said in @p c (restored), or keeps it set aside (kept) when the path is
/// still taken.
pub fn settle(aside: &[SetAside], ok: bool, c: &mut Cleanup) {
    let replaced = settle_back(aside, ok, c);
    drop_replaced(&replaced);
}

/// settle in two steps (review round 3): the earlier files go back (or are
/// kept aside) and the backups of files the finished run replaced are
/// returned, still on disk; drop_replaced removes them once the run is
/// recorded, so a kill in between leaves a backup, never a sweep that offers
/// the new complete file with its predecessor gone.
pub fn settle_back(aside: &[SetAside], ok: bool, c: &mut Cleanup) -> Vec<PathBuf> {
    let mut replaced = Vec::new();
    for a in aside {
        let taken = std::fs::symlink_metadata(&a.orig).is_ok();
        // Replaced only by a file the run wrote there (not a folder).
        if ok && is_regular_file(&a.orig) {
            replaced.push(a.kept.clone());
        } else if !taken && std::fs::rename(&a.kept, &a.orig).is_ok() {
            // Also after a finished run that wrote nothing there: the file
            // is the earlier run's, not this one's (History, review round 2).
            c.restored.push(a.orig.display().to_string());
        } else {
            c.kept.push(a.kept.display().to_string());
        }
    }
    replaced
}

/// Remove the backups @p replaced of files a finished run replaced.
pub fn drop_replaced(replaced: &[PathBuf]) {
    for k in replaced {
        let _ = std::fs::remove_file(k);
    }
}

/// <path>.incomplete
pub fn incomplete_name(p: &Path) -> PathBuf {
    let mut s = p.as_os_str().to_owned();
    s.push(".incomplete");
    PathBuf::from(s)
}

/// Remove what a run that did not finish leaves at its output paths: every
/// regular file at one of @p paths. A file that was there before the run was
/// confirmed for overwriting before it started (start_run refuses otherwise)
/// and set aside (set_aside), so what is there now is this run's own; settle
/// then puts the earlier files back. Every file of
/// @p inputs (the spectra, the databases, the identification file, ...) and
/// anything that is not a regular file (/dev/null, a folder) are never
/// touched.
pub fn cleanup(paths: &[PathBuf], inputs: &[PathBuf]) -> Cleanup {
    cleanup_with(paths, inputs, |p| std::fs::remove_file(p), |a, b| std::fs::rename(a, b))
}

pub fn cleanup_with(
    paths: &[PathBuf],
    inputs: &[PathBuf],
    remove: impl Fn(&Path) -> std::io::Result<()>,
    rename: impl Fn(&Path, &Path) -> std::io::Result<()>,
) -> Cleanup {
    let mut c = Cleanup::default();
    for path in paths {
        if !is_regular_file(path) || is_input(path, inputs) {
            continue;
        }
        // A link the run wrote through (dangling before it, so not set
        // aside): the run's file is its target, which goes; the link stays
        // as it was (review round 4).
        let link = std::fs::symlink_metadata(path).is_ok_and(|m| m.file_type().is_symlink());
        let target = if link { path.canonicalize().ok().filter(|t| !is_input(t, inputs)) } else { None };
        let path = &target.unwrap_or_else(|| path.clone());
        let shown = path.display().to_string();
        if remove(path).is_ok() {
            c.removed.push(shown);
            continue;
        }
        // Never over a file that is there (review round 2): the first free
        // of <name>.incomplete, <name>.incomplete-2, ...
        let first = incomplete_name(path);
        let to = std::iter::once(first.clone())
            .chain((2..1000).map(|n| {
                let mut s = first.as_os_str().to_owned();
                s.push(format!("-{n}"));
                PathBuf::from(s)
            }))
            .find(|c| std::fs::symlink_metadata(c).is_err())
            .unwrap_or(first);
        if rename(path, &to).is_ok() {
            c.renamed.push(to.display().to_string());
        } else {
            c.failed.push(shown);
        }
    }
    c
}

#[cfg(test)]
mod tests {
    use super::*;

    fn v(a: &[&str]) -> Vec<String> {
        a.iter().map(|s| s.to_string()).collect()
    }

    #[test]
    fn resolves_every_output_option_and_the_derived_reports() {
        let args = v(&[
            "-in", "/d/a.mzML", "-out", "/d/a.tags.tsv", "-species", "-glyco", "-digest_out", "/d/a.digest.tsv",
            "-tag_length", "3", "-progress",
        ]);
        assert_eq!(
            resolved_outputs(&args),
            v(&["/d/a.tags.tsv", "/d/a.digest.tsv", "/d/a.tags.glyco.tsv", "/d/a.tags.species.tsv"])
        );
        // Explicit report paths win over the derived ones; no duplicates.
        let args = v(&["-in", "i", "-out", "o.tsv", "-species", "-species_out", "s.tsv", "-label_out", "o.tsv"]);
        assert_eq!(resolved_outputs(&args), v(&["o.tsv", "s.tsv"]));
        // A dotted folder keeps its name (FASTag.cpp defaultReportPath).
        assert_eq!(default_report_path("/runs.2026/x", ".species.tsv"), "/runs.2026/x.species.tsv");
        assert_eq!(default_report_path("C:\\r.1\\x.tsv", ".glyco.tsv"), "C:\\r.1\\x.glyco.tsv");
        // No -out: nothing derived.
        assert!(resolved_outputs(&v(&["-in", "i", "-species"])).is_empty());
        // -census writes its table and summary beside -out.
        assert_eq!(
            resolved_outputs(&v(&["-in", "i", "-out", "/d/a.tags.tsv", "-census", "-census_sorted_out", "/d/a.census_sorted.tsv"])),
            v(&["/d/a.tags.tsv", "/d/a.census_sorted.tsv", "/d/a.tags.census.tsv", "/d/a.tags.census_summary.tsv"])
        );
    }

    #[test]
    fn every_output_file_option_of_the_manifest_is_an_output() {
        let options = output_options();
        for o in [
            "out", "qc_out", "shortlist_out", "fasta_out", "search_config_out", "census_out", "census_summary_out",
            "census_sorted_out", "alkylation_out", "alkylation_tags_out", "delta_spectra_out", "delta_counts_out",
            "check_header_out", "species_out", "glyco_out", "recon_out", "delta_out",
        ] {
            assert!(options.iter().any(|x| x == o), "{o} is not an output-file option of the manifest");
        }
        assert!(!options.iter().any(|x| x == "in" || x == "recon_fasta"));
    }

    /// The argv each Setup workflow sends (gui/src/setup/tasks.ts), and the
    /// files it writes: every one must be confirmed before an overwrite and
    /// removed after a cancel or failure.
    fn workflow_argv() -> Vec<(&'static str, Vec<String>, Vec<&'static str>)> {
        let base = |extra: &[&str]| {
            let mut a = v(&["-in", "a.mzML", "-out", "a.tags.tsv", "-threads", "0"]);
            a.extend(extra.iter().map(|s| s.to_string()));
            a
        };
        vec![
            ("export-tags", base(&["-res_conf", "-out_spectra", "a.spectra.mzML"]), vec!["a.tags.tsv", "a.spectra.mzML"]),
            ("run-qc", base(&["-qc_out", "a.qc.tsv"]), vec!["a.tags.tsv", "a.qc.tsv"]),
            (
                "mass-shift",
                base(&[
                    "-recon_fasta", "h.fasta", "-recon_out", "a.recon.tsv", "-delta_out", "a.delta.tsv", "-delta_spectra_out",
                    "a.delta_spectra.tsv", "-delta_counts_out", "a.delta_counts.tsv",
                ]),
                vec!["a.tags.tsv", "a.recon.tsv", "a.delta.tsv", "a.delta_spectra.tsv", "a.delta_counts.tsv"],
            ),
            ("species", base(&["-species", "-extension", "2"]), vec!["a.tags.tsv", "a.tags.species.tsv"]),
            (
                "db-reduction",
                base(&["-recon_fasta", "h.fasta", "-shortlist_out", "a.shortlist.tsv", "-fasta_out", "a.reduced.fasta", "-search_config_out", "a.search.json"]),
                vec!["a.tags.tsv", "a.shortlist.tsv", "a.reduced.fasta", "a.search.json"],
            ),
            (
                "triage",
                base(&["-census", "-census_score", "-census_sorted_out", "a.census_sorted.tsv"]),
                vec!["a.tags.tsv", "a.census_sorted.tsv", "a.tags.census.tsv", "a.tags.census_summary.tsv"],
            ),
            (
                "characterize",
                base(&["-digest_out", "a.digest.tsv", "-label_out", "a.label.tsv", "-alkylation_out", "a.alkylation.tsv", "-glyco", "-species", "-check_header_out", "a.check_header.tsv"]),
                vec!["a.tags.tsv", "a.digest.tsv", "a.label.tsv", "a.alkylation.tsv", "a.check_header.tsv", "a.tags.glyco.tsv", "a.tags.species.tsv"],
            ),
        ]
    }

    #[test]
    fn every_workflow_output_is_confirmed_and_cleaned_up() {
        for (wf, argv, files) in workflow_argv() {
            assert_eq!(resolved_outputs(&argv), v(&files), "{wf}");
            let d = tmp(&format!("wf-{wf}"));
            let input = d.join("a.mzML");
            std::fs::write(&input, "spectra").unwrap();
            for f in &files {
                std::fs::write(d.join(f), "an earlier result").unwrap();
            }
            let paths = resolve(&resolved_outputs(&argv), Some(&d));
            // Overwrite confirmation: every earlier file is asked about.
            assert_eq!(existing(&paths, std::slice::from_ref(&input)).len(), files.len(), "{wf}: existing");
            // Cancel or failure: none is left behind.
            let c = cleanup(&paths, std::slice::from_ref(&input));
            assert_eq!(c.removed.len(), files.len(), "{wf}: cleanup");
            assert!(files.iter().all(|f| !d.join(f).exists()), "{wf}: a file was left");
            assert!(input.exists());
            let _ = std::fs::remove_dir_all(&d);
        }
    }

    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("fastag-outputs-{}-{name}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn existing_lists_the_files_to_confirm_but_never_the_input() {
        let d = tmp("existing");
        let earlier = d.join("a.tags.tsv");
        let input = d.join("a.mzML");
        std::fs::write(&earlier, "an earlier result\n").unwrap();
        std::fs::write(&input, "spectra").unwrap();
        let paths = resolve(&v(&["a.tags.tsv", "a.digest.tsv", "a.mzML"]), Some(&d));
        assert_eq!(existing(&paths, std::slice::from_ref(&input)), vec![earlier.clone()]);
        let _ = std::fs::remove_dir_all(&d);
    }

    // Replaces cleanup_removes_new_and_rewritten_files_but_keeps_untouched_ones:
    // a file that was there before the run was confirmed for overwriting, so
    // it goes too, whether the run rewrote it, truncated it or never got to it
    // (no earlier report is left next to this run's missing table).
    #[test]
    fn cleanup_removes_every_file_at_an_output_path_but_never_the_input() {
        let d = tmp("all");
        let new = d.join("new.tsv");
        let rewritten = d.join("rewritten.tsv");
        let untouched = d.join("untouched.tsv");
        let never = d.join("never.tsv");
        let input = d.join("a.mzML");
        std::fs::write(&rewritten, "old complete table\n").unwrap();
        std::fs::write(&untouched, "an earlier result\n").unwrap();
        std::fs::write(&input, "spectra").unwrap();
        let paths = vec![new.clone(), rewritten.clone(), untouched.clone(), never.clone(), input.clone()];
        // The run: writes new, truncates rewritten, has not reached untouched.
        std::fs::write(&new, "spectrum\ttag\n").unwrap();
        std::fs::write(&rewritten, "x").unwrap();
        let c = cleanup(&paths, std::slice::from_ref(&input));
        assert_eq!(
            c.removed,
            vec![new.display().to_string(), rewritten.display().to_string(), untouched.display().to_string()]
        );
        assert!(c.renamed.is_empty() && c.failed.is_empty());
        assert!(!new.exists() && !rewritten.exists() && !untouched.exists() && !never.exists());
        assert!(input.exists(), "the input is never touched");
        let _ = std::fs::remove_dir_all(&d);
    }

    // A database reduction run with the reduced FASTA of an earlier run as its
    // database: fasta_out names the database. The run is refused before it
    // starts, and a cleanup never removes any input, not only the spectra.
    #[test]
    fn an_output_that_is_an_input_is_refused_and_never_cleaned_up() {
        let d = tmp("clash");
        let spectra = d.join("a.mzML");
        let db = d.join("run01.reduced.fasta");
        std::fs::write(&spectra, "spectra").unwrap();
        std::fs::write(&db, ">P1\nPEPTIDE\n").unwrap();
        let argv = v(&[
            "-in", "a.mzML", "-out", "a.tags.tsv", "-recon_fasta", "run01.reduced.fasta", "-fasta_out", "./run01.reduced.fasta",
            "-shortlist_background", "",
        ]);
        assert_eq!(inputs_of(&argv), v(&["a.mzML", "run01.reduced.fasta"]));
        let inputs = resolve(&inputs_of(&argv), Some(&d));
        let paths = resolve(&resolved_outputs(&argv), Some(&d));
        assert_eq!(clashes(&paths, &inputs), vec![d.join("./run01.reduced.fasta")]);
        assert!(clash_reason(&clashes(&paths, &inputs)).contains("also an input"));
        assert!(existing(&paths, &inputs).is_empty(), "an input is not offered for overwriting");
        let c = cleanup(&paths, &inputs);
        assert!(c.removed.is_empty() && db.exists() && spectra.exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    // -alkylation_proteome is a string option (a shipped proteome's name or
    // a FASTA path): a FASTA named there is an input like -recon_fasta. An
    // output named like it is refused, never offered for overwriting, and a
    // failed run's cleanup leaves its bytes as they were.
    #[test]
    fn a_proteome_fasta_is_an_input_and_keeps_its_bytes() {
        let d = tmp("proteome");
        let spectra = d.join("a.mzML");
        let db = d.join("my.reduced.fasta");
        let bytes = b">P1\nPEPTIDECK\n";
        std::fs::write(&spectra, "spectra").unwrap();
        std::fs::write(&db, bytes).unwrap();
        let argv = v(&["-in", "a.mzML", "-out", "a.tags.tsv", "-alkylation_out", "a.alk.tsv", "-alkylation_proteome", "my.reduced.fasta", "-fasta_out", "./my.reduced.fasta"]);
        assert_eq!(inputs_of(&argv), v(&["a.mzML", "my.reduced.fasta"]));
        let inputs = run_inputs("a.mzML", &argv, &[], Some(&d));
        let paths = resolve(&resolved_outputs(&argv), Some(&d));
        assert_eq!(clashes(&paths, &inputs), vec![d.join("./my.reduced.fasta")]);
        assert!(existing(&paths, &inputs).is_empty());
        let c = cleanup(&paths, &inputs);
        assert!(c.removed.is_empty());
        assert_eq!(std::fs::read(&db).unwrap(), bytes, "the proteome keeps its bytes");
        // A shipped proteome's name is not a file.
        for name in PROTEOME_NAMES {
            assert!(!is_proteome_file(name));
            assert_eq!(inputs_of(&v(&["-alkylation_proteome", name])), Vec::<String>::new());
        }
        let _ = std::fs::remove_dir_all(&d);
    }

    // A batch: job 1 (s.mzML) writes s.spectra.mzML, which job 2 reads. The
    // other jobs' inputs are protected like the job's own.
    #[test]
    fn another_batch_jobs_input_is_protected() {
        let d = tmp("batch");
        let job2 = d.join("s.spectra.mzML");
        std::fs::write(d.join("s.mzML"), "spectra").unwrap();
        std::fs::write(&job2, "job 2 input").unwrap();
        let argv = v(&["-in", "s.mzML", "-out", "s.tags.tsv", "-out_spectra", "s.spectra.mzML"]);
        let protect = vec![job2.display().to_string()];
        let alone = run_inputs("s.mzML", &argv, &[], Some(&d));
        let paths = resolve(&resolved_outputs(&argv), Some(&d));
        assert!(clashes(&paths, &alone).is_empty(), "alone, the run sees an existing output");
        let inputs = run_inputs("s.mzML", &argv, &protect, Some(&d));
        assert_eq!(clashes(&paths, &inputs).len(), 1);
        assert!(cleanup(&paths, &inputs).removed.is_empty() && job2.exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn cleanup_renames_what_it_cannot_delete() {
        let d = tmp("rename");
        let out = d.join("a.tags.tsv");
        let paths = vec![out.clone()];
        std::fs::write(&out, "partial").unwrap();
        let denied = |_: &Path| Err(std::io::Error::from(std::io::ErrorKind::PermissionDenied));
        let c = cleanup_with(&paths, &[PathBuf::from("/nonexistent/in.mzML")], denied, |a, b| std::fs::rename(a, b));
        assert_eq!(c.renamed, vec![format!("{}.incomplete", out.display())]);
        assert!(!out.exists() && d.join("a.tags.tsv.incomplete").exists());
        // Round 2: never renamed over a file at <name>.incomplete.
        std::fs::write(&out, "partial again").unwrap();
        let c = cleanup_with(&paths, &[PathBuf::from("/nonexistent/in.mzML")], denied, |a, b| std::fs::rename(a, b));
        assert_eq!(c.renamed, vec![format!("{}.incomplete-2", out.display())]);
        assert_eq!(std::fs::read_to_string(d.join("a.tags.tsv.incomplete")).unwrap(), "partial");
        // Neither works: reported, not hidden.
        std::fs::write(&out, "partial").unwrap();
        let c = cleanup_with(&paths, &[PathBuf::from("/x")], denied, |_, _| Err(std::io::Error::from(std::io::ErrorKind::PermissionDenied)));
        assert_eq!(c.failed, vec![out.display().to_string()]);
        let _ = std::fs::remove_dir_all(&d);
    }

    // M12 of the 1.16.5 UI test: a cancelled or failed run removes only its
    // own partial output and puts each earlier file back; a finished one
    // replaces an earlier file it rewrote and keeps one it did not write.
    #[test]
    fn an_earlier_file_is_set_aside_and_put_back_after_a_cancel() {
        let d = tmp("aside-cancel");
        let input = d.join("a.mzML");
        let tags = d.join("a.tags.tsv");
        let qc = d.join("a.qc.tsv");
        std::fs::write(&input, "spectra").unwrap();
        std::fs::write(&tags, "earlier tags\n").unwrap();
        std::fs::write(&qc, "earlier qc\n").unwrap();
        let paths = vec![tags.clone(), qc.clone(), d.join("a.digest.tsv")];
        let existing = existing(&paths, std::slice::from_ref(&input));
        let aside = set_aside(&existing, &paths).unwrap();
        assert_eq!(aside.iter().map(|a| a.kept.clone()).collect::<Vec<_>>(), vec![d.join("a.tags.tsv.previous"), d.join("a.qc.tsv.previous")]);
        assert!(!tags.exists() && !qc.exists(), "the paths are free for the run");
        // The run writes a partial table and a new report, then is cancelled.
        std::fs::write(&tags, "partial").unwrap();
        std::fs::write(d.join("a.digest.tsv"), "partial").unwrap();
        let mut c = cleanup(&paths, std::slice::from_ref(&input));
        settle(&aside, false, &mut c);
        assert_eq!(c.removed, vec![tags.display().to_string(), d.join("a.digest.tsv").display().to_string()]);
        assert_eq!(c.restored, vec![tags.display().to_string(), qc.display().to_string()]);
        assert!(c.kept.is_empty());
        assert_eq!(std::fs::read_to_string(&tags).unwrap(), "earlier tags\n");
        assert_eq!(std::fs::read_to_string(&qc).unwrap(), "earlier qc\n");
        assert!(!d.join("a.digest.tsv").exists() && !d.join("a.tags.tsv.previous").exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn a_finished_run_replaces_what_it_rewrote_and_keeps_what_it_did_not_write() {
        let d = tmp("aside-ok");
        let tags = d.join("a.tags.tsv");
        let qc = d.join("a.qc.tsv");
        std::fs::write(&tags, "earlier tags").unwrap();
        std::fs::write(&qc, "earlier qc").unwrap();
        let aside = set_aside(&[tags.clone(), qc.clone()], &[]).unwrap();
        std::fs::write(&tags, "new tags").unwrap();
        let mut c = Cleanup::default();
        settle(&aside, true, &mut c);
        // The QC file the run did not write is the earlier run's again.
        assert_eq!(c.restored, vec![qc.display().to_string()]);
        assert!(c.removed.is_empty() && c.kept.is_empty());
        assert_eq!(std::fs::read_to_string(&tags).unwrap(), "new tags");
        assert_eq!(std::fs::read_to_string(&qc).unwrap(), "earlier qc", "not written by the run: as before");
        assert!(!d.join("a.tags.tsv.previous").exists() && !d.join("a.qc.tsv.previous").exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn a_kept_previous_file_is_never_overwritten_and_a_failed_set_aside_puts_back() {
        let d = tmp("aside-names");
        let tags = d.join("a.tags.tsv");
        std::fs::write(&tags, "earlier").unwrap();
        std::fs::write(d.join("a.tags.tsv.previous"), "kept from a crash").unwrap();
        assert_eq!(previous_name(&tags, &[]), d.join("a.tags.tsv.previous-2"));
        // Round 2: nor one spelled another way (a `..`, another case).
        std::fs::create_dir_all(d.join("x")).unwrap();
        assert_eq!(previous_name(&tags, &[d.join("x").join("..").join("A.TAGS.TSV.previous-2")]), d.join("a.tags.tsv.previous-3"));
        // Codex review 1: never a path the run writes (a custom output named so).
        assert_eq!(previous_name(&tags, &[d.join("a.tags.tsv.previous-2")]), d.join("a.tags.tsv.previous-3"));
        let qc = d.join("a.qc.tsv");
        std::fs::write(&qc, "qc").unwrap();
        // The second rename fails: the first is put back and the run refused.
        let n = std::cell::Cell::new(0);
        let r = set_aside_with(&[tags.clone(), qc.clone()], &[], |a, b| {
            n.set(n.get() + 1);
            if n.get() == 2 {
                Err(std::io::Error::from(std::io::ErrorKind::PermissionDenied))
            } else {
                std::fs::rename(a, b)
            }
        });
        assert!(r.unwrap_err().contains("could not be set aside"));
        assert_eq!(std::fs::read_to_string(&tags).unwrap(), "earlier");
        assert_eq!(std::fs::read_to_string(d.join("a.tags.tsv.previous")).unwrap(), "kept from a crash");
        assert!(qc.exists());
        // A path the cleanup could not free keeps the earlier file aside, said so.
        let aside = set_aside(std::slice::from_ref(&tags), &[]).unwrap();
        std::fs::write(&tags, "partial the cleanup failed on").unwrap();
        let mut c = Cleanup::default();
        settle(&aside, false, &mut c);
        assert_eq!(c.kept, vec![d.join("a.tags.tsv.previous-2").display().to_string()]);
        assert!(c.restored.is_empty());
        let _ = std::fs::remove_dir_all(&d);
    }

    // Review round 4: a dangling link the run wrote through: its target goes,
    // the link stays.
    #[cfg(unix)]
    #[test]
    fn cleanup_removes_the_target_of_a_link_the_run_wrote_through() {
        let d = tmp("link");
        std::fs::create_dir_all(d.join("results")).unwrap();
        let link = d.join("a.tags.tsv");
        std::os::unix::fs::symlink(d.join("results").join("a.tags.tsv"), &link).unwrap();
        assert!(existing(std::slice::from_ref(&link), &[]).is_empty(), "dangling: nothing to set aside");
        std::fs::write(&link, "partial").unwrap();
        let c = cleanup(std::slice::from_ref(&link), &[]);
        assert_eq!(c.removed.len(), 1);
        assert!(!d.join("results").join("a.tags.tsv").exists());
        assert!(std::fs::symlink_metadata(&link).is_ok(), "the link stays");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[cfg(unix)]
    #[test]
    fn cleanup_never_touches_a_device() {
        let paths = resolve(&["/dev/null".to_string()], None);
        assert!(existing(&paths, &[PathBuf::from("/x")]).is_empty());
        assert!(cleanup(&paths, &[PathBuf::from("/x")]).is_empty());
        assert!(Path::new("/dev/null").exists());
    }

    #[test]
    fn relative_outputs_resolve_against_the_child_cwd() {
        let d = tmp("rel");
        let abs = if cfg!(windows) { "C:/abs/r.tsv" } else { "/abs/r.tsv" };
        let paths = resolve(&["r.tsv".to_string(), abs.to_string()], Some(&d));
        assert_eq!(paths, vec![d.join("r.tsv"), PathBuf::from(abs)]);
        let _ = std::fs::remove_dir_all(&d);
    }
}
