// The app runs only with the FASTag CLI of exactly its own version (owner
// decision 19, 2026-11-30). Every place that starts the CLI asks gate()
// first: the start-up probe (fastag::probe), a run (fastag::launch: Run, a
// batch job, a History Re-run), the option listing behind the input checks
// (inspect::cached_capabilities: -probe_input, -data_paths), the Spectrum
// tab (spectrum.rs) and Export INI (ini.rs). A CLI of another version, or
// one whose version cannot be read, is refused with one message that names
// both versions and the fix.
//
// The version is read from `FASTag --version` ("FASTag 1.16.9 (OpenMS
// 3.5.0)"), and from a TOPP "Version:" banner when the program does not
// know --version, so an old program is still named by its version. The
// answer is kept per binary (key_of: path, size, mtime, and the file's
// identity: device, inode and ctime on Unix, creation time and a hash of
// its bytes on Windows): a binary replaced under the same name, or another
// FASTAG_BIN, is asked again.
//
// What "the same version" means (same_version): the two strings are equal
// once SemVer build metadata ("+...") is dropped. The x.y.z core must be
// equal, and so must a pre-release suffix when either has one: 1.16.9 and
// 1.16.9-dev do not match, 1.16.9-dev and 1.16.9-dev do. A local dev build
// of one commit has one version everywhere (CMakeLists.txt, Cargo.toml,
// tauri.conf.json and package.json are raised together; the test
// versions_of_app_and_cli_sources_agree holds them to it), so it always
// matches its own CLI.

use std::path::PathBuf;
use std::sync::Mutex;
use std::time::SystemTime;

use crate::fastag::Resolved;

/// The app's own version (gui/src-tauri/Cargo.toml).
pub const APP_VERSION: &str = env!("CARGO_PKG_VERSION");

/// @p a and @p b name the same release: equal without build metadata.
pub fn same_version(a: &str, b: &str) -> bool {
    let key = |v: &str| v.trim().split('+').next().unwrap_or("").to_string();
    let (a, b) = (key(a), key(b));
    !a.is_empty() && a == b
}

/// The version a CLI printed: "FASTag <version> (OpenMS <version>)", the
/// first line of `--version` on stdout (@p stdout), else, from a program
/// that does not know --version and prints its usage, the line that starts
/// with the TOPP banner's "Version: X" (in @p stdout or @p stderr). Only a
/// token that starts with a digit counts, and only those two line shapes.
pub fn parse_cli_version(stdout: &str, stderr: &str) -> Option<String> {
    let digit = |t: &str| t.chars().next().is_some_and(|c| c.is_ascii_digit());
    if let Some(first) = stdout.lines().map(str::trim).find(|l| !l.is_empty()) {
        let w: Vec<&str> = first.split_whitespace().collect();
        if w.len() >= 2 && w[0] == "FASTag" && digit(w[1]) && (w.len() == 2 || w[2].starts_with("(OpenMS")) {
            return Some(w[1].to_string());
        }
    }
    stdout.lines().chain(stderr.lines()).find_map(|l| {
        let tok: String = l.trim_start().strip_prefix("Version:")?.trim_start().chars().take_while(|c| !c.is_whitespace() && *c != ',').collect();
        digit(&tok).then_some(tok)
    })
}

/// What asking the CLI for its version gave.
#[derive(Clone, Debug, PartialEq)]
pub struct VersionRead {
    /// The version it printed, if any.
    pub version: Option<String>,
    /// It could not be started, or it crashed or timed out without printing
    /// a version: why, in words (the probe's "cannot run" detail).
    pub failure: Option<String>,
}

// Per binary: path, size, mtime and (Unix) the file's device, inode and
// status-change time, which no copy that keeps the mtime (cp -p, rsync -a,
// touch -r) keeps; on Windows its creation time. Only a version that was
// read is kept; a failure is asked again next time.
type Key = (PathBuf, Option<u64>, Option<SystemTime>, Option<(u64, u64, i64, i64)>);
static CACHE: Mutex<Option<(Key, VersionRead)>> = Mutex::new(None);

fn key_of(r: &Resolved) -> Key {
    let m = std::fs::metadata(&r.bin).ok();
    #[cfg(unix)]
    let id = m.as_ref().map(|m| {
        use std::os::unix::fs::MetadataExt;
        (m.dev(), m.ino(), m.ctime(), m.ctime_nsec())
    });
    // Windows keeps a file's creation time when it is written over, and a
    // copy can keep its mtime: the content itself is hashed (a few ms for
    // the CLI's executable).
    #[cfg(not(unix))]
    let id = m.as_ref().and_then(|m| m.created().ok()).and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()).map(|d| {
        (content_hash(&r.bin).unwrap_or(0), 0, d.as_secs() as i64, i64::from(d.subsec_nanos()))
    });
    (r.bin.clone(), m.as_ref().map(|m| m.len()), m.and_then(|m| m.modified().ok()), id)
}

