// Export INI (GUI-DESIGN 3 S1, 6.7): the session's parameters as a TOPP INI
// that the CLI reads back with -ini.
//
// TOPPBase's -write_ini stores the default parameters, updated only from
// -ini (TOPPBase.cpp:252-287; FASTag.cpp keeps that precedence), so a
// `FASTag <argv> -write_ini out` would drop every command-line value. The
// GUI therefore writes the run's argv as a temporary INI and lets the CLI
// merge it: `FASTag -ini <tmp> -write_ini <out>`. The items come from the
// very argv a run of the same request is given (fastag.rs build_args), so
// the INI cannot say anything the run would not do. The temporary file is
// removed again and never appears in an argv, History or Copy command.

use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

use tauri::AppHandle;

use crate::fastag::{self, RunParams};
use crate::lifetime;

/// A parameter's value as an INI holds it.
#[derive(Clone, Debug, PartialEq)]
pub enum IniValue {
    Scalar(String),
    List(Vec<String>),
}

/// One ITEM or ITEMLIST of the exported INI.
#[derive(Clone, Debug, PartialEq)]
pub struct IniItem {
    pub name: String,
    /// The INI type: int, double, string, input-file, output-file (a bool
    /// is a string with the value true, as TOPPBase writes it).
    pub ty: &'static str,
    pub value: IniValue,
}

/// Parameters the app manages and an exported INI leaves to the CLI's own
/// default: -progress is added to every GUI run for the progress bar, and a
/// CLI user running the INI wants the plain log.
const APP_MANAGED: [&str; 1] = ["progress"];

fn ini_type(t: &str) -> &'static str {
    match t {
        "int" => "int",
        "double" => "double",
        "input-file" => "input-file",
        "output-file" => "output-file",
        _ => "string",
    }
}

/// The INI items of @p argv, an argv build_args produced (no binary): each
/// `-name value`, each switch `-name` (true), each list `-name a b ...`
/// (empty for a list cleared with `-name ''`). Tokens that are no option of
/// the tool are skipped; build_args never emits one.
pub fn items_from_argv(argv: &[String]) -> Vec<IniItem> {
    let types = &*fastag::PARAM_TYPES;
    let is_option = |tok: &str| tok.strip_prefix('-').is_some_and(|n| types.contains_key(n));
    let mut items = Vec::new();
    let mut i = 0;
    while i < argv.len() {
        let tok = &argv[i];
        i += 1;
        let Some(name) = tok.strip_prefix('-') else { continue };
        let Some(fastag::ParamType { ty: t, item_type: item, .. }) = types.get(name) else { continue };
        if APP_MANAGED.contains(&name) {
            continue;
        }
        match t.as_str() {
            "bool" => items.push(IniItem { name: name.into(), ty: "string", value: IniValue::Scalar("true".into()) }),
            "string-list" => {
                let mut vals = Vec::new();
                while i < argv.len() && !is_option(&argv[i]) {
                    if !argv[i].is_empty() {
                        vals.push(argv[i].clone());
                    }
                    i += 1;
                }
                let ty = if item.as_deref() == Some("int") { "int" } else if item.as_deref() == Some("double") { "double" } else { "string" };
                items.push(IniItem { name: name.into(), ty, value: IniValue::List(vals) });
            }
            other => {
                let Some(v) = argv.get(i) else { break };
                i += 1;
                if v.is_empty() {
                    continue; // -in "" before a file is chosen: nothing to store
                }
                items.push(IniItem { name: name.into(), ty: ini_type(other), value: IniValue::Scalar(v.clone()) });
            }
        }
    }
    items
}

fn esc(s: &str) -> String {
    let mut o = String::with_capacity(s.len());
    for c in s.chars() {
        match c {
            '&' => o.push_str("&amp;"),
            '<' => o.push_str("&lt;"),
            '>' => o.push_str("&gt;"),
            '"' => o.push_str("&quot;"),
            '\'' => o.push_str("&apos;"),
            '\n' => o.push_str("&#10;"),
            '\r' => o.push_str("&#13;"),
            '\t' => o.push_str("&#9;"),
            c => o.push(c),
        }
    }
    o
}

/// @p items as a TOPP INI (Param_1_8_0) for the tool FASTag, instance 1.
pub fn ini_xml(items: &[IniItem]) -> String {
    let mut x = String::from(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<PARAMETERS version=\"1.8.0\">\n  <NODE name=\"FASTag\">\n    <NODE name=\"1\">\n",
    );
    for it in items {
        match &it.value {
            IniValue::Scalar(v) => {
                x.push_str(&format!("      <ITEM name=\"{}\" value=\"{}\" type=\"{}\" />\n", esc(&it.name), esc(v), it.ty))
            }
            IniValue::List(vs) => {
                x.push_str(&format!("      <ITEMLIST name=\"{}\" type=\"{}\">\n", esc(&it.name), it.ty));
                for v in vs {
                    x.push_str(&format!("        <LISTITEM value=\"{}\"/>\n", esc(v)));
                }
                x.push_str("      </ITEMLIST>\n");
            }
        }
    }
    x.push_str("    </NODE>\n  </NODE>\n</PARAMETERS>\n");
    x
}

