//! The one rule every save and export keeps (review of the 1.16.5 UI-test
//! fixes, F2), and the one way to write a file the user chose.
//!
//! The rule: a destination that is the same file as one the app read for
//! the Results page this session, or as an input, output or file argument
//! of a run this app recorded or is running, is refused. "The same file" is
//! its identity on disk (device and inode on Unix; volume serial number and
//! file index on Windows), so another spelling, a symbolic or hard link, a
//! case variant, or a file moved after it was read are all caught; a path
//! whose identity cannot be read is compared by path (and canonical path).
//! A destination that does not exist overwrites nothing and is allowed.
//!
//! The write: `guarded_write` (or `begin` and `Part::commit` for a writer
//! that streams on a thread of its own) refuses, writes a part file of its
//! own beside the destination (created new: never through an existing name
//! or link, never removing a file it did not create), checks the rule again
//! immediately before the rename, then renames it over the destination.
//! Every writer of a user-chosen file goes through it; the lists the
//! frontend sends are for its own messages, and are checked as well.

use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Mutex, OnceLock};

use tauri::AppHandle;

/// A file's identity on disk.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct FileId(u64, u64);

/// The identity of the file at @p path (links followed), when it can be read.
pub fn file_id(path: &Path) -> Option<FileId> {
    #[cfg(unix)]
    {
        use std::os::unix::fs::MetadataExt;
        let m = std::fs::metadata(path).ok()?;
        Some(FileId(m.dev(), m.ino()))
    }
    #[cfg(windows)]
    {
        use std::os::windows::io::AsRawHandle;
        use windows_sys::Win32::Storage::FileSystem::{GetFileInformationByHandle, BY_HANDLE_FILE_INFORMATION};
        let f = std::fs::File::open(path).ok()?;
        // SAFETY: a valid open handle and a zeroed out-structure the call fills.
        let mut info: BY_HANDLE_FILE_INFORMATION = unsafe { std::mem::zeroed() };
        let ok = unsafe { GetFileInformationByHandle(f.as_raw_handle() as _, &mut info) };
        // FAT and exFAT give no stable index (0): no identity, the path decides.
        if ok == 0 || (info.nFileIndexHigh == 0 && info.nFileIndexLow == 0) {
            return None;
        }
        Some(FileId(info.dwVolumeSerialNumber as u64, ((info.nFileIndexHigh as u64) << 32) | info.nFileIndexLow as u64))
    }
    #[cfg(not(any(unix, windows)))]
    {
        let _ = path;
        None
    }
}

/// Whether @p a and @p b name the same file: the same path, the same
/// identity on disk, or (an identity unreadable) the same canonical path.
pub fn same_file(a: &str, b: &str) -> bool {
    if a == b {
        return true;
    }
    match (file_id(Path::new(a)), file_id(Path::new(b))) {
        (Some(x), Some(y)) => x == y,
        _ => matches!((std::fs::canonicalize(a), std::fs::canonicalize(b)), (Ok(x), Ok(y)) if x == y),
    }
}

/// The app, for the run record; set once at start (lib.rs setup).
static APP: OnceLock<AppHandle> = OnceLock::new();

pub fn init(app: AppHandle) {
    let _ = APP.set(app);
}

/// Every file a read command served this session, with its identity then
/// (so a file moved or renamed afterwards is still known, and a file that
/// later takes its old name is not).
static READ: Mutex<Vec<(String, Option<FileId>)>> = Mutex::new(Vec::new());

/// Record that @p path was read for the Results page. A path with no file
/// (a probe for a sibling that is not there, a failed read) records nothing.
pub fn note_read(path: &str) {
    if path.trim().is_empty() || std::fs::metadata(path).is_err() {
        return;
    }
    // Not while a write commits: a read noted now is either seen by that
    // commit's check or reads the file the commit wrote.
    let _w = COMMIT.lock().unwrap_or_else(|p| p.into_inner());
    let id = file_id(Path::new(path));
    let mut r = READ.lock().unwrap_or_else(|p| p.into_inner());
    if !r.iter().any(|(p, i)| p == path && *i == id) {
        r.push((path.to_string(), id));
    }
}

/// Held from a commit's last check to its rename, and by note_read.
static COMMIT: Mutex<()> = Mutex::new(());

