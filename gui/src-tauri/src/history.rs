// The run record (GUI-DESIGN 6.4 and 6.5, the minimal P0a part): one JSON
// line per run in app data, with the outputs it resolved, how it ended and
// its exit code, plus last-failure.log with the log of the latest run that
// did not finish. A later session reads it back, so a run that was cancelled
// or failed is never taken for a complete one: the last-run line says so
// after a restart, and a tags file one of those runs left behind (its
// cleanup could not remove it) opens as incomplete.
//
// The History view (P2a PR h) reads the same lines: argv is the command line
// as the run was started, so Copy command in History equals the command the
// run reply offered (RunStarted.command) by construction -- the outputs in
// it are the final paths (no staging folder, no .part, no .incomplete, no
// temporary INI). The one rewrite is argv[0] when the binary sits on a mount
// that ends with the app (an AppImage's /tmp/.mount_*, a macOS App
// Translocation copy): that path does not exist once the app quits, so the
// record names the program instead (argv_as_run). Deleting a record removes
// its line only; the files stay.

use std::io::Write;
use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};
use serde_json::{Map, Value};
use tauri::{AppHandle, Manager};

use crate::outputs::Cleanup;

pub const HISTORY_FILE: &str = "history.jsonl";
pub const FAILURE_LOG: &str = "last-failure.log";

/// How a run ended.
#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
pub enum Status {
    Ok,
    Cancelled,
    Failed,
}

/// One run, as history.jsonl stores it.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct RunRecord {
    /// <start in ms>-<pid of the CLI>: unique across sessions.
    pub id: String,
    pub input: String,
    /// Every file the run writes (outputs::resolved_outputs), as given to the
    /// CLI (relative ones are relative to `cwd`).
    pub outputs: Vec<String>,
    pub cwd: Option<String>,
    /// The command line, binary first.
    pub argv: Vec<String>,
    pub status: Status,
    pub exit_code: Option<i32>,
    pub message: Option<String>,
    /// Unix time in ms.
    pub start: u64,
    pub end: u64,
    /// What happened to the outputs of a run that did not finish.
    pub cleanup: Cleanup,
    /// The parameters the run was sent (the renderer's `params`, before
    /// build_args), for Settings into form and Re-run. Absent in records of
    /// 1.13.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub params: Option<Map<String, Value>>,
    /// The tags the run wrote, from the CLI's summary line (tags_of_log);
    /// None when it printed none (a run that did not finish).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub tags: Option<u64>,
    /// The log lines the run's Overview reads (D-02 of the test spec: a run
    /// reopened from History shows its MS2, glyco and acquisition lines):
    /// the CLI's own lines, per-spectrum warnings left out, at most
    /// SUMMARY_LINES (its first and last half). Absent in older records.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub summary: Vec<String>,
    /// The Setup workflow the run was started from (gui/src/setup/tasks.ts
    /// TaskId), so a Re-run shows its results as that workflow's. Absent in
    /// records before 1.15.4 and for runs of no workflow.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub workflow: Option<String>,
    /// The batch pass the run was one job of (RunParams.batch): History
    /// groups the jobs of one pass. Absent for a single run and in records
    /// before 1.16.6.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub batch: Option<String>,
    /// The databases the run read (-fasta, -entrapment_fasta), each as it
    /// was when the run started (fasta.rs identity_of): the only files the
    /// Spectrum tab's alignment of this run reads. Absent in records before
    /// 1.16, which align nothing.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub databases: Vec<crate::fasta::DbIdentity>,
    /// The tags table (-out) the run wrote, as it was when the run ended with
    /// exit 0 (fasta.rs identity_of_file): the Spectrum tab's alignment reads
    /// this run's databases only for that very file. Absent for a run that
    /// failed or was cancelled, and in older records, which align nothing.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub tags_identity: Option<crate::fasta::FileIdentity>,
    /// The files Open may hand to the system (reveal.rs OPENABLE: the
    /// -recon_id_out, -fasta_out and -search_config_out the run committed),
    /// as they were when the run ended with exit 0 (reveal.rs
    /// openable_identity): a later session opens them while each is still
    /// that file. Absent for a run that did not finish, and in older records.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub open_identities: Vec<crate::fasta::FileIdentity>,
    /// The input check's answer on the spectrum types of the input, as the
    /// app had it when the run started (#172, owner decision 18): Run QC
    /// shows this snapshot. Absent in older records and when the check gave
    /// no answer.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub input_check: Option<InputCheck>,
    /// The app version that recorded the run (cli_version.rs APP_VERSION):
    /// a Re-run maps the options a later FASTag removed (removed.rs).
    /// Absent in records before 1.21.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub app_version: Option<String>,
}

/// The input check's (-probe_input) count of the MS2 spectrum types of a
/// run's input, as the app had it when the run started.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct InputCheck {
    /// The input it is about (the run's -in).
    pub input: String,
    /// The probe's file_format (mzML, MGF, mzPeak).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub format: Option<String>,
    /// The MS2 spectra it read, and how many were centroided, profile, or
    /// of no stated type.
    pub probed: u64,
    pub centroid: u64,
    pub profile: u64,
    pub unknown: u64,
}

