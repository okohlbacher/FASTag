// The Spectrum tab's two backend commands (GUI-DESIGN S5 and 6.7, P4):
//
// - spectrum_support: whether the CLI can dump spectra: the CLI of the app's
//   own version has -dump_spectrum (decision 19, cli_version.rs: no option
//   list is read). One of another version, or one that cannot run, is not
//   asked, and the tab stays hidden.
// - spectrum_peaks: `FASTag <the run's argv> -dump_spectrum <nativeId>`, the
//   peaks FASTag tagged in one spectrum, under the run's own options. The
//   JSON lines go to the renderer as text; src/spectrum/dump.ts is their one
//   parser. The last 64 dumps are kept (an LRU keyed by the binary, the
//   input file's size and mtime, and the argv), so prev/next and a redraw
//   start no CLI.
//
// No fallback reader: raw peaks from another reader are not the peaks
// FASTag used, and a ladder on them would mislead. The GUI reads no spectra
// file itself. The CLI is spawned with an argv array (no shell), with the
// environment a run gets, through lifetime::spawn_cli like every CLI child.

use std::io::Read;
use std::path::Path;
use std::process::{Command, Stdio};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime};

use serde::Serialize;
use serde_json::{Map, Value};
use tauri::AppHandle;

use crate::fastag::{build_args, no_console_window, cli_env, resolve_binary, taxonomy_dir, Resolved, RunParams, PARAM_TYPES};
use crate::lifetime;

/// One spectrum; an mzML without an index is scanned for it, so a large
/// file on a network share may take a while.
pub const DUMP_TIMEOUT: Duration = Duration::from_secs(180);
/// A dump holds at most 1024 peaks (-max_peaks); far more is not a dump.
pub const DUMP_MAX_BYTES: usize = 8 << 20;
/// The dumps kept (GUI-DESIGN 6.7).
pub const LRU_CAPACITY: usize = 64;

#[derive(Serialize, Clone, Debug, PartialEq)]
pub struct SpectrumSupport {
    /// The CLI can dump spectra: it is the app's own version (decision 19).
    pub supported: bool,
    /// The CLI was asked (its version read); false: it could not be asked.
    pub probed: bool,
    pub detail: String,
}

#[derive(Serialize, Clone, Debug, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct SpectrumDump {
    /// Exited 0 within the timeout.
    pub ok: bool,
    pub code: Option<i32>,
    pub timed_out: bool,
    /// The input file does not exist (it moved): "Locate input…".
    pub missing: bool,
    /// The JSON lines, for dump.ts.
    pub stdout: String,
    /// The last stderr line: why a dump failed.
    pub reason: Option<String>,
    /// Served from the LRU.
    pub cached: bool,
}

/// Option families of the run that do not change the peaks of a spectrum or
/// its tags: the species, glyco, reconciliation, mass-gap and digest/label
/// reports and their settings, and subsampling (which could skip the very
/// spectrum asked for). A dump drops them, beside every file-typed option.
const NOT_FOR_A_DUMP: &[&str] = &["species", "glyco", "recon_", "massgap_", "digest_", "label_", "delta_", "subsample"];
const NOT_FOR_A_DUMP_EXACT: &[&str] = &["stream", "log", "test", "progress_events", "no_progress", "dump_spectrum", "probe_input"];

/// Whether a dump keeps the run's option @p name: not a file (TOPPBase
/// checks every file option it reads, so a moved -taxdb or an unwritable
/// report folder would refuse the dump, and the CLI would warn that every
/// output is ignored), nor one of NOT_FOR_A_DUMP.
fn kept_for_a_dump(name: &str) -> bool {
    let file = PARAM_TYPES.get(name).is_some_and(|t| t.ty == "input-file" || t.ty == "output-file");
    !file && !NOT_FOR_A_DUMP_EXACT.contains(&name) && !NOT_FOR_A_DUMP.iter().any(|p| name.starts_with(p))
}