/// The runs this session started, from before their CLI starts (fastag.rs):
/// their files are refused while they run and through the hand-over from
/// their marker to their record, with or without a marker.
static RUNS: Mutex<Vec<crate::history::RunRecord>> = Mutex::new(Vec::new());

/// Record a run about to start.
pub fn note_run(rec: &crate::history::RunRecord) {
    RUNS.lock().unwrap_or_else(|p| p.into_inner()).push(rec.clone());
}

/// The identities of the files of @p rec now, for its record (history.rs file_ids).
pub fn run_file_ids(rec: &crate::history::RunRecord) -> Vec<[u64; 2]> {
    let mut v: Vec<[u64; 2]> = run_files(rec).iter().filter_map(|p| file_id(p)).map(|FileId(a, b)| [a, b]).collect();
    v.sort();
    v.dedup();
    v
}

/// The folders of FASTag's own data the CLI reads without an argument
/// naming the file (the taxonomy and species call tables, digest and
/// alkylation data): nothing in them is a save destination.
fn data_dirs(app: &AppHandle) -> Vec<PathBuf> {
    let r = crate::fastag::resolve_binary(app);
    let mut v = crate::species::taxonomy_dirs(app);
    v.extend(crate::data::digest_dir(&r));
    v.extend(crate::data::alkylation_dir(&r));
    v.into_iter().filter_map(|d| std::fs::canonicalize(d).ok()).collect()
}

/// Whether @p dest lies in one of @p dirs (canonical paths; case as the file system stores it).
fn inside(dest: &str, dirs: &[PathBuf]) -> Option<PathBuf> {
    let parent = Path::new(dest).parent().filter(|d| !d.as_os_str().is_empty()).unwrap_or(Path::new("."));
    let p = std::fs::canonicalize(parent).ok()?;
    dirs.iter().find(|d| p.starts_with(d)).cloned()
}

/// The identities of @p paths now (for a writer that checks them again at commit).
fn ids_of(paths: &[String]) -> Vec<(String, Option<FileId>)> {
    paths.iter().map(|p| (p.clone(), file_id(Path::new(p)))).collect()
}

/// Why @p dest may not be written, or Ok. @p extra: the files the page says
/// it reads, with their identity when it was taken (checked too; the rule
/// does not depend on them).
fn refuse_with(dest: &str, extra: &[(String, Option<FileId>)]) -> Result<(), String> {
    if std::fs::symlink_metadata(dest).is_err() {
        return Ok(());
    }
    let dest_id = file_id(Path::new(dest));
    // One stat per candidate: its identity (kept, or now), else its path.
    let same = |p: &str, id: Option<FileId>| -> bool {
        if p.is_empty() {
            return false;
        }
        match (dest_id, id) {
            (Some(x), Some(y)) => x == y,
            _ => same_file(dest, p),
        }
    };
    if let Some((p, _)) = extra.iter().find(|(p, id)| same(p, *id) || same(p, file_id(Path::new(p)))) {
        return Err(format!("cannot write {dest}: it is {p}, which the Results page reads (choose another name)"));
    }
    let read = READ.lock().unwrap_or_else(|p| p.into_inner()).clone();
    if let Some((p, _)) = read.iter().find(|(p, id)| same(p, *id)) {
        return Err(format!("cannot write {dest}: it is {p}, which the app has read for Results (choose another name)"));
    }
    let runs = RUNS.lock().unwrap_or_else(|p| p.into_inner()).clone();
    if let Some((rec, p)) = runs.iter().find_map(|r| run_hit(dest, dest_id, r).map(|p| (r, p))) {
        return Err(format!("cannot write {dest}: it is {}, a file of the run of {} (choose another name)", p.display(), rec.input));
    }
    let Some(app) = APP.get() else { return Ok(()) };
    if let Some(d) = inside(dest, &data_dirs(app)) {
        return Err(format!("cannot write {dest}: it is in {}, FASTag's own data (choose another folder)", d.display()));
    }
    if let Some(dir) = crate::history::dir(app) {
        if let Some((rec, p)) = recorded_and_running(&dir).iter().find_map(|r| run_hit(dest, dest_id, r).map(|p| (r.clone(), p))) {
            return Err(format!("cannot write {dest}: it is {}, a file of the run of {} (choose another name)", p.display(), rec.input));
        }
    }
    Ok(())
}

