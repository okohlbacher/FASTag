//! Never replace (owner decision, 2026-11-29): every file the GUI exports or
//! saves at a name the user chose is a new file. A name that exists is
//! refused ("A file with this name exists. Choose another name."), whatever
//! the save dialog asked. The file is written to a part file of its own
//! beside the destination (created new, so never through an existing name
//! or link) and moved into place by a rename that does not replace: a file
//! that appears at the name between the check and the rename is refused too,
//! and the part file is removed. Nothing the export did not create is ever
//! removed or written.
//!
//! The rename: renamex_np(RENAME_EXCL) on macOS, renameat2(RENAME_NOREPLACE)
//! on Linux, MoveFileExW without MOVEFILE_REPLACE_EXISTING on Windows; where
//! the call is not there or the file system does not support it, link() and
//! unlink() of the part (link never replaces).

use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

/// What a refusal says.
pub const EXISTS: &str = "A file with this name exists. Choose another name.";

/// The refusal for @p dest when a file (or a link, or a folder) has that name.
pub fn refuse_existing(dest: &str) -> Result<(), String> {
    if std::fs::symlink_metadata(dest).is_ok() {
        return Err(format!("{EXISTS} ({dest})"));
    }
    Ok(())
}

/// A part file being written for a new file at @p dest (begin); commit moves
/// it into place without replacing, a drop without commit removes it.
pub struct NewFile {
    part: PathBuf,
    dest: PathBuf,
    done: bool,
}

/// Refuse @p dest if it exists, then create a part file of this writer's own
/// beside it (same folder, so the move is a rename). Returns it and its open file.
pub fn begin(dest: &str) -> Result<(NewFile, std::fs::File), String> {
    refuse_existing(dest)?;
    static SEQ: AtomicU64 = AtomicU64::new(0);
    let d = Path::new(dest);
    let dir = d.parent().filter(|p| !p.as_os_str().is_empty()).unwrap_or(Path::new("."));
    let nanos = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|t| t.as_nanos()).unwrap_or(0);
    // `.<name>.fastag-<pid>-<nanos>-<seq>.part`: hidden, named after its
    // destination (at most 64 characters of it, to stay under NAME_MAX).
    // At most 64 bytes of the name (NAME_MAX counts bytes), cut at a character.
    let name: String = d
        .file_name()
        .map(|n| n.to_string_lossy().chars().scan(0, |len, c| { *len += c.len_utf8(); (*len <= 64).then_some(c) }).collect())
        .unwrap_or_default();
    let part = dir.join(format!(".{name}.fastag-{}-{nanos}-{}.part", std::process::id(), SEQ.fetch_add(1, Ordering::Relaxed)));
    #[cfg(windows)]
    let open_at = verbatim(&part);
    #[cfg(not(windows))]
    let open_at = part.clone();
    let f = std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(&open_at)
        .map_err(|e| format!("cannot write {dest}: its temporary file {} could not be created: {e}", part.display()))?;
    Ok((NewFile { part, dest: d.to_path_buf(), done: false }, f))
}

impl NewFile {
    /// Move the part into place, never over a file that has the name by now.
    pub fn commit(mut self) -> Result<(), String> {
        let dest = self.dest.display().to_string();
        // On the disk before it has the name: a crash after the move never
        // leaves an empty file under it.
        #[cfg(windows)]
        let at = verbatim(&self.part);
        #[cfg(not(windows))]
        let at = self.part.clone();
        std::fs::OpenOptions::new().write(true).open(&at).and_then(|f| f.sync_all()).map_err(|e| format!("cannot write {dest}: {e}"))?;
        match rename_noreplace(&self.part, &self.dest) {
            Ok(()) => {
                self.done = true;
                Ok(())
            }
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => Err(format!("{EXISTS} ({dest})")),
            Err(e) => Err(format!("cannot write {dest}: {e}")),
        }
    }
}

impl Drop for NewFile {
    fn drop(&mut self) {
        if !self.done {
            let _ = std::fs::remove_file(&self.part);
        }
    }
}