impl RunRecord {
    /// The outputs as absolute paths (joined to the child's cwd).
    pub fn output_paths(&self) -> Vec<PathBuf> {
        crate::outputs::resolve(&self.outputs, self.cwd.as_deref().map(Path::new))
    }
}

pub fn now_ms() -> u64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

/// The program name a record shows for a binary that is gone with the app.
pub const PROGRAM: &str = "FASTag";

/// @p bin lives on a mount or copy that ends with the app: inside @p appdir
/// (the AppImage runtime's $APPDIR), on an AppImage mount (`.mount_*` in
/// the temp folder), or in a macOS App Translocation copy.
pub fn is_ephemeral_bin(bin: &Path, appdir: Option<&Path>) -> bool {
    if appdir.is_some_and(|d| !d.as_os_str().is_empty() && bin.starts_with(d)) {
        return true;
    }
    bin.components().any(|c| {
        let c = c.as_os_str().to_string_lossy();
        c == "AppTranslocation" || c.starts_with(".mount_")
    })
}

/// The command line of a run of @p bin with @p args, binary first, as the
/// run reply offers it and the record stores it: @p args unchanged, and
/// @p bin unless it is ephemeral (is_ephemeral_bin), then PROGRAM.
pub fn argv_as_run(bin: &Path, args: &[String], appdir: Option<&Path>) -> Vec<String> {
    let first = if is_ephemeral_bin(bin, appdir) { PROGRAM.to_string() } else { bin.display().to_string() };
    std::iter::once(first).chain(args.iter().cloned()).collect()
}

/// How many log lines a record keeps for its Overview (RunRecord.summary).
pub const SUMMARY_LINES: usize = 400;

/// The lines of @p log a record keeps (RunRecord.summary).
pub fn summary_of_log(log: &[String]) -> Vec<String> {
    let kept: Vec<&String> = log.iter().filter(|l| !l.starts_with("Warning: spectrum ") && !l.trim().is_empty()).collect();
    if kept.len() <= SUMMARY_LINES {
        return kept.into_iter().cloned().collect();
    }
    let half = SUMMARY_LINES / 2;
    kept[..half].iter().chain(kept[kept.len() - half..].iter()).map(|l| (*l).clone()).collect()
}

/// The tags a run wrote (the rows of its -out), from @p log's last summary
/// line: "... 2028 tags -> 5 after filtering" gives 5 (the rows written:
/// the filter's count already leaves the subsumed rows out), else "139 MS2
/// spectra, 6632 tags" less the "Subsumed tags dropped: 457" that follows it
/// (6175; A-1: the summary counts the tags before subsumption). The same
/// rule as the frontend's parseLog(...).written (results/calls.ts).
pub fn tags_of_log(log: &[String]) -> Option<u64> {
    let at = log.iter().rposition(|l| summary_of(l).is_some())?;
    let (tags, filtered) = summary_of(&log[at])?;
    let mut subsumed = 0u64;
    for l in &log[at + 1..] {
        if let Some(n) = l.trim().strip_prefix("Subsumed tags dropped: ").and_then(|v| v.trim().parse::<u64>().ok()) {
            subsumed = n;
        }
    }
    Some(match filtered {
        Some(f) => f,
        None => tags.saturating_sub(subsumed),
    })
}

/// "139 MS2 spectra, 2028 tags[ -> 5 after filtering]": the tags and the
/// rows after the filter.
fn summary_of(l: &str) -> Option<(u64, Option<u64>)> {
    let (n, rest) = l.trim().split_once(' ')?;
    if n.is_empty() || !n.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    let rest = rest.strip_prefix("MS2 spectra, ")?;
    let (tags, after) = rest.split_once(" tags").unwrap_or((rest, ""));
    let tags: u64 = tags.parse().ok()?;
    match after.trim().strip_prefix("->").map(str::trim) {
        Some(f) => Some((tags, Some(f.strip_suffix("after filtering")?.trim().parse().ok()?))),
        None => Some((tags, None)),
    }
}

// One writer at a time in this process: a delete rewrites the file, and an
// append between its read and its rename would be lost.
static LOCK: std::sync::Mutex<()> = std::sync::Mutex::new(());

/// Append @p rec to <dir>/history.jsonl (the folder is created).
pub fn append(dir: &Path, rec: &RunRecord) -> std::io::Result<()> {
    let _g = LOCK.lock().unwrap_or_else(|p| p.into_inner());
    std::fs::create_dir_all(dir)?;
    let mut line = serde_json::to_string(rec).map_err(std::io::Error::other)?;
    line.push('\n');
    // One write of one line: an appending writer never interleaves it.
    let mut f = std::fs::OpenOptions::new().create(true).append(true).open(dir.join(HISTORY_FILE))?;
    f.write_all(line.as_bytes())
}