/// The CLI writes its INI as UTF-8 but declares ISO-8859-1, so reading it
/// back with -ini turns a non-ASCII path ("Café") into mojibake ("CafÃ©").
/// A file with non-ASCII text is given the declaration of what it is; an
/// ASCII-only file is left byte for byte as the CLI wrote it.
pub fn fix_declaration(bytes: &[u8]) -> Option<Vec<u8>> {
    if bytes.is_ascii() || std::str::from_utf8(bytes).is_err() {
        return None;
    }
    let text = std::str::from_utf8(bytes).ok()?;
    let end = text.find("?>")?;
    let decl = &text[..end];
    if !decl.starts_with("<?xml") {
        return None;
    }
    let fixed = decl.replace("encoding=\"ISO-8859-1\"", "encoding=\"UTF-8\"");
    (fixed != decl).then(|| format!("{fixed}{}", &text[end..]).into_bytes())
}

/// A temporary file name no other export uses.
fn temp_ini(dir: &Path) -> PathBuf {
    use std::sync::atomic::{AtomicU64, Ordering};
    static SEQ: AtomicU64 = AtomicU64::new(0);
    let n = SEQ.fetch_add(1, Ordering::Relaxed);
    let t = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
    dir.join(format!("fastag-export-{}-{t}-{n}.ini", std::process::id()))
}

/// What Export INI wrote.
#[derive(serde::Serialize, Debug)]
pub struct IniExport {
    /// The INI the CLI wrote.
    pub dest: String,
    /// The parameters it was given beyond its defaults.
    pub items: usize,
}

/// Export @p params to @p dest through the CLI @p cmd (the binary, or the
/// stub in the tests), with the temporary INI in @p tmp_dir.
pub fn export_with(mut cmd: Command, params: &RunParams, dest: &Path, tmp_dir: &Path) -> Result<IniExport, String> {
    if !dest.is_absolute() {
        return Err(format!("{} is not an absolute path", dest.display()));
    }
    let args = fastag::build_args(params);
    let items = items_from_argv(&args);
    // A save dialog does not prevent selecting an input, FASTA or report.
    // Use the resolved argv, including implicit species/glyco reports, and
    // the same alias check as the summary export before the CLI can write.
    let files = items.iter().filter_map(|item| match (&item.value, item.ty) {
        (IniValue::Scalar(path), "input-file" | "output-file") => Some(path.clone()),
        _ => None,
    }).chain(crate::outputs::inputs_of(&args)).chain(params.protect.iter().cloned()).chain(crate::outputs::resolved_outputs(&args));
    let dest_text = dest.to_string_lossy();
    if let Some(path) = files.into_iter().find(|path| crate::report::same_file(&dest_text, path)) {
        return Err(format!("cannot export INI to {}: it is a run input or output ({path}); choose another name", dest.display()));
    }
    let tmp = temp_ini(tmp_dir);
    std::fs::write(&tmp, ini_xml(&items)).map_err(|e| format!("cannot write the temporary INI {}: {e}", tmp.display()))?;
    cmd.arg("-ini")
        .arg(&tmp)
        .arg("-write_ini")
        .arg(dest)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());
    // Started by the spawner thread like every CLI child (lifetime.rs); on
    // Windows in a job of its own, which is closed once it has ended.
    let out = lifetime::spawn_cli(cmd).and_then(|(c, _job)| c.wait_with_output());
    let _ = std::fs::remove_file(&tmp);
    let out = out.map_err(|e| format!("cannot start FASTag: {e}"))?;
    if !out.status.success() {
        let text = format!("{}\n{}", String::from_utf8_lossy(&out.stdout), String::from_utf8_lossy(&out.stderr));
        let why = text.lines().rev().find(|l| !l.trim().is_empty()).unwrap_or("no message").trim().to_string();
        return Err(format!("FASTag could not write the INI ({why})"));
    }
    let bytes = std::fs::read(dest).map_err(|e| format!("FASTag wrote no INI at {}: {e}", dest.display()))?;
    if let Some(fixed) = fix_declaration(&bytes) {
        std::fs::write(dest, fixed).map_err(|e| format!("cannot write {}: {e}", dest.display()))?;
    }
    Ok(IniExport { dest: dest.display().to_string(), items: items.len() })
}

/// Export INI: the request a run would be given, written to @p dest as an
/// INI the CLI runs with `FASTag -ini <dest>`.
#[tauri::command]
pub async fn export_ini(app: AppHandle, params: RunParams, dest: String) -> Result<IniExport, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let r = fastag::resolve_binary(&app);
        if r.source == "missing" {
            return Err("the FASTag command-line tool is not in this app".to_string());
        }
        // Started like the probe: a short child that ends on its own.
        let mut cmd = Command::new(&r.bin);
        fastag::no_console_window(&mut cmd);
        if let Some(d) = &r.data {
            cmd.env("OPENMS_DATA_PATH", d);
        }
        fastag::cli_env(&mut cmd);
        lifetime::die_with_parent(&mut cmd);
        refuse_recorded(&app, Path::new(&dest))?;
        export_with(cmd, &params, Path::new(&dest), &std::env::temp_dir())
    })
    .await
    .unwrap_or_else(|e| Err(format!("export failed: {e}")))
}