/// The one way to write a file the user chose: a new file at @p dest, written
/// through @p write. Published for every writer (F1's preset save included).
pub fn write_new(dest: &str, write: impl FnOnce(&mut std::fs::File) -> Result<(), String>) -> Result<(), String> {
    let (new, mut f) = begin(dest)?;
    write(&mut f)?;
    std::io::Write::flush(&mut f).map_err(|e| format!("cannot write {dest}: {e}"))?;
    drop(f);
    new.commit()
}

/// Rename @p from to @p to unless @p to exists (ErrorKind::AlreadyExists).
fn rename_noreplace(from: &Path, to: &Path) -> std::io::Result<()> {
    match native_noreplace(from, to) {
        Some(Ok(())) => Ok(()),
        Some(Err(e)) if !unsupported(&e) => Err(e),
        // No such call, or not on this file system: link (never replaces), then unlink.
        _ => match link_noreplace(from, to) {
            Err(e) if unsupported(&e) || e.kind() == std::io::ErrorKind::PermissionDenied && std::fs::symlink_metadata(to).is_err() => copy_noreplace(from, to),
            r => r,
        },
    }
}

/// The last resort on a volume with neither a no-replace rename nor hard
/// links (exFAT on macOS, FUSE): @p to created new (O_EXCL: a file that
/// appears first wins and is never touched), the part copied into it, the
/// part removed. The documented trade-off (#174; gui/README "Exports on exFAT
/// and FUSE", Help faq-export-partial): a crash mid-copy leaves a partial file
/// at the new name, never an older file's loss, and Cancel does not stop it.
fn copy_noreplace(from: &Path, to: &Path) -> std::io::Result<()> {
    let mut out = std::fs::OpenOptions::new().write(true).create_new(true).open(to)?;
    let done = std::fs::File::open(from).and_then(|mut i| std::io::copy(&mut i, &mut out)).and_then(|_| out.sync_all());
    drop(out);
    if let Err(e) = done {
        // The file is this export's own: created above, so removed again.
        let _ = std::fs::remove_file(to);
        return Err(e);
    }
    let _ = std::fs::remove_file(from);
    Ok(())
}

/// The fallback: a hard link at @p to (refused if it exists), then the part removed.
fn link_noreplace(from: &Path, to: &Path) -> std::io::Result<()> {
    std::fs::hard_link(from, to)?;
    let _ = std::fs::remove_file(from);
    Ok(())
}

/// The call or the file system does not offer a rename that does not replace.
fn unsupported(e: &std::io::Error) -> bool {
    #[cfg(unix)]
    {
        // EOPNOTSUPP is ENOTSUP on Linux, its own value on macOS.
        e.raw_os_error().is_some_and(|c| [libc::EINVAL, libc::ENOSYS, libc::ENOTSUP, libc::EOPNOTSUPP].contains(&c))
    }
    #[cfg(not(unix))]
    {
        let _ = e;
        false
    }
}

#[cfg(any(target_os = "macos", target_os = "ios"))]
fn native_noreplace(from: &Path, to: &Path) -> Option<std::io::Result<()>> {
    use std::os::unix::ffi::OsStrExt;
    let (a, b) = (cstr(from.as_os_str().as_bytes())?, cstr(to.as_os_str().as_bytes())?);
    // SAFETY: two NUL-terminated paths.
    let r = unsafe { libc::renamex_np(a.as_ptr(), b.as_ptr(), libc::RENAME_EXCL) };
    Some(if r == 0 { Ok(()) } else { Err(std::io::Error::last_os_error()) })
}

#[cfg(any(target_os = "linux", target_os = "android"))]
fn native_noreplace(from: &Path, to: &Path) -> Option<std::io::Result<()>> {
    use std::os::unix::ffi::OsStrExt;
    let (a, b) = (cstr(from.as_os_str().as_bytes())?, cstr(to.as_os_str().as_bytes())?);
    // SAFETY: two NUL-terminated paths, relative to the working directory.
    // The raw system call, not glibc's wrapper (glibc 2.28 on): an older glibc
    // lacks the symbol, and an older kernel answers ENOSYS (the fallback).
    let r = unsafe { libc::syscall(libc::SYS_renameat2, libc::AT_FDCWD, a.as_ptr(), libc::AT_FDCWD, b.as_ptr(), libc::RENAME_NOREPLACE) };
    Some(if r == 0 { Ok(()) } else { Err(std::io::Error::last_os_error()) })
}

