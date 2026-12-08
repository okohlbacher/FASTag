// The options removed from the CLI (1.21, owner decisions Q25 and Q26):
// data/cli/removed-options.tsv, which gen-params.mjs copies into the
// manifest as `removed`. The CLI stops with exit 6 on a removed name or
// value, so a History Re-run maps the parameters a run of an older FASTag
// was sent (history.rs rerun_params) and says what changed in one line.
// The same rules and the same line as the renderer's
// gui/src/setup/removedOptions.ts, which maps presets, the last-used values
// and imported INI files:
//   drop                       the key goes; the default applies
//   rename:<new>               the value moves to <new>; one that is empty,
//                              false or the old default goes without a
//                              word, and so does the move when <new> holds
//                              a value other than its default: then <new>
//                              stays and the old key goes
//   set:<new>=<value>          a value that is not empty or false becomes
//                              <new> = <value>; an empty or false one goes
//   when:<old>:<new>=<value>   the value <old> becomes <new> = <value>; any
//                              other value (the old default) goes
//   replace:<new>              as rename, but the value replaces <new>
//                              whatever it holds (the old option won over
//                              the new one: -tag_lengths over -tag_length)
//   percent:<new>              a share f in (0, 1] becomes <new> = 100f%,
//                              after the renames, unless <new> is set (a
//                              count wins)
//   append:<new>=<item>        true adds <item> to the list <new> (in the
//                              order of its choices); false goes, any
//                              other value goes and is said
//   custom:complement_window   the three complement options of 1.20 become
//                              one -complement_window (complement_window)
//   custom:glyco, species,     the flags of 1.20 (C1: an output path switches
//   census                     its report on): true sets <x>_out auto
//                              unless a path is set; false clears a path
//                              1.20 ignored, said in the line, except the
//                              species report 1.20 wrote for -taxdb with
//                              -species_out (report_switch)
// A row with a value applies only when the saved value is that value; a
// value type:<t> says the option's type changed: a saved single value of a
// list option (-tag_length of 1.20) becomes a one-item list. A key that goes
// is named in the line unless its value was empty, false or the old default.

use std::sync::LazyLock;

use serde_json::{Map, Value};

use crate::fastag::{MANIFEST, PARAM_TYPES};

/// One row of removed-options.tsv.
#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) struct Row {
    pub name: String,
    /// Empty for the option itself; otherwise the removed value of a kept option.
    pub value: String,
    pub removed_in: String,
    pub app: String,
    /// The default in the last release that had the option ("" for none or
    /// for a value row): a saved value equal to it goes without being named.
    pub old_default: String,
    /// "ignore" (1.21.3, owner 2026-12-07): the CLI ignores an -ini item at
    /// old_default with a warning; the app names the dropped value even then,
    /// unless it is empty or false (-gap_groups false of 1.21 goes silently).
    pub ini_at_default: String,
}

pub(crate) static ROWS: LazyLock<Vec<Row>> = LazyLock::new(|| rows_of(MANIFEST));

fn rows_of(json: &str) -> Vec<Row> {
    let manifest: Value = serde_json::from_str(json).unwrap_or(Value::Null);
    let s = |r: &Value, k: &str| r.get(k).and_then(|v| v.as_str()).unwrap_or("").to_string();
    manifest
        .get("removed")
        .and_then(|v| v.as_array())
        .into_iter()
        .flatten()
        .map(|r| Row {
            name: s(r, "name"),
            value: s(r, "value"),
            removed_in: s(r, "removedIn"),
            app: s(r, "app"),
            old_default: s(r, "oldDefault"),
            ini_at_default: s(r, "iniAtDefault"),
        })
        .filter(|r| !r.name.is_empty())
        .collect()
}

/// What became of one saved key.
#[derive(Debug, Clone, PartialEq)]
pub(crate) enum Kind {
    Renamed,
    Set,
    Cleared,
    Dropped,
}

#[derive(Debug, Clone, PartialEq)]
pub(crate) struct Change {
    pub name: String,
    /// The saved value, as text (a switch as true or false).
    pub value: String,
    /// The row is about a value of the option, not the option itself.
    pub of_value: bool,
    pub kind: Kind,
    /// Renamed and Set: the option that holds it now, and its value.
    pub to: Option<String>,
    pub to_value: Option<Value>,
    /// Cleared: the paths it cleared (a report 1.20 did not write).
    pub cleared: Vec<String>,
    /// Named in the line (not an empty or false value that went).
    pub reported: bool,
    pub removed_in: String,
}

/// A saved value as text: a switch as true or false, a list space-separated.
fn text(v: &Value) -> String {
    match v {
        Value::String(s) => s.trim().to_string(),
        Value::Bool(b) => b.to_string(),
        Value::Number(n) => n.to_string(),
        Value::Array(a) => a.iter().map(text).filter(|s| !s.is_empty()).collect::<Vec<_>>().join(" "),
        _ => String::new(),
    }
}

fn unset(v: &Value) -> bool {
    let t = text(v);
    t.is_empty() || t == "false"
}

/// @p t is the old default @p d: the same text, or the same number ("700" and
/// "700.0", "0.005" and "5.0e-03").
fn at_old_default(t: &str, d: &str) -> bool {
    if d.is_empty() {
        return false;
    }
    if t == d {
        return true;
    }
    match (t.parse::<f64>(), d.parse::<f64>()) {
        (Ok(a), Ok(b)) => a == b,
        _ => false,
    }
}

