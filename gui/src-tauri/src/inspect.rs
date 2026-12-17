// The inspector's two backend commands (GUI-DESIGN 3 S1 and 6.7, P2b):
//
// - cli_capabilities: the options the CLI's `--helphelp` lists (the
//   metadata probe, the acquisition check). Only the CLI of the app's own
//   version is asked (decision 19, cli_version.rs); another one lists none.
// - probe_input: `FASTag -probe_input <file>`, the metadata probe whose JSON
//   lines the renderer parses (src/inspector/probe.ts has the contract). It
//   runs only when --helphelp lists -probe_input; with a CLI that lacks the
//   flag it refuses, and the inspector shows "not checked".
//
// The GUI reads no spectra file itself: no mzML, mzPeak or MGF reader is
// added here. Both commands spawn the CLI with an argv array (no shell),
// with the same environment a run gets, through lifetime::spawn_cli (the
// spawner thread; on Windows a job of its own) like every CLI child.

use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant, SystemTime};

use serde::Serialize;
use tauri::AppHandle;

use crate::fastag::{no_console_window, cli_env, resolve_binary, Resolved};
use crate::lifetime;

/// How long a probe may take: it reads metadata only (the 1.12 acquisition
/// probe reads at most 10 x 4000 spectrum heads), so a minute means a hung
/// or a cold network share; the run itself then shows what is wrong.
pub const PROBE_TIMEOUT: Duration = Duration::from_secs(60);
/// The probe prints a handful of JSON lines; more than this is not a probe.
pub const PROBE_MAX_BYTES: usize = 1 << 20;
const HELP_TIMEOUT: Duration = Duration::from_secs(60);

#[derive(Serialize, Clone, Debug, PartialEq)]
pub struct Capabilities {
    // The option names --helphelp lists, without the leading dash.
    pub options: Vec<String>,
    // --helphelp ran and listed options.
    pub ok: bool,
    pub detail: String,
}

#[derive(Serialize, Clone, Debug, PartialEq)]
pub struct ProbeRun {
    // The CLI has -probe_input; false: nothing was run.
    pub supported: bool,
    // Exited 0 within the timeout.
    pub ok: bool,
    pub code: Option<i32>,
    pub timed_out: bool,
    // The JSON lines, for probe.ts (cut at PROBE_MAX_BYTES).
    pub stdout: String,
    // The last stderr line: why a probe failed.
    pub reason: Option<String>,
}

/// The option names of a TOPP `--help`/`--helphelp` text: the lines indented
/// by exactly two spaces that start with one dash ("  -probe_input <file>").
/// Continuation lines are indented deeper, the common TOPP flags have two
/// dashes, and neither is an option of the tool.
pub fn parse_options(text: &str) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    for line in text.lines() {
        let Some(rest) = line.strip_prefix("  -") else { continue };
        if rest.starts_with('-') || rest.starts_with(' ') {
            continue;
        }
        let name: String = rest.chars().take_while(|c| c.is_ascii_alphanumeric() || *c == '_' || *c == ':').collect();
        if !name.is_empty() && !out.contains(&name) {
            out.push(name);
        }
    }
    out
}

/// The argv of a probe of @p input (and @p fasta), or why there is none:
/// the CLI lacks -probe_input, or the path is not an absolute file path (the
/// renderer passes picked paths; a relative or dash-led one is refused so it
/// can never read as an option).
pub fn probe_args(options: &[String], input: &str, fasta: Option<&str>) -> Result<Vec<String>, String> {
    if !options.iter().any(|o| o == "probe_input") {
        return Err("this FASTag has no -probe_input".into());
    }
    let abs = |p: &str| Path::new(p).is_absolute() && !p.starts_with('-');
    if !abs(input) {
        return Err(format!("not an absolute path: {input}"));
    }
    let mut a = vec!["-probe_input".to_string(), input.to_string()];
    if let Some(f) = fasta.filter(|f| !f.is_empty()) {
        if !abs(f) {
            return Err(format!("not an absolute path: {f}"));
        }
        if options.iter().any(|o| o == "fasta") {
            a.push("-fasta".into());
            a.push(f.to_string());
        }
    }
    Ok(a)
}

