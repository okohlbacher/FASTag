// Read a digest, label, mass-gap or species report (-digest_out, -label_out,
// -massgap_out, -species_out), or one of the P4c wide tables (-recon_out,
// -delta_out, -recon_id_out, -glyco_out). The frontend parses them
// (digestReport.ts, results/species.ts, results/tables.ts). A file the run
// did not write is not an error.

use std::io::{ErrorKind, Read};

// The long-form reports are a few thousand rows at most; the wide tables
// are larger: -glyco_out has a row per MS2 spectrum (about 100 B, so 50 MB
// for a 500k-spectrum Astral or timsTOF run), and a proteome-scale
// -recon_out a row per placement. Parsing 50 MB took 0.2 s and about 100 MB
// of heap in V8 (gui/README.md, "Large tables"); above this cap the table
// opens only in a spreadsheet.
const MAX_BYTES: u64 = 128 << 20;
// The batch summary the app writes (a row per batch job).
const SUMMARY_MAX_BYTES: u64 = MAX_BYTES;
/// What report_head reads: enough for the header line of a wide table and
/// the first lines of an mzTab or XML file (results/reports.ts sniffPath).
pub(crate) const HEAD_BYTES: u64 = 64 << 10;
/// The start of read_report's error for a file over MAX_BYTES: the
/// renderer tells it from a read failure by it (results/useTable.ts) and
/// keeps an identifications mzTab listed as a file with Open and Reveal.
pub(crate) const TOO_LARGE_PREFIX: &str = "too large to show";

pub(crate) fn read_report(path: &str) -> Result<Option<String>, String> {
    if path.trim().is_empty() {
        return Ok(None);
    }
    let meta = match std::fs::metadata(path) {
        Ok(m) => m,
        Err(e) if e.kind() == ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(format!("{path}: {e}")),
    };
    if !meta.is_file() {
        return Err(format!("{path} is not a file"));
    }
    if meta.len() > MAX_BYTES {
        return Err(format!(
            "{TOO_LARGE_PREFIX}: {path} is {} MB (the limit is {} MB); open it in a spreadsheet or an identification tool",
            meta.len() >> 20,
            MAX_BYTES >> 20
        ));
    }
    // Lossy: a Windows build writes the input's basename in the ANSI code
    // page, and one non-UTF-8 byte must not hide the whole report.
    std::fs::read(path)
        .map(|b| Some(String::from_utf8_lossy(&b).into_owned()))
        .map_err(|e| format!("{path}: {e}"))
}

/// Whether @p path names an mzQC file (".mzQC" in any case, as the CLI's
/// -qc_out tells the format by it).
pub(crate) fn is_mzqc(path: &str) -> bool {
    path.len() >= 5 && path.is_char_boundary(path.len() - 5) && path[path.len() - 5..].eq_ignore_ascii_case(".mzqc")
}

/// A run QC report the run wrote as mzQC (-qc_out <name>.mzQC), as the
/// -qc_out TSV rows its metrics give back: the CLI of the app's own version
/// reads it (`-qc_read`, inspect::qc_read_with), so the app has no mzQC parser
/// of its own. A missing file is not an error (as for every report).
pub(crate) fn read_mzqc_report(r: &crate::fastag::Resolved, path: &str) -> Result<Option<String>, String> {
    match std::fs::metadata(path) {
        Ok(m) if m.is_file() => {}
        Ok(_) => return Err(format!("{path} is not a file")),
        Err(e) if e.kind() == ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(format!("{path}: {e}")),
    }
    // Only the CLI of the app's own version is asked (decision 19).
    crate::cli_version::gate(r)?;
    let caps = crate::inspect::cached_capabilities(r);
    crate::inspect::qc_read_with(r, &caps.options, path, crate::inspect::QC_READ_TIMEOUT).map(Some)
}