/// The argv of a dump of @p native_id in @p input under the run's @p params
/// (as `run` was sent them; none: the CLI's defaults), or why there is none.
/// The options that prepare the peaks and build the tags are kept (the
/// tolerance, deisotoping, the peak budget, modifications, tag lengths,
/// threads); -in is the one file. Every other file option (-out, -fasta,
/// -taxdb, the reports), the species/glyco/report modes, subsampling and
/// -progress are not (kept_for_a_dump).
pub fn dump_args(input: &str, native_id: &str, params: Option<&Map<String, Value>>) -> Result<Vec<String>, String> {
    if !Path::new(input).is_absolute() || input.starts_with('-') {
        return Err(format!("not an absolute path: {input}"));
    }
    if native_id.is_empty() || native_id.starts_with('-') || native_id.contains(['\n', '\r', '\0']) {
        return Err(format!("not a native ID: {native_id:?}"));
    }
    let mut rp = serde_json::json!({ "in": input, "out": "" });
    if let Some(p) = params {
        // A run of an older FASTag (History): its removed options mapped as a Re-run maps them (1.21), or
        // the CLI would stop with exit 6. Any row applies: a name of the table is unknown to this CLI.
        let (p, _) = crate::removed::map_removed(p, None, &crate::removed::ROWS);
        rp["params"] = Value::Object(p.iter().filter(|(k, _)| kept_for_a_dump(k)).map(|(k, v)| (k.clone(), v.clone())).collect());
    }
    let rp: RunParams = serde_json::from_value(rp).map_err(|e| e.to_string())?;
    let built = build_args(&rp);
    let mut args: Vec<String> = Vec::with_capacity(built.len() + 2);
    let mut i = 0;
    while i < built.len() {
        let a = built[i].as_str();
        match a {
            "-progress_events" => i += 1,
            // An option and its value.
            "-out" | "-dump_spectrum" | "-probe_input" | "-params_out" => i += 2,
            _ => {
                args.push(built[i].clone());
                i += 1;
            }
        }
    }
    args.push("-dump_spectrum".into());
    args.push(native_id.into());
    Ok(args)
}

/// A small LRU of dumps by key; the most recent last.
pub struct Lru<V> {
    cap: usize,
    items: Vec<(String, V)>,
}

impl<V: Clone> Lru<V> {
    pub fn new(cap: usize) -> Self {
        Lru { cap, items: Vec::new() }
    }
    pub fn get(&mut self, key: &str) -> Option<V> {
        let i = self.items.iter().position(|(k, _)| k == key)?;
        let it = self.items.remove(i);
        let v = it.1.clone();
        self.items.push(it);
        Some(v)
    }
    pub fn put(&mut self, key: String, v: V) {
        self.items.retain(|(k, _)| *k != key);
        self.items.push((key, v));
        if self.items.len() > self.cap {
            self.items.remove(0);
        }
    }
    #[cfg(test)]
    pub fn len(&self) -> usize {
        self.items.len()
    }
}

fn command(r: &Resolved) -> Command {
    let mut cmd = Command::new(&r.bin);
    no_console_window(&mut cmd);
    crate::data::data_env(&mut cmd, r);
    cli_env(&mut cmd);
    lifetime::die_with_parent(&mut cmd);
    cmd
}

struct Bounded {
    code: Option<i32>,
    timed_out: bool,
    stdout: String,
    stderr: String,
}

/// Run @p cmd to its end or @p timeout (then kill it), reading at most
/// @p max bytes of stdout.
fn run_bounded(mut cmd: Command, timeout: Duration, max: usize) -> std::io::Result<Bounded> {
    cmd.stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::piped());
    let (mut child, job) = lifetime::spawn_cli(cmd)?;
    let mut so = child.stdout.take().expect("piped");
    let mut se = child.stderr.take().expect("piped");
    let out = std::thread::spawn(move || {
        let mut buf = Vec::new();
        let _ = so.by_ref().take(max as u64).read_to_end(&mut buf);
        let _ = std::io::copy(&mut so, &mut std::io::sink());
        buf
    });
    let err = std::thread::spawn(move || {
        let mut buf = Vec::new();
        let _ = se.by_ref().take(256 * 1024).read_to_end(&mut buf);
        let _ = std::io::copy(&mut se, &mut std::io::sink());
        buf
    });
    let until = Instant::now() + timeout;
    let status = loop {
        if let Some(s) = child.try_wait()? {
            break Some(s);
        }
        if Instant::now() >= until {
            #[cfg(windows)]
            if let Some(j) = &job {
                j.terminate();
            }
            let _ = child.kill();
            let _ = child.wait();
            break None;
        }
        std::thread::sleep(Duration::from_millis(10));
    };
    #[cfg(windows)]
    drop(job);
    #[cfg(not(windows))]
    let () = job;
    // A grandchild holding the pipes would keep the readers alive: joined
    // only when the child itself ended in time.
    let (stdout, stderr) = if status.is_none() {
        (Vec::new(), Vec::new())
    } else {
        (out.join().unwrap_or_default(), err.join().unwrap_or_default())
    };
    Ok(Bounded {
        code: status.and_then(|s| s.code()),
        timed_out: status.is_none(),
        stdout: String::from_utf8_lossy(&stdout).into_owned(),
        stderr: String::from_utf8_lossy(&stderr).into_owned(),
    })
}