fn command(r: &Resolved) -> Command {
    let mut cmd = Command::new(&r.bin);
    no_console_window(&mut cmd);
    crate::data::data_env(&mut cmd, r);
    cli_env(&mut cmd);
    // Started by the spawner thread like every CLI child (lifetime.rs, see
    // run_bounded): the blocking-pool thread that asks may exit when idle.
    lifetime::die_with_parent(&mut cmd);
    cmd
}

struct Bounded {
    code: Option<i32>,
    // How the child ended (None: killed at the timeout or on cancel).
    status: Option<std::process::ExitStatus>,
    timed_out: bool,
    // @p cancel said stop before the child ended: it was killed.
    cancelled: bool,
    stdout: String,
    stderr: String,
}

/// Run @p cmd to its end or @p timeout, or until @p cancel returns true
/// (then kill it), reading at most @p max bytes of stdout.
fn run_bounded(mut cmd: Command, timeout: Duration, max: usize, cancel: &dyn Fn() -> bool) -> std::io::Result<Bounded> {
    cmd.stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::piped());
    // On Windows in a kill-on-close job of its own: job is dropped after the
    // child is reaped, which also ends any process the CLI left behind.
    let (mut child, job) = lifetime::spawn_cli(cmd)?;
    let mut so = child.stdout.take().expect("piped");
    let mut se = child.stderr.take().expect("piped");
    let out = std::thread::spawn(move || {
        let mut buf = Vec::new();
        let _ = so.by_ref().take(max as u64).read_to_end(&mut buf);
        // Drain the rest so the child never blocks on a full pipe.
        let _ = std::io::copy(&mut so, &mut std::io::sink());
        buf
    });
    let err = std::thread::spawn(move || {
        let mut buf = Vec::new();
        let _ = se.by_ref().take(64 * 1024).read_to_end(&mut buf);
        let _ = std::io::copy(&mut se, &mut std::io::sink());
        buf
    });
    let until = Instant::now() + timeout;
    let mut timed_out = false;
    let mut cancelled = false;
    let status = loop {
        if let Some(s) = child.try_wait()? {
            break Some(s);
        }
        cancelled = cancel();
        if cancelled || Instant::now() >= until {
            timed_out = !cancelled;
            // Windows: the job holds the whole tree (a .bat wrapper's exe).
            #[cfg(windows)]
            if let Some(j) = &job {
                j.terminate();
            }
            let _ = child.kill();
            let _ = child.wait();
            break None;
        }
        std::thread::sleep(Duration::from_millis(20));
    };
    // The child is reaped: closing its job (Windows) ends what it left behind.
    #[cfg(windows)]
    drop(job);
    #[cfg(not(windows))]
    let () = job;
    // A grandchild holding the pipes would keep the readers alive: they are
    // joined only when the child itself has ended without a timeout.
    let (stdout, stderr) = if status.is_none() {
        (Vec::new(), Vec::new())
    } else {
        (out.join().unwrap_or_default(), err.join().unwrap_or_default())
    };
    Ok(Bounded {
        code: status.and_then(|s| s.code()),
        status,
        timed_out,
        cancelled,
        stdout: String::from_utf8_lossy(&stdout).into_owned(),
        stderr: String::from_utf8_lossy(&stderr).into_owned(),
    })
}

/// What `FASTag --version` printed (cli_version.rs reads the version).
pub(crate) struct VersionRun {
    pub stdout: String,
    pub stderr: String,
    pub timed_out: bool,
    // Why it did not succeed, in words (fastag::exit_message); None on exit 0.
    pub failure: Option<String>,
}

/// `@p r --version`, with the environment a run gets, at most HELP_TIMEOUT.
pub(crate) fn run_version(r: &Resolved) -> std::io::Result<VersionRun> {
    let mut cmd = command(r);
    cmd.arg("--version");
    let b = run_bounded(cmd, HELP_TIMEOUT, 64 * 1024, &|| false)?;
    let failure = match b.status {
        Some(s) => crate::fastag::exit_message(&s),
        None => Some("no answer".into()),
    };
    Ok(VersionRun { stdout: b.stdout, stderr: b.stderr, timed_out: b.timed_out, failure })
}