/// A settings file is never written over a file of a run this app recorded
/// (its input or an output, any spelling of it: report::same_file).
// ponytail: F2's guard::refuse (#164) is the one rule for every save; call it
// here instead once #164 is merged (it also covers the files Results reads).
fn refuse_recorded(app: &AppHandle, dest: &Path) -> Result<(), String> {
    refuse_recorded_in(crate::history::dir(app).as_deref(), dest)
}

/// refuse_recorded with the history in @p dir: every record (review round
/// 6: not only the newest 1,000), its input, outputs and every argument that
/// names a file, and nothing inside a folder of earlier files.
fn refuse_recorded_in(dir: Option<&Path>, dest: &Path) -> Result<(), String> {
    // Any spelling: a case variant, a link to the folder (review round 7).
    let real = dest.parent().and_then(|p| p.canonicalize().ok());
    let earlier = |p: &Path| p.ancestors().any(|a| a.file_name().and_then(|n| n.to_str()).is_some_and(|n| n.to_ascii_lowercase().starts_with(crate::outputs::EARLIER_PREFIX)));
    if earlier(dest) || real.as_deref().is_some_and(earlier) {
        return Err(format!("cannot write {}: it is in a folder of earlier results FASTag set aside (choose another folder)", dest.display()));
    }
    if std::fs::symlink_metadata(dest).is_err() {
        return Ok(());
    }
    let d = dest.to_string_lossy();
    let Some(dir) = dir else { return Ok(()) };
    for rec in crate::history::list(dir, usize::MAX) {
        let cwd = rec.cwd.as_deref().map(Path::new);
        let args = rec.argv.iter().skip(1).filter(|a| !a.is_empty() && !a.starts_with('-')).map(|a| match (Path::new(a).is_absolute(), cwd) {
            (false, Some(c)) => c.join(a),
            _ => PathBuf::from(a),
        });
        let backups = rec.aside.iter().map(|[_, kept]| PathBuf::from(kept));
        let files = std::iter::once(PathBuf::from(&rec.input)).chain(rec.output_paths()).chain(args).chain(backups);
        if let Some(p) = files.into_iter().find(|p| crate::report::same_file(&d, &p.to_string_lossy())) {
            return Err(format!("cannot write {}: it is {}, a file of the run of {} (choose another name)", dest.display(), p.display(), rec.input));
        }
    }
    Ok(())
}

/// The largest settings file Import reads or a preset export writes: an INI
/// of every FASTag parameter is about 60 kB.
const SETTINGS_FILE_MAX: u64 = 2 * 1024 * 1024;

/// The extensions of a settings file: a TOPP INI (-write_ini, Export INI…)
/// and a preset file (Export preset…).
fn settings_kind(p: &Path) -> Option<&'static str> {
    match p.extension().and_then(|e| e.to_str()).map(|e| e.to_ascii_lowercase()).as_deref() {
        Some("ini") | Some("xml") => Some("ini"),
        Some("json") => Some("preset"),
        _ => None,
    }
}

/// The text of the settings file @p path (Import settings…, a dropped .ini):
/// only a regular .ini, .xml or .json file, read to at most
/// SETTINGS_FILE_MAX through the one open handle. The CLI writes UTF-8
/// under an ISO-8859-1 declaration (fix_declaration): bytes that are not
/// UTF-8 are read as Latin-1, as the declaration says.
pub fn read_settings_file(path: &Path) -> Result<String, String> {
    use std::io::Read;
    if settings_kind(path).is_none() {
        return Err(format!("{} is not a settings file (.ini or a preset .json)", path.display()));
    }
    let f = std::fs::File::open(path).map_err(|e| format!("cannot read {}: {e}", path.display()))?;
    let m = f.metadata().map_err(|e| format!("cannot read {}: {e}", path.display()))?;
    if !m.is_file() {
        return Err(format!("{} is not a file", path.display()));
    }
    let mut bytes = Vec::new();
    f.take(SETTINGS_FILE_MAX + 1).read_to_end(&mut bytes).map_err(|e| format!("cannot read {}: {e}", path.display()))?;
    if bytes.len() as u64 > SETTINGS_FILE_MAX {
        return Err(format!("{} is too large for a settings file", path.display()));
    }
    Ok(match String::from_utf8(bytes) {
        Ok(s) => s,
        Err(e) => e.into_bytes().iter().map(|&b| b as char).collect(),
    })
}

/// @p text is a preset file as Export preset… writes it.
fn is_preset_text(text: &str) -> bool {
    serde_json::from_str::<serde_json::Value>(text).is_ok_and(|v| v.get("fastagPreset") == Some(&serde_json::json!(1)) && v.get("preset").is_some_and(|p| p.is_object()))
}