#[cfg(windows)]
fn native_noreplace(from: &Path, to: &Path) -> Option<std::io::Result<()>> {
    use std::os::windows::ffi::OsStrExt;
    use windows_sys::Win32::Storage::FileSystem::{MoveFileExW, MOVEFILE_WRITE_THROUGH};
    // Extended-length paths (\\?\), so a part name past MAX_PATH still moves.
    let w = |p: &Path| verbatim(p).as_os_str().encode_wide().chain(std::iter::once(0)).collect::<Vec<u16>>();
    let (a, b) = (w(from), w(to));
    // SAFETY: two NUL-terminated wide paths; no MOVEFILE_REPLACE_EXISTING, so
    // an existing destination fails with ERROR_ALREADY_EXISTS / ERROR_FILE_EXISTS.
    let ok = unsafe { MoveFileExW(a.as_ptr(), b.as_ptr(), MOVEFILE_WRITE_THROUGH) };
    Some(if ok != 0 {
        Ok(())
    } else {
        let e = std::io::Error::last_os_error();
        // 80 ERROR_FILE_EXISTS, 183 ERROR_ALREADY_EXISTS: std maps both to AlreadyExists.
        Err(e)
    })
}

/// @p p as an extended-length path: \\?\C:\… or \\?\UNC\server\share\…
#[cfg(windows)]
fn verbatim(p: &Path) -> PathBuf {
    let abs = std::path::absolute(p).unwrap_or_else(|_| p.to_path_buf());
    let s = abs.as_os_str().to_string_lossy().replace('/', "\\");
    if s.starts_with("\\\\?\\") {
        PathBuf::from(s)
    } else if let Some(unc) = s.strip_prefix("\\\\") {
        PathBuf::from(format!("\\\\?\\UNC\\{unc}"))
    } else {
        PathBuf::from(format!("\\\\?\\{s}"))
    }
}

#[cfg(not(any(target_os = "macos", target_os = "ios", target_os = "linux", target_os = "android", windows)))]
fn native_noreplace(_: &Path, _: &Path) -> Option<std::io::Result<()>> {
    None
}