/// @p a is an older release than @p b ("1.20.0" < "1.21"); no version is
/// older than any.
pub(crate) fn older_than(a: Option<&str>, b: &str) -> bool {
    let Some(a) = a.filter(|a| !a.is_empty()) else { return true };
    let parts = |s: &str| s.split('.').map(|x| x.parse::<u64>().unwrap_or(0)).collect::<Vec<_>>();
    let (pa, pb) = (parts(a), parts(b));
    for i in 0..pa.len().max(pb.len()) {
        let (x, y) = (pa.get(i).copied().unwrap_or(0), pb.get(i).copied().unwrap_or(0));
        if x != y {
            return x < y;
        }
    }
    false
}

enum Rule {
    Drop,
    Rename(String),
    Replace(String),
    Set(String, String),
    When(String, String, String),
    Percent(String),
    Append(String, String),
    Custom(String),
}

/// The handlers of custom:<handler>.
const CUSTOM: &[&str] = &["complement_window", "glyco", "species", "census"];

/// The reports a flag of 1.20 switched on, by the options that switch them
/// on since 1.21 (the census: its table or its summary).
pub(crate) const REPORT_SWITCH: &[(&str, &[&str])] =
    &[("glyco", &["glyco_out"]), ("species", &["species_out"]), ("census", &["census_out", "census_summary_out"])];


fn is_name(s: &str) -> bool {
    !s.is_empty() && s.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_')
}

/// "<new>=<value>" as (new, value).
fn assignment(s: &str) -> Option<(String, String)> {
    let (n, v) = s.split_once('=')?;
    is_name(n).then(|| (n.to_string(), v.to_string()))
}

fn parse_rule(app: &str) -> Option<Rule> {
    if app == "drop" {
        return Some(Rule::Drop);
    }
    if let Some(n) = app.strip_prefix("rename:") {
        return is_name(n).then(|| Rule::Rename(n.to_string()));
    }
    if let Some(n) = app.strip_prefix("replace:") {
        return is_name(n).then(|| Rule::Replace(n.to_string()));
    }
    if let Some(a) = app.strip_prefix("set:") {
        return assignment(a).map(|(n, v)| Rule::Set(n, v));
    }
    if let Some(n) = app.strip_prefix("percent:") {
        return is_name(n).then(|| Rule::Percent(n.to_string()));
    }
    if let Some(a) = app.strip_prefix("append:") {
        return assignment(a).filter(|(_, v)| !v.is_empty()).map(|(n, v)| Rule::Append(n, v));
    }
    if let Some(n) = app.strip_prefix("custom:") {
        return CUSTOM.contains(&n).then(|| Rule::Custom(n.to_string()));
    }
    if let Some(rest) = app.strip_prefix("when:") {
        // <old> is the shortest prefix before a ':' that leaves "<new>=<value>".
        for (i, _) in rest.match_indices(':') {
            if let Some((n, v)) = assignment(&rest[i + 1..]) {
                return Some(Rule::When(rest[..i].to_string(), n, v));
            }
        }
    }
    None
}

/// The value <new> = <value> of a set or when rule: a switch as true or
/// false (an option this app does not know: "true" and "false" too).
fn target_value(name: &str, v: &str) -> Value {
    let switch = PARAM_TYPES.get(name).is_none_or(|t| t.ty == "bool");
    match v {
        "true" if switch => Value::Bool(true),
        "false" if switch => Value::Bool(false),
        _ => Value::String(v.to_string()),
    }
}

/// A parameter's default as text, and its choices, from the manifest.
static DEFAULTS: LazyLock<std::collections::HashMap<String, (String, Vec<String>)>> = LazyLock::new(|| {
    let manifest: Value = serde_json::from_str(MANIFEST).unwrap_or(Value::Null);
    let strs = |v: Option<&Value>| v.and_then(|v| v.as_array()).into_iter().flatten().filter_map(|x| x.as_str().map(str::to_string)).collect::<Vec<_>>();
    manifest
        .get("params")
        .and_then(|v| v.as_array())
        .into_iter()
        .flatten()
        .filter_map(|p| {
            let n = p.get("name")?.as_str()?.to_string();
            Some((n, (p.get("default").map(text).unwrap_or_default(), strs(p.get("choices")))))
        })
        .collect()
});

/// @p rec holds a value of @p name other than its default (a name this app
/// does not know: any value but an empty one).
fn holds_value(rec: &Map<String, Value>, name: &str) -> bool {
    let Some(v) = rec.get(name) else { return false };
    let t = text(v);
    !t.is_empty() && !at_old_default(&t, DEFAULTS.get(name).map(|d| d.0.as_str()).unwrap_or(""))
}

/// A share as a percentage, by moving the decimal point of its text two places (as removedOptions.ts
/// percentText; the CLI moves it back the same way, so the run reads exactly the double 1.20 read):
/// "0.1" -> "10%", "1.0e-05" -> "0.001%"; None for no plain or exponent decimal.
fn percent_text(t: &str) -> Option<String> {
    let t = t.trim().trim_start_matches('+');
    let (mant, exp) = match t.find(['e', 'E']) {
        Some(i) => (&t[..i], t[i + 1..].parse::<i64>().ok()?),
        None => (t, 0),
    };
    let (ip, fp) = match mant.find('.') {
        Some(i) => (&mant[..i], &mant[i + 1..]),
        None => (mant, ""),
    };
    if (ip.is_empty() && fp.is_empty()) || !ip.chars().chain(fp.chars()).all(|c| c.is_ascii_digit()) {
        return None;
    }
    let digits = format!("{ip}{fp}");
    let point = ip.len() as i64 + exp + 2;
    let mut s = if point <= 0 {
        format!("0.{}{}", "0".repeat((-point) as usize), digits)
    } else if point as usize >= digits.len() {
        format!("{}{}", digits, "0".repeat(point as usize - digits.len()))
    } else {
        format!("{}.{}", &digits[..point as usize], &digits[point as usize..])
    };
    let lead = s.len() - s.trim_start_matches('0').len();
    if lead > 0 {
        let keep = if s[lead..].starts_with('.') || s[lead..].is_empty() { lead - 1 } else { lead };
        s = s[keep..].to_string();
    }
    if s.contains('.') {
        s = s.trim_end_matches('0').trim_end_matches('.').to_string();
    }
    Some(format!("{s}%"))
}