/// A report's text (read_report); a run QC report in mzQC as the TSV the
/// CLI reads it into (read_mzqc_report), so every view that reads the QC
/// report (Overview tiles, Run QC page, batch summary) works for both.
#[tauri::command]
pub async fn report_text(app: tauri::AppHandle, path: String) -> Result<Option<String>, String> {
    if !is_mzqc(&path) {
        return read_report(&path);
    }
    tauri::async_runtime::spawn_blocking(move || read_mzqc_report(&crate::fastag::resolve_binary(&app), &path))
        .await
        .unwrap_or_else(|e| Err(format!("failed: {e}")))
}

/// The first HEAD_BYTES of @p path (lossy UTF-8; a character cut at the end
/// reads as U+FFFD): what a file holds, told without reading it whole.
pub(crate) fn read_head(path: &str) -> Result<Option<String>, String> {
    if path.trim().is_empty() {
        return Ok(None);
    }
    let meta = match std::fs::metadata(path) {
        Ok(m) => m,
        Err(e) if e.kind() == ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(format!("{path}: {e}")),
    };
    if !meta.is_file() {
        return Err(format!("{path} is not a file"));
    }
    let mut buf = Vec::new();
    std::fs::File::open(path)
        .and_then(|f| f.take(HEAD_BYTES).read_to_end(&mut buf))
        .map_err(|e| format!("{path}: {e}"))?;
    Ok(Some(String::from_utf8_lossy(&buf).into_owned()))
}

#[tauri::command]
pub fn report_head(path: String) -> Result<Option<String>, String> {
    read_head(&path)
}

/// Write the batch summary TSV (P2b), or a table the app exports (the
/// residue matrix: .tsv or .csv), to @p dest, a file the user chose:
/// as a new file (guard.rs write_new: never over an existing name; a part
/// file of its own, moved into place when complete, so a failed write
/// leaves nothing under the chosen name).
///
/// @p protect: kept for its callers (the corrections export passes the
/// loaded SDRF); never-replace covers it, since every such file exists.
pub(crate) fn write_summary(dest: &str, text: &str, protect: &[String]) -> Result<(), String> {
    let lower = dest.to_ascii_lowercase();
    if !(lower.ends_with(".tsv") || lower.ends_with(".csv")) {
        return Err(format!("the summary is a .tsv or .csv file, not {dest:?}"));
    }
    if text.len() as u64 > SUMMARY_MAX_BYTES {
        return Err(format!("the summary is {} MB, too large", text.len() >> 20));
    }
    // Never replace (guard.rs): a name that exists (the loaded SDRF, a
    // folder, a link) is refused with one sentence; @p protect is kept for
    // its callers and is covered by it.
    let _ = protect;
    crate::guard::write_new(dest, |f| std::io::Write::write_all(f, text.as_bytes()).map_err(|e| format!("cannot write {dest}: {e}")))
}

/// Whether @p a and @p b name the same file: the same path, or (both
/// existing) the same file on disk, by device and inode on Unix and by the
/// canonical path elsewhere (which resolves case and links on Windows).
pub(crate) fn same_file(a: &str, b: &str) -> bool {
    if a == b {
        return true;
    }
    #[cfg(unix)]
    {
        use std::os::unix::fs::MetadataExt;
        if let (Ok(x), Ok(y)) = (std::fs::metadata(a), std::fs::metadata(b)) {
            return x.dev() == y.dev() && x.ino() == y.ino();
        }
    }
    #[cfg(not(unix))]
    {
        if let (Ok(x), Ok(y)) = (std::fs::canonicalize(a), std::fs::canonicalize(b)) {
            return x == y;
        }
    }
    false
}

