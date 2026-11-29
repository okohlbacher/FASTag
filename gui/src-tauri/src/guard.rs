//! The one rule every save and export command keeps (review of the 1.16.5
//! UI-test fixes, F2): a destination that resolves to a file the app read
//! for the Results page this session, or to an input, output or file
//! argument of a run this app recorded, is refused. "Resolves" is
//! report::same_file: the same path, or the same file on disk (device and
//! inode on Unix, the canonical path elsewhere), so another spelling, a
//! symbolic or hard link, and a case variant on a case-insensitive file
//! system are all the same file. A destination that does not exist
//! overwrites nothing and is allowed. The lists the frontend sends are for
//! its own messages; this rule does not depend on them.

use std::path::{Path, PathBuf};
use std::sync::Mutex;

use tauri::AppHandle;

/// Every file a read command served this session (reports, tables, the
/// tags, spectra and databases the Results page reads).
static READ: Mutex<Vec<String>> = Mutex::new(Vec::new());

/// Record that @p path was read for the Results page.
pub fn note_read(path: &str) {
    if path.trim().is_empty() {
        return;
    }
    let mut r = READ.lock().unwrap_or_else(|p| p.into_inner());
    if !r.iter().any(|x| x == path) {
        r.push(path.to_string());
    }
}

fn exists(dest: &str) -> bool {
    std::fs::symlink_metadata(dest).is_ok()
}

/// Why @p dest may not be written, or Ok. @p extra: the files the page
/// says it reads; @p app: the run record is consulted when given.
pub fn refuse(app: Option<&AppHandle>, dest: &str, extra: &[String]) -> Result<(), String> {
    if !exists(dest) {
        return Ok(());
    }
    let same = |p: &str| !p.is_empty() && crate::report::same_file(dest, p);
    if let Some(p) = extra.iter().find(|p| same(p)) {
        return Err(format!("cannot write {dest}: it is {p}, which the Results page reads (choose another name)"));
    }
    let read: Vec<String> = READ.lock().unwrap_or_else(|p| p.into_inner()).clone();
    if let Some(p) = read.iter().find(|p| same(p)) {
        return Err(format!("cannot write {dest}: it is {p}, which the app has read for Results (choose another name)"));
    }
    if let Some(dir) = app.and_then(crate::history::dir) {
        for rec in crate::history::list(&dir, 1000) {
            if let Some(p) = run_files(&rec).into_iter().find(|p| same(&p.display().to_string())) {
                return Err(format!(
                    "cannot write {dest}: it is {}, a file of the run of {} (choose another name)",
                    p.display(),
                    rec.input
                ));
            }
        }
    }
    Ok(())
}

/// The files of a recorded run: its input, its outputs, and every argument
/// that names an existing file (databases, identifications, indexes).
fn run_files(rec: &crate::history::RunRecord) -> Vec<PathBuf> {
    let cwd = rec.cwd.as_deref().map(Path::new);
    let mut v = vec![PathBuf::from(&rec.input)];
    v.extend(rec.output_paths());
    for a in rec.argv.iter().skip(1) {
        if a.starts_with('-') || a.is_empty() {
            continue;
        }
        let p = Path::new(a);
        let p = match (p.is_absolute(), cwd) {
            (false, Some(c)) => c.join(p),
            _ => p.to_path_buf(),
        };
        if p.is_file() {
            v.push(p);
        }
    }
    v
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
    fn a_file_read_for_results_is_never_overwritten_by_any_spelling() {
        let read = tmp("run01.census_summary.tsv");
        std::fs::write(&read, "section\tkey\n").unwrap();
        let p = read.display().to_string();
        note_read(&p);
        // The path itself, another spelling of it, and a link to it.
        assert!(refuse(None, &p, &[]).unwrap_err().contains("which the app has read for Results"));
        let dotted = format!("{}/./run01.census_summary.tsv", read.parent().unwrap().display());
        assert!(refuse(None, &dotted, &[]).is_err());
        #[cfg(unix)]
        {
            let link = tmp("link.tsv");
            std::fs::remove_file(&link).ok();
            std::os::unix::fs::symlink(&read, &link).unwrap();
            assert!(refuse(None, link.to_str().unwrap(), &[]).is_err());
            let hard = tmp("hard.tsv");
            std::fs::remove_file(&hard).ok();
            std::fs::hard_link(&read, &hard).unwrap();
            assert!(refuse(None, hard.to_str().unwrap(), &[]).is_err());
        }
        // A new name, or another existing file the app did not read, is fine.
        assert!(refuse(None, tmp("new.tsv").to_str().unwrap(), &[]).is_ok());
        let other = tmp("other.tsv");
        std::fs::write(&other, "x\n").unwrap();
        assert!(refuse(None, other.to_str().unwrap(), &[]).is_ok());
        // The page's own list refuses too.
        assert!(refuse(None, other.to_str().unwrap(), &[other.display().to_string()]).unwrap_err().contains("the Results page reads"));
    }

    #[test]
    fn the_files_of_a_recorded_run_are_its_input_outputs_and_file_arguments() {
        let input = tmp("a.mzML");
        let fasta = tmp("db.fasta");
        let out = tmp("a.tags.tsv");
        for f in [&input, &fasta, &out] {
            std::fs::write(f, "x").unwrap();
        }
        let rec: crate::history::RunRecord = serde_json::from_value(serde_json::json!({
            "id": "r", "input": input.display().to_string(), "outputs": [out.display().to_string()], "cwd": null,
            "argv": ["FASTag", "-in", input.display().to_string(), "-fasta", fasta.display().to_string(), "-out", out.display().to_string(), "-tag_length", "3"],
            "status": "ok", "exitCode": 0, "message": null, "start": 0, "end": 1, "cleanup": { "removed": [], "failed": [], "renamed": [] }
        }))
        .unwrap();
        let files = run_files(&rec);
        for f in [&input, &fasta, &out] {
            assert!(files.contains(f), "{} in {files:?}", f.display());
        }
        assert!(!files.iter().any(|p| p.ends_with("3")));
    }
}