#[cfg(unix)]
fn cstr(b: &[u8]) -> Option<std::ffi::CString> {
    std::ffi::CString::new(b).ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// @p name in a folder of its own (tests run in parallel; part counts are per folder).
    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("fastag-guard-{}-{name}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let p = d.join(name);
        std::fs::remove_file(&p).ok();
        p
    }

    fn parts(dir: &Path) -> usize {
        std::fs::read_dir(dir).unwrap().filter_map(|e| e.ok()).filter(|e| e.file_name().to_string_lossy().ends_with(".part")).count()
    }

    #[test]
    fn a_new_name_is_written_and_an_existing_one_refused() {
        let dest = tmp("new.tsv");
        let d = dest.to_str().unwrap();
        write_new(d, |f| std::io::Write::write_all(f, b"a\n").map_err(|e| e.to_string())).unwrap();
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "a\n");
        // The name exists now: refused, the file as it was, no part file left.
        let e = write_new(d, |f| std::io::Write::write_all(f, b"b\n").map_err(|e| e.to_string())).unwrap_err();
        assert!(e.starts_with(EXISTS), "{e}");
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "a\n");
        assert_eq!(parts(dest.parent().unwrap()), 0);
        // A link or a folder at the name is refused the same way.
        #[cfg(unix)]
        {
            let link = tmp("link.tsv");
            std::os::unix::fs::symlink(&dest, &link).unwrap();
            assert!(write_new(link.to_str().unwrap(), |_| Ok(())).unwrap_err().starts_with(EXISTS));
            let dangling = tmp("dangling.tsv");
            std::os::unix::fs::symlink(tmp("nowhere.tsv"), &dangling).unwrap();
            assert!(write_new(dangling.to_str().unwrap(), |_| Ok(())).unwrap_err().starts_with(EXISTS));
        }
        let dir = tmp("a-folder.tsv");
        std::fs::create_dir_all(&dir).unwrap();
        assert!(write_new(dir.to_str().unwrap(), |_| Ok(())).unwrap_err().starts_with(EXISTS));
    }

    #[test]
    fn a_long_multibyte_name_still_gets_a_part_file() {
        // 60 four-byte characters: a valid name of 244 bytes; its part name stays under 255.
        let dest = tmp("long").with_file_name(format!("{}.tsv", "\u{20BB7}".repeat(60)));
        std::fs::remove_file(&dest).ok();
        write_new(dest.to_str().unwrap(), |f| std::io::Write::write_all(f, b"x").map_err(|e| e.to_string())).unwrap();
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "x");
    }

    #[test]
    fn a_file_created_after_the_check_is_not_replaced() {
        let dest = tmp("race.tsv");
        let (new, f) = begin(dest.to_str().unwrap()).unwrap();
        drop(f);
        // Another program takes the name while the export writes.
        std::fs::write(&dest, "theirs\n").unwrap();
        let e = new.commit().unwrap_err();
        assert!(e.starts_with(EXISTS), "{e}");
        assert_eq!(std::fs::read_to_string(&dest).unwrap(), "theirs\n");
        assert_eq!(parts(dest.parent().unwrap()), 0);
    }

    #[test]
    fn the_part_file_is_removed_on_an_error_and_never_left_behind() {
        let dest = tmp("failed.tsv");
        let e = write_new(dest.to_str().unwrap(), |_| Err("boom".into())).unwrap_err();
        assert_eq!(e, "boom");
        assert!(std::fs::symlink_metadata(&dest).is_err());
        assert_eq!(parts(dest.parent().unwrap()), 0);
        // A folder that is not there: no part, a clear message.
        let e = write_new(tmp("no-such-dir").join("x.tsv").to_str().unwrap(), |_| Ok(())).unwrap_err();
        assert!(e.contains("could not be created"), "{e}");
    }

    #[test]
    fn every_platform_path_refuses_an_existing_name() {
        // The native call of this platform (renamex_np, renameat2 or MoveFileExW).
        let from = tmp("n-from.part");
        let to = tmp("n-to.tsv");
        std::fs::write(&from, "x").unwrap();
        std::fs::write(&to, "kept").unwrap();
        if let Some(r) = native_noreplace(&from, &to) {
            assert_eq!(r.unwrap_err().kind(), std::io::ErrorKind::AlreadyExists);
        }
        assert_eq!(std::fs::read_to_string(&to).unwrap(), "kept");
        // The link fallback (no native call, or a file system without one).
        assert_eq!(link_noreplace(&from, &to).unwrap_err().kind(), std::io::ErrorKind::AlreadyExists);
        assert_eq!(std::fs::read_to_string(&to).unwrap(), "kept");
        // The last resort (neither, as on exFAT): created new, so refused too.
        assert_eq!(copy_noreplace(&from, &to).unwrap_err().kind(), std::io::ErrorKind::AlreadyExists);
        assert_eq!(std::fs::read_to_string(&to).unwrap(), "kept");
        assert!(std::fs::symlink_metadata(&from).is_ok(), "the part stays for its owner to remove");
        let copied = tmp("n-copied.tsv");
        let from3 = tmp("n-from3.part");
        std::fs::write(&from3, "z").unwrap();
        copy_noreplace(&from3, &copied).unwrap();
        assert!(std::fs::symlink_metadata(&from3).is_err());
        assert_eq!(std::fs::read_to_string(&copied).unwrap(), "z");
        // And both move a part to a free name.
        let free = tmp("n-free.tsv");
        rename_noreplace(&from, &free).unwrap();
        assert!(std::fs::symlink_metadata(&from).is_err());
        assert_eq!(std::fs::read_to_string(&free).unwrap(), "x");
        let from2 = tmp("n-from2.part");
        std::fs::write(&from2, "y").unwrap();
        let free2 = tmp("n-free2.tsv");
        link_noreplace(&from2, &free2).unwrap();
        assert!(std::fs::symlink_metadata(&from2).is_err());
        assert_eq!(std::fs::read_to_string(&free2).unwrap(), "y");
    }
}