/// @p out with @p item added to its list @p to, in the order of the list's
/// choices (the order the CLI writes them in).
fn append_item(out: &mut Map<String, Value>, to: &str, item: &str) {
    let mut cur: Vec<String> = out.get(to).map(text).unwrap_or_default().split(' ').filter(|x| !x.is_empty()).map(str::to_string).collect();
    if !cur.iter().any(|x| x == item) {
        cur.push(item.to_string());
    }
    let order = DEFAULTS.get(to).map(|d| d.1.clone()).unwrap_or_default();
    cur.sort_by_key(|x| order.iter().position(|o| o == x).unwrap_or(order.len()));
    out.insert(to.to_string(), Value::Array(cur.into_iter().map(Value::String).collect()));
}

/// -complement_window from the 1.20 options -complement_tolerance (0.02),
/// -complement_tol_factor (0.5) and -complement_tolerance_unit (Da): auto
/// (auto:<x>Da off 0.02), <k>fragment, or <x>Da (empty at 0.02). The key
/// that decides it is named in the line; its value folds in silently.
fn complement_window(params: &Map<String, Value>, out: &mut Map<String, Value>, changes: &mut [Change], custom: &[usize]) {
    let get = |n: &str, d: &str| params.get(n).map(text).filter(|t| !t.is_empty()).unwrap_or_else(|| d.to_string());
    let unit = get("complement_tolerance_unit", "Da");
    let tol = get("complement_tolerance", "0.02");
    let at = at_old_default(&tol, "0.02");
    let (w, by): (String, &[&str]) = match unit.as_str() {
        "auto" => (if at { "auto".into() } else { format!("auto:{tol}Da") }, &["complement_tolerance_unit", "complement_tolerance"]),
        "fragment" => (format!("{}fragment", get("complement_tol_factor", "0.5")), &["complement_tolerance_unit", "complement_tol_factor"]),
        // 1.20 read a given -complement_tol_factor as a chosen window: fixed, not measured (auto by unit).
        _ => (
            if at && at_old_default(&get("complement_tol_factor", "0.5"), "0.5") { String::new() } else { format!("{tol}Da") },
            &["complement_tolerance", "complement_tol_factor"],
        ),
    };
    if w.is_empty() || holds_value(params, "complement_window") {
        return;
    }
    out.insert("complement_window".into(), Value::String(w.clone()));
    let mut first = true;
    for n in by {
        let Some(&i) = custom.iter().find(|&&i| changes[i].name == *n) else { continue };
        let c = &mut changes[i];
        c.kind = Kind::Set;
        c.to = Some("complement_window".into());
        c.to_value = Some(Value::String(w.clone()));
        c.reported = first;
        first = false;
    }
}

/// The flag @p c (-glyco, -species or -census of 1.20) in @p params: true
/// switches its report on at the path derived from -out (auto), unless a
/// path is set (it switches the report on now); any other value turns it
/// off (a preset's base may have it on) and clears a path 1.20 ignored
/// without the flag, and says so, except the species report 1.20 also
/// wrote for -taxdb with -species_out.
fn report_switch(c: &mut Change, params: &Map<String, Value>, out: &mut Map<String, Value>) {
    let Some((_, paths)) = REPORT_SWITCH.iter().find(|(f, _)| *f == c.name) else { return };
    let set: Vec<String> = paths.iter().filter(|n| params.get(**n).is_some_and(|v| !text(v).is_empty())).map(|n| n.to_string()).collect();
    // A file of 1.20 literally named auto is ./auto since 1.21 (auto names the derived path).
    let literal = |out: &mut Map<String, Value>| {
        for n in &set {
            if text(&params[n.as_str()]) == "auto" {
                out.insert(n.clone(), Value::String("./auto".into()));
            }
        }
    };
    if c.value == "true" {
        if !set.is_empty() {
            c.reported = false;
            literal(out);
        } else {
            out.insert(paths[0].to_string(), Value::String("auto".into()));
            c.kind = Kind::Set;
            c.to = Some(paths[0].to_string());
            c.to_value = Some(Value::String("auto".into()));
            c.reported = true;
        }
        return;
    }
    if !set.is_empty() && c.name == "species" && params.get("taxdb").is_some_and(|v| !text(v).is_empty()) {
        literal(out);
        return;
    }
    for n in *paths {
        out.insert(n.to_string(), Value::String(String::new()));
    }
    if !set.is_empty() {
        c.kind = Kind::Cleared;
        c.cleared = set;
        c.reported = true;
    }
}