/// Replace <dir>/last-failure.log with the record of @p rec and its log
/// @p lines (temp file and rename, so a reader never sees half of it).
pub fn write_failure_log(dir: &Path, rec: &RunRecord, lines: &[String]) -> std::io::Result<()> {
    std::fs::create_dir_all(dir)?;
    let mut text = String::new();
    text.push_str(&format!("run: {}\nstatus: {:?}\n", rec.id, rec.status));
    text.push_str(&format!(
        "exit code: {}\n",
        rec.exit_code.map(|c| c.to_string()).unwrap_or_else(|| "none".into())
    ));
    if let Some(m) = &rec.message {
        text.push_str(&format!("message: {m}\n"));
    }
    text.push_str(&format!("input: {}\ncommand: {}\n", rec.input, rec.argv.join(" ")));
    for p in &rec.cleanup.removed {
        text.push_str(&format!("removed: {p}\n"));
    }
    for p in &rec.cleanup.renamed {
        text.push_str(&format!("renamed: {p}\n"));
    }
    for p in &rec.cleanup.failed {
        text.push_str(&format!("not removed: {p}\n"));
    }
    text.push_str("--- log ---\n");
    for l in lines {
        text.push_str(l);
        text.push('\n');
    }
    let tmp = dir.join(format!("{FAILURE_LOG}.tmp"));
    std::fs::write(&tmp, text)?;
    std::fs::rename(&tmp, dir.join(FAILURE_LOG))
}

/// The runs in <dir>/history.jsonl, newest first, at most @p limit. A line
/// that does not parse (a newer schema, a torn write) is skipped.
pub fn list(dir: &Path, limit: usize) -> Vec<RunRecord> {
    let Ok(text) = std::fs::read_to_string(dir.join(HISTORY_FILE)) else { return Vec::new() };
    text.lines().rev().filter_map(|l| serde_json::from_str(l).ok()).take(limit).collect()
}

/// What delete did.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Deleted {
    Yes,
    /// No record has that id.
    NotFound,
    /// Kept: the record is the only mark that this file, still at its final
    /// path, is incomplete (marks_incomplete).
    Kept(PathBuf),
}

/// A file that only @p rec marks as incomplete: @p rec did not finish, the
/// file is one of its outputs or one its cleanup could not remove, it is
/// still on disk, and @p rec is the newest run that wrote it (the one
/// of_output reads). Deleting that record would let the file open as
/// complete (an older finished run of the same path, or none), so delete
/// keeps it (P0a: a run that did not finish never opens as complete).
fn marks_incomplete(text: &str, rec: &RunRecord) -> Option<PathBuf> {
    if rec.status == Status::Ok {
        return None;
    }
    let cwd = rec.cwd.as_deref().map(Path::new);
    let failed = crate::outputs::resolve(&rec.cleanup.failed, cwd).into_iter().chain(crate::outputs::resolve(&rec.cleanup.left, cwd));
    rec.output_paths().into_iter().chain(failed).find(|p| {
        p.exists() && newest_of(text, p).is_some_and(|n| n.id == rec.id)
    })
}

/// The reason delete gives for a record it keeps.
pub fn kept_reason(p: &Path) -> String {
    format!(
        "The record was kept: it is what marks {} as incomplete (the run did not finish and left the file as it was). Delete or replace that file first.",
        p.display()
    )
}

/// Remove the record @p id from <dir>/history.jsonl; every other line stays
/// byte for byte (also one this version cannot read). The run's files are
/// not touched. A record that alone marks a file on disk as incomplete is
/// kept (marks_incomplete).
pub fn delete(dir: &Path, id: &str) -> std::io::Result<Deleted> {
    let _g = LOCK.lock().unwrap_or_else(|p| p.into_inner());
    let path = dir.join(HISTORY_FILE);
    let text = match std::fs::read_to_string(&path) {
        Ok(t) => t,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(Deleted::NotFound),
        Err(e) => return Err(e),
    };
    let target = text
        .lines()
        .filter_map(|l| serde_json::from_str::<RunRecord>(l).ok())
        .find(|r| r.id == id);
    if let Some(p) = target.as_ref().and_then(|r| marks_incomplete(&text, r)) {
        return Ok(Deleted::Kept(p));
    }
    let mut found = false;
    let mut kept = String::with_capacity(text.len());
    for l in text.split_inclusive('\n') {
        let mine = serde_json::from_str::<Value>(l.trim_end())
            .ok()
            .is_some_and(|v| v.get("id").and_then(Value::as_str) == Some(id));
        if mine {
            found = true;
        } else {
            kept.push_str(l);
        }
    }
    if !found {
        return Ok(Deleted::NotFound);
    }
    let tmp = dir.join(format!("{HISTORY_FILE}.tmp"));
    std::fs::write(&tmp, kept)?;
    std::fs::rename(&tmp, &path)?;
    Ok(Deleted::Yes)
}

/// The newest run that wrote @p path, if any.
pub fn of_output(dir: &Path, path: &Path) -> Option<RunRecord> {
    let Ok(text) = std::fs::read_to_string(dir.join(HISTORY_FILE)) else { return None };
    newest_of(&text, path)
}