#[tauri::command]
pub fn summary_write(dest: String, text: String, protect: Option<Vec<String>>) -> Result<(), String> {
    write_summary(&dest, &text, protect.as_deref().unwrap_or(&[]))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(name: &str) -> std::path::PathBuf {
        std::env::temp_dir().join(format!("fastag-report-{}-{}", std::process::id(), name))
    }

    #[test]
    fn missing_or_empty_path_is_none() {
        assert_eq!(read_report("").unwrap(), None);
        assert_eq!(read_report("/nonexistent/fastag/r.tsv").unwrap(), None);
    }

    #[test]
    fn directory_is_an_error() {
        assert!(read_report(std::env::temp_dir().to_str().unwrap()).is_err());
    }

    #[test]
    fn reads_text() {
        let f = tmp("ok.tsv");
        std::fs::write(&f, "section\tkey\tvalue\tn\tdescription\n").unwrap();
        assert_eq!(read_report(f.to_str().unwrap()).unwrap().unwrap(), "section\tkey\tvalue\tn\tdescription\n");
        std::fs::remove_file(&f).ok();
    }

    /// A part file of a write to @p f left beside it (guard.rs names them `.<name>.fastag-….part`).
    fn parts_beside(f: &std::path::Path) -> bool {
        let lead = format!(".{}.", f.file_name().unwrap().to_string_lossy());
        std::fs::read_dir(f.parent().unwrap()).map(|d| d.flatten().any(|e| { let n = e.file_name().to_string_lossy().into_owned(); n.starts_with(&lead) && n.ends_with(".part") })).unwrap_or(false)
    }

    // The batch summary TSV (P2b): written whole or not at all.
    #[test]
    fn summary_is_written_through_a_part_file() {
        let f = tmp("summary.tsv");
        // Never replace: an existing file keeps its content.
        std::fs::write(&f, "old\n").unwrap();
        assert!(write_summary(f.to_str().unwrap(), "x\n", &[]).unwrap_err().starts_with(crate::guard::EXISTS));
        assert_eq!(std::fs::read_to_string(&f).unwrap(), "old\n");
        std::fs::remove_file(&f).unwrap();
        write_summary(f.to_str().unwrap(), "file\tstatus\na.mzML\tdone\n", &[]).unwrap();
        assert_eq!(std::fs::read_to_string(&f).unwrap(), "file\tstatus\na.mzML\tdone\n");
        assert!(!parts_beside(&f));
        std::fs::remove_file(&f).ok();
    }

    #[test]
    fn summary_needs_a_tsv_name_and_a_writable_folder() {
        let e = write_summary(tmp("summary.txt").to_str().unwrap(), "x\n", &[]).unwrap_err();
        assert!(e.contains(".tsv"), "{e}");
        // A CSV export (the residue matrix) is written the same way.
        let c = tmp("matrix.CSV");
        write_summary(c.to_str().unwrap(), "delta,name\n", &[]).unwrap();
        assert_eq!(std::fs::read_to_string(&c).unwrap(), "delta,name\n");
        std::fs::remove_file(&c).ok();
        let e = write_summary("", "x\n", &[]).unwrap_err();
        assert!(e.contains(".tsv"), "{e}");
        let missing = std::env::temp_dir().join("fastag-no-such-dir").join("s.tsv");
        let e = write_summary(missing.to_str().unwrap(), "x\n", &[]).unwrap_err();
        assert!(e.contains("cannot write"), "{e}");
        assert!(!parts_beside(&missing));
        // Not over a folder of that name.
        let d = tmp("dir.tsv");
        std::fs::create_dir_all(&d).unwrap();
        assert!(write_summary(d.to_str().unwrap(), "x\n", &[]).is_err());
        assert!(d.is_dir());
        std::fs::remove_dir_all(&d).ok();
        let e = write_summary(tmp("huge.tsv").to_str().unwrap(), &"x".repeat(SUMMARY_MAX_BYTES as usize + 1), &[]).unwrap_err();
        assert!(e.contains("too large"), "{e}");
    }

    // P4c: a wide table is told by its head, never read whole for that.
    #[test]
    fn the_head_is_the_first_64_kib_or_the_whole_small_file() {
        assert_eq!(read_head("").unwrap(), None);
        assert_eq!(read_head("/nonexistent/fastag/r.tsv").unwrap(), None);
        assert!(read_head(std::env::temp_dir().to_str().unwrap()).is_err());
        let f = tmp("head.tsv");
        std::fs::write(&f, "delta\tspectra\ttop_interps\n").unwrap();
        assert_eq!(read_head(f.to_str().unwrap()).unwrap().unwrap(), "delta\tspectra\ttop_interps\n");
        let big = format!("spectrum\tn_oxonium\n{}", "scan=1\t3\n".repeat(20_000));
        std::fs::write(&f, &big).unwrap();
        let h = read_head(f.to_str().unwrap()).unwrap().unwrap();
        assert_eq!(h.len() as u64, HEAD_BYTES);
        assert!(big.starts_with(&h));
        std::fs::remove_file(&f).ok();
    }

    // Successor of species.rs non_utf8_name_does_not_hide_the_report (P4:
    // the species TSV is parsed in TS): a Latin-1 byte becomes U+FFFD and
    // the rest of the report is still read.
    #[test]
    fn a_non_utf8_byte_does_not_hide_the_report() {
        let f = tmp("latin1.tsv");
        std::fs::write(&f, b"rank\ttaxid\tname\tobserved\ngenus\t1\tCaf\xE9ella\t5\n").unwrap();
        let t = read_report(f.to_str().unwrap()).unwrap().expect("report despite a non-UTF-8 byte");
        assert_eq!(t, "rank\ttaxid\tname\tobserved\ngenus\t1\tCaf\u{FFFD}ella\t5\n");
        std::fs::remove_file(&f).ok();
    }

    #[test]
    fn oversized_file_is_an_error() {
        let f = tmp("big.tsv");
        let fh = std::fs::File::create(&f).unwrap();
        fh.set_len(MAX_BYTES + 1).unwrap();
        let e = read_report(f.to_str().unwrap()).unwrap_err();
        assert!(e.starts_with(TOO_LARGE_PREFIX), "{e}");
        assert!(e.contains("the limit is 128 MB"), "{e}");
        std::fs::remove_file(&f).ok();
    }

    // The corrections export (P4) never replaces the loaded SDRF: not by its
    // path, and not through another spelling of the same file.
    #[test]
    fn summary_never_replaces_a_protected_file() {
        let sdrf = tmp("project.sdrf.tsv");
        std::fs::write(&sdrf, b"\xef\xbb\xbfsource name\r\ns1\r\n").unwrap();
        let before = std::fs::read(&sdrf).unwrap();
        let p = sdrf.to_str().unwrap().to_string();
        let e = write_summary(&p, "data_file\n", std::slice::from_ref(&p)).unwrap_err();
        assert!(e.starts_with(crate::guard::EXISTS), "{e}");
        // The same file by another path (a "." segment).
        let dir = sdrf.parent().unwrap();
        let other = format!("{}/./{}", dir.display(), sdrf.file_name().unwrap().to_str().unwrap());
        let e = write_summary(&other, "data_file\n", std::slice::from_ref(&p)).unwrap_err();
        assert!(e.starts_with(crate::guard::EXISTS), "{e}");
        #[cfg(unix)]
        {
            let link = tmp("link.sdrf.tsv");
            std::fs::remove_file(&link).ok();
            std::os::unix::fs::symlink(&sdrf, &link).unwrap();
            assert!(write_summary(link.to_str().unwrap(), "data_file\n", std::slice::from_ref(&p)).is_err());
            std::fs::remove_file(&link).ok();
        }
        assert_eq!(std::fs::read(&sdrf).unwrap(), before);
        assert!(!parts_beside(std::path::Path::new(&p)));
        // Another file in the same folder is written.
        let out = tmp("project.corrections.tsv");
        write_summary(out.to_str().unwrap(), "data_file\n", std::slice::from_ref(&p)).unwrap();
        assert_eq!(std::fs::read_to_string(&out).unwrap(), "data_file\n");
        std::fs::remove_file(&out).ok();
        std::fs::remove_file(&sdrf).ok();
    }

    #[test]
    fn mzqc_is_told_by_its_extension() {
        assert!(is_mzqc("/d/run.mzQC") && is_mzqc("/d/RUN.MZQC") && is_mzqc("a.mzqc"));
        assert!(!is_mzqc("/d/run.qc.tsv") && !is_mzqc("/d/run.mzQC.tsv") && !is_mzqc("mzQC") && !is_mzqc(""));
        assert!(!is_mzqc("/d/\u{e9}.tsv"));
    }

    /// A FASTag stub of the app's version: --helphelp lists -qc_read (when @p with_flag), -qc_read prints a TSV
    /// for a file whose first line is "ok", else fails with the CLI's kind of message.
    #[cfg(unix)]
    fn stub(dir: &std::path::Path, with_flag: bool) -> crate::fastag::Resolved {
        use std::os::unix::fs::PermissionsExt;
        std::fs::create_dir_all(dir).unwrap();
        let bin = dir.join("FASTag");
        let flag = if with_flag { "  -qc_read <file>                  Print the run QC of this mzQC file\n" } else { "" };
        let script = format!(
            "#!/bin/sh\ncase \"$1\" in\n--version) echo 'FASTag {v} (OpenMS stub)'; exit 0;;\n--helphelp) printf 'FASTag -- stub\\nVersion: {v}\\n\\nOptions:\\n  -in <file>                       Input\\n{flag}'; exit 0;;\n-qc_read) if [ \"$(head -1 \"$2\")\" = ok ]; then printf 'section\\tkey\\tvalue\\tn\\tdescription\\nqc\\tcount_ms2\\t139\\t-\\tSpectra of MS level 2 (MS:4000060).\\n'; exit 0; fi; echo \"-qc_read: $2: not a valid mzQC 1.0 file: Invalid JSON\" >&2; echo 'FASTag took 0.00 s (wall)' >&2; exit 3;;\nesac\nexit 1\n",
            v = crate::cli_version::APP_VERSION
        );
        std::fs::write(&bin, script).unwrap();
        std::fs::set_permissions(&bin, std::fs::Permissions::from_mode(0o755)).unwrap();
        crate::fastag::Resolved { bin, data: None, taxonomy: None, source: "env" }
    }

    #[cfg(unix)]
    #[test]
    fn an_mzqc_report_is_read_by_the_cli() {
        let d = tmp("mzqc");
        let r = stub(&d.join("with"), true);
        let good = d.join("run.mzQC");
        std::fs::write(&good, "ok\n").unwrap();
        let t = read_mzqc_report(&r, good.to_str().unwrap()).unwrap().unwrap();
        assert!(t.starts_with("section\tkey\tvalue\tn\tdescription\n"), "{t}");
        assert!(t.contains("\tcount_ms2\t139\t"), "{t}");
        // The CLI's refusal is the error, not its timing line.
        let bad = d.join("bad.mzQC");
        std::fs::write(&bad, "{\n").unwrap();
        let e = read_mzqc_report(&r, bad.to_str().unwrap()).unwrap_err();
        assert!(e.contains("not a valid mzQC 1.0 file") && !e.contains("took"), "{e}");
        // Missing: none, as every report; a folder: an error.
        assert_eq!(read_mzqc_report(&r, d.join("gone.mzQC").to_str().unwrap()).unwrap(), None);
        std::fs::create_dir_all(d.join("dir.mzQC")).unwrap();
        assert!(read_mzqc_report(&r, d.join("dir.mzQC").to_str().unwrap()).unwrap_err().contains("not a file"));
        // A CLI without -qc_read says so.
        let old = stub(&d.join("without"), false);
        assert!(read_mzqc_report(&old, good.to_str().unwrap()).unwrap_err().contains("no -qc_read"));
        let _ = std::fs::remove_dir_all(&d);
    }
}
