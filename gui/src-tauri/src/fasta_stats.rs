// The placement database's size and decoys, before a run (D. Tabb,
// 2026-12-16): -probe_input's fasta record has no residue count, and the
// floor -recon_min_length 0 derives from it steps with the database size
// (FastaFilter.cpp autoMinFilterLen). Counted as the CLI counts
// (ProteomeIndex::build, ResidueFold normResidue): letters, upper case;
// X, B, Z, J, U and O are no residues. The identifier is the header up to
// the first white space (OpenMS FASTAFile); a decoy is one whose identifier
// starts with an affix of -shortlist_decoy_affix, or ends with it for an
// affix that starts with '_' and does not end with one (Shortlist::isDecoy),
// in any case. Only counts leave this module, never the file's text.

use std::fs::File;
use std::io::{BufRead, BufReader};
use std::path::Path;

use serde::Serialize;

#[derive(Debug, Default, Clone, PartialEq, Eq, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct FastaStats {
    pub entries: u64,
    pub residues: u64,
    pub decoys: u64,
    pub decoy_residues: u64,
    /// The affix that marked the most decoys, as given; None without decoys.
    pub affix: Option<String>,
}

/// The counts of the FASTA read from @p r, by @p affixes.
pub(crate) fn count<R: BufRead>(mut r: R, affixes: &[String]) -> Result<FastaStats, String> {
    let given: Vec<&String> = affixes.iter().filter(|a| !a.is_empty()).collect();
    let rules: Vec<(String, bool)> = given
        .iter()
        .map(|a| {
            let l = a.to_ascii_lowercase();
            let suffix = l.starts_with('_') && !l.ends_with('_');
            (l, suffix)
        })
        .collect();
    let mut s = FastaStats::default();
    let mut hits = vec![0u64; rules.len()];
    let mut decoy = false;
    let mut line = Vec::new();
    loop {
        line.clear();
        if r.read_until(b'\n', &mut line).map_err(|e| e.to_string())? == 0 {
            break;
        }
        if line.first() == Some(&b'>') {
            s.entries += 1;
            let head = &line[1..];
            let end = head.iter().position(|b| b.is_ascii_whitespace()).unwrap_or(head.len());
            let id = String::from_utf8_lossy(&head[..end]).to_ascii_lowercase();
            let k = rules.iter().position(|(a, suffix)| if *suffix { id.ends_with(a.as_str()) } else { id.starts_with(a.as_str()) });
            decoy = k.is_some();
            if let Some(k) = k {
                s.decoys += 1;
                hits[k] += 1;
            }
        } else if s.entries > 0 {
            let n = line
                .iter()
                .filter(|b| b.is_ascii_alphabetic() && !matches!(b.to_ascii_uppercase(), b'X' | b'B' | b'Z' | b'J' | b'U' | b'O'))
                .count() as u64;
            s.residues += n;
            if decoy {
                s.decoy_residues += n;
            }
        }
    }
    // The first of the most frequent: the affix list's order breaks a tie.
    let best = hits.iter().enumerate().filter(|(_, n)| **n > 0).fold(None::<(usize, u64)>, |b, (k, n)| match b {
        Some((_, m)) if m >= *n => b,
        _ => Some((k, *n)),
    });
    s.affix = best.map(|(k, _)| given[k].clone());
    Ok(s)
}

pub(crate) fn stats_of(path: &Path, affixes: &[String]) -> Result<FastaStats, String> {
    // Ask before opening: Windows refuses to open a folder ("access denied").
    if !std::fs::metadata(path).map_err(|e| format!("{}: {e}", path.display()))?.is_file() {
        return Err(format!("{} is not a file", path.display()));
    }
    let f = File::open(path).map_err(|e| format!("{}: {e}", path.display()))?;
    count(BufReader::with_capacity(1 << 20, f), affixes)
}

/// The entries, residues and decoys of the FASTA @p path (the database tags
/// are placed on), off the main thread.
#[tauri::command]
pub async fn fasta_stats(path: String, affixes: Vec<String>) -> Result<FastaStats, String> {
    tauri::async_runtime::spawn_blocking(move || stats_of(Path::new(&path), &affixes)).await.map_err(|e| e.to_string())?
}

#[cfg(test)]
mod tests {
    use super::*;

    fn aff(v: &[&str]) -> Vec<String> {
        v.iter().map(|s| s.to_string()).collect()
    }

    #[test]
    fn counts_residues_and_decoys_as_the_cli_does() {
        let fasta = b">sp|P1|A desc\nACDEFGHIK\nLMNPQRSTVWY\n>rev_sp|P1|A\nKIHGFEDCA\n>tr|B|X_REV\nAXBZJUOacd*-12\n>DECOY_P2\nmmmm\r\n";
        let s = count(&fasta[..], &aff(&["DECOY_", "rev_", "", "_rev"])).unwrap();
        assert_eq!(s.entries, 4);
        // 20 + 9 + (A, a, c, d) + 4: X, B, Z, J, U, O, '*', '-', digits and '\r' are no residues.
        assert_eq!(s.residues, 20 + 9 + 4 + 4);
        // rev_sp|P1|A (prefix), tr|B|X_REV (suffix _rev, any case), DECOY_P2.
        assert_eq!(s.decoys, 3);
        assert_eq!(s.decoy_residues, 9 + 4 + 4);
        assert_eq!(s.affix.as_deref(), Some("DECOY_"), "a tie goes to the first affix listed");
    }

    #[test]
    fn a_target_only_database_has_no_decoys_and_no_affix() {
        let s = count(&b"text before a header\n>P1\nPEPTIDE\n>P2 rev_ in the description\nPEPTIDES\n"[..], &aff(&["rev_"])).unwrap();
        assert_eq!((s.entries, s.residues, s.decoys, s.affix), (2, 15, 0, None));
    }

    #[test]
    fn a_folder_is_refused() {
        assert!(stats_of(&std::env::temp_dir(), &[]).unwrap_err().contains("is not a file"));
    }
}