/// Write the preset file @p text to @p path (the path the save dialog
/// confirmed, a .json name): never over a folder or another kind of file,
/// through a temporary file of a fresh name created anew (never one that is
/// there, never through a link) and a rename, so a failed write leaves no
/// half file. The rename replaces an existing preset file on every platform.
pub fn write_settings_file(path: &Path, text: &str) -> Result<(), String> {
    use std::io::Write;
    let name = path.file_name().and_then(|n| n.to_str()).unwrap_or("");
    if !name.to_ascii_lowercase().ends_with(".json") {
        return Err(format!("{} is not a preset file (.json)", path.display()));
    }
    if !path.is_absolute() {
        return Err(format!("{} is not an absolute path", path.display()));
    }
    if text.len() as u64 > SETTINGS_FILE_MAX || !is_preset_text(text) {
        return Err("not a FASTag preset".into());
    }
    if let Ok(m) = std::fs::symlink_metadata(path) {
        if !m.is_file() {
            return Err(format!("{} is not a file", path.display()));
        }
    }
    let dir = path.parent().ok_or_else(|| format!("{} has no folder", path.display()))?;
    let tmp = temp_ini(dir).with_extension("json.tmp");
    let mut f = std::fs::OpenOptions::new().write(true).create_new(true).open(&tmp).map_err(|e| format!("cannot write {}: {e}", path.display()))?;
    let wrote = f.write_all(text.as_bytes()).and_then(|_| f.sync_all());
    drop(f);
    if let Err(e) = wrote.and_then(|_| std::fs::rename(&tmp, path)) {
        let _ = std::fs::remove_file(&tmp);
        return Err(format!("cannot write {}: {e}", path.display()));
    }
    Ok(())
}

/// The settings files the renderer may read by path: those dropped on the
/// window (drop.rs: the OS named them). A picked one is read where it is
/// picked (settings_file_open), so no other path is readable.
#[derive(Default)]
pub struct SettingsGrants(pub std::sync::Mutex<Vec<PathBuf>>);

/// A settings file the user picked: its path and text.
#[derive(serde::Serialize)]
pub struct SettingsFile {
    pub path: String,
    pub text: String,
}

/// Import settings…: the open dialog for an INI or a preset file, and its
/// text (None: no file was picked).
#[tauri::command]
pub async fn settings_file_open(app: AppHandle) -> Result<Option<SettingsFile>, String> {
    use tauri_plugin_dialog::DialogExt;
    tauri::async_runtime::spawn_blocking(move || {
        let Some(picked) = app.dialog().file().add_filter("FASTag settings (INI, preset)", &["ini", "xml", "json"]).blocking_pick_file() else {
            return Ok(None);
        };
        let path = picked.into_path().map_err(|e| e.to_string())?;
        let text = read_settings_file(&path)?;
        Ok(Some(SettingsFile { path: path.display().to_string(), text }))
    })
    .await
    .unwrap_or_else(|e| Err(format!("import failed: {e}")))
}

/// A dropped settings file's text: only a path drop.rs routed as one.
#[tauri::command]
pub fn settings_file_read(grants: tauri::State<'_, SettingsGrants>, path: String) -> Result<String, String> {
    let p = PathBuf::from(&path);
    // A grant is used once (review round 2): the file read is the one dropped.
    let granted = grants
        .0
        .lock()
        .map(|mut g| match g.iter().position(|x| x == &p) {
            Some(i) => {
                g.remove(i);
                true
            }
            None => false,
        })
        .unwrap_or(false);
    if !granted {
        return Err(format!("{path} was not dropped on the window"));
    }
    read_settings_file(&p)
}

/// Export preset…: the save dialog (named @p name), and the preset file
/// @p text written there. None: no file was chosen.
#[tauri::command]
pub async fn settings_file_save(app: AppHandle, name: String, text: String) -> Result<Option<String>, String> {
    use tauri_plugin_dialog::DialogExt;
    if !is_preset_text(&text) {
        return Err("not a FASTag preset".into());
    }
    tauri::async_runtime::spawn_blocking(move || {
        let Some(chosen) = app.dialog().file().add_filter("FASTag preset", &["json"]).set_file_name(name).blocking_save_file() else {
            return Ok(None);
        };
        // Written where the dialog confirmed it, never renamed after (review
        // round 2: a changed name could replace another file unasked); a
        // name without .json is refused.
        let path = chosen.into_path().map_err(|e| e.to_string())?;
        refuse_recorded(&app, &path)?;
        write_settings_file(&path, &text)?;
        Ok(Some(path.display().to_string()))
    })
    .await
    .unwrap_or_else(|e| Err(format!("export failed: {e}")))
}