/// The binary's identity for the caches: its path, size and mtime (a new
/// CLI under the same name is asked again).
fn bin_key(bin: &Path) -> String {
    let m = std::fs::metadata(bin).ok();
    let mtime = m.as_ref().and_then(|m| m.modified().ok()).and_then(|t| t.duration_since(SystemTime::UNIX_EPOCH).ok());
    format!("{}\u{0}{:?}\u{0}{:?}", bin.display(), m.map(|m| m.len()), mtime)
}

/// Whether the binary @p r resolves to can dump spectra: the CLI of the
/// app's own version has -dump_spectrum (decision 19: no option list is
/// read for it), any other, or one that cannot run, is not asked.
pub fn support_of(r: &Resolved) -> SpectrumSupport {
    if r.source == "missing" {
        return SpectrumSupport { supported: false, probed: false, detail: "no FASTag binary".into() };
    }
    match crate::cli_version::gate(r) {
        Ok(()) => SpectrumSupport { supported: true, probed: true, detail: "the CLI of the app's version".into() },
        Err(why) => SpectrumSupport { supported: false, probed: false, detail: why },
    }
}

/// The last stderr line that says something.
fn last_line(text: &str) -> Option<String> {
    text.lines().map(str::trim).rfind(|l| !l.is_empty() && !l.starts_with("FASTag took ")).map(|l| l.chars().take(300).collect())
}

/// The CLI's answer for a native ID the input does not have (exit 6).
fn is_not_found(code: Option<i32>, reason: Option<&str>) -> bool {
    code == Some(6) && reason.is_some_and(|r| r.starts_with("-dump_spectrum: no spectrum of"))
}

/// The dump of @p native_id in @p input under @p params, through @p lru.
pub fn dump_of(
    r: &Resolved,
    lru: &Mutex<Lru<Arc<SpectrumDump>>>,
    input: &str,
    native_id: &str,
    params: Option<&Map<String, Value>>,
) -> Result<SpectrumDump, String> {
    let args = dump_args(input, native_id, params)?;
    let meta = match std::fs::metadata(input) {
        Ok(m) if m.is_file() => m,
        Ok(_) => return Err(format!("{input} is not a file")),
        Err(_) => {
            return Ok(SpectrumDump {
                ok: false,
                code: None,
                timed_out: false,
                missing: true,
                stdout: String::new(),
                reason: Some(format!("{input} does not exist")),
                cached: false,
            })
        }
    };
    let mtime = meta.modified().ok().and_then(|t| t.duration_since(SystemTime::UNIX_EPOCH).ok());
    // The environment the CLI is given is part of what it answers.
    let env = format!("{:?}\u{0}{:?}", r.data, taxonomy_dir(r));
    let key = format!("{}\u{0}{}\u{0}{:?}\u{0}{}\u{0}{}", bin_key(&r.bin), meta.len(), mtime, env, args.join("\u{0}"));
    // Only the CLI of the app's own version (decision 19), also for a dump
    // already kept: the binary may have been replaced since.
    if r.source != "missing" {
        crate::cli_version::gate(r)?;
    }
    if let Some(hit) = lru.lock().map_err(|_| "the dump cache is poisoned")?.get(&key) {
        return Ok(SpectrumDump { cached: true, ..(*hit).clone() });
    }
    if r.source == "missing" {
        return Err("no FASTag binary".into());
    }
    let mut cmd = command(r);
    cmd.args(&args);
    let b = run_bounded(cmd, DUMP_TIMEOUT, DUMP_MAX_BYTES).map_err(|e| format!("cannot execute {}: {e}", r.bin.display()))?;
    let ok = b.code == Some(0) && !b.timed_out;
    let d = SpectrumDump {
        ok,
        code: b.code,
        timed_out: b.timed_out,
        missing: false,
        stdout: if ok { b.stdout } else { String::new() },
        reason: if ok { None } else if b.timed_out { Some(format!("no answer within {} s", DUMP_TIMEOUT.as_secs())) } else { last_line(&b.stderr) },
        cached: false,
    };
    // Only answers that hold until the input changes: a dump, or the
    // spectrum is not in the file. Every other refusal (exit 6 is any
    // ILLEGAL_PARAMETERS: an option this CLI does not take, a check on a file
    // the key does not cover) and a timeout may pass on a second try.
    if ok || is_not_found(b.code, d.reason.as_deref()) {
        lru.lock().map_err(|_| "the dump cache is poisoned")?.put(key, Arc::new(d.clone()));
    }
    Ok(d)
}

