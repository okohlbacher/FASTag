// The files a run writes, resolved from the argv it was given, and their
// cleanup when the run is cancelled or fails (GUI-DESIGN 6.4, P0a).
//
// The argv is not changed: the CLI writes its outputs in place, exactly as a
// cluster user's command line would. A file already at an output path is
// confirmed before the run (existing, and RunParams.overwrite), never after.
// The CLI writes each output to a temporary file beside it and renames it
// once finished (owner decision "CLI temp+rename", track F4), so whatever is
// at an output path after a run is either the file that was there before or
// one the CLI completed. The GUI never deletes at an output path: after a run
// that did not finish it removes only that run's own temporary files and
// says which outputs are unchanged and which it changed (left as they are,
// marked incomplete in Results and History).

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

/// The names -recon_fasta takes for a shipped proteome (1.21; -recon_proteome
/// until 1.20); any other value is the path of a FASTA.
pub const RECON_PROTEOMES: [&str; 4] = ["human", "mouse", "yeast", "ecoli"];

/// @p value of the file option @p name is no file: a shipped proteome's name
/// given as -recon_fasta, sent as it is.
pub fn is_shipped_name(name: &str, value: &str) -> bool {
    name == "recon_fasta" && RECON_PROTEOMES.contains(&value.trim())
}

/// @p value of -alkylation_proteome names a file, not a shipped proteome.
pub fn is_proteome_file(value: &str) -> bool {
    let v = value.trim();
    !v.is_empty() && !PROTEOME_NAMES.contains(&v.to_ascii_lowercase().as_str())
}