/// The file of run @p rec that @p dest (identity @p dest_id) is: by the
/// identity each file had when the run ended (so a file moved since), else
/// by its path now.
fn run_hit(dest: &str, dest_id: Option<FileId>, rec: &crate::history::RunRecord) -> Option<PathBuf> {
    if dest_id.is_some_and(|FileId(a, b)| rec.file_ids.contains(&[a, b])) {
        return Some(PathBuf::from(dest));
    }
    run_files(rec).into_iter().find(|p| match (dest_id, file_id(p)) {
        (Some(x), Some(y)) => x == y,
        _ => same_file(dest, &p.display().to_string()),
    })
}

/// Why @p dest may not be written, or Ok. @p extra: the files the page says
/// it reads (checked too; the rule does not depend on them).
pub fn refuse(dest: &str, extra: &[String]) -> Result<(), String> {
    refuse_with(dest, &ids_of(extra))
}

/// Every run the app recorded (all of them) and every run still going (its
/// marker holds its record, flattened beside host and pid: its outputs
/// exist before its record does).
fn recorded_and_running(dir: &Path) -> Vec<crate::history::RunRecord> {
    let mut v = crate::history::list(dir, usize::MAX);
    v.extend(crate::sweep::markers(dir).iter().filter_map(|m| marker_record(m)));
    v
}

/// The run record of the marker @p m (sweep::mark_running).
fn marker_record(m: &Path) -> Option<crate::history::RunRecord> {
    serde_json::from_slice(&std::fs::read(m).ok()?).ok()
}

/// The files of a run: its input, its outputs, and every argument (an
/// argument that names no file matches nothing); relative ones against its
/// folder.
fn run_files(rec: &crate::history::RunRecord) -> Vec<PathBuf> {
    let cwd = rec.cwd.as_deref().map(Path::new);
    let at = |a: &str| -> PathBuf {
        let p = Path::new(a);
        match (p.is_absolute(), cwd) {
            (false, Some(c)) => c.join(p),
            _ => p.to_path_buf(),
        }
    };
    let mut v = vec![at(&rec.input)];
    v.extend(rec.output_paths());
    v.extend(rec.argv.iter().skip(1).filter(|a| !a.is_empty() && !a.starts_with('-')).map(|a| at(a)));
    v
}

/// A part file being written for @p dest (begin); commit renames it over
/// the destination, a drop without commit removes it (it is this writer's).
pub struct Part {
    path: PathBuf,
    dest: String,
    /// The page's files with their identity at begin: one moved onto the
    /// destination while the part is written is still refused.
    extra: Vec<(String, Option<FileId>)>,
    done: bool,
}

/// Refuse @p dest under the rule, then create a part file of this writer's
/// own beside it (same folder, so the rename is atomic), never through a
/// name that exists. Returns the part and its open file.
pub fn begin(dest: &str, extra: &[String]) -> Result<(Part, std::fs::File), String> {
    let extra = ids_of(extra);
    refuse_with(dest, &extra)?;
    if Path::new(dest).is_dir() {
        return Err(format!("cannot write {dest}: it is a folder"));
    }
    static SEQ: AtomicU64 = AtomicU64::new(0);
    let dir = Path::new(dest).parent().filter(|d| !d.as_os_str().is_empty()).unwrap_or(Path::new("."));
    let nanos = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
    let path = dir.join(format!(".fastag-{}-{nanos}-{}.part", std::process::id(), SEQ.fetch_add(1, Ordering::Relaxed)));
    let f = std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(&path)
        .map_err(|e| format!("cannot write {dest}: its temporary file {} could not be created: {e}", path.display()))?;
    Ok((Part { path, dest: dest.to_string(), extra, done: false }, f))
}

impl Part {
    /// Check the rule again, immediately before the rename, and rename the
    /// part over the destination. On a refusal or a failed rename the part
    /// is removed and the destination left as it was.
    pub fn commit(mut self) -> Result<(), String> {
        let _w = COMMIT.lock().unwrap_or_else(|p| p.into_inner());
        refuse_with(&self.dest, &self.extra)?;
        std::fs::rename(&self.path, &self.dest).map_err(|e| format!("cannot write {}: {e}", self.dest))?;
        self.done = true;
        Ok(())
    }
}

impl Drop for Part {
    fn drop(&mut self) {
        if !self.done {
            let _ = std::fs::remove_file(&self.path);
        }
    }
}