/// A hash of the bytes of @p p (std's SipHash; no cryptographic claim:
/// it tells a replaced file from the one asked before).
#[cfg_attr(unix, allow(dead_code))]
fn content_hash(p: &std::path::Path) -> Option<u64> {
    use std::hash::Hasher;
    use std::io::Read;
    let mut f = std::fs::File::open(p).ok()?;
    let mut h = std::collections::hash_map::DefaultHasher::new();
    let mut buf = vec![0u8; 1 << 16];
    loop {
        let n = f.read(&mut buf).ok()?;
        if n == 0 {
            return Some(h.finish());
        }
        h.write(&buf[..n]);
    }
}

/// `@p r --version`, once per binary (see CACHE).
pub fn read(r: &Resolved) -> VersionRead {
    let key = key_of(r);
    if let Ok(g) = CACHE.lock() {
        if let Some((k, v)) = g.as_ref() {
            if *k == key {
                return v.clone();
            }
        }
    }
    let v = read_uncached(r);
    if v.version.is_some() {
        if let Ok(mut g) = CACHE.lock() {
            *g = Some((key, v.clone()));
        }
    }
    v
}

fn read_uncached(r: &Resolved) -> VersionRead {
    if r.source == "missing" {
        return VersionRead { version: None, failure: Some(format!("{} is missing", r.bin.display())) };
    }
    match crate::inspect::run_version(r) {
        Ok(b) => {
            let version = parse_cli_version(&b.stdout, &b.stderr);
            if version.is_some() {
                return VersionRead { version, failure: None };
            }
            if b.timed_out {
                return VersionRead { version: None, failure: Some("it did not answer within a minute".into()) };
            }
            match b.failure {
                Some(why) => {
                    let last = b.stderr.lines().chain(b.stdout.lines()).map(str::trim).rfind(|l| !l.is_empty()).unwrap_or("");
                    let last: String = last.chars().take(200).collect();
                    let failure = if last.is_empty() { why } else { format!("{why}: {last}") };
                    VersionRead { version: None, failure: Some(failure) }
                }
                // It ran and ended normally, but printed no version.
                None => VersionRead { version: None, failure: None },
            }
        }
        Err(e) => VersionRead { version: None, failure: Some(format!("cannot execute: {e}")) },
    }
}

/// Where the program was found, for the message.
fn found_at(r: &Resolved) -> String {
    let bin = r.bin.display();
    match r.source {
        "env" => format!("FASTAG_BIN={bin}"),
        "bundled" => format!("bundled with the app, {bin}"),
        "path" => format!("found on PATH, {bin}"),
        _ => bin.to_string(),
    }
}

/// How to get the program of the app's version.
fn fix_for(r: &Resolved) -> String {
    match r.source {
        "env" => format!("Use the program that came with the app (remove FASTAG_BIN), or set FASTAG_BIN to a FASTag program of version {APP_VERSION}."),
        "bundled" => "Install the app again from the release page.".to_string(),
        _ => format!("Use the program that came with the app, or set FASTAG_BIN to a FASTag program of version {APP_VERSION}."),
    }
}

/// The refusal for @p read of @p r, or None when the versions match. A
/// program that could not be started at all is not a version question
/// (None too): the probe reports it as "cannot run", and a run as a start
/// failure.
pub fn refusal(r: &Resolved, read: &VersionRead) -> Option<String> {
    match &read.version {
        Some(v) if same_version(v, APP_VERSION) => None,
        Some(v) => Some(format!(
            "This app is FASTag {APP_VERSION}; the FASTag program it found is {v} ({}). It runs only with the program of its own version. {}",
            found_at(r),
            fix_for(r)
        )),
        None if read.failure.is_some() => None,
        None => Some(format!(
            "This app is FASTag {APP_VERSION}; the FASTag program it found ({}) does not say which version it is. It runs only with the program of its own version. {}",
            found_at(r),
            fix_for(r)
        )),
    }
}