/// Managed state: the dumps and the support answer per binary.
pub struct SpectrumCache {
    // An Arc: the blocking task of a dump outlives the State borrow.
    lru: Arc<Mutex<Lru<Arc<SpectrumDump>>>>,
}

impl Default for SpectrumCache {
    fn default() -> Self {
        SpectrumCache { lru: Arc::new(Mutex::new(Lru::new(LRU_CAPACITY))) }
    }
}

// async + spawn_blocking: the version read and a dump start the CLI, and a sync
// command would block the main thread meanwhile.
#[tauri::command]
pub async fn spectrum_support(app: AppHandle) -> Result<SpectrumSupport, String> {
    // No cache of its own: the version read is cached per binary (cli_version.rs).
    let r = resolve_binary(&app);
    tauri::async_runtime::spawn_blocking(move || support_of(&r)).await.map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn spectrum_peaks(
    app: AppHandle,
    state: tauri::State<'_, SpectrumCache>,
    input: String,
    native_id: String,
    params: Option<Map<String, Value>>,
) -> Result<SpectrumDump, String> {
    let r = resolve_binary(&app);
    let lru = state.lru.clone();
    tauri::async_runtime::spawn_blocking(move || dump_of(&r, &lru, &input, &native_id, params.as_ref()))
        .await
        .map_err(|e| e.to_string())?
}

#[cfg(test)]
mod tests {
    use super::*;

    /// @p p ("/d/a.mzML") as an absolute path on this platform: "C:/d/a.mzML" on Windows,
    /// where a path without a drive is not absolute.
    fn abs(p: &str) -> String {
        if cfg!(windows) { format!("C:{p}") } else { p.to_string() }
    }
    use std::path::PathBuf;

    // Real --helphelp output (gui/src/fixtures/cli/v112-ecoli-dump/README):
    // the G1 CLI, which has -dump_spectrum, and FASTag 1.11.0, which has not.
    fn fixture(name: &str) -> String {
        let p = format!("{}/../src/fixtures/cli/v112-ecoli-dump/{name}", env!("CARGO_MANIFEST_DIR"));
        std::fs::read_to_string(&p).unwrap_or_else(|e| panic!("{p}: {e}"))
    }
    const STUB: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/../testing/stub-fastag/FASTag");
    const STUB_111: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/../testing/stub-fastag-1.11/FASTag");
    const SCAN: &str = "controllerType=0 controllerNumber=1 scan=11461";

    fn resolved(bin: &str) -> Resolved {
        Resolved { bin: PathBuf::from(bin), data: None, taxonomy: None, source: "env" }
    }

    #[test]
    fn helphelp_of_the_g1_cli_lists_dump_spectrum_and_1_11_does_not() {
        use crate::inspect::parse_options;
        let g1 = parse_options(&fixture("helphelp.txt"));
        assert!(g1.iter().any(|o| o == "dump_spectrum"), "{g1:?}");
        assert!(g1.iter().any(|o| o == "probe_input"));
        assert!(g1.iter().any(|o| o == "fragment_tolerance"));
        let v111 = parse_options(&fixture("helphelp-1.11.0.txt"));
        assert!(v111.iter().any(|o| o == "fragment_tolerance"), "{v111:?}");
        assert!(!v111.iter().any(|o| o == "dump_spectrum"));
        // Neither the TOPP common flags (two dashes) nor continuation lines.
        assert!(!g1.iter().any(|o| o.starts_with('-') || o == "helphelp"));
    }

    #[test]
    fn a_dump_keeps_the_runs_options_and_drops_out_and_progress() {
        let params: Map<String, Value> = serde_json::from_str(
            r#"{"fragment_tolerance": "0.3", "fragment_tolerance_unit": "Da", "deisotope": true,
                "digest_out": "run.digest.tsv", "dump_spectrum": "other", "fixed_modifications": [],
                "taxdb": "/moved/custom.taxdb", "species": true, "species_out": "/ro/run.species.tsv",
                "species_rank": "genus", "taxonomy_nodes": "/moved/nodes.dmp", "fasta": "/db/ecoli.fasta",
                "glyco": true, "glyco_out": "/ro/g.tsv", "recon_out": "/ro/r.tsv", "subsample": "10%",
                "max_peaks": 300, "tag_length": ["4", "5"], "threads": 2, "no_deisotope": true}"#,
        )
        .unwrap();
        let a = dump_args(&abs("/data/run01.mzML"), SCAN, Some(&params)).unwrap();
        let has = |o: &str| a.iter().position(|x| x == o);
        assert_eq!(&a[0..2], ["-in", abs("/data/run01.mzML").as_str()]);
        let t = has("-fragment_tolerance").expect("the run's tolerance");
        assert_eq!(a[t + 1], "0.3");
        assert!(has("-out").is_none() && has("-progress_events").is_none(), "{a:?}");
        // No file but -in, no species/glyco/report mode, no subsampling.
        for o in ["-digest_out", "-taxdb", "-species_out", "-species", "-species_rank", "-taxonomy_nodes", "-fasta", "-glyco", "-glyco_out", "-recon_out", "-subsample"] {
            assert!(has(o).is_none(), "{o} in {a:?}");
        }
        // What prepares the peaks and builds the tags stays.
        for (o, v) in [("-max_peaks", "300"), ("-tag_length", "4"), ("-threads", "2")] {
            assert_eq!(a[has(o).unwrap_or_else(|| panic!("{o} in {a:?}")) + 1], v);
        }
        assert!(has("-no_deisotope").is_some() && has("-fragment_tolerance_unit").is_some(), "{a:?}");
        assert_eq!(a.iter().filter(|x| *x == "-dump_spectrum").count(), 1, "{a:?}");
        assert_eq!(&a[a.len() - 2..], ["-dump_spectrum", SCAN]);
        // A cleared fixed-modification list stays cleared ("-name ''").
        let f = has("-fixed_modifications").expect("cleared list");
        assert_eq!(a[f + 1], "");
        // No params: the CLI's defaults.
        assert_eq!(dump_args(&abs("/d/a.mgf"), "index=3", None).unwrap(), ["-in", abs("/d/a.mgf").as_str(), "-dump_spectrum", "index=3"]);
    }

    #[test]
    fn a_dump_refuses_a_relative_input_and_an_id_that_reads_as_an_option() {
        assert!(dump_args("run.mzML", SCAN, None).unwrap_err().starts_with("not an absolute path"));
        // An absolute input on every platform (Windows: "/d/a.mzML" is not
        // absolute, so the input check alone would refuse these).
        let input = abs("/d/a.mzML");
        for id in ["-force", "", "scan=1\n-force"] {
            assert!(dump_args(&input, id, None).unwrap_err().starts_with("not a native ID"), "{id:?}");
        }
    }

    #[test]
    fn the_lru_keeps_the_64_most_recent_and_a_get_refreshes() {
        let mut l: Lru<u32> = Lru::new(LRU_CAPACITY);
        for i in 0..LRU_CAPACITY as u32 {
            l.put(format!("k{i}"), i);
        }
        assert_eq!(l.get("k0"), Some(0)); // now the most recent
        l.put("new".into(), 99);
        assert_eq!(l.len(), LRU_CAPACITY);
        assert_eq!(l.get("k1"), None, "the least recent went");
        assert_eq!(l.get("k0"), Some(0));
        assert_eq!(l.get("new"), Some(99));
        l.put("new".into(), 100);
        assert_eq!(l.len(), LRU_CAPACITY);
        assert_eq!(l.get("new"), Some(100));
    }

    #[cfg(unix)]
    #[test]
    fn the_stub_cli_has_dump_spectrum_and_the_1_11_stub_is_not_asked() {
        let s = support_of(&resolved(STUB));
        assert!(s.probed && s.supported, "{s:?}");
        // Another version (decision 19): refused before its options are read.
        let old = support_of(&resolved(STUB_111));
        assert!(!old.probed && !old.supported && old.detail.contains("is 1.11.0"), "{old:?}");
        let gone = support_of(&Resolved { source: "missing", ..resolved("/nonexistent/FASTag") });
        assert!(!gone.probed && !gone.supported);
    }

    #[cfg(unix)]
    #[test]
    fn a_dump_through_the_stub_is_the_cli_output_and_is_cached() {
        let dir = std::env::temp_dir().join(format!("fastag-spectrum-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let input = dir.join("run01.mzML");
        std::fs::write(&input, "spectra (the stub reads nothing)\n").unwrap();
        let input = input.to_str().unwrap();
        let lru = Mutex::new(Lru::new(LRU_CAPACITY));
        let r = resolved(STUB);
        let d = dump_of(&r, &lru, input, SCAN, None).unwrap();
        assert!(d.ok && !d.cached, "{d:?}");
        assert!(d.stdout.starts_with(r#"{"record":"spectrum","format":1,"native_id":"controllerType=0 controllerNumber=1 scan=11461""#));
        assert!(d.stdout.ends_with("{\"record\":\"end\"}\n"));
        let again = dump_of(&r, &lru, input, SCAN, None).unwrap();
        assert!(again.cached && again.stdout == d.stdout);
        // Other options are another dump.
        let p: Map<String, Value> = serde_json::from_str(r#"{"fragment_tolerance": "0.3"}"#).unwrap();
        assert!(!dump_of(&r, &lru, input, SCAN, Some(&p)).unwrap().cached);
        // An unknown ID: exit 6, its reason, nothing to parse.
        let none = dump_of(&r, &lru, input, "scan=does-not-exist", None).unwrap();
        assert!(!none.ok && none.code == Some(6) && none.stdout.is_empty(), "{none:?}");
        assert!(none.reason.as_deref().unwrap_or("").contains("has the native ID 'scan=does-not-exist'"), "{none:?}");
        // An input that moved: "Locate input…", no CLI started.
        let moved = dump_of(&r, &lru, &format!("{input}.moved"), SCAN, None).unwrap();
        assert!(moved.missing && !moved.ok);
        // ... and is cached: the input does not have it.
        assert!(dump_of(&r, &lru, input, "scan=does-not-exist", None).unwrap().cached);
        // A CLI of another version (decision 19) is not started: the
        // refusal names both versions, and nothing is cached.
        let old_lru = Mutex::new(Lru::new(4));
        let old = dump_of(&resolved(STUB_111), &old_lru, input, SCAN, None).unwrap_err();
        assert!(old.contains("the FASTag program it found is 1.11.0"), "{old}");
        assert_eq!(old_lru.lock().unwrap().len(), 0);
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn the_unknown_id_message_of_the_real_cli_is_the_reason() {
        // unknown.err: the G1 CLI's stderr for an unknown ID (exit 6).
        let r = last_line(&fixture("unknown.err")).unwrap();
        assert!(r.starts_with("-dump_spectrum: no spectrum of '") && r.contains("scan=does-not-exist"), "{r}");
    }

    #[test]
    fn dump_of_an_older_run_maps_its_removed_options() {
        let mut p = Map::new();
        p.insert("pick_profile".into(), Value::String("auto".into()));
        p.insert("max_peaks".into(), Value::String("300".into()));
        let a = dump_args(&abs("/d/run01.mzML"), "scan=1", Some(&p)).unwrap();
        assert!(!a.iter().any(|x| x == "auto"), "{a:?}");
        assert!(a.windows(2).any(|w| w[0] == "-max_peaks" && w[1] == "300"), "{a:?}");
    }
}