/// The capabilities of the binary @p r resolves to.
pub fn capabilities_of(r: &Resolved) -> Capabilities {
    if r.source == "missing" {
        return Capabilities { options: vec![], ok: false, detail: "no FASTag binary".into() };
    }
    let mut cmd = command(r);
    cmd.arg("--helphelp");
    match run_bounded(cmd, HELP_TIMEOUT, 4 << 20, &|| false) {
        Ok(b) if b.timed_out => Capabilities { options: vec![], ok: false, detail: "--helphelp timed out".into() },
        // TOPP prints the help on stdout; some builds exit non-zero after it.
        Ok(b) => {
            let options = parse_options(&format!("{}\n{}", b.stdout, b.stderr));
            let ok = !options.is_empty();
            let detail = if ok { format!("{} options", options.len()) } else { "--helphelp listed no options".into() };
            Capabilities { options, ok, detail }
        }
        Err(e) => Capabilities { options: vec![], ok: false, detail: format!("cannot execute: {e}") },
    }
}

/// Why a CLI mode failed, from its @p stderr: the last line that is not
/// empty and not TOPP's timing epilogue ("FASTag took 0.00 s (wall), ...;
/// Peak Memory Usage: 42 MB."), which FASTag prints after its own refusal
/// (Dave's report, 2026-12-16: the probe of a .raw showed the timing line
/// instead of the reason). At most 300 characters.
pub(crate) fn failure_reason(stderr: &str) -> Option<String> {
    stderr
        .lines()
        .map(str::trim)
        .rfind(|l| !l.is_empty() && !l.starts_with("FASTag took"))
        .map(|l| l.chars().take(300).collect())
}

/// Probe @p input with the binary @p r, if @p options has -probe_input. The
/// child is killed when @p cancel returns true (a newer probe superseded it).
pub fn probe_with(
    r: &Resolved,
    options: &[String],
    input: &str,
    fasta: Option<&str>,
    timeout: Duration,
    cancel: &dyn Fn() -> bool,
) -> ProbeRun {
    let none = |reason: String, supported: bool| ProbeRun {
        supported,
        ok: false,
        code: None,
        timed_out: false,
        stdout: String::new(),
        reason: Some(reason),
    };
    let args = match probe_args(options, input, fasta) {
        Ok(a) => a,
        Err(e) => return none(e, options.iter().any(|o| o == "probe_input")),
    };
    let mut cmd = command(r);
    cmd.args(&args);
    match run_bounded(cmd, timeout, PROBE_MAX_BYTES, cancel) {
        Ok(b) => {
            let last = failure_reason(&b.stderr);
            ProbeRun {
                supported: true,
                ok: !b.timed_out && !b.cancelled && b.code == Some(0),
                code: b.code,
                timed_out: b.timed_out,
                stdout: b.stdout,
                reason: if b.cancelled {
                    Some("superseded by a newer probe".into())
                } else if b.timed_out {
                    Some(format!("no answer within {} s", timeout.as_secs()))
                } else {
                    last
                },
            }
        }
        Err(e) => none(format!("cannot execute: {e}"), true),
    }
}

/// How long `-qc_read` may take: it reads one mzQC file (a few MB with its
/// per-spectrum tables) and prints a few dozen TSV rows.
pub const QC_READ_TIMEOUT: Duration = Duration::from_secs(60);
/// What `-qc_read` prints is a short report; more than this is not one.
pub const QC_READ_MAX_BYTES: usize = 1 << 20;

/// The argv of `-qc_read` of @p path, or why there is none: the CLI lacks the
/// flag (built before 1.18, or against an OpenMS without the mzQC reader), or
/// the path is not absolute (it could read as an option).
pub fn qc_read_args(options: &[String], path: &str) -> Result<Vec<String>, String> {
    if !options.iter().any(|o| o == "qc_read") {
        return Err("this FASTag cannot read mzQC reports (it has no -qc_read; FASTag 1.18 or later reads them)".into());
    }
    if !Path::new(path).is_absolute() || path.starts_with('-') {
        return Err(format!("not an absolute path: {path}"));
    }
    Ok(vec!["-qc_read".to_string(), path.to_string()])
}