/// Ok when @p r is the CLI of the app's version; else why not, as the
/// message to show. A program that cannot be started is refused too (with
/// why), so no caller starts it.
pub fn gate(r: &Resolved) -> Result<(), String> {
    let v = read(r);
    if let Some(m) = refusal(r, &v) {
        return Err(m);
    }
    match v.failure {
        Some(why) => Err(format!("The FASTag program ({}) cannot run: {why}.", found_at(r))),
        None => Ok(()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn at(source: &'static str, bin: &str) -> Resolved {
        Resolved { bin: PathBuf::from(bin), data: None, taxonomy: None, source }
    }

    #[test]
    fn same_version_compares_core_and_suffix_but_not_build_metadata() {
        assert!(same_version("1.16.9", "1.16.9"));
        assert!(same_version("1.16.9", " 1.16.9\n"));
        assert!(same_version("1.16.9+abc123", "1.16.9"));
        assert!(same_version("1.16.9-dev", "1.16.9-dev+g1234"));
        // Older, newer, another suffix, or a suffix on one side only.
        assert!(!same_version("1.16.9", "1.16.6"));
        assert!(!same_version("1.16.9", "1.17.0"));
        assert!(!same_version("1.16.9", "1.16.10"));
        assert!(!same_version("1.16.9", "1.16.9-dev"));
        assert!(!same_version("1.16.9-dev", "1.16.9-rc1"));
        assert!(!same_version("", ""));
    }

    #[test]
    fn the_version_is_read_from_version_or_from_the_banner() {
        assert_eq!(parse_cli_version("FASTag 1.16.9 (OpenMS 3.5.0)\n", "").as_deref(), Some("1.16.9"));
        assert_eq!(
            parse_cli_version("FASTag 1.16.9 (OpenMS 3.5.0)\nThermo .raw input: Copyright 2025 Thermo Fisher\n", "OpenBLAS warning\n").as_deref(),
            Some("1.16.9")
        );
        assert_eq!(parse_cli_version("FASTag 1.16.9-dev (OpenMS 3.6.0-pre)", "").as_deref(), Some("1.16.9-dev"));
        // An older program without --version prints its usage with the banner.
        assert_eq!(parse_cli_version("", "FASTag -- tagger\nVersion: 1.11.0 Jul 23 2026, 10:00:00\n").as_deref(), Some("1.11.0"));
        assert_eq!(parse_cli_version("FASTag -- stub for the GUI tests\n", ""), None);
        assert_eq!(parse_cli_version("", ""), None);
        assert_eq!(parse_cli_version("dyld: Library not loaded", ""), None);
        // Only the first line, in the CLI's shape: a wrapper's own line does not count.
        assert_eq!(parse_cli_version("FASTag 1.16.9 starting\nFASTag 1.15.0 (OpenMS 3.5.0)\n", ""), None);
        assert_eq!(parse_cli_version("wrapper\nFASTag 1.16.9 (OpenMS 3.5.0)\n", ""), None);
        // "Version:" counts only at the start of a line.
        assert_eq!(parse_cli_version("", "the Version: 1.16.9 of something\n"), None);
    }

    #[test]
    fn a_mismatch_names_both_versions_and_the_fix() {
        let env = at("env", "/opt/fastag/bin/FASTag");
        let older = VersionRead { version: Some("1.16.6".into()), failure: None };
        let m = refusal(&env, &older).expect("refused");
        assert!(m.starts_with(&format!("This app is FASTag {APP_VERSION}; the FASTag program it found is 1.16.6 (FASTAG_BIN=/opt/fastag/bin/FASTag).")), "{m}");
        assert!(m.contains(&format!("set FASTAG_BIN to a FASTag program of version {APP_VERSION}")), "{m}");
        // No CLI option is named in the message.
        assert!(!m.split_whitespace().any(|w| w.starts_with('-')), "{m}");
        let newer = VersionRead { version: Some("99.0.0".into()), failure: None };
        assert!(refusal(&env, &newer).unwrap().contains("is 99.0.0 (FASTAG_BIN="));
        let dev = VersionRead { version: Some(format!("{APP_VERSION}-dev")), failure: None };
        assert!(refusal(&env, &dev).unwrap().contains(&format!("is {APP_VERSION}-dev")));
        // The bundled program of another version: a broken install.
        let bundled = refusal(&at("bundled", "/App/FASTag"), &older).unwrap();
        assert!(bundled.contains("(bundled with the app, /App/FASTag)") && bundled.ends_with("Install the app again from the release page."), "{bundled}");
        // The same version passes, also with build metadata.
        assert_eq!(refusal(&env, &VersionRead { version: Some(APP_VERSION.into()), failure: None }), None);
        assert_eq!(refusal(&env, &VersionRead { version: Some(format!("{APP_VERSION}+local")), failure: None }), None);
    }

    #[test]
    fn an_unreadable_version_is_refused_and_a_program_that_cannot_run_is_a_start_failure() {
        let env = at("env", "/x/FASTag");
        let silent = VersionRead { version: None, failure: None };
        let m = refusal(&env, &silent).expect("refused");
        assert!(m.contains("(FASTAG_BIN=/x/FASTag) does not say which version it is"), "{m}");
        let crashed = VersionRead { version: None, failure: Some("killed by signal 6 (SIGABRT)".into()) };
        assert_eq!(refusal(&env, &crashed), None);
    }

    #[cfg(unix)]
    #[test]
    fn gate_asks_the_program_and_refuses_another_version() {
        use std::os::unix::fs::PermissionsExt;
        let d = std::env::temp_dir().join(format!("fastag-version-gate-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let script = |name: &str, body: &str| {
            let p = d.join(name);
            std::fs::write(&p, format!("#!/bin/sh\n{body}\n")).unwrap();
            std::fs::set_permissions(&p, std::fs::Permissions::from_mode(0o755)).unwrap();
            at("env", p.to_str().unwrap())
        };
        let same = script("same", &format!("echo 'FASTag {APP_VERSION} (OpenMS 3.5.0)'"));
        assert_eq!(gate(&same), Ok(()));
        let older = script("older", "echo 'FASTag 1.16.6 (OpenMS 3.5.0)'");
        assert!(gate(&older).unwrap_err().contains("the FASTag program it found is 1.16.6"));
        let old_banner = script("banner", "echo 'Unknown option --version' >&2; echo 'Version: 1.11.0 Jul' >&2; exit 1");
        assert!(gate(&old_banner).unwrap_err().contains("is 1.11.0"));
        let silent = script("silent", "echo hello");
        assert!(gate(&silent).unwrap_err().contains("does not say which version it is"));
        let crash = script("crash", "echo 'dyld: Library not loaded' >&2; kill -ABRT $$");
        let e = gate(&crash).unwrap_err();
        assert!(e.contains("cannot run") && e.contains("SIGABRT") && e.contains("dyld"), "{e}");
        // A copy that keeps size and mtime (cp -p) over a matching program
        // is asked again: the cached match does not carry over.
        let swap = script("swap", &format!("echo 'FASTag {APP_VERSION} (OpenMS 3.5.0)'"));
        assert_eq!(gate(&swap), Ok(()));
        let old_body = format!("#!/bin/sh\necho 'FASTag {:width$} (OpenMS 3.5.0)'\n", "1.0.0", width = APP_VERSION.len());
        assert_eq!(old_body.len() as u64, std::fs::metadata(&swap.bin).unwrap().len());
        let mtime = std::fs::metadata(&swap.bin).unwrap().modified().unwrap();
        std::thread::sleep(std::time::Duration::from_millis(20));
        std::fs::write(&swap.bin, old_body).unwrap();
        std::fs::File::options().write(true).open(&swap.bin).unwrap().set_modified(mtime).unwrap();
        assert_eq!(std::fs::metadata(&swap.bin).unwrap().modified().unwrap(), mtime);
        assert!(gate(&swap).unwrap_err().contains("the FASTag program it found is 1.0.0"));
        // The stub the app-level tests run reports the app's version.
        let stub = at("env", concat!(env!("CARGO_MANIFEST_DIR"), "/../testing/stub-fastag/FASTag"));
        assert_eq!(gate(&stub), Ok(()));
        let stub_111 = at("env", concat!(env!("CARGO_MANIFEST_DIR"), "/../testing/stub-fastag-1.11/FASTag"));
        assert!(gate(&stub_111).unwrap_err().contains("is 1.11.0"));
        let _ = std::fs::remove_dir_all(&d);
    }

    /// The gate compares the app's Cargo version with the CLI's
    /// (project(FASTag VERSION) in CMakeLists.txt): every version string of
    /// one commit is the same, so a build of one commit matches itself.
    #[test]
    fn versions_of_app_and_cli_sources_agree() {
        let root = concat!(env!("CARGO_MANIFEST_DIR"), "/../..");
        let cmake = std::fs::read_to_string(format!("{root}/CMakeLists.txt")).unwrap();
        let cli = cmake.split("project(FASTag VERSION ").nth(1).and_then(|s| s.split_whitespace().next()).unwrap();
        assert_eq!(cli, APP_VERSION, "CMakeLists.txt vs Cargo.toml");
        let conf: serde_json::Value = serde_json::from_str(include_str!("../tauri.conf.json")).unwrap();
        assert_eq!(conf["version"], APP_VERSION, "tauri.conf.json vs Cargo.toml");
        let pkg: serde_json::Value = serde_json::from_str(include_str!("../../package.json")).unwrap();
        assert_eq!(pkg["version"], APP_VERSION, "package.json vs Cargo.toml");
    }
}