/// The one way to write a file the user chose: refused under the rule, written
/// through @p write to a part file of its own, the rule checked again, then
/// renamed over @p dest. @p extra: the files the page says it reads.
pub fn guarded_write(dest: &str, extra: &[String], write: impl FnOnce(&mut std::fs::File) -> Result<(), String>) -> Result<(), String> {
    let (part, mut f) = begin(dest, extra)?;
    write(&mut f)?;
    std::io::Write::flush(&mut f).map_err(|e| format!("cannot write {dest}: {e}"))?;
    drop(f);
    part.commit()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("fastag-guard-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        d.join(name)
    }

    #[test]
    fn a_file_read_for_results_is_never_overwritten_by_any_spelling_or_after_a_move() {
        let read = tmp("run01.census_summary.tsv");
        std::fs::write(&read, "section\tkey\n").unwrap();
        let p = read.display().to_string();
        note_read(&p);
        assert!(refuse(&p, &[]).unwrap_err().contains("which the app has read for Results"));
        let dotted = format!("{}/./run01.census_summary.tsv", read.parent().unwrap().display());
        assert!(refuse(&dotted, &[]).is_err());
        #[cfg(unix)]
        {
            let link = tmp("link.tsv");
            std::fs::remove_file(&link).ok();
            std::os::unix::fs::symlink(&read, &link).unwrap();
            assert!(refuse(link.to_str().unwrap(), &[]).is_err());
            let hard = tmp("hard.tsv");
            std::fs::remove_file(&hard).ok();
            std::fs::hard_link(&read, &hard).unwrap();
            assert!(refuse(hard.to_str().unwrap(), &[]).is_err());
        }
        // Moved after it was read: its identity is still known.
        let moved = tmp("archive.census_summary.tsv");
        std::fs::rename(&read, &moved).unwrap();
        assert!(refuse(moved.to_str().unwrap(), &[]).is_err());
        // A new name, or another file the app did not read, is fine.
        assert!(refuse(tmp("new.tsv").to_str().unwrap(), &[]).is_ok());
        let other = tmp("other.tsv");
        std::fs::write(&other, "x\n").unwrap();
        assert!(refuse(other.to_str().unwrap(), &[]).is_ok());
        assert!(refuse(other.to_str().unwrap(), &[other.display().to_string()]).unwrap_err().contains("the Results page reads"));
    }

    #[test]
    fn the_files_of_a_run_are_its_input_outputs_and_file_arguments() {
        let input = tmp("a.mzML");
        let fasta = tmp("db.fasta");
        let out = tmp("a.tags.tsv");
        for f in [&input, &fasta, &out] {
            std::fs::write(f, "x").unwrap();
        }
        let rec: crate::history::RunRecord = serde_json::from_value(serde_json::json!({
            "id": "r", "input": "a.mzML", "outputs": [out.display().to_string()], "cwd": input.parent().unwrap().display().to_string(),
            "argv": ["FASTag", "-in", "a.mzML", "-fasta", fasta.display().to_string(), "-out", out.display().to_string(), "-tag_length", "3"],
            "status": "ok", "exitCode": 0, "message": null, "start": 0, "end": 1, "cleanup": { "removed": [], "failed": [], "renamed": [] }
        }))
        .unwrap();
        let files = run_files(&rec);
        for f in [&input, &fasta, &out] {
            assert!(files.contains(f), "{} in {files:?}", f.display());
        }
    }

    #[test]
    fn a_running_marker_gives_its_record_and_a_missing_file_is_not_noted() {
        let dir = tmp("markers");
        let out = tmp("live.tags.tsv");
        let rec: crate::history::RunRecord = serde_json::from_value(serde_json::json!({
            "id": "m", "input": "/d/a.mzML", "outputs": [out.display().to_string()], "argv": ["FASTag"],
            "status": "failed", "exitCode": null, "message": null, "start": 7, "end": 0, "cleanup": { "removed": [], "failed": [], "renamed": [] }
        }))
        .unwrap();
        let m = crate::sweep::mark_running(&dir, &rec).unwrap();
        let got = marker_record(&m).expect("the marker's record");
        assert_eq!(got.output_paths(), vec![out.clone()]);
        assert!(recorded_and_running(&dir).iter().any(|r| r.id == "m"));
        crate::sweep::clear_running(&m);
        // A read of a path with no file notes nothing: a file that takes the name later may be written.
        let later = tmp("later.massgap.tsv");
        std::fs::remove_file(&later).ok();
        note_read(later.to_str().unwrap());
        std::fs::write(&later, "x").unwrap();
        assert!(refuse(later.to_str().unwrap(), &[]).is_ok());
        // A read file replaced by another at its name: the other may be written.
        let old = tmp("replaced.tsv");
        std::fs::write(&old, "a").unwrap();
        note_read(old.to_str().unwrap());
        std::fs::rename(&old, tmp("replaced.kept.tsv")).unwrap();
        std::fs::write(&old, "b").unwrap();
        assert!(refuse(old.to_str().unwrap(), &[]).is_ok());
        // The page's file moved onto a destination being written: refused at commit.
        let page = tmp("page.delta.tsv");
        std::fs::write(&page, "p").unwrap();
        let dest = tmp("moved-onto.tsv");
        std::fs::remove_file(&dest).ok();
        let (part, f) = begin(dest.to_str().unwrap(), &[page.display().to_string()]).unwrap();
        drop(f);
        std::fs::rename(&page, &dest).unwrap();
        assert!(part.commit().is_err());
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "p");
    }

    #[test]
    fn a_run_file_is_refused_after_a_move_and_from_the_start_of_its_run() {
        let out = tmp("moved-run.tags.tsv");
        std::fs::write(&out, "x").unwrap();
        let input = tmp("live.mzML");
        std::fs::write(&input, "x").unwrap();
        let mut rec: crate::history::RunRecord = serde_json::from_value(serde_json::json!({
            "id": "v", "input": input.display().to_string(), "outputs": [out.display().to_string()], "argv": ["FASTag"],
            "status": "ok", "exitCode": 0, "message": null, "start": 9, "end": 10, "cleanup": { "removed": [], "failed": [], "renamed": [] }
        }))
        .unwrap();
        rec.file_ids = run_file_ids(&rec);
        assert_eq!(rec.file_ids.len(), 2);
        // Moved after the run: refused at its new name by the identity the record keeps.
        let archived = tmp("archive.tsv");
        std::fs::rename(&out, &archived).unwrap();
        let a = archived.display().to_string();
        assert!(run_hit(&a, file_id(&archived), &rec).is_some());
        // Not by path alone: an unrelated file at the old name has another identity.
        std::fs::write(&out, "y").unwrap();
        let o = out.display().to_string();
        let mut plain = rec.clone();
        plain.file_ids.clear();
        assert!(run_hit(&a, file_id(&archived), &plain).is_none());
        assert!(run_hit(&o, file_id(&out), &plain).is_some(), "the path the run names is still refused");
        // A run this session started: its input refused from the start.
        note_run(&rec);
        assert!(refuse(&input.display().to_string(), &[]).unwrap_err().contains("a file of the run of"));
    }

    #[test]
    fn guarded_write_commits_whole_or_not_at_all_and_never_through_a_link() {
        let dest = tmp("shown.tsv");
        std::fs::remove_file(&dest).ok();
        guarded_write(dest.to_str().unwrap(), &[], |f| std::io::Write::write_all(f, b"a\n").map_err(|e| e.to_string())).unwrap();
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "a\n");
        // A failing writer leaves the destination as it was and no part file.
        let e = guarded_write(dest.to_str().unwrap(), &[], |_| Err("boom".into())).unwrap_err();
        assert_eq!(e, "boom");
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "a\n");
        let parts = std::fs::read_dir(dest.parent().unwrap()).unwrap().filter_map(|e| e.ok()).filter(|e| e.file_name().to_string_lossy().ends_with(".part")).count();
        assert_eq!(parts, 0);
        // Refused at commit: a destination read while it was being written.
        let (part, f) = begin(dest.to_str().unwrap(), &[]).unwrap();
        drop(f);
        note_read(dest.to_str().unwrap());
        assert!(part.commit().is_err());
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "a\n");
    }

    #[test]
    fn file_identity_tells_one_file_by_any_name() {
        let a = tmp("id-a.tsv");
        std::fs::write(&a, "x").unwrap();
        let b = tmp("id-b.tsv");
        std::fs::remove_file(&b).ok();
        std::fs::hard_link(&a, &b).unwrap();
        assert!(same_file(a.to_str().unwrap(), b.to_str().unwrap()));
        let c = tmp("id-c.tsv");
        std::fs::write(&c, "x").unwrap();
        assert!(!same_file(a.to_str().unwrap(), c.to_str().unwrap()));
    }
}