/// The run QC of the mzQC file @p path as the rows of the -qc_out TSV that its
/// metrics give back (`FASTag -qc_read`, src/MzQCRead.h): what the app shows
/// for a run that wrote its QC as mzQC, read by the CLI's (OpenMS's) reader,
/// not by a parser of the app's own. Err: why not (no -qc_read, the CLI's
/// refusal: its last stderr line, a timeout).
pub(crate) fn qc_read_with(r: &Resolved, options: &[String], path: &str, timeout: Duration) -> Result<String, String> {
    let args = qc_read_args(options, path)?;
    let mut cmd = command(r);
    cmd.args(&args);
    let b = run_bounded(cmd, timeout, QC_READ_MAX_BYTES, &|| false).map_err(|e| format!("cannot execute FASTag: {e}"))?;
    if b.timed_out {
        return Err(format!("FASTag -qc_read gave no answer within {} s", timeout.as_secs()));
    }
    if b.code != Some(0) {
        let last = b.stderr.lines().map(str::trim).rfind(|l| !l.is_empty() && !l.starts_with("FASTag took")).unwrap_or("");
        return Err(format!("FASTag cannot read {path}: {}", if last.is_empty() { "it exited with an error" } else { last }));
    }
    Ok(b.stdout)
}

// --helphelp loads the CLI's whole library closure: run it once per binary
// (path and mtime), not for every file the inspector looks at.
static CAPS: Mutex<Option<(PathBuf, Option<SystemTime>, Capabilities)>> = Mutex::new(None);

pub(crate) fn cached_capabilities(r: &Resolved) -> Capabilities {
    // Only the CLI of the app's own version is asked (decision 19).
    if let Err(why) = crate::cli_version::gate(r) {
        return Capabilities { options: vec![], ok: false, detail: why };
    }
    let mtime = std::fs::metadata(&r.bin).and_then(|m| m.modified()).ok();
    if let Ok(g) = CAPS.lock() {
        if let Some((p, t, c)) = g.as_ref() {
            if *p == r.bin && *t == mtime {
                return c.clone();
            }
        }
    }
    let c = capabilities_of(r);
    if c.ok {
        if let Ok(mut g) = CAPS.lock() {
            *g = Some((r.bin.clone(), mtime, c.clone()));
        }
    }
    c
}

/// Whether the binary @p r resolves to lists @p opt (no dash) in its
/// --helphelp (cached_capabilities). A --helphelp that failed or timed out
/// lists nothing, so an optional flag gated on it is left out.
pub(crate) fn cli_has(r: &Resolved, opt: &str) -> bool {
    let c = cached_capabilities(r);
    c.ok && c.options.iter().any(|o| o == opt)
}

/// The JSON line `-data_paths` prints with the binary @p r and the data
/// environment its runs get (command: data_env), when it exits 0 within
/// HELP_TIMEOUT. None for a binary without the flag (cli_has) or one that
/// fails.
pub(crate) fn data_paths_of(r: &Resolved) -> Option<String> {
    if !cli_has(r, "data_paths") {
        return None;
    }
    let mut cmd = command(r);
    cmd.arg("-data_paths");
    match run_bounded(cmd, HELP_TIMEOUT, 1 << 20, &|| false) {
        Ok(b) if !b.timed_out && b.code == Some(0) => b.stdout.lines().map(str::trim).find(|l| l.starts_with('{')).map(str::to_string),
        _ => None,
    }
}

#[tauri::command]
pub async fn cli_capabilities(app: AppHandle) -> Capabilities {
    tauri::async_runtime::spawn_blocking(move || cached_capabilities(&resolve_binary(&app)))
        .await
        .unwrap_or_else(|e| Capabilities { options: vec![], ok: false, detail: format!("failed: {e}") })
}