/// @p params (the parameters a run was sent) with every removed name and
/// value mapped by @p rows, and what changed.
/// @p from: the app version that recorded them; None: before 1.21.
pub(crate) fn map_removed(params: &Map<String, Value>, from: Option<&str>, rows: &[Row]) -> (Map<String, Value>, Vec<Change>) {
    let mut out = params.clone();
    let mut changes = Vec::new();
    // percent and custom rows apply after the renames.
    let mut percents: Vec<(usize, String)> = Vec::new();
    let mut custom: Vec<usize> = Vec::new();
    let mut reports: Vec<usize> = Vec::new();
    for (name, v) in params {
        let live: Vec<&Row> = rows.iter().filter(|r| r.name == *name && older_than(from, &r.removed_in)).collect();
        let Some(row) = live.iter().find(|r| r.value.is_empty()).or_else(|| live.iter().find(|r| r.value == text(v))) else {
            continue;
        };
        let mut c = Change {
            name: name.clone(),
            value: text(v),
            of_value: !row.value.is_empty(),
            kind: Kind::Dropped,
            to: None,
            to_value: None,
            cleared: Vec::new(),
            reported: !unset(v) && (row.ini_at_default == "ignore" || !at_old_default(&text(v), &row.old_default)),
            removed_in: row.removed_in.clone(),
        };
        out.remove(name);
        match parse_rule(&row.app) {
            Some(Rule::Drop) => {}
            Some(Rule::Rename(to)) => {
                if c.reported && !holds_value(params, &to) {
                    rename(&mut out, &mut c, v, to);
                }
            }
            Some(Rule::Replace(to)) => {
                if c.reported {
                    rename(&mut out, &mut c, v, to);
                }
            }
            Some(Rule::Set(to, value)) => set(&mut out, &mut c, !unset(v), to, &value),
            Some(Rule::When(old, to, value)) => set(&mut out, &mut c, text(v) == old, to, &value),
            // Only a true switch adds its item; any other value goes.
            Some(Rule::Append(to, item)) => {
                if text(v) == "true" {
                    append_item(&mut out, &to, &item);
                    c.kind = Kind::Set;
                    c.to = Some(to);
                    c.to_value = Some(Value::String(item));
                    c.reported = true;
                }
            }
            Some(Rule::Percent(to)) => percents.push((changes.len(), to)),
            Some(Rule::Custom(h)) => if h == "complement_window" { custom.push(changes.len()) } else { reports.push(changes.len()) },
            // A rule this app cannot read: the key goes, and is said.
            None => c.reported = true,
        }
        changes.push(c);
    }
    for (i, to) in percents {
        let c = &mut changes[i];
        let f = c.value.parse::<f64>().unwrap_or(f64::NAN);
        let share = f > 0.0 && f <= 1.0;
        let Some(p) = percent_text(&c.value) else { continue };
        if !c.reported || !share || holds_value(&out, &to) {
            continue;
        }
        let v = Value::String(p);
        out.insert(to.clone(), v.clone());
        c.kind = Kind::Set;
        c.to = Some(to);
        c.to_value = Some(v);
    }
    if !custom.is_empty() {
        complement_window(params, &mut out, &mut changes, &custom);
    }
    for i in reports {
        report_switch(&mut changes[i], params, &mut out);
    }
    if older_than(from, "1.21") {
        shortlist_recipe(params, &mut out);
    }
    for (k, v) in out.iter_mut() {
        if matches!(v, Value::String(_) | Value::Number(_)) && retyped(k, rows) {
            let t = text(v);
            *v = Value::Array(if t.is_empty() { vec![] } else { vec![Value::String(t)] });
        }
    }
    (out, changes)
}

/// The implicit shortlist recipe of 1.15.4 to 1.20 (removedOptions.ts RECIPE): a tryptic shortlist run took
/// each value the run did not give; 1.21 has none (Q20), so a record of an older app gets the values its run
/// used (Q26), and a 1.20 switch off stays off. A record of the app: tag_length and extension were always sent
/// (RECIPE_ALWAYS_SENT), so they are given.
const RECIPE: [(&str, &str); 7] = [
    ("tag_length", "4"),
    ("extension", "6"),
    ("shortlist_min_spectra", "1"),
    ("recon_min_length", "6"),
    ("recon_missed_cleavages", "2"),
    ("shortlist_gapped", "on"),
    ("shortlist_max_evalue", "10"),
];

fn shortlist_recipe(params: &Map<String, Value>, out: &mut Map<String, Value>) {
    let t = |n: &str| params.get(n).map(text).unwrap_or_default();
    let gapped = t("shortlist_gapped") == "true";
    let run = ["shortlist_out", "fasta_out", "search_config_out"].iter().any(|n| !t(n).is_empty());
    let or = |n: &str, d: &str| Some(t(n)).filter(|x| !x.is_empty()).unwrap_or_else(|| d.to_string());
    let on = run && or("shortlist_protease", "trypsin") == "trypsin" && or("shortlist_defaults", "recipe") == "recipe";
    if !on {
        if t("shortlist_gapped") == "false" {
            out.insert("shortlist_gapped".into(), Value::String("off".into()));
        }
        return;
    }
    for (n, v) in RECIPE {
        let given = match n {
            "shortlist_gapped" => gapped,
            "tag_length" | "extension" => true,
            _ => holds_value(params, n),
        };
        if !given {
            out.insert(n.into(), Value::String(v.into()));
        }
    }
}

/// @p name is a list option whose type changed (a type:<t> row of @p rows):
/// a saved single value of it is read as a one-item list.
fn retyped(name: &str, rows: &[Row]) -> bool {
    rows.iter().any(|r| r.name == name && r.value.starts_with("type:")) && PARAM_TYPES.get(name).is_some_and(|t| t.ty == "string-list")
}