/// The newest run that recorded @p tags as the identity of the tags table it
/// wrote (RunRecord.tags_identity): the record of that very file, whatever
/// path it is asked for by.
pub fn of_tags(dir: &Path, tags: &crate::fasta::FileIdentity) -> Option<RunRecord> {
    let Ok(text) = std::fs::read_to_string(dir.join(HISTORY_FILE)) else { return None };
    text.lines()
        .rev()
        .filter_map(|l| serde_json::from_str::<RunRecord>(l).ok())
        .find(|r| r.tags_identity.as_ref() == Some(tags))
}

/// The newest record in @p text (history.jsonl) that wrote @p path.
fn newest_of(text: &str, path: &Path) -> Option<RunRecord> {
    let canon = |p: &Path| p.canonicalize().unwrap_or_else(|_| p.to_path_buf());
    let want = canon(path);
    text.lines()
        .rev()
        .filter_map(|l| serde_json::from_str::<RunRecord>(l).ok())
        // A run that left the earlier file at @p path unchanged (a cancel or
        // a failure, outputs::cleanup) did not leave its own there.
        .find(|r| {
            r.output_paths().iter().any(|p| p == path || canon(p) == want)
                && !r.cleanup.unchanged.iter().any(|x| Path::new(x) == path || canon(Path::new(x)) == want)
        })
}

/// The app's data folder, where the record, the run markers, the failure log
/// and the kept leftovers live: app_local_data_dir. On Windows that is
/// %LOCALAPPDATA%\de.openms.fastag, which is never roamed or redirected to a
/// share: the paths in the record and the runs the markers stand for are
/// this machine's. On macOS and Linux it is the same folder as app_data_dir
/// (~/Library/Application Support/de.openms.fastag, ~/.local/share/...).
/// Settings stay in app_config_dir (settings.rs).
pub fn dir(app: &AppHandle) -> Option<PathBuf> {
    app.path().app_local_data_dir().ok()
}

/// Where 1.13.3 and earlier kept them (app_data_dir: Roaming on Windows);
/// sweep::migrate moves them from there once.
pub fn old_dir(app: &AppHandle) -> Option<PathBuf> {
    app.path().app_data_dir().ok()
}

#[tauri::command]
pub fn history_list(app: AppHandle, limit: Option<usize>) -> Vec<RunRecord> {
    dir(&app).map(|d| list(&d, limit.unwrap_or(50))).unwrap_or_default()
}

/// Delete the record @p id (the record only: its files stay). False when no
/// record has that id; an error with the reason when it is kept.
#[tauri::command]
pub fn history_delete(app: AppHandle, id: String) -> Result<bool, String> {
    let d = dir(&app).ok_or("no app data folder")?;
    match delete(&d, &id).map_err(|e| e.to_string())? {
        Deleted::Yes => Ok(true),
        Deleted::NotFound => Ok(false),
        Deleted::Kept(p) => Err(kept_reason(&p)),
    }
}

/// What a Re-run of @p rec starts: the `run` parameters it was started with
/// ({"in", "out", "params"}), so build_args gives the recorded argv again
/// (fastag.rs a_rerun_starts_the_recorded_command_line). "out" is the -out
/// of the recorded argv, which build_args made final (absolute beside the
/// input). The options a later FASTag removed are mapped (removed.rs; the
/// CLI refuses them), and "removedNote" says what changed, when anything
/// did. None for a record without its parameters (1.13) or its -out.
pub fn rerun_params(rec: &RunRecord) -> Option<Value> {
    let (params, changes) = crate::removed::map_removed(rec.params.as_ref()?, rec.app_version.as_deref(), &crate::removed::ROWS);
    let i = rec.argv.iter().skip(1).position(|a| a == "-out")? + 1;
    let out = rec.argv.get(i + 1)?;
    let mut call = serde_json::json!({ "in": rec.input, "out": out, "params": params });
    if let Some(w) = &rec.workflow {
        call["workflow"] = Value::String(w.clone());
    }
    let note = crate::removed::summary(&changes);
    if !note.is_empty() {
        call["removedNote"] = Value::String(note);
    }
    Some(call)
}

/// The `run` parameters of a Re-run of the record @p id (rerun_params). The
/// renderer starts it with `run` itself, through the same overwrite question
/// and job as any run, so the new record's argv equals this one's.
#[tauri::command]
pub fn history_rerun(app: AppHandle, id: String) -> Result<Value, String> {
    let d = dir(&app).ok_or("no app data folder")?;
    let rec = list(&d, usize::MAX).into_iter().find(|r| r.id == id).ok_or("the record is gone")?;
    rerun_params(&rec).ok_or_else(|| "this record does not keep the parameters of its run (it was written by 1.13)".into())
}