/// Every file @p args (as build_args produced them) reads: the value of each
/// input-file option, -in included (not a shipped proteome's name), and a
/// FASTA given as -alkylation_proteome, without empty ones.
pub fn inputs_of(args: &[String]) -> Vec<String> {
    let options = input_options();
    let mut found = Vec::new();
    let mut i = 0;
    while i < args.len() {
        if let Some(name) = args[i].strip_prefix('-') {
            let file_valued = (options.iter().any(|o| o == name) && !args.get(i + 1).is_some_and(|v| is_shipped_name(name, v)))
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

/// The reports the CLI derives a path for from -out (FASTag.cpp
/// defaultReportPath): (option, suffix, the switch of 1.20). Since 1.21 (C1)
/// the option switches its report on, and its value auto is the derived
/// path; a census path not given is derived while the census is on (its
/// table or its summary given). Until 1.20 the switch wrote the report at
/// the derived path when the option was empty (a run in History).
const DERIVED: [(&str, &str, &str); 4] = [
    ("glyco_out", ".glyco.tsv", "glyco"),
    ("species_out", ".species.tsv", "species"),
    ("census_out", ".census.tsv", "census"),
    ("census_summary_out", ".census_summary.tsv", "census"),
];

/// @p value of the report option @p name is auto: the path the CLI derives
/// from -out, sent as it is.
pub fn is_auto(name: &str, value: &str) -> bool {
    value.trim() == "auto" && DERIVED.iter().any(|d| d.0 == name)
}

/// <out> with its final extension (a dot inside the basename) replaced by
/// @p suffix: FASTag.cpp defaultReportPath.
pub(crate) fn default_report_path(out: &str, suffix: &str) -> String {
    let slash = out.rfind(['/', '\\']);
    match out.rfind('.') {
        Some(dot) if slash.is_none_or(|s| dot > s) => format!("{}{suffix}", &out[..dot]),
        _ => format!("{out}{suffix}"),
    }
}

/// Every file the CLI writes for @p args (as build_args produced them, the
/// binary not included), with the option that names it: each output-file
/// option with a value (auto: the path derived from -out), plus the reports
/// the CLI derives from -out without a path of their own (DERIVED: the
/// census table or summary beside the other; species, glyco and the census
/// of a 1.20 run by its switch), under their own option. Paths are as the
/// child sees them; relative ones are relative to its cwd. In argv order,
/// derived reports last, without empty values.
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
    let get = |found: &[(&str, String)], opt: &str| found.iter().find(|(o, _)| *o == opt).map(|(_, v)| v.clone()).unwrap_or_default();
    let out = get(&found, "out");
    let census = flags.contains(&"census") || !get(&found, "census_out").is_empty() || !get(&found, "census_summary_out").is_empty();
    for (opt, v) in found.iter_mut() {
        if let Some(d) = DERIVED.iter().find(|d| d.0 == *opt && is_auto(opt, v)) {
            *v = if out.is_empty() { String::new() } else { default_report_path(&out, d.1) };
        }
    }
    let mut derived: Vec<(&'static str, String)> = Vec::new();
    if !out.is_empty() {
        for (opt, suffix, flag) in DERIVED {
            if (flags.contains(&flag) || (flag == "census" && census)) && get(&found, opt).is_empty() {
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
    /// Earlier files at the output paths the run did not touch (the CLI
    /// writes each output to a temporary file and renames it once finished:
    /// a stopped run leaves them as they were). Absent from the wire and the
    /// record when there are none.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub unchanged: Vec<String>,
    /// Output paths the run changed although it did not finish (a CLI that
    /// writes in place, 1.16.5 and earlier): left as they are, possibly
    /// incomplete; offered as leftovers (sweep.rs).
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub left: Vec<String>,
}

// The tests' check that a cleanup did nothing.
#[cfg(test)]
impl Cleanup {
    pub fn is_empty(&self) -> bool {
        self.removed.is_empty() && self.renamed.is_empty() && self.failed.is_empty() && self.unchanged.is_empty() && self.left.is_empty()
    }
}

/// A file as it is on disk: size, mtime and (Unix) device and inode. Equal
/// before and after a run: the run did not write it.
#[derive(Debug, Clone, PartialEq)]
pub struct FileId(u64, Option<std::time::SystemTime>, u64, u64);

fn file_id(p: &Path) -> Option<FileId> {
    let m = std::fs::metadata(p).ok().filter(|m| m.is_file())?;
    #[cfg(unix)]
    let (dev, ino) = {
        use std::os::unix::fs::MetadataExt;
        (m.dev(), m.ino())
    };
    #[cfg(not(unix))]
    let (dev, ino) = (0, 0);
    Some(FileId(m.len(), m.modified().ok(), dev, ino))
}

/// The earlier files at @p paths when a run starts, as they are.
pub fn identities(paths: &[PathBuf]) -> Vec<(PathBuf, FileId)> {
    paths.iter().filter_map(|p| Some((p.clone(), file_id(p)?))).collect()
}

/// The temporary files the CLI writes beside @p paths (`<out>.part`, the
/// q-value pass's `<out>.qtmp`) that are there now.
pub fn temps_of(paths: &[PathBuf]) -> Vec<PathBuf> {
    paths
        .iter()
        .flat_map(|p| {
            [".part", ".qtmp"].map(|suffix| {
                let mut s = p.as_os_str().to_owned();
                s.push(suffix);
                PathBuf::from(s)
            })
        })
        .filter(|t| std::fs::symlink_metadata(t).is_ok())
        .collect()
}

/// Those temporary files of a run that did not finish go, as its outputs
/// do (review round 5): not one that was there before it (@p before,
/// temps_of at its start), nor one older than its start @p since (less
/// two seconds for coarse file times), nor an output of the run or an
/// input.
pub fn remove_temps(paths: &[PathBuf], inputs: &[PathBuf], before: &[PathBuf], since: std::time::SystemTime) -> Vec<String> {
    let since = since.checked_sub(std::time::Duration::from_secs(2)).unwrap_or(since);
    let mut gone = Vec::new();
    for t in temps_of(paths) {
        let fresh = std::fs::symlink_metadata(&t).ok().filter(|m| m.is_file()).and_then(|m| m.modified().ok()).is_some_and(|m| m >= since);
        let output = paths.iter().any(|p| p == &t || same_file(p, &t));
        if fresh && !output && !before.contains(&t) && !is_input(&t, inputs) && std::fs::remove_file(&t).is_ok() {
            gone.push(t.display().to_string());
        }
    }
    gone
}

/// The hidden staged entries beside @p paths (`.<name>.fastag-tmp-*`), as
/// they are now: those of a run's start are never its own.
pub fn staged_of(paths: &[PathBuf]) -> Vec<PathBuf> {
    let mut dirs: Vec<&Path> = paths.iter().filter_map(|p| p.parent()).collect();
    dirs.sort();
    dirs.dedup();
    let mut found = Vec::new();
    for d in dirs {
        let Ok(rd) = std::fs::read_dir(if d.as_os_str().is_empty() { Path::new(".") } else { d }) else { continue };
        for e in rd.filter_map(|e| e.ok()) {
            if e.file_name().to_str().is_some_and(|n| n.starts_with('.') && n.contains(".fastag-tmp-")) {
                found.push(e.path());
            }
        }
    }
    found
}

/// The CLI's staged files of the run of process @p pid beside @p paths
/// (`.<name>.fastag-tmp-<pid>-<random><ext>`, OutputGuard.cpp; a file or a
/// folder), left when it was killed before it could remove them: its own
/// by the process id in the name, not there at its start (@p before),
/// written since @p since (two seconds of slack), and neither an output nor
/// an input of the run (review round 10). Removed; returns those removed.
pub fn remove_staged(paths: &[PathBuf], inputs: &[PathBuf], pid: u32, before: &[PathBuf], since: std::time::SystemTime) -> Vec<String> {
    let tag = format!(".fastag-tmp-{pid}-");
    let since = since.checked_sub(std::time::Duration::from_secs(2)).unwrap_or(since);
    let mut gone = Vec::new();
    for p in staged_of(paths) {
        let own = p.file_name().and_then(|n| n.to_str()).is_some_and(|n| n.contains(&tag));
        let Ok(m) = std::fs::symlink_metadata(&p) else { continue };
        let fresh = m.modified().is_ok_and(|t| t >= since);
        let declared = paths.iter().any(|o| o == &p || same_file(o, &p)) || is_input(&p, inputs);
        if !own || !fresh || declared || before.contains(&p) {
            continue;
        }
        let ok = if m.is_dir() { std::fs::remove_dir_all(&p).is_ok() } else { std::fs::remove_file(&p).is_ok() };
        if ok {
            gone.push(p.display().to_string());
        }
    }
    gone
}

/// <path>.incomplete
pub fn incomplete_name(p: &Path) -> PathBuf {
    let mut s = p.as_os_str().to_owned();
    s.push(".incomplete");
    PathBuf::from(s)
}

/// What a run that did not finish (@p pid, started at @p since) left: each
/// regular file at one of @p paths is said unchanged (the file there when it
/// started, as @p before recorded it) or left (changed: kept as it is,
/// possibly incomplete); never deleted. The run's own temporary files go
/// (remove_staged, remove_temps with @p temps_before). Inputs and anything
/// that is not a regular file are never touched.
pub fn cleanup(paths: &[PathBuf], inputs: &[PathBuf], before: &[(PathBuf, FileId)], pid: u32, temps_before: &[PathBuf], since: std::time::SystemTime) -> Cleanup {
    // temps_before: temps_of and staged_of at the run's start.
    let mut c = Cleanup::default();
    for path in paths {
        if !is_regular_file(path) || is_input(path, inputs) {
            continue;
        }
        let same = before.iter().any(|(p, id)| p == path && file_id(path).as_ref() == Some(id));
        (if same { &mut c.unchanged } else { &mut c.left }).push(path.display().to_string());
    }
    c.removed = remove_staged(paths, inputs, pid, temps_before, since);
    c.removed.extend(remove_temps(paths, inputs, temps_before, since));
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
            "-tag_length", "3", "-progress_events",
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

    // 1.21 C1: an output path switches its report on; auto is the derived path.
    #[test]
    fn auto_is_the_path_derived_from_out() {
        let args = v(&["-in", "/d/a.mzML", "-out", "/d/a.tags.tsv", "-glyco_out", "auto", "-species_out", "/e/s.tsv"]);
        assert_eq!(resolved_outputs(&args), v(&["/d/a.tags.tsv", "/d/a.tags.glyco.tsv", "/e/s.tsv"]));
        assert!(is_auto("species_out", "auto") && !is_auto("digest_out", "auto") && !is_auto("glyco_out", "/d/auto"));
        // The census: one path given, the other derived beside -out.
        assert_eq!(
            outputs_by_option(&v(&["-out", "/d/a.tags.tsv", "-census_out", "auto"])),
            vec![("out", "/d/a.tags.tsv".to_string()), ("census_out", "/d/a.tags.census.tsv".into()), ("census_summary_out", "/d/a.tags.census_summary.tsv".into())]
        );
        assert_eq!(
            resolved_outputs(&v(&["-out", "/d/a.tags.tsv", "-census_summary_out", "/e/sum.tsv"])),
            v(&["/d/a.tags.tsv", "/e/sum.tsv", "/d/a.tags.census.tsv"])
        );
        // No -out: nothing derived.
        assert!(resolved_outputs(&v(&["-in", "i", "-glyco_out", "auto"])).is_empty());
    }

    #[test]
    fn every_output_file_option_of_the_manifest_is_an_output() {
        let options = output_options();
        for o in [
            "out", "qc_out", "shortlist_out", "fasta_out", "search_config_out", "census_out", "census_summary_out",
            "census_sorted_out", "alkylation_out", "delta_spectra_out", "delta_counts_out",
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
            ("export-tags", base(&["-columns", "res_conf", "-out_spectra", "a.spectra.mzML"]), vec!["a.tags.tsv", "a.spectra.mzML"]),
            ("run-qc", base(&["-qc_out", "a.qc.tsv"]), vec!["a.tags.tsv", "a.qc.tsv"]),
            (
                "mass-shift",
                base(&[
                    "-recon_fasta", "h.fasta", "-recon_out", "a.recon.tsv", "-delta_out", "a.delta.tsv", "-delta_spectra_out",
                    "a.delta_spectra.tsv", "-delta_counts_out", "a.delta_counts.tsv",
                ]),
                vec!["a.tags.tsv", "a.recon.tsv", "a.delta.tsv", "a.delta_spectra.tsv", "a.delta_counts.tsv"],
            ),
            ("species", base(&["-species_out", "auto", "-extension", "2"]), vec!["a.tags.tsv", "a.tags.species.tsv"]),
            (
                "db-reduction",
                base(&["-recon_fasta", "h.fasta", "-shortlist_out", "a.shortlist.tsv", "-fasta_out", "a.reduced.fasta", "-search_config_out", "a.search.json"]),
                vec!["a.tags.tsv", "a.shortlist.tsv", "a.reduced.fasta", "a.search.json"],
            ),
            (
                "triage",
                base(&["-census_out", "auto", "-census_score", "-census_sorted_out", "a.census_sorted.tsv"]),
                vec!["a.tags.tsv", "a.tags.census.tsv", "a.census_sorted.tsv", "a.tags.census_summary.tsv"],
            ),
            (
                "characterize",
                base(&[
                    "-digest_out", "a.digest.tsv", "-label_out", "a.label.tsv", "-alkylation_out", "a.alkylation.tsv", "-glyco_out", "auto", "-species_out",
                    "auto", "-check_header_out", "a.check_header.tsv",
                ]),
                vec!["a.tags.tsv", "a.digest.tsv", "a.label.tsv", "a.alkylation.tsv", "a.tags.glyco.tsv", "a.tags.species.tsv", "a.check_header.tsv"],
            ),
        ]
    }

    #[test]
    fn every_workflow_output_is_confirmed_and_kept_by_a_stopped_run() {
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
            // Cancel or failure before the CLI touched them: every earlier
            // file is unchanged and stays (track F4).
            let before = identities(&paths);
            let c = cleanup(&paths, std::slice::from_ref(&input), &before, 1, &[], std::time::SystemTime::now());
            assert_eq!(c.unchanged.len(), files.len(), "{wf}: cleanup");
            assert!(files.iter().all(|f| d.join(f).exists()), "{wf}: a file was removed");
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
        let c = cleanup(&paths, &inputs, &[], 1, &[], std::time::SystemTime::now());
        assert!(c.left.is_empty() && db.exists() && spectra.exists());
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
        let c = cleanup(&paths, &inputs, &[], 1, &[], std::time::SystemTime::now());
        assert!(c.left.is_empty());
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
        assert!(cleanup(&paths, &inputs, &[], 1, &[], std::time::SystemTime::now()).left.is_empty() && job2.exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    // M12 of the 1.16.5 UI test, with the CLI's temp+rename (track F4): a
    // stopped run deletes nothing at an output path. An earlier file it did
    // not touch is said unchanged; one changed (a CLI that writes in place)
    // is left, possibly incomplete; its own staged files go (review round 9).
    #[test]
    fn a_stopped_run_deletes_no_output_and_removes_its_staged_files() {
        let d = tmp("untouched");
        let tags = d.join("a.tags.tsv");
        let qc = d.join("a.qc.tsv");
        std::fs::write(&tags, "earlier tags\n").unwrap();
        std::fs::write(&qc, "earlier qc\n").unwrap();
        let paths = vec![tags.clone(), qc.clone(), d.join("a.digest.tsv")];
        let before = identities(&paths);
        assert_eq!(before.len(), 2);
        std::fs::remove_file(&qc).unwrap();
        std::fs::write(&qc, "partial").unwrap();
        std::fs::write(d.join(".a.tags.fastag-tmp-77-0a1b2c3d.tsv"), "another run's").unwrap();
        // Review round 10: one there before the run (its pid reused) stays.
        std::fs::create_dir_all(d.join(".archive.fastag-tmp-4242-results")).unwrap();
        let at_start = staged_of(&paths);
        std::fs::write(d.join(".a.tags.fastag-tmp-4242-0a1b2c3d.tsv"), "staged").unwrap();
        std::fs::create_dir_all(d.join(".a.d.fastag-tmp-4242-0a1b2c3e")).unwrap();
        let c = cleanup(&paths, &[], &before, 4242, &at_start, std::time::SystemTime::now() - std::time::Duration::from_secs(1));
        assert!(d.join(".archive.fastag-tmp-4242-results").exists());
        assert_eq!(c.unchanged, vec![tags.display().to_string()]);
        assert_eq!(c.left, vec![qc.display().to_string()]);
        assert_eq!(std::fs::read_to_string(&qc).unwrap(), "partial", "never deleted");
        assert_eq!(c.removed.len(), 2);
        assert!(!d.join(".a.tags.fastag-tmp-4242-0a1b2c3d.tsv").exists() && !d.join(".a.d.fastag-tmp-4242-0a1b2c3e").exists());
        assert!(d.join(".a.tags.fastag-tmp-77-0a1b2c3d.tsv").exists(), "another process's");
        let _ = std::fs::remove_dir_all(&d);
    }

    // Review round 5: the run's own temporary files go after a cancel; an
    // older one (an earlier crash's, a leftover to offer) stays.
    #[test]
    fn a_cancelled_runs_temporary_files_go() {
        let d = tmp("temps");
        let out = d.join("a.qc.tsv");
        std::fs::write(d.join("a.qc.tsv.part"), "old").unwrap();
        let f = std::fs::OpenOptions::new().write(true).open(d.join("a.qc.tsv.part")).unwrap();
        f.set_modified(std::time::SystemTime::UNIX_EPOCH + std::time::Duration::from_secs(1000)).unwrap();
        let since = std::time::SystemTime::now() - std::time::Duration::from_secs(5);
        std::fs::write(d.join("a.qc.tsv.qtmp"), "run's").unwrap();
        // One that was there when the run started is not the run's.
        std::fs::write(d.join("a.tags.tsv.qtmp"), "someone else's").unwrap();
        let before = temps_of(&[d.join("a.tags.tsv")]);
        remove_temps(&[out.clone(), d.join("a.tags.tsv")], &[], &before, since);
        assert!(d.join("a.tags.tsv.qtmp").exists());
        assert!(!d.join("a.qc.tsv.qtmp").exists());
        // Review round 7: an output of the run named like a temporary file
        // of another is never removed.
        std::fs::write(d.join("a.qc.tsv.qtmp"), "an earlier complete output").unwrap();
        remove_temps(&[out.clone(), d.join("a.qc.tsv.qtmp")], &[], &[], since);
        assert!(d.join("a.qc.tsv.qtmp").exists());
        assert!(d.join("a.qc.tsv.part").exists(), "an older .part is a leftover, not this run's");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[cfg(unix)]
    #[test]
    fn cleanup_never_touches_a_device() {
        let paths = resolve(&["/dev/null".to_string()], None);
        assert!(existing(&paths, &[PathBuf::from("/x")]).is_empty());
        assert!(cleanup(&paths, &[PathBuf::from("/x")], &[], 1, &[], std::time::SystemTime::now()).is_empty());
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