// The generation of the newest probe of each kind (0: the spectra file, 1:
// with a FASTA). The renderer probes one input at a time, so a newer call
// of a kind supersedes the older one, whose CLI child is killed instead of
// running on to its timeout.
static PROBE_GEN: [AtomicU64; 2] = [AtomicU64::new(0), AtomicU64::new(0)];

#[tauri::command]
pub async fn probe_input(app: AppHandle, input: String, fasta: Option<String>) -> ProbeRun {
    let kind = usize::from(fasta.as_deref().is_some_and(|f| !f.is_empty()));
    let generation = PROBE_GEN[kind].fetch_add(1, Ordering::SeqCst) + 1;
    tauri::async_runtime::spawn_blocking(move || {
        let r = resolve_binary(&app);
        let caps = cached_capabilities(&r);
        let superseded = || PROBE_GEN[kind].load(Ordering::SeqCst) != generation;
        if superseded() {
            return ProbeRun {
                supported: true,
                ok: false,
                code: None,
                timed_out: false,
                stdout: String::new(),
                reason: Some("superseded by a newer probe".into()),
            };
        }
        // A program the app does not run (decision 19), or one that did not
        // answer: its reason, not a generic "no -probe_input".
        if let Err(why) = crate::cli_version::gate(&r) {
            return ProbeRun { supported: false, ok: false, code: None, timed_out: false, stdout: String::new(), reason: Some(why) };
        }
        probe_with(&r, &caps.options, &input, fasta.as_deref(), PROBE_TIMEOUT, &superseded)
    })
    .await
    .unwrap_or_else(|e| ProbeRun {
        supported: false,
        ok: false,
        code: None,
        timed_out: false,
        stdout: String::new(),
        reason: Some(format!("failed: {e}")),
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    /// @p p ("/d/a.mzML") as an absolute path on this platform: "C:/d/a.mzML" on Windows,
    /// where a path without a drive is not absolute.
    fn abs(p: &str) -> String {
        if cfg!(windows) { format!("C:{p}") } else { p.to_string() }
    }

    // The real --helphelp of the integration/1.12 build (0e4b0c5) on node
    // data: src/fixtures/cli-1.12/helphelp.txt.
    const HELPHELP_112: &str = include_str!("../../src/fixtures/cli-1.12/helphelp.txt");

    #[test]
    fn options_of_the_real_1_12_helphelp() {
        let o = parse_options(HELPHELP_112);
        for name in ["in", "out", "fasta", "fragment_tolerance_unit", "acquisition_check", "acquisition_probe_spectra", "pick_profile"] {
            assert!(o.iter().any(|x| x == name), "{name} missing");
        }
        // No 1.12 build has the probe yet; the common TOPP flags and the
        // continuation lines are not options.
        assert!(!o.iter().any(|x| x == "probe_input"));
        assert!(!o.iter().any(|x| x == "helphelp" || x == "help" || x.is_empty()));
        assert_eq!(o.iter().filter(|x| *x == "threads").count(), 1);
        assert_eq!(o.len(), o.iter().collect::<std::collections::HashSet<_>>().len());
    }

    #[test]
    fn a_helphelp_with_the_probe_lists_it() {
        let t = HELPHELP_112.replacen("  -in <file>", "  -probe_input <file>               Print the input's metadata as JSON lines and exit\n  -in <file>", 1);
        assert!(parse_options(&t).iter().any(|x| x == "probe_input"));
    }

    #[test]
    fn qc_read_args_need_the_flag_and_an_absolute_path() {
        let without = parse_options(HELPHELP_112);
        assert!(qc_read_args(&without, &abs("/d/a.mzQC")).unwrap_err().contains("no -qc_read"));
        let with: Vec<String> = vec!["qc_read".to_string()];
        assert_eq!(qc_read_args(&with, &abs("/d/a.mzQC")).unwrap(), vec!["-qc_read", &abs("/d/a.mzQC")]);
        assert!(qc_read_args(&with, "a.mzQC").unwrap_err().contains("not an absolute path"));
        assert!(qc_read_args(&with, "-in").unwrap_err().contains("not an absolute path"));
    }

    #[test]
    fn probe_args_need_the_flag_and_absolute_paths() {
        let without = parse_options(HELPHELP_112);
        assert!(probe_args(&without, &abs("/d/a.mzML"), None).unwrap_err().contains("no -probe_input"));
        let with: Vec<String> = ["probe_input", "fasta"].iter().map(|s| s.to_string()).collect();
        assert_eq!(probe_args(&with, &abs("/d/a.mzML"), None).unwrap(), vec!["-probe_input", &abs("/d/a.mzML")]);
        assert_eq!(
            probe_args(&with, &abs("/d/a.mzML"), Some(&abs("/d/h.fasta"))).unwrap(),
            vec!["-probe_input", &abs("/d/a.mzML"), "-fasta", &abs("/d/h.fasta")]
        );
        assert!(probe_args(&with, "a.mzML", None).is_err());
        assert!(probe_args(&with, "-force", None).is_err());
        assert!(probe_args(&with, &abs("/d/a.mzML"), Some("-x")).is_err());
        // A CLI whose probe takes no -fasta: the FASTA is left out.
        let only: Vec<String> = vec!["probe_input".into()];
        assert_eq!(probe_args(&only, &abs("/d/a.mzML"), Some(&abs("/d/h.fasta"))).unwrap(), vec!["-probe_input", &abs("/d/a.mzML")]);
    }

    #[cfg(unix)]
    mod stub_cli {
        use super::super::*;

        const STUB: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/../testing/stub-fastag/FASTag");
        const PROBE_FIXTURE: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/../src/fixtures/probe/iontrap.probe.jsonl");

        fn stub() -> Resolved {
            Resolved { bin: PathBuf::from(STUB), data: None, taxonomy: None, source: "env" }
        }

        fn dir(name: &str) -> PathBuf {
            let d = std::env::temp_dir().join(format!("fastag-inspect-{}-{name}", std::process::id()));
            let _ = std::fs::remove_dir_all(&d);
            std::fs::create_dir_all(&d).unwrap();
            d
        }

        fn opts() -> Vec<String> {
            vec!["probe_input".into(), "fasta".into()]
        }

        #[test]
        fn the_stub_helphelp_has_no_probe_unless_asked() {
            // Like the real 1.12 CLI: the GUI must not probe with it.
            let c = capabilities_of(&stub());
            assert!(c.ok, "{}", c.detail);
            assert!(c.options.iter().any(|o| o == "out"));
            assert!(!c.options.iter().any(|o| o == "probe_input"));
        }

        #[test]
        fn a_probe_returns_the_cli_json_lines() {
            let d = dir("ok");
            let input = d.join("run01.mzML");
            std::fs::write(&input, "").unwrap();
            std::fs::copy(PROBE_FIXTURE, d.join("run01.mzML.probe.jsonl")).unwrap();
            let p = probe_with(&stub(), &opts(), input.to_str().unwrap(), None, PROBE_TIMEOUT, &|| false);
            assert!(p.ok && p.supported && !p.timed_out, "{p:?}");
            assert_eq!(p.code, Some(0));
            assert_eq!(p.stdout, std::fs::read_to_string(PROBE_FIXTURE).unwrap());
        }

        #[test]
        fn a_file_the_probe_cannot_read_fails_with_its_reason() {
            let d = dir("unreadable");
            let p = probe_with(&stub(), &opts(), d.join("gone.mzML").to_str().unwrap(), None, PROBE_TIMEOUT, &|| false);
            assert!(!p.ok && p.supported);
            // TOPP's own check, as the real CLI words it.
            assert_eq!(p.code, Some(1));
            assert!(p.reason.unwrap().starts_with("Error: File not found"));
        }

        /// FASTag's own refusals end with TOPP's timing line: the reason is
        /// the line before it (Dave's report: the .raw red flag quoted
        /// "FASTag took 0.00 s (wall), ...").
        #[test]
        fn a_refusal_gives_its_reason_not_the_timing_line() {
            let d = dir("refusal");
            let input = d.join("run01.mzML.bz2");
            std::fs::write(&input, "").unwrap();
            let why = "-probe_input: Input 'run01.mzML.bz2' is compressed; FASTag reads uncompressed input only. Decompress it first.";
            std::fs::write(d.join("run01.mzML.bz2.stub"), format!("STUB_PROBE_FAIL=6\nSTUB_PROBE_ERROR=\"{why}\"\n")).unwrap();
            let p = probe_with(&stub(), &opts(), input.to_str().unwrap(), None, PROBE_TIMEOUT, &|| false);
            assert!(!p.ok && p.supported, "{p:?}");
            assert_eq!(p.code, Some(6));
            assert_eq!(p.reason.as_deref(), Some(why));
            // The 1.23 vendor refusal, the same way.
            let raw = d.join("run01.raw");
            std::fs::write(&raw, "").unwrap();
            std::fs::write(d.join("run01.raw.stub"), "STUB_PROBE_VENDOR=old\n").unwrap();
            let p = probe_with(&stub(), &opts(), raw.to_str().unwrap(), None, PROBE_TIMEOUT, &|| false);
            assert_eq!(p.code, Some(6));
            assert_eq!(
                p.reason.as_deref(),
                Some("-probe_input does not read Thermo .raw files yet; tag the run directly with -in, or convert it to mzML first.")
            );
        }

        /// 1.24: a vendor file the build reads is "not_probed", exit 0.
        #[test]
        fn a_vendor_file_is_not_probed_with_exit_0() {
            let d = dir("vendor");
            let raw = d.join("run01.RAW");
            std::fs::write(&raw, "").unwrap();
            let p = probe_with(&stub(), &opts(), raw.to_str().unwrap(), None, PROBE_TIMEOUT, &|| false);
            assert!(p.ok && p.code == Some(0), "{p:?}");
            assert!(p.stdout.contains(r#""status":"not_probed""#), "{}", p.stdout);
        }

        #[test]
        fn the_reason_skips_the_timing_line_and_blank_lines() {
            let err = "-probe_input does not read Thermo .raw files yet; tag the run directly with -in, or convert it to mzML first.\n\
                       FASTag took 0.00 s (wall), 0.00 s (CPU), 0.00 s (system), 0.00 s (user); Peak Memory Usage: 42 MB.\n\n";
            assert_eq!(failure_reason(err).as_deref(), Some(err.lines().next().unwrap()));
            assert_eq!(failure_reason("FASTag took 0.00 s (wall)\n"), None);
            assert_eq!(failure_reason("x".repeat(400).as_str()).map(|s| s.len()), Some(300));
        }

        #[test]
        fn a_hung_probe_is_killed_at_the_timeout() {
            let d = dir("hang");
            let input = d.join("run01.mzML");
            std::fs::write(&input, "").unwrap();
            std::fs::write(d.join("run01.mzML.stub"), "STUB_PROBE_SLEEP=30\n").unwrap();
            let t = Instant::now();
            let p = probe_with(&stub(), &opts(), input.to_str().unwrap(), None, Duration::from_millis(500), &|| false);
            assert!(p.timed_out && !p.ok, "{p:?}");
            assert!(t.elapsed() < Duration::from_secs(10));
        }

        #[test]
        fn a_superseded_probe_is_killed_at_once() {
            let d = dir("superseded");
            let input = d.join("run01.mzML");
            std::fs::write(&input, "").unwrap();
            std::fs::write(d.join("run01.mzML.stub"), "STUB_PROBE_SLEEP=30\n").unwrap();
            let t = Instant::now();
            // A newer probe arrives 300 ms in.
            let newer = || t.elapsed() > Duration::from_millis(300);
            let p = probe_with(&stub(), &opts(), input.to_str().unwrap(), None, PROBE_TIMEOUT, &newer);
            assert!(!p.ok && !p.timed_out, "{p:?}");
            assert_eq!(p.reason.as_deref(), Some("superseded by a newer probe"));
            assert!(t.elapsed() < Duration::from_secs(10));
        }

        #[test]
        fn without_the_flag_nothing_runs() {
            let p = probe_with(&stub(), &["in".to_string()], "/d/a.mzML", None, PROBE_TIMEOUT, &|| false);
            assert!(!p.supported && !p.ok && p.code.is_none());
        }
    }
}