/// The items of a TOPP INI by name, for the round-trip tests: every ITEM's
/// value and every ITEMLIST's items, entities decoded.
#[cfg(test)]
pub fn parse_ini(xml: &str) -> std::collections::HashMap<String, IniValue> {
    fn attr(line: &str, key: &str) -> Option<String> {
        let pat = format!(" {key}=\"");
        let s = line.find(&pat)? + pat.len();
        let e = line[s..].find('"')? + s;
        Some(unesc(&line[s..e]))
    }
    fn unesc(s: &str) -> String {
        s.replace("&lt;", "<")
            .replace("&gt;", ">")
            .replace("&quot;", "\"")
            .replace("&apos;", "'")
            .replace("&#10;", "\n")
            .replace("&#13;", "\r")
            .replace("&#9;", "\t")
            .replace("&amp;", "&")
    }
    let mut out = std::collections::HashMap::new();
    let mut list: Option<(String, Vec<String>)> = None;
    for line in xml.lines() {
        let l = line.trim_start();
        if l.starts_with("<ITEMLIST ") {
            list = attr(l, "name").map(|n| (n, Vec::new()));
        } else if l.starts_with("<LISTITEM ") {
            if let (Some((_, vs)), Some(v)) = (list.as_mut(), attr(l, "value")) {
                vs.push(v);
            }
        } else if l.starts_with("</ITEMLIST>") {
            if let Some((n, vs)) = list.take() {
                out.insert(n, IniValue::List(vs));
            }
        } else if l.starts_with("<ITEM ") {
            if let (Some(n), Some(v)) = (attr(l, "name"), attr(l, "value")) {
                out.insert(n, IniValue::Scalar(v));
            }
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;

    /// @p p ("/d/a.mzML") as an absolute path on this platform: "C:/d/a.mzML" on Windows,
    /// where a path without a drive is not absolute.
    fn abs(p: &str) -> String {
        if cfg!(windows) { format!("C:{p}") } else { p.to_string() }
    }
    /// A request whose "/d/..." paths are abs("/d/...").
    fn on_d(json: &str) -> String {
        json.replace("\"/d/", &format!("\"{}", abs("/d/")))
    }
    /// @p name made absolute against the folder abs("/d"), the way build_args does it.
    fn in_d(name: &str) -> String {
        std::path::Path::new(&abs("/d")).join(name).display().to_string()
    }


    fn rp(json: &str) -> RunParams {
        serde_json::from_str(json).unwrap()
    }
    fn argv(json: &str) -> Vec<String> {
        fastag::build_args(&rp(json))
    }
    fn scalar(s: &str) -> IniValue {
        IniValue::Scalar(s.into())
    }
    fn by_name(items: &[IniItem]) -> HashMap<String, IniValue> {
        items.iter().map(|i| (i.name.clone(), i.value.clone())).collect()
    }

    #[test]
    fn items_are_the_argv_of_the_same_request() {
        let a = argv(
            &on_d(r#"{"in":"/d/a.mzML","out":"/d/a.tags.tsv","params":{"tag_length":"5","species":true,"glyco":false,
               "fragment_tolerance":"0.3","fragment_tolerance_unit":"Da","tag_lengths":["5","6"],
               "fixed_modifications":[],"digest_out":"a.digest.tsv","threads":"0"}}"#),
        );
        let items = items_from_argv(&a);
        let m = by_name(&items);
        assert_eq!(m.get("in"), Some(&scalar(&abs("/d/a.mzML"))));
        assert_eq!(m.get("out"), Some(&scalar(&abs("/d/a.tags.tsv"))));
        assert_eq!(m.get("tag_length"), Some(&scalar("5")));
        assert_eq!(m.get("species"), Some(&scalar("true")));
        // A switch that is off is not in the argv, so the CLI default (off) stays.
        assert!(!m.contains_key("glyco"));
        assert_eq!(m.get("tag_lengths"), Some(&IniValue::List(vec!["5".into(), "6".into()])));
        // Cleared on purpose: an empty list, not the Carbamidomethyl default.
        assert_eq!(m.get("fixed_modifications"), Some(&IniValue::List(vec![])));
        // A relative report path is the absolute one the run is given.
        assert_eq!(m.get("digest_out"), Some(&scalar(&in_d("a.digest.tsv"))));
        assert_eq!(m.get("threads"), Some(&scalar("0")));
        // -progress is the GUI's own; an exported INI leaves it to the CLI.
        assert!(!m.contains_key("progress"));
        let ty = |n: &str| items.iter().find(|i| i.name == n).unwrap().ty;
        assert_eq!((ty("tag_length"), ty("fragment_tolerance"), ty("in"), ty("digest_out")), ("int", "double", "input-file", "output-file"));
        assert_eq!((ty("tag_lengths"), ty("fixed_modifications"), ty("species")), ("int", "string", "string"));
    }

    #[test]
    fn negative_numbers_and_dash_file_names_stay_values() {
        let a = argv(&on_d(r#"{"in":"/d/a.mzML","out":"/d/o.tsv","params":{"subsample_seed":"-1","fasta":"-db.fasta"}}"#));
        let m = by_name(&items_from_argv(&a));
        assert_eq!(m.get("subsample_seed"), Some(&scalar("-1")));
        assert_eq!(m.get("fasta"), Some(&scalar(&in_d("-db.fasta"))));
    }

    #[test]
    fn the_xml_escapes_every_value_and_parses_back() {
        let items = items_from_argv(&argv(
            r#"{"in":"/d/Café & <x> \"q\" 'a'/a.mzML","out":"/d/o.tsv","params":{"variable_modifications":["Phospho (S)","Oxidation (M)"]}}"#,
        ));
        let xml = ini_xml(&items);
        assert!(xml.starts_with("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"));
        assert!(xml.contains("&amp; &lt;x&gt; &quot;q&quot; &apos;a&apos;"));
        assert_eq!(parse_ini(&xml), by_name(&items));
    }

    #[test]
    fn the_declaration_is_fixed_only_for_non_ascii_text() {
        let ascii = b"<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n<PARAMETERS/>\n";
        assert_eq!(fix_declaration(ascii), None);
        let utf8 = "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n<ITEM value=\"Café\"/>\n";
        assert_eq!(
            String::from_utf8(fix_declaration(utf8.as_bytes()).unwrap()).unwrap(),
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<ITEM value=\"Café\"/>\n"
        );
        // Real Latin-1 bytes are what they say they are.
        assert_eq!(fix_declaration(b"<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><x v=\"Caf\xE9\"/>"), None);
    }

    // Review round 6: a settings file never replaces a file of any recorded
    // run (an argument file too), nor lands in a folder of earlier files.
    #[test]
    fn a_settings_file_is_never_written_over_a_recorded_runs_file() {
        let d = std::env::temp_dir().join(format!("fastag-refuse-recorded-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let template = d.join("template.ini");
        std::fs::write(&template, "<ITEM/>").unwrap();
        let rec: crate::history::RunRecord = serde_json::from_value(serde_json::json!({
            "id": "1-1", "input": d.join("a.mzML").display().to_string(), "outputs": ["a.tags.tsv"],
            "cwd": d.display().to_string(), "argv": ["FASTag", "-comet_template", "template.ini"],
            "status": "ok", "start": 1, "end": 2, "cleanup": {"removed": [], "renamed": [], "failed": []}
        }))
        .unwrap();
        crate::history::append(&d, &rec).unwrap();
        assert!(refuse_recorded_in(Some(&d), &template).unwrap_err().contains("a file of the run"));
        assert!(refuse_recorded_in(Some(&d), &d.join("new.ini")).is_ok());
        let other = d.join("other.ini");
        std::fs::write(&other, "x").unwrap();
        assert!(refuse_recorded_in(Some(&d), &other).is_ok());
        assert!(refuse_recorded_in(None, &d.join(".fastag-earlier-1-2-0").join("files").join("x.json")).is_err());
        assert!(refuse_recorded_in(None, &d.join(".FASTAG-EARLIER-1-2-0").join("files").join("x.json")).is_err(), "a case variant");
        #[cfg(unix)]
        {
            std::fs::create_dir_all(d.join(".fastag-earlier-9").join("files")).unwrap();
            std::os::unix::fs::symlink(d.join(".fastag-earlier-9").join("files"), d.join("alias")).unwrap();
            assert!(refuse_recorded_in(None, &d.join("alias").join("run.search.json")).is_err(), "a link to the folder");
        }
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn settings_files_are_read_and_written_only_as_settings() {
        let d = std::env::temp_dir().join(format!("fastag-settings-file-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let ini = d.join("run01.ini");
        std::fs::write(&ini, b"<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><ITEM value=\"Caf\xE9\"/>").unwrap();
        assert!(read_settings_file(&ini).unwrap().contains("Caf\u{e9}"), "Latin-1 bytes read as such");
        std::fs::write(&ini, "<ITEM value=\"Café\"/>").unwrap();
        assert!(read_settings_file(&ini).unwrap().contains("Café"));
        // Not a settings file, a folder, too large: refused.
        let tsv = d.join("run01.tags.tsv");
        std::fs::write(&tsv, "x").unwrap();
        assert!(read_settings_file(&tsv).unwrap_err().contains("not a settings file"));
        std::fs::create_dir_all(d.join("dir.ini")).unwrap();
        assert!(read_settings_file(&d.join("dir.ini")).is_err());
        let big = d.join("big.json");
        std::fs::write(&big, vec![b' '; (SETTINGS_FILE_MAX + 1) as usize]).unwrap();
        assert!(read_settings_file(&big).unwrap_err().contains("too large"));
        // A preset file: its ending, and preset text only (review round 1).
        let preset = "{\"fastagPreset\":1,\"name\":\"Lab\",\"preset\":{\"v\":2,\"base\":\"defaults\",\"diff\":{}}}";
        let p = d.join("lab.fastag-preset.json");
        write_settings_file(&p, preset).unwrap();
        assert_eq!(std::fs::read_to_string(&p).unwrap(), preset);
        // Over an existing preset file: replaced, no temporary file left.
        write_settings_file(&p, preset).unwrap();
        assert_eq!(std::fs::read_dir(&d).unwrap().filter(|e| e.as_ref().unwrap().file_name().to_string_lossy().ends_with(".tmp")).count(), 0);
        // A .json name the save dialog confirmed is written as it is.
        write_settings_file(&d.join("other.json"), preset).unwrap();
        assert!(write_settings_file(&d.join("x.ini"), preset).unwrap_err().contains("not a preset file"));
        assert!(write_settings_file(&d.join("y.fastag-preset.json"), "{\"other\": true}").unwrap_err().contains("not a FASTag preset"));
        std::fs::create_dir_all(d.join("folder.fastag-preset.json")).unwrap();
        assert!(write_settings_file(&d.join("folder.fastag-preset.json"), preset).unwrap_err().contains("not a file"));
        assert!(write_settings_file(Path::new("rel.fastag-preset.json"), preset).unwrap_err().contains("not an absolute path"));
        assert_eq!(std::fs::read_to_string(&tsv).unwrap(), "x");
        std::fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_relative_destination_is_refused() {
        let e = export_with(Command::new("true"), &rp(r#"{"in":"","out":""}"#), Path::new("x.ini"), &std::env::temp_dir());
        assert!(e.unwrap_err().contains("not an absolute path"));
    }

    #[test]
    fn export_never_overwrites_run_files_or_their_aliases() {
        let d = std::env::temp_dir().join(format!("fastag-ini-protect-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let p = rp(&serde_json::json!({
            "in": d.join("input.mzML"), "out": "run.tags.tsv",
            "params": {"fasta": "proteins.fasta", "digest_out": "run.digest.tsv", "species": true, "glyco": true}
        }).to_string());
        // Even a not-yet-written output is reserved for the run. Existing
        // files must keep their original bytes, and no CLI or temp file is needed.
        for name in ["input.mzML", "proteins.fasta", "run.tags.tsv", "run.digest.tsv", "run.tags.species.tsv", "run.tags.glyco.tsv"] {
            let file = d.join(name);
            let fail = |dest: &Path| {
                let err = export_with(Command::new("fastag-export-must-not-start"), &p, dest, &d).unwrap_err();
                assert!(err.contains("run input or output"), "{}: {err}", dest.display());
            };
            fail(&file);
            assert!(!file.exists());
            std::fs::write(&file, b"keep original data").unwrap();
            fail(&file);
            fail(&d.join(".").join(name));
            #[cfg(unix)]
            {
                let link = d.join("alias.ini");
                std::os::unix::fs::symlink(&file, &link).unwrap();
                fail(&link);
                std::fs::remove_file(&link).unwrap();
                std::fs::hard_link(&file, &link).unwrap();
                fail(&link);
                std::fs::remove_file(&link).unwrap();
            }
            assert_eq!(std::fs::read(&file).unwrap(), b"keep original data");
        }
        assert_eq!(std::fs::read_dir(&d).unwrap().count(), 6);
        std::fs::remove_dir_all(d).unwrap();
    }

    // The round trip of the acceptance test (GUI-DESIGN 10 P2a): export,
    // then the CLI's effective parameters under `-ini <export>` equal the
    // GUI run's argv over the CLI's defaults.
    #[cfg(unix)]
    mod round_trip {
        use super::*;

        const STUB: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/../testing/stub-fastag/FASTag");

        fn dir(name: &str) -> PathBuf {
            let d = std::env::temp_dir().join(format!("fastag-ini-{}-{name}", std::process::id()));
            let _ = std::fs::remove_dir_all(&d);
            std::fs::create_dir_all(&d).unwrap();
            d
        }

        /// The installed FASTag CLI: FASTAG_REAL_CLI, else FASTag on PATH.
        /// None when there is none (the GUI CI job has only the stub).
        fn real_cli() -> Option<PathBuf> {
            if let Ok(p) = std::env::var("FASTAG_REAL_CLI") {
                return Some(PathBuf::from(p)).filter(|p| p.exists());
            }
            let out = Command::new("sh").arg("-c").arg("command -v FASTag").output().ok()?;
            let p = String::from_utf8_lossy(&out.stdout).trim().to_string();
            (!p.is_empty() && out.status.success()).then(|| PathBuf::from(p))
        }

        fn stub() -> Command {
            let mut c = Command::new("sh");
            c.arg(STUB);
            c
        }

        fn run_ok(mut cmd: Command) -> std::process::Output {
            let out = cmd.stdin(Stdio::null()).output().expect("start the CLI");
            assert!(out.status.success(), "CLI failed: {}", String::from_utf8_lossy(&out.stderr));
            out
        }

        // A request with every kind of value: numbers (one negative-free
        // double the CLI writes as 0.3), a unit, a switch, two lists (one
        // cleared against a non-empty default), a report path relative to
        // the input folder, and a folder with non-ASCII and XML characters.
        fn request(d: &Path, stem: &str) -> String {
            let input = d.join("Ecoli_MS2_small.mzML");
            serde_json::json!({
                "in": input.display().to_string(),
                "out": format!("{stem}.tags.tsv"),
                "params": {
                    "tag_length": "4", "extension": "2", "max_tags": "20",
                    "fragment_tolerance": "0.3", "fragment_tolerance_unit": "Da",
                    "proforma": true, "diversity": false,
                    "fixed_modifications": [], "variable_modifications": ["Oxidation (M)"],
                    "digest_out": format!("{stem}.digest.tsv"), "threads": "1", "max_evalue": ""
                }
            })
            .to_string()
        }

        /// The effective parameters of @p argv over @p defaults: what the
        /// CLI runs with when given that argv.
        fn effective(defaults: &HashMap<String, IniValue>, argv: &[String]) -> HashMap<String, IniValue> {
            let mut m = defaults.clone();
            for it in items_from_argv(argv) {
                m.insert(it.name, it.value);
            }
            m
        }

        /// Numbers compare as numbers: the CLI writes 20 as 20.0.
        fn same(a: &HashMap<String, IniValue>, b: &HashMap<String, IniValue>) -> Vec<String> {
            let num = |v: &IniValue| match v {
                IniValue::Scalar(s) => s.parse::<f64>().ok(),
                _ => None,
            };
            let mut keys: Vec<&String> = a.keys().chain(b.keys()).collect();
            keys.sort();
            keys.dedup();
            keys.into_iter()
                .filter(|k| *k != "version")
                .filter(|k| {
                    let (x, y) = (a.get(*k), b.get(*k));
                    match (x.and_then(num), y.and_then(num)) {
                        (Some(p), Some(q)) => p != q,
                        _ => x != y,
                    }
                })
                .map(|k| format!("{k}: {:?} vs {:?}", a.get(k), b.get(k)))
                .collect()
        }

        fn fixture(d: &Path) {
            let src = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/fixtures/Ecoli_MS2_small.mzML");
            std::fs::copy(src, d.join("Ecoli_MS2_small.mzML")).unwrap();
        }

        #[test]
        fn export_ini_round_trip_with_the_stub_cli() {
            eprintln!("Export INI round trip: stub CLI ({STUB})");
            let d = dir("stub Café &");
            fixture(&d);
            let p = rp(&request(&d, "a"));
            let dest = d.join("exported.ini");
            let r = export_with(stub(), &p, &dest, &d).expect("export");
            // The temporary INI is gone again.
            let left: Vec<_> = std::fs::read_dir(&d)
                .unwrap()
                .filter_map(|e| e.ok())
                .filter(|e| e.file_name().to_string_lossy().starts_with("fastag-export-"))
                .collect();
            assert!(left.is_empty(), "temporary INI left behind");
            let exported = parse_ini(&std::fs::read_to_string(&dest).unwrap());
            // The stub has no defaults of its own: its INI is the given items,
            // which are the run's argv.
            let want = effective(&HashMap::new(), &fastag::build_args(&p));
            assert_eq!(same(&exported, &want), Vec::<String>::new());
            assert_eq!(r.items, want.len());
            // A run with -ini reads its input and output from the INI.
            let mut run = stub();
            run.arg("-ini").arg(&dest);
            run_ok(run);
            assert!(d.join("a.tags.tsv").exists(), "the -ini run wrote no -out");
        }

        #[test]
        fn a_failing_cli_reports_why_and_leaves_no_temporary_file() {
            let d = dir("fail");
            let p = rp(r#"{"in":"/nowhere/a.mzML","out":"/nowhere/a.tags.tsv"}"#);
            let mut c = stub();
            c.env("STUB_INI_FAIL", "1");
            let e = export_with(c, &p, &d.join("x.ini"), &d).unwrap_err();
            assert!(e.contains("stub told to fail"), "{e}");
            assert_eq!(std::fs::read_dir(&d).unwrap().count(), 0);
        }

        #[test]
        fn export_ini_round_trip_with_the_real_cli() {
            let Some(cli) = real_cli() else {
                eprintln!("Export INI round trip: no real FASTag CLI (FASTAG_REAL_CLI or PATH); covered by the stub test only");
                return;
            };
            eprintln!("Export INI round trip: real CLI {}", cli.display());
            let d = dir("real Café & <x>");
            fixture(&d);
            // The CLI's own defaults.
            let defaults_ini = d.join("defaults.ini");
            let mut c = Command::new(&cli);
            c.arg("-write_ini").arg(&defaults_ini);
            run_ok(c);
            let defaults = parse_ini(&std::fs::read_to_string(&defaults_ini).unwrap());

            // 1. The effective parameters of `-ini <export>` are the run's.
            let p = rp(&request(&d, "ini"));
            let dest = d.join("exported.ini");
            export_with(Command::new(&cli), &p, &dest, &d).expect("export");
            let reread = d.join("reread.ini");
            let mut c = Command::new(&cli);
            c.arg("-ini").arg(&dest).arg("-write_ini").arg(&reread);
            run_ok(c);
            let eff = parse_ini(&std::fs::read_to_string(&reread).unwrap());
            let want = effective(&defaults, &fastag::build_args(&p));
            assert_eq!(same(&eff, &want), Vec::<String>::new(), "effective parameters differ");

            // 2. And the runs agree: the GUI's argv and `-ini <export>` write
            // the same tags and the same digest report.
            let gui = rp(&request(&d, "gui"));
            let mut c = Command::new(&cli);
            c.args(fastag::build_args(&gui)).current_dir(&d);
            run_ok(c);
            let mut c = Command::new(&cli);
            c.arg("-ini").arg(&dest).current_dir(&d);
            run_ok(c);
            let read = |n: &str| std::fs::read(d.join(n)).unwrap_or_else(|e| panic!("{n}: {e}"));
            assert!(!read("gui.tags.tsv").is_empty());
            assert_eq!(read("gui.tags.tsv"), read("ini.tags.tsv"), "tags differ");
            assert!(!read("gui.digest.tsv").is_empty());
            assert_eq!(read("gui.digest.tsv"), read("ini.digest.tsv"), "digest reports differ");
        }
    }
}