#[tauri::command]
pub fn history_of(app: AppHandle, path: String) -> Option<RunRecord> {
    dir(&app).and_then(|d| of_output(&d, Path::new(&path)))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("fastag-history-{}-{name}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        d
    }

    #[test]
    fn rerun_params_carry_the_workflow() {
        let mut r = rec("1-2", "a.tags.tsv", Status::Ok);
        r.params = Some(Map::new());
        assert!(rerun_params(&r).unwrap().get("workflow").is_none());
        r.workflow = Some("species".into());
        assert_eq!(rerun_params(&r).unwrap()["workflow"], "species");
    }

    // Golden app settings (1.21 Q26, gui/src/setup/goldenSettings.test.ts):
    // a History record as 1.16.10, 1.18.1 and 1.20.0 wrote it still reads;
    // its Re-run sends no option the CLI removed, says which went in the
    // line the renderer says for it, and build_args drops none of the rest.
    #[test]
    fn golden_records_rerun_without_the_removed_options() {
        const DIR: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/../src/fixtures/settings");
        let dropped = |names: &str| format!("Settings from an older FASTag: dropped (removed in 1.21): {names}.");
        let cases = [
            ("1.16.10", dropped("-ion_series ax, -label_call_min_tags, -mzpeak_read_memory")),
            // 1.21 C1: -species (no -species_out) is the species report at its derived path.
            ("1.18.1", "Settings from an older FASTag: -species is now -species_out auto; dropped (removed in 1.21): -search_shifts, -shift_max_variable, -species_call explain.".to_string()),
            // 1.21 C merges: -tag_lengths 3 4 (at -tag_length 3), -subsample_fraction 0.1,
            // -complement_tolerance_unit fragment, -res_conf, -recon_proteome human.
            ("1.20.0", "Settings from an older FASTag: -recon_proteome renamed to -recon_fasta; -tag_lengths renamed to -tag_length; -complement_tolerance_unit is now -complement_window 0.5fragment; -res_conf is now -columns res_conf; -subsample_fraction is now -subsample 10%; dropped (removed in 1.21): -ion_series_photo and 3 more.".to_string()),
        ];
        for (v, names) in cases {
            let text = std::fs::read_to_string(format!("{DIR}/history-{v}.jsonl")).unwrap();
            let rec: RunRecord = serde_json::from_str(text.trim()).unwrap_or_else(|e| panic!("{v}: {e}"));
            assert_eq!(rec.app_version, None, "{v}");
            let call = rerun_params(&rec).unwrap();
            assert_eq!(call["removedNote"], names, "{v}");
            let params = call["params"].as_object().unwrap().clone();
            let p: crate::fastag::RunParams = serde_json::from_value(call).unwrap();
            let argv = crate::fastag::build_args(&p);
            for row in crate::removed::ROWS.iter() {
                let flag = format!("-{}", row.name);
                let at = argv.iter().position(|a| *a == flag);
                if row.value.is_empty() {
                    assert!(at.is_none(), "{v}: {flag} in {argv:?}");
                } else if let Some(i) = at {
                    assert_ne!(argv.get(i + 1), Some(&row.value), "{v}: {flag} {}", row.value);
                }
            }
            for (k, x) in &params {
                assert!(crate::fastag::PARAM_TYPES.contains_key(k), "{v}: {k} is no option of the CLI");
                if x != &Value::Bool(false) {
                    assert!(argv.contains(&format!("-{k}")), "{v}: -{k} dropped from {argv:?}");
                }
            }
        }
    }

    #[test]
    fn a_record_of_this_app_is_rerun_as_it_is() {
        let mut r = rec("1-2", "a.tags.tsv", Status::Ok);
        r.params = Some(serde_json::from_str(r#"{"tag_length":"5","ion_series":"ax"}"#).unwrap());
        r.app_version = Some("1.21.0".into());
        let call = rerun_params(&r).unwrap();
        assert_eq!(call["params"]["ion_series"], "ax");
        assert!(call.get("removedNote").is_none());
        r.app_version = None;
        let call = rerun_params(&r).unwrap();
        assert!(call["params"].get("ion_series").is_none());
        assert_eq!(call["removedNote"], "Settings from an older FASTag: dropped (removed in 1.21): -ion_series ax.");
    }

    fn rec(id: &str, out: &str, status: Status) -> RunRecord {
        RunRecord {
            summary: Vec::new(),
            id: id.into(),
            input: "/d/a.mzML".into(),
            outputs: vec![out.into(), "a.digest.tsv".into()],
            cwd: Some("/d".into()),
            argv: vec!["FASTag".into(), "-in".into(), "/d/a.mzML".into(), "-out".into(), out.into()],
            status,
            exit_code: if status == Status::Ok { Some(0) } else { None },
            message: if status == Status::Cancelled { Some("cancelled".into()) } else { None },
            start: 1,
            end: 2,
            cleanup: Cleanup::default(),
            params: None,
            tags: None,
            workflow: None,
            databases: Vec::new(),
            tags_identity: None,
            open_identities: Vec::new(),
            input_check: None,
            app_version: None,
            batch: None,
        }
    }

    // Codex review round 1: a cancelled rerun that left the earlier table
    // unchanged is not that table's run; the run that wrote it is.
    #[test]
    fn a_run_that_left_the_earlier_file_unchanged_is_not_its_record() {
        let d = tmp("restored");
        append(&d, &rec("1-1", "/d/a.tags.tsv", Status::Ok)).unwrap();
        let mut c = rec("2-2", "/d/a.tags.tsv", Status::Cancelled);
        c.cleanup.unchanged = vec!["/d/a.tags.tsv".into()];
        append(&d, &c).unwrap();
        assert_eq!(of_output(&d, Path::new("/d/a.tags.tsv")).unwrap().id, "1-1");
        // Its other output, which it wrote, is still its own.
        assert_eq!(of_output(&d, Path::new("/d/a.digest.tsv")).unwrap().id, "2-2");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn records_append_and_read_back_newest_first() {
        let d = tmp("list");
        append(&d, &rec("1-1", "/d/a.tags.tsv", Status::Ok)).unwrap();
        append(&d, &rec("2-2", "/d/a.tags.tsv", Status::Cancelled)).unwrap();
        // A torn or foreign line does not hide the others.
        std::fs::OpenOptions::new().append(true).open(d.join(HISTORY_FILE)).unwrap().write_all(b"{not json\n").unwrap();
        let all = list(&d, 10);
        assert_eq!(all.iter().map(|r| r.id.as_str()).collect::<Vec<_>>(), vec!["2-2", "1-1"]);
        assert_eq!(all[0].status, Status::Cancelled);
        assert_eq!(list(&d, 1).len(), 1);
        // The JSON a later session (and the UI) reads.
        let line = std::fs::read_to_string(d.join(HISTORY_FILE)).unwrap();
        assert!(line.lines().nth(1).unwrap().contains(r#""status":"cancelled""#));
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn the_newest_run_of_an_output_is_found_also_by_its_relative_name() {
        let d = tmp("of");
        append(&d, &rec("1-1", "/d/a.tags.tsv", Status::Ok)).unwrap();
        append(&d, &rec("2-2", "/d/a.tags.tsv", Status::Failed)).unwrap();
        assert_eq!(of_output(&d, Path::new("/d/a.tags.tsv")).unwrap().id, "2-2");
        // "a.digest.tsv" is relative to the run's cwd /d.
        assert_eq!(of_output(&d, Path::new("/d/a.digest.tsv")).unwrap().status, Status::Failed);
        assert!(of_output(&d, Path::new("/elsewhere/a.tags.tsv")).is_none());
        let _ = std::fs::remove_dir_all(&d);
    }

    // Codex #3, part 2 (d): the identity of the tags table a run wrote reads
    // back whole; a record without it (before) reads as None and writes no
    // key, and of_tags finds the record by that identity only.
    #[test]
    fn the_tags_identity_reads_back_and_defaults_to_none() {
        let d = tmp("tagsid");
        let mut r = rec("6-6", "/d/a.tags.tsv", Status::Ok);
        let line = serde_json::to_string(&r).unwrap();
        assert!(!line.contains("tagsIdentity"), "{line}");
        let id = crate::fasta::FileIdentity { path: "/d/a.tags.tsv".into(), dev: 1, ino: 2, len: 3, mtime_ns: -4 };
        r.tags_identity = Some(id.clone());
        let line = serde_json::to_string(&r).unwrap();
        assert!(line.contains(r#""tagsIdentity":{"path":"/d/a.tags.tsv","dev":1,"ino":2,"len":3,"mtimeNs":-4}"#), "{line}");
        assert_eq!(serde_json::from_str::<RunRecord>(&line).unwrap(), r);
        append(&d, &rec("5-5", "/d/a.tags.tsv", Status::Ok)).unwrap();
        append(&d, &r).unwrap();
        append(&d, &rec("7-7", "/d/a.tags.tsv", Status::Failed)).unwrap();
        assert_eq!(list(&d, 10)[2].tags_identity, None);
        assert_eq!(of_tags(&d, &id).unwrap().id, "6-6");
        assert!(of_tags(&d, &crate::fasta::FileIdentity { len: 9, ..id }).is_none());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn the_failure_log_holds_the_run_and_its_log() {
        let d = tmp("faillog");
        let mut r = rec("3-3", "/d/a.tags.tsv", Status::Cancelled);
        r.cleanup.removed.push("/d/a.tags.tsv".into());
        write_failure_log(&d, &r, &["Reading spectra".into(), "progress".into()]).unwrap();
        let t = std::fs::read_to_string(d.join(FAILURE_LOG)).unwrap();
        assert!(t.contains("status: Cancelled") && t.contains("removed: /d/a.tags.tsv"), "{t}");
        assert!(t.ends_with("Reading spectra\nprogress\n"), "{t}");
        let _ = std::fs::remove_dir_all(&d);
    }

    // P2a PR h: what History shows and Copy command copies survives the
    // session: every field reads back as written, and a line of the P0a
    // schema (no params, no tags) still reads.
    #[test]
    fn a_record_reads_back_whole_in_a_later_session() {
        let d = tmp("persist");
        let mut r = rec("4-4", "/d/a.tags.tsv", Status::Failed);
        r.exit_code = Some(3);
        r.message = Some("exit code 3".into());
        r.cleanup.renamed.push("/d/a.tags.tsv.incomplete".into());
        let mut p = Map::new();
        p.insert("species".into(), Value::Bool(true));
        p.insert("fixed_mods".into(), serde_json::json!(["Carbamidomethyl (C)"]));
        r.params = Some(p);
        r.tags = Some(2028);
        append(&d, &r).unwrap();
        // A line as 1.13 wrote it.
        let old = r#"{"id":"0-1","input":"/d/o.mzML","outputs":["/d/o.tags.tsv"],"cwd":"/d","argv":["FASTag","-in","/d/o.mzML"],"status":"ok","exitCode":0,"message":null,"start":1,"end":2,"cleanup":{"removed":[],"renamed":[],"failed":[]}}"#;
        std::fs::OpenOptions::new().append(true).open(d.join(HISTORY_FILE)).unwrap().write_all(format!("{old}\n").as_bytes()).unwrap();
        let all = list(&d, 10);
        assert_eq!(all.len(), 2);
        assert_eq!(all[1], r);
        assert_eq!((all[0].id.as_str(), all[0].params.as_ref(), all[0].tags), ("0-1", None, None));
        // The wire names types.ts reads.
        let line = std::fs::read_to_string(d.join(HISTORY_FILE)).unwrap();
        assert!(line.contains(r#""tags":2028"#) && line.contains(r#""params":{"#), "{line}");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn delete_removes_that_record_only_and_keeps_its_files() {
        let d = tmp("delete");
        let out = d.join("a.tags.tsv");
        std::fs::create_dir_all(&d).unwrap();
        std::fs::write(&out, "tags").unwrap();
        append(&d, &rec("1-1", &out.display().to_string(), Status::Ok)).unwrap();
        std::fs::OpenOptions::new().append(true).open(d.join(HISTORY_FILE)).unwrap().write_all(b"{\"future\":1}\n").unwrap();
        append(&d, &rec("2-2", &out.display().to_string(), Status::Cancelled)).unwrap();
        append(&d, &rec("3-3", &out.display().to_string(), Status::Ok)).unwrap();
        assert_eq!(delete(&d, "2-2").unwrap(), Deleted::Yes);
        assert_eq!(list(&d, 10).iter().map(|r| r.id.as_str()).collect::<Vec<_>>(), vec!["3-3", "1-1"]);
        // A line this version cannot read is not this version's to drop.
        assert!(std::fs::read_to_string(d.join(HISTORY_FILE)).unwrap().contains("{\"future\":1}\n"));
        assert_eq!(std::fs::read_to_string(&out).unwrap(), "tags");
        assert_eq!(delete(&d, "2-2").unwrap(), Deleted::NotFound);
        assert_eq!(delete(&tmp("delete-none"), "1-1").unwrap(), Deleted::NotFound);
        let _ = std::fs::remove_dir_all(&d);
    }

    // Review of PR h: Delete record must not remove the only mark that a
    // file a run left behind is incomplete (P0a, GUI-DESIGN 3 S9, 6.4).
    #[test]
    fn delete_keeps_the_record_that_alone_marks_a_left_over_file_incomplete() {
        let d = tmp("delete-marker");
        std::fs::create_dir_all(&d).unwrap();
        let out = d.join("a.tags.tsv");
        let o = out.display().to_string();
        // Run 1 finished and wrote it; run 2 wrote over it, was cancelled,
        // and its cleanup could neither remove nor rename it.
        std::fs::write(&out, "partial").unwrap();
        append(&d, &rec("1-1", &o, Status::Ok)).unwrap();
        let mut cancelled = rec("2-2", &o, Status::Cancelled);
        cancelled.cleanup.failed.push(o.clone());
        append(&d, &cancelled).unwrap();
        let before = std::fs::read_to_string(d.join(HISTORY_FILE)).unwrap();
        assert_eq!(delete(&d, "2-2").unwrap(), Deleted::Kept(out.clone()));
        assert!(kept_reason(&out).contains(&o));
        // Nothing changed: the file still opens as incomplete.
        assert_eq!(std::fs::read_to_string(d.join(HISTORY_FILE)).unwrap(), before);
        assert_eq!(of_output(&d, &out).unwrap().status, Status::Cancelled);
        // The finished run's record is not the marker: it may go.
        assert_eq!(delete(&d, "1-1").unwrap(), Deleted::Yes);
        assert_eq!(of_output(&d, &out).unwrap().id, "2-2");
        // Once the file is gone, nothing is left to mark.
        std::fs::remove_file(&out).unwrap();
        assert_eq!(delete(&d, "2-2").unwrap(), Deleted::Yes);
        assert!(of_output(&d, &out).is_none());
        // A newer run of the same path decides how it opens: the older
        // cancelled record is no longer the marker.
        std::fs::write(&out, "complete").unwrap();
        append(&d, &cancelled).unwrap();
        append(&d, &rec("3-3", &o, Status::Ok)).unwrap();
        assert_eq!(delete(&d, "2-2").unwrap(), Deleted::Yes);
        assert_eq!(of_output(&d, &out).unwrap().id, "3-3");
        // A failed run whose output is still at its final path is kept too,
        // also when its cleanup reported nothing.
        let mut failed = rec("4-4", &o, Status::Failed);
        failed.cleanup = Cleanup::default();
        append(&d, &failed).unwrap();
        assert_eq!(delete(&d, "4-4").unwrap(), Deleted::Kept(out.clone()));
        assert_eq!(of_output(&d, &out).unwrap().status, Status::Failed);
        let _ = std::fs::remove_dir_all(&d);
    }

    // The command a record keeps names no path that is gone with the app.
    #[test]
    fn the_argv_names_no_binary_on_a_temporary_mount() {
        let args = vec!["-in".to_string(), "/d/a.mzML".into(), "-out".into(), "/d/a.tags.tsv".into(), "-progress_events".into()];
        let run = |bin: &str, appdir: Option<&str>| argv_as_run(Path::new(bin), &args, appdir.map(Path::new));
        // As run: the bundled CLI of an installed app, a CLI the user set.
        let installed = "/Applications/FASTag.app/Contents/Resources/fastag/FASTag";
        assert_eq!(run(installed, None)[0], installed);
        assert_eq!(run("/opt/fastag/bin/FASTag", Some("")), [&["/opt/fastag/bin/FASTag".to_string()][..], &args[..]].concat());
        // An AppImage's mount, by $APPDIR and by its name.
        assert_eq!(run("/tmp/.mount_FASTagAbC/usr/lib/FASTag/resources/fastag/FASTag", Some("/tmp/.mount_FASTagAbC"))[0], PROGRAM);
        assert_eq!(run("/tmp/.mount_FASTagAbC/usr/lib/FASTag/resources/fastag/FASTag", None)[0], PROGRAM);
        assert_eq!(run("/run/user/1000/appimage/usr/bin/FASTag", Some("/run/user/1000/appimage"))[0], PROGRAM);
        // A macOS App Translocation copy (an app run from the dmg or Downloads).
        let tr = "/private/var/folders/x1/T/AppTranslocation/0A1B/d/FASTag.app/Contents/Resources/fastag/FASTag";
        assert_eq!(run(tr, None), [&[PROGRAM.to_string()][..], &args[..]].concat());
        // The arguments are never rewritten.
        assert_eq!(&run(tr, None)[1..], &args[..]);
    }

    #[test]
    fn the_tag_count_is_read_from_the_summary_line() {
        let log = |l: &[&str]| l.iter().map(|s| s.to_string()).collect::<Vec<_>>();
        assert_eq!(tags_of_log(&log(&["Reading spectra", "139 MS2 spectra, 2028 tags", "Digest: 3 calls -> d.tsv"])), Some(2028));
        assert_eq!(tags_of_log(&log(&["139 MS2 spectra, 2028 tags -> 5 after filtering"])), Some(5));
        assert_eq!(tags_of_log(&log(&["139 MS2 spectra, 2028 tags", "Subsumed tags dropped: 28"])), Some(2000));
        assert_eq!(tags_of_log(&log(&["139 MS2 spectra, 2028 tags -> 5 after filtering", "Subsumed tags dropped: 28"])), Some(5));
        assert_eq!(tags_of_log(&log(&["Reading spectra", "progress 3/4"])), None);
        // D-02: the record keeps the run's own lines for its Overview.
        let mut many: Vec<String> = vec!["Acquisition: DDA".into()];
        many.extend((0..5000).map(|i| format!("Warning: spectrum {i} has no peaks")));
        many.extend((0..600).map(|i| format!("line {i}")));
        many.push("139 MS2 spectra, 2028 tags".into());
        let kept = summary_of_log(&many);
        assert_eq!(kept.len(), SUMMARY_LINES);
        assert_eq!(kept[0], "Acquisition: DDA");
        assert_eq!(kept.last().unwrap(), "139 MS2 spectra, 2028 tags");
        assert!(!kept.iter().any(|l| l.starts_with("Warning: spectrum")));
        assert_eq!(tags_of_log(&log(&["MS2 spectra, 3 tags", "x MS2 spectra, 3 tags"])), None);
        // A-1: the subsumed rows are not in -out; the CLI's own count wins.
        assert_eq!(tags_of_log(&log(&["139 MS2 spectra, 6632 tags", "Subsumed tags dropped: 457"])), Some(6175));
        assert_eq!(tags_of_log(&log(&["139 MS2 spectra, 2028 tags -> 5 after filtering", "Subsumed tags dropped: 2"])), Some(5));
        // A summary of an earlier run in the log: only the last one's lines count.
        assert_eq!(tags_of_log(&log(&["9 MS2 spectra, 90 tags", "Subsumed tags dropped: 10", "9 MS2 spectra, 80 tags"])), Some(80));
    }
}