/// @p v moves to @p to (rename, replace).
fn rename(out: &mut Map<String, Value>, c: &mut Change, v: &Value, to: String) {
    out.insert(to.clone(), v.clone());
    c.kind = Kind::Renamed;
    c.to_value = Some(v.clone());
    c.to = Some(to);
}

fn set(out: &mut Map<String, Value>, c: &mut Change, hit: bool, to: String, value: &str) {
    if !hit {
        c.reported = false;
        return;
    }
    let v = target_value(&to, value);
    out.insert(to.clone(), v.clone());
    c.kind = Kind::Set;
    c.to = Some(to);
    c.to_value = Some(v);
    c.reported = true;
}

/// The most options the line names; the rest are counted.
const NAMED: usize = 6;

fn option_text(c: &Change) -> String {
    if c.of_value { format!("-{} {}", c.name, c.value) } else { format!("-{}", c.name) }
}

/// The one line that says what @p changes did, or "" when there is nothing
/// to say (removedOptions.ts removedSummary, word for word).
pub(crate) fn summary(changes: &[Change]) -> String {
    let said: Vec<&Change> = changes.iter().filter(|c| c.reported).collect();
    if said.is_empty() {
        return String::new();
    }
    // Renamed, then set, cleared, dropped; each by name.
    let rank = |k: &Kind| match k {
        Kind::Renamed => 0,
        Kind::Set => 1,
        Kind::Cleared => 2,
        Kind::Dropped => 3,
    };
    let mut order = said;
    order.sort_by(|a, b| rank(&a.kind).cmp(&rank(&b.kind)).then_with(|| a.name.cmp(&b.name)));
    let shown = &order[..order.len().min(NAMED)];
    let mut parts = Vec::new();
    for c in shown {
        let to = c.to.as_deref().unwrap_or("");
        match c.kind {
            Kind::Renamed => parts.push(format!("{} renamed to -{to}", option_text(c))),
            Kind::Set => {
                let v = c.to_value.as_ref().map(|v| if *v == Value::Bool(true) { String::new() } else { format!(" {}", text(v)) });
                parts.push(format!("{} is now -{to}{}", option_text(c), v.unwrap_or_default()))
            }
            Kind::Cleared => {
                let paths: Vec<String> = c.cleared.iter().map(|n| format!("-{n}")).collect();
                parts.push(format!("{} cleared (ignored without -{})", paths.join(", "), c.name))
            }
            Kind::Dropped => {}
        }
    }
    let dropped: Vec<&&Change> = shown.iter().filter(|c| c.kind == Kind::Dropped).collect();
    let mut versions: Vec<&str> = Vec::new();
    for c in &dropped {
        if !versions.contains(&c.removed_in.as_str()) {
            versions.push(&c.removed_in);
        }
    }
    for v in versions {
        let names: Vec<String> = dropped.iter().filter(|c| c.removed_in == v).map(|c| option_text(c)).collect();
        parts.push(format!("dropped (removed in {v}): {}", names.join(", ")));
    }
    let more = order.len() - shown.len();
    let more = if more > 0 { format!(" and {more} more") } else { String::new() };
    format!("Settings from an older FASTag: {}{more}.", parts.join("; "))
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn row(name: &str, value: &str, app: &str) -> Row {
        Row { name: name.into(), value: value.into(), removed_in: "1.21".into(), app: app.into(), old_default: String::new(), ini_at_default: String::new() }
    }

    fn obj(v: Value) -> Map<String, Value> {
        v.as_object().unwrap().clone()
    }

    #[test]
    fn each_rule_kind() {
        let rows = vec![
            row("gone", "", "drop"),
            row("old_name", "", "rename:new_name"),
            row("old_flag", "", "set:new_flag=true"),
            row("mode", "", "when:off:uniform=true"),
            row("series", "ax", "drop"),
            row("odd", "", "frobnicate"),
        ];
        let p = obj(json!({ "gone": "3", "old_name": "5", "old_flag": true, "mode": "off", "series": "ax", "odd": "1", "kept": "x" }));
        let (v, c) = map_removed(&p, None, &rows);
        assert_eq!(Value::Object(v), json!({ "new_name": "5", "new_flag": true, "uniform": true, "kept": "x" }));
        assert_eq!(c.len(), 6);
        assert!(c.iter().all(|c| c.reported));
        assert_eq!(
            summary(&c),
            "Settings from an older FASTag: -old_name renamed to -new_name; -mode is now -uniform; -old_flag is now -new_flag; dropped (removed in 1.21): -gone, -odd, -series ax."
        );
    }

    #[test]
    fn ini_at_default_ignore_is_named_at_the_old_default() {
        // 1.21.3 (owner 2026-12-07): the CLI warns for such an -ini item at its old default, so the app names it too.
        let r = Row { name: "budget".into(), value: String::new(), removed_in: "1.21.3".into(), app: "drop".into(), old_default: "0.0".into(), ini_at_default: "ignore".into() };
        for v in ["0.0", "0", "0.5"] {
            let (out, c) = map_removed(&obj(json!({ "budget": v, "kept": "x" })), Some("1.21.2"), std::slice::from_ref(&r));
            assert_eq!(Value::Object(out), json!({ "kept": "x" }));
            assert_eq!(summary(&c), "Settings from an older FASTag: dropped (removed in 1.21.3): -budget.");
        }
        let plain = Row { ini_at_default: String::new(), ..r };
        let (_, c) = map_removed(&obj(json!({ "budget": "0.0" })), Some("1.21.2"), &[plain]);
        assert!(!c[0].reported);
    }

    #[test]
    fn old_defaults_go_silently_and_a_set_name_stays() {
        let rows = vec![row("gone", "", "drop"), row("old_name", "", "rename:new_name"), row("old_flag", "", "set:x=true"), row("mode", "", "when:off:y=true")];
        let p = obj(json!({ "gone": "", "old_name": "5", "new_name": "6", "old_flag": false, "mode": "on" }));
        let (v, c) = map_removed(&p, None, &rows);
        assert_eq!(Value::Object(v), json!({ "new_name": "6" }));
        assert_eq!(summary(&c), "Settings from an older FASTag: dropped (removed in 1.21): -old_name.");
        // A value row applies to that value only.
        let (v, c) = map_removed(&obj(json!({ "series": "by" })), None, &[row("series", "ax", "drop")]);
        assert_eq!(Value::Object(v), json!({ "series": "by" }));
        assert!(c.is_empty());
    }

    #[test]
    fn a_record_of_the_removing_release_or_later_is_not_mapped() {
        let rows = vec![row("gone", "", "drop")];
        let p = obj(json!({ "gone": "3" }));
        assert!(map_removed(&p, Some("1.21.0"), &rows).1.is_empty());
        assert_eq!(map_removed(&p, Some("1.20.0"), &rows).1.len(), 1);
        assert!(older_than(None, "1.21") && older_than(Some("1.9.3"), "1.21") && !older_than(Some("1.22"), "1.21"));
        // 1.21.3 (a patch release removed -alkylation_alias_budget): patch levels count
        assert!(older_than(Some("1.21.2"), "1.21.3") && older_than(Some("1.21"), "1.21.3"));
        assert!(!older_than(Some("1.21.3"), "1.21.3") && !older_than(Some("1.21.10"), "1.21.3"));
    }

    #[test]
    fn at_most_six_are_named() {
        let rows: Vec<Row> = (0..9).map(|i| row(&format!("o{i}"), "", "drop")).collect();
        let p: Map<String, Value> = (0..9).map(|i| (format!("o{i}"), json!("1"))).collect();
        assert_eq!(summary(&map_removed(&p, None, &rows).1), "Settings from an older FASTag: dropped (removed in 1.21): -o0, -o1, -o2, -o3, -o4, -o5 and 3 more.");
    }

    #[test]
    fn the_manifest_table_is_read() {
        assert!(ROWS.iter().any(|r| r.name == "label_call_min_tags" && r.value.is_empty()));
        assert!(ROWS.iter().any(|r| r.name == "ion_series" && r.value == "ax"));
        for r in ROWS.iter() {
            assert!(parse_rule(&r.app).is_some(), "{}: {}", r.name, r.app);
            // A removed option is gone from the manifest; a removed value's option is not.
            assert_eq!(PARAM_TYPES.contains_key(&r.name), !r.value.is_empty(), "{}", r.name);
        }
    }

    #[test]
    fn a_value_at_the_old_default_goes_silently() {
        let mut r = row("knob", "", "drop");
        r.old_default = "5.0e-03".into();
        let mut p = Map::new();
        p.insert("knob".into(), Value::String("0.005".into()));
        let (_, c) = map_removed(&p, None, &[r.clone()]);
        assert!(!c[0].reported);
        p.insert("knob".into(), Value::String("0.01".into()));
        let (_, c) = map_removed(&p, None, &[r]);
        assert!(c[0].reported);
    }

    // 1.21 C merges: the rules of the real table, with the lines removedOptions.ts says too.
    fn line(v: Value) -> String {
        summary(&map_removed(&obj(v), None, &ROWS).1)
    }
    fn mapped(v: Value) -> Value {
        Value::Object(map_removed(&obj(v), None, &ROWS).0)
    }

    #[test]
    fn replace_wins_over_the_new_name_and_is_said_as_a_rename() {
        let rows = vec![row("old_list", "", "replace:new_list")];
        let (v, c) = map_removed(&obj(json!({ "old_list": ["5", "6"], "new_list": "7" })), None, &rows);
        assert_eq!(Value::Object(v), json!({ "new_list": ["5", "6"] }));
        assert_eq!(summary(&c), "Settings from an older FASTag: -old_list renamed to -new_list.");
        // Empty, or the old default: dropped without a word, the new name kept.
        let (v, c) = map_removed(&obj(json!({ "old_list": [], "new_list": "7" })), None, &rows);
        assert_eq!(Value::Object(v), json!({ "new_list": "7" }));
        assert!(c[0].kind == Kind::Dropped && !c[0].reported);
        let mut d = row("old_list", "", "replace:new_list");
        d.old_default = "4".into();
        assert_eq!(Value::Object(map_removed(&obj(json!({ "old_list": "4", "new_list": "7" })), None, &[d]).0), json!({ "new_list": "7" }));
        // The real table: the v1 preset "Ion trap Café" (tests/fixtures/settings-v1.json).
        assert_eq!(mapped(json!({ "tag_length": "7", "tag_lengths": ["5", "6"] })), json!({ "tag_length": ["5", "6"] }));
        assert_eq!(line(json!({ "tag_length": "7", "tag_lengths": ["5", "6"] })), "Settings from an older FASTag: -tag_lengths renamed to -tag_length.");
    }

    #[test]
    fn rename_drops_an_old_default_and_keeps_a_new_name_off_its_default() {
        assert_eq!(mapped(json!({ "tag_lengths": ["3", "4"], "tag_length": "3" })), json!({ "tag_length": ["3", "4"] }));
        assert_eq!(line(json!({ "tag_lengths": ["3", "4"], "tag_length": "3" })), "Settings from an older FASTag: -tag_lengths renamed to -tag_length.");
        // A single -tag_length of 1.20 is a one-item list (its type:int row).
        // -tag_lengths replaces -tag_length (replace:, as 1.20 ran it).
        assert_eq!(mapped(json!({ "tag_lengths": ["4"], "tag_length": "5" })), json!({ "tag_length": ["4"] }));
        assert_eq!(line(json!({ "tag_lengths": ["4"], "tag_length": "5" })), "Settings from an older FASTag: -tag_lengths renamed to -tag_length.");
        // A rename keeps a new name off its default: -recon_fasta a file over -recon_proteome.
        assert_eq!(line(json!({ "recon_proteome": "human", "recon_fasta": "/d/x.fasta" })), "Settings from an older FASTag: dropped (removed in 1.21): -recon_proteome.");
        assert_eq!(mapped(json!({ "tag_lengths": [], "tag_length": "3" })), json!({ "tag_length": ["3"] }));
        assert_eq!(line(json!({ "tag_lengths": [], "tag_length": "3", "subsample_spectra": "0", "recon_proteome": "" })), "");
        assert_eq!(mapped(json!({ "recon_proteome": "human" })), json!({ "recon_fasta": "human" }));
        assert_eq!(mapped(json!({ "recon_proteome": "human", "recon_fasta": "/d/x.fasta" })), json!({ "recon_fasta": "/d/x.fasta" }));
    }

    #[test]
    fn percent_after_the_renames_and_a_count_wins() {
        assert_eq!(mapped(json!({ "subsample_fraction": "0.1" })), json!({ "subsample": "10%" }));
        assert_eq!(line(json!({ "subsample_fraction": "0.1" })), "Settings from an older FASTag: -subsample_fraction is now -subsample 10%.");
        assert_eq!(mapped(json!({ "subsample_fraction": "0.07", "subsample_spectra": "0" })), json!({ "subsample": "7%" }));
        assert_eq!(mapped(json!({ "subsample_fraction": "0.1", "subsample_spectra": "500" })), json!({ "subsample": "500" }));
        assert_eq!(
            line(json!({ "subsample_fraction": "0.1", "subsample_spectra": "500" })),
            "Settings from an older FASTag: -subsample_spectra renamed to -subsample; dropped (removed in 1.21): -subsample_fraction."
        );
        let (v, c) = map_removed(&obj(json!({ "subsample_fraction": "0.0" })), None, &ROWS);
        assert!(v.is_empty() && c[0].kind == Kind::Dropped && !c[0].reported);
        let (_, c) = map_removed(&obj(json!({ "subsample_fraction": "1.5" })), None, &ROWS);
        assert!(c[0].kind == Kind::Dropped && c[0].reported);
    }

    #[test]
    fn append_adds_a_column_in_the_order_of_the_choices() {
        let flags = json!({ "res_conf": true, "terminus": true, "proforma": false });
        assert_eq!(mapped(flags.clone()), json!({ "columns": ["terminus", "res_conf"] }));
        assert_eq!(line(flags), "Settings from an older FASTag: -res_conf is now -columns res_conf; -terminus is now -columns terminus.");
        assert_eq!(mapped(json!({ "columns": ["res_conf"], "terminus": true })), json!({ "columns": ["terminus", "res_conf"] }));
        assert_eq!(line(json!({ "terminus": false, "proforma": false, "res_conf": false })), "");
        // A value that is no switch adds nothing, and is said.
        assert_eq!(mapped(json!({ "res_conf": "ture" })), json!({}));
        assert_eq!(line(json!({ "res_conf": "ture" })), "Settings from an older FASTag: dropped (removed in 1.21): -res_conf.");
    }

    #[test]
    fn three_complement_options_become_one_window() {
        let fragment = json!({ "complement_tolerance": "0.02", "complement_tol_factor": "0.7", "complement_tolerance_unit": "fragment" });
        assert_eq!(mapped(fragment.clone()), json!({ "complement_window": "0.7fragment" }));
        assert_eq!(line(fragment.clone()), "Settings from an older FASTag: -complement_tolerance_unit is now -complement_window 0.7fragment.");
        assert_eq!(mapped(json!({ "complement_tolerance_unit": "auto", "complement_tolerance": "0.02" })), json!({ "complement_window": "auto" }));
        assert_eq!(mapped(json!({ "complement_tolerance_unit": "auto", "complement_tolerance": "0.03" })), json!({ "complement_window": "auto:0.03Da" }));
        assert_eq!(
            line(json!({ "complement_tolerance_unit": "Da", "complement_tolerance": "0.05" })),
            "Settings from an older FASTag: -complement_tolerance is now -complement_window 0.05Da."
        );
        let default = json!({ "complement_tolerance_unit": "Da", "complement_tolerance": "0.02", "complement_tol_factor": "0.5" });
        assert_eq!(mapped(default.clone()), json!({}));
        assert_eq!(line(default), "");
        // A factor given under unit Da made 1.20 keep the fixed window (no auto by unit).
        assert_eq!(mapped(json!({ "complement_tol_factor": "2" })), json!({ "complement_window": "0.02Da" }));
        // A window that is set stays.
        let mut set = fragment.clone();
        set["complement_window"] = json!("0.01Da");
        assert_eq!(mapped(set.clone()), json!({ "complement_window": "0.01Da" }));
        assert_eq!(line(set), "Settings from an older FASTag: dropped (removed in 1.21): -complement_tol_factor, -complement_tolerance_unit.");
    }

    // 1.21 C1 and Q12 (removedOptions.test.ts says the same lines).
    #[test]
    fn a_report_flag_of_1_20_becomes_its_path() {
        assert_eq!(mapped(json!({ "glyco": true })), json!({ "glyco_out": "auto" }));
        assert_eq!(
            line(json!({ "glyco": true, "species": true, "census": true })),
            "Settings from an older FASTag: -census is now -census_out auto; -glyco is now -glyco_out auto; -species is now -species_out auto."
        );
        // A path that is set switches its report on: nothing changes, nothing is said.
        assert_eq!(mapped(json!({ "species": true, "species_out": "/d/s.tsv" })), json!({ "species_out": "/d/s.tsv" }));
        assert_eq!(line(json!({ "species": true, "species_out": "/d/s.tsv" })), "");
        assert_eq!(mapped(json!({ "census": true, "census_summary_out": "/d/c.tsv" })), json!({ "census_summary_out": "/d/c.tsv" }));
        // Off: a path 1.20 ignored is cleared, and said.
        assert_eq!(mapped(json!({ "glyco": false, "glyco_out": "/d/g.tsv" })), json!({ "glyco_out": "" }));
        // Off over a base that has it on (a preset): the report stays off.
        assert_eq!(mapped(json!({ "census": false })), json!({ "census_out": "", "census_summary_out": "" }));
        assert_eq!(line(json!({ "glyco": false, "glyco_out": "/d/g.tsv" })), "Settings from an older FASTag: -glyco_out cleared (ignored without -glyco).");
        assert_eq!(
            line(json!({ "census": false, "census_out": "/d/c.tsv", "census_summary_out": "/d/s.tsv" })),
            "Settings from an older FASTag: -census_out, -census_summary_out cleared (ignored without -census)."
        );
        assert_eq!(line(json!({ "glyco": false, "glyco_out": "", "species": false, "species_out": "", "census": false })), "");
        // The species report 1.20 wrote for -taxdb with -species_out keeps its path.
        let taxdb = json!({ "species": false, "species_out": "/d/s.tsv", "taxdb": "/d/x.taxdb" });
        assert_eq!(mapped(taxdb.clone()), json!({ "species_out": "/d/s.tsv", "taxdb": "/d/x.taxdb" }));
        assert_eq!(line(taxdb), "");
        assert_eq!(line(json!({ "species": false, "species_out": "/d/s.tsv" })), "Settings from an older FASTag: -species_out cleared (ignored without -species).");
    }

    #[test]
    fn shortlist_gapped_of_1_20_is_on_or_the_default() {
        assert_eq!(mapped(json!({ "shortlist_gapped": true, "shortlist_defaults": "plain" })), json!({ "shortlist_gapped": "on" }));
        assert_eq!(
            line(json!({ "shortlist_gapped": true, "shortlist_defaults": "plain" })),
            "Settings from an older FASTag: -shortlist_gapped true is now -shortlist_gapped on; dropped (removed in 1.21): -shortlist_defaults."
        );
        // Off stays off (a base may have it on).
        assert_eq!(mapped(json!({ "shortlist_gapped": false, "shortlist_defaults": "recipe" })), json!({ "shortlist_gapped": "off" }));
        assert_eq!(line(json!({ "shortlist_gapped": false, "shortlist_defaults": "recipe" })), "");
        assert_eq!(mapped(json!({ "shortlist_gapped": "off" })), json!({ "shortlist_gapped": "off" }));
    }

    #[test]
    fn a_1_20_report_file_named_auto_is_dot_slash_auto() {
        assert_eq!(mapped(json!({ "glyco": true, "glyco_out": "auto" })), json!({ "glyco_out": "./auto" }));
        assert_eq!(mapped(json!({ "census": true, "census_summary_out": "auto" })), json!({ "census_summary_out": "./auto" }));
    }

    // removedOptions.test.ts says the same.
    #[test]
    fn a_tryptic_shortlist_record_of_1_20_gets_the_recipe_values_it_ran_with() {
        let sl = json!({ "shortlist_out": "/d/a.sl.tsv", "recon_fasta": "/d/db.fasta" });
        let mut rec = sl.clone();
        rec["shortlist_max_evalue"] = json!("100");
        let mut want = rec.clone();
        for (k, v) in [("shortlist_min_spectra", "1"), ("recon_min_length", "6"), ("recon_missed_cleavages", "2"), ("shortlist_gapped", "on")] {
            want[k] = json!(v);
        }
        assert_eq!(mapped(rec), want);
        let mut plain = sl.clone();
        plain["shortlist_defaults"] = json!("plain");
        assert_eq!(mapped(plain), sl);
        assert_eq!(mapped(json!({ "shortlist_defaults": "plain", "shortlist_gapped": false })), json!({ "shortlist_gapped": "off" }));
    }

    #[test]
    fn a_share_moves_its_decimal_point_and_keeps_every_digit() {
        assert_eq!(percent_text("0.1").as_deref(), Some("10%"));
        assert_eq!(percent_text("0.123456789").as_deref(), Some("12.3456789%"));
        assert_eq!(percent_text("0.000000001").as_deref(), Some("0.0000001%"));
        assert_eq!(percent_text("1").as_deref(), Some("100%"));
        assert_eq!(percent_text("1.0e-05").as_deref(), Some("0.001%"));
        assert_eq!(percent_text("0.25").as_deref(), Some("25%"));
        assert_eq!(percent_text("x"), None);
    }
}
