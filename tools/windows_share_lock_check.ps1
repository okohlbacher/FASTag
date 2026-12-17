<#
  Windows share modes against an installed FASTag CLI (the release's bundled
  FASTag.exe): what a user's other programs do to FASTag's files while it
  runs, and the reverse. PowerShell 7 (.NET File APIs). Used by
  windows-installer-smoke.yml; any machine with an installed FASTag works.

    windows_share_lock_check.ps1 -Cli <install>\resources\fastag\bin\FASTag.exe -Out <dir>
                                 [-Copies 300] [-Repeat <gui\e2e-tauri\mzml.mjs>]

  A reader holds an existing output while FASTag commits a new run to that
  name (src/ReplaceFile.h: POSIX-semantics rename, MoveFileExW fallback, 10
  tries over ~1.5 s on sharing errors; OutputGuard rolls back on failure):
    A   FileShare.Read for the whole run (a reader without share-delete:
        many Windows programs): the commit must fail CLEARLY: exit 5, the
        message names the file and says to close the other program, the
        earlier output intact, no temporary or backup file left.
    A2  FileShare.ReadWrite for the whole run (the C runtime's fopen, Python's
        open(), std::ifstream): as A.
    B   FileShare.Read, closed 300 ms after the commit starts (its backup
        .<name>.fastag-bak-* appears): the retry must carry the commit: exit
        0, the new output in place.
    C   FileShare.Read | FileShare.Delete for the whole run (the share mode
        of the desktop app's results browser, browser.rs open_read): exit 0,
        the new output in place while the reader still reads the old bytes.
  FASTag holds its input while another program renames, deletes, replaces
  or writes it:
    D   a run on a larger mzML (-Copies repetitions of the bundled example,
        built with -Repeat, gui/e2e-tauri/mzml.mjs, through node); while it
        runs, rounds of: rename, delete, replace by rename (File.Move with
        overwrite), open for writing (closed at once, nothing written).
        FASTag's spectrum readers open the input without share-delete ON
        PURPOSE (ReplaceFile.h): rename, delete and replace must be refused
        in every round, and the run must end 0 with the same tags as a run
        without interference. Opening for writing is recorded, not judged.
    E   recorded, not judged: another program cuts the input to half its
        length in place 2 s into a run (the share mode lets writers in).
  Writes <Out>\share-lock.json and a job summary table; exits 1 when a case
  misses its expectation.
#>
param(
  [Parameter(Mandatory = $true)][string]$Cli,
  [Parameter(Mandatory = $true)][string]$Out,
  [int]$Copies = 300,
  [string]$Repeat = ''
)
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSVersion.Major -lt 7) { throw 'needs PowerShell 7 (pwsh)' }
if (-not (Test-Path $Cli)) { throw "no CLI at $Cli" }
$Install = Split-Path (Split-Path $Cli -Parent) -Parent     # resources\fastag
$Example = Join-Path $Install 'examples\Ecoli_MS2_small.mzML'
if (-not (Test-Path $Example)) { throw "no example at $Example" }
$W = Join-Path $Out 'share-lock'
Remove-Item -Recurse -Force $W -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $W | Out-Null
$Arm64 = (Get-CimInstance Win32_Processor | Select-Object -First 1).Architecture -eq 12
$results = [System.Collections.Generic.List[object]]::new()
$Sentinel = "OLD OUTPUT, written before the run`n"

Add-Type -TypeDefinition @'
using System;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
public static class FastagShare {
  // Closes @p fs @p delayMs after a file matching @p pattern appears in
  // @p dir; returns the ms since the start at which it appeared (-1: never,
  // the token ended the wait).
  public static Task<long> CloseAfter(FileStream fs, string dir, string pattern, int delayMs, CancellationToken ct) {
    return Task.Run(() => {
      var sw = Stopwatch.StartNew();
      try {
        while (!ct.IsCancellationRequested) {
          using (var e = Directory.EnumerateFiles(dir, pattern).GetEnumerator()) {
            if (e.MoveNext()) { long seen = sw.ElapsedMilliseconds; Thread.Sleep(delayMs); return seen; }
          }
          Thread.Sleep(2);
        }
        return -1L;
      } finally { fs.Dispose(); }
    });
  }
}
'@

function Start-Cli([string[]]$argv, [string]$cwd) {
  $psi = [System.Diagnostics.ProcessStartInfo]::new($Cli)
  foreach ($a in $argv) { $psi.ArgumentList.Add($a) }
  $psi.UseShellExecute = $false
  $psi.CreateNoWindow = $true
  $psi.RedirectStandardOutput = $true
  $psi.RedirectStandardError = $true
  $psi.WorkingDirectory = $cwd
  foreach ($v in @('OPENMS_DATA_PATH', 'FASTAG_TAXONOMY_DIR', 'FASTAG_TAXDB_CACHE', 'DOTNET_ROOT')) { $psi.Environment.Remove($v) | Out-Null }
  if ($Arm64) { $psi.Environment['MIMALLOC_DISABLE_REDIRECT'] = '1' }
  $p = [System.Diagnostics.Process]::Start($psi)
  $o = $p.StandardOutput.ReadToEndAsync(); $e = $p.StandardError.ReadToEndAsync()
  return [pscustomobject]@{ p = $p; o = $o; e = $e; t = [Diagnostics.Stopwatch]::StartNew() }
}
function Wait-Cli($r, [int]$seconds = 900) {
  if (-not $r.p.WaitForExit($seconds * 1000)) { $r.p.Kill($true); throw "the CLI did not end within $seconds s" }
  $r.p.WaitForExit()
  return [pscustomobject]@{ code = $r.p.ExitCode; text = $r.o.Result + $r.e.Result; seconds = [math]::Round($r.t.Elapsed.TotalSeconds, 2) }
}
function Get-Strays([string]$dir) { return , @(Get-ChildItem $dir -Force -Name | Where-Object { $_ -match '\.fastag-(tmp|bak)-' }) }
function Get-Rows([string]$tsv) { if (-not (Test-Path $tsv)) { return -1 }; return @(Get-Content $tsv | Where-Object { $_ -and -not $_.StartsWith('#') }).Count - 1 }
function Add-Result([string]$case, [string]$what, [string]$want, [string]$got, [bool]$ok, $detail) {
  $results.Add([pscustomobject]@{ case = $case; what = $what; expected = $want; observed = $got; ok = $ok; detail = $detail })
  Write-Host ("[{0}] {1}: {2} -- expected: {3}; observed: {4}" -f $(if ($ok) { 'ok' } else { 'FAIL' }), $case, $what, $want, $got)
}
function Tail([string]$t, [int]$n = 6) { return (($t -split "`r?`n" | Where-Object { $_ }) | Select-Object -Last $n) -join ' | ' }

# Each case in its own folder, input copied there, the output pre-existing
# (the earlier run's output, here a sentinel text).
function New-Case([string]$name) {
  $d = Join-Path $W $name
  New-Item -ItemType Directory -Force $d | Out-Null
  Copy-Item $Example (Join-Path $d 'in.mzML')
  $tsv = Join-Path $d 'in.tags.tsv'
  [IO.File]::WriteAllText($tsv, $Sentinel)
  return [pscustomobject]@{ dir = $d; in = (Join-Path $d 'in.mzML'); tsv = $tsv }
}
$Argv = { param($c) @('-in', $c.in, '-out', $c.tsv, '-threads', '2') }

# A reference run with nobody holding anything: its tags are what B and C must write.
$ref = New-Case 'reference'
$r = Wait-Cli (Start-Cli (& $Argv $ref) $ref.dir)
$refRows = Get-Rows $ref.tsv
Add-Result 'ref' 'no holder' 'exit 0, tags written' "exit $($r.code), $refRows rows, $($r.seconds) s" ($r.code -eq 0 -and $refRows -gt 0) (Tail $r.text)
$refHash = (Get-FileHash $ref.tsv).Hash

# --- A, A2: a holder without share-delete for the whole run.
foreach ($k in @(@{ n = 'A'; s = [IO.FileShare]::Read; w = 'FileShare.Read held all run' }, @{ n = 'A2'; s = [IO.FileShare]::ReadWrite; w = 'FileShare.ReadWrite held all run (fopen, Python open)' })) {
  $c = New-Case $k.n
  $fs = [IO.FileStream]::new($c.tsv, [IO.FileMode]::Open, [IO.FileAccess]::Read, $k.s)
  try { $r = Wait-Cli (Start-Cli (& $Argv $c) $c.dir) } finally { $fs.Dispose() }
  $kept = [IO.File]::ReadAllText($c.tsv) -eq $Sentinel
  $strays = Get-Strays $c.dir
  $msg = $r.text -match 'close it and run again' -and $r.text -match 'in\.tags\.tsv'
  $ok = $r.code -eq 5 -and $kept -and -not $strays.Count -and $msg
  Add-Result $k.n $k.w 'exit 5, message names in.tags.tsv and says close it, old output kept, no temporary files' ("exit {0} after {1} s; message {2}; old output kept {3}; strays {4}" -f $r.code, $r.seconds, $(if ($msg) { 'clear' } else { 'MISSING' }), $kept, $(if ($strays.Count) { $strays -join ',' } else { 'none' })) $ok (Tail $r.text 4)
}

# --- B: the holder lets go 300 ms after the commit starts.
$c = New-Case 'B'
$fs = [IO.FileStream]::new($c.tsv, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
$cts = [System.Threading.CancellationTokenSource]::new()
$watch = [FastagShare]::CloseAfter($fs, $c.dir, '.in.tags.tsv.fastag-bak-*', 300, $cts.Token)
try { $r = Wait-Cli (Start-Cli (& $Argv $c) $c.dir) } finally { $cts.Cancel(); $seen = $watch.GetAwaiter().GetResult() }
$new = (Get-FileHash $c.tsv).Hash -eq $refHash
$strays = Get-Strays $c.dir
Add-Result 'B' 'FileShare.Read, closed 300 ms after the commit began' 'exit 0 within the retry, new output = reference, no temporary files' ("exit {0} after {1} s; backup seen at {2} ms; new output {3}; strays {4}" -f $r.code, $r.seconds, $seen, $new, $(if ($strays.Count) { $strays -join ',' } else { 'none' })) ($r.code -eq 0 -and $new -and $seen -ge 0 -and -not $strays.Count) (Tail $r.text 4)

# --- C: the results browser's share mode (read | delete) for the whole run.
$c = New-Case 'C'
$fs = [IO.FileStream]::new($c.tsv, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read -bor [IO.FileShare]::Delete)
try {
  $r = Wait-Cli (Start-Cli (& $Argv $c) $c.dir)
  $buf = [byte[]]::new(256); $n = $fs.Read($buf, 0, 256)
  $oldSeen = [Text.Encoding]::UTF8.GetString($buf, 0, $n) -eq $Sentinel
} finally { $fs.Dispose() }
$new = (Get-FileHash $c.tsv).Hash -eq $refHash
$strays = Get-Strays $c.dir
Add-Result 'C' 'FileShare.Read|Delete held all run (results browser open_read)' 'exit 0, new output = reference, the holder still reads the old bytes' ("exit {0} after {1} s; new output {2}; holder read old bytes {3}; strays {4}" -f $r.code, $r.seconds, $new, $oldSeen, $(if ($strays.Count) { $strays -join ',' } else { 'none' })) ($r.code -eq 0 -and $new -and $oldSeen -and -not $strays.Count) (Tail $r.text 4)

# --- D: FASTag holds its input; another program renames, deletes, replaces, writes it.
if ($Repeat) {
  $d = Join-Path $W 'D'
  New-Item -ItemType Directory -Force $d | Out-Null
  $big = Join-Path $d 'big.mzML'
  $node = Get-Command node -ErrorAction SilentlyContinue
  if (-not $node) { throw 'no node on PATH for -Repeat' }
  $js = "import(process.argv[1]).then(m => m.repeatMzML(process.argv[2], process.argv[3], Number(process.argv[4]))).then(n => console.log(n), e => { console.error(e); process.exit(1) })"
  $n = & node --input-type=module -e $js ([Uri]::new((Resolve-Path $Repeat).Path).AbsoluteUri) $Example $big $Copies
  if ($LASTEXITCODE) { throw "mzml.mjs failed: $n" }
  $pristine = "$big.pristine"
  Copy-Item $big $pristine
  $other = Join-Path $d 'other.mzML'
  Copy-Item $Example $other
  Write-Host ("D: {0} spectra, {1:N0} MiB" -f $n, ((Get-Item $big).Length / 1MB))
  # Without interference first: its tags are the reference, its time the window.
  $tsv0 = Join-Path $d 'quiet.tags.tsv'
  $q = Wait-Cli (Start-Cli @('-in', $big, '-out', $tsv0, '-threads', '1') $d)
  $quietRows = Get-Rows $tsv0
  Add-Result 'D0' "run on $n spectra, nobody interferes" 'exit 0' "exit $($q.code) after $($q.seconds) s, $quietRows rows" ($q.code -eq 0 -and $quietRows -gt 0) (Tail $q.text 3)
  $tsv = Join-Path $d 'held.tags.tsv'
  $run = Start-Cli @('-in', $big, '-out', $tsv, '-threads', '1') $d
  $rounds = @()
  $bad = @()
  Start-Sleep -Milliseconds 700
  for ($i = 1; $i -le 8 -and -not $run.p.HasExited; $i++) {
    $at = [math]::Round($run.t.Elapsed.TotalSeconds, 1)
    $row = [ordered]@{ round = $i; at = $at }
    foreach ($op in @('rename', 'delete', 'replace', 'write-open')) {
      if ($run.p.HasExited) { $row[$op] = 'run ended'; continue }
      try {
        switch ($op) {
          'rename' { [IO.File]::Move($big, "$big.moved"); [IO.File]::Move("$big.moved", $big) }
          'delete' { [IO.File]::Delete($big); Copy-Item $pristine $big }
          'replace' { Copy-Item $other "$other.tmp"; [IO.File]::Move("$other.tmp", $big, $true); Copy-Item -Force $pristine $big }
          'write-open' { $h = [IO.FileStream]::new($big, [IO.FileMode]::Open, [IO.FileAccess]::Write, [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete); $h.Dispose() }
        }
        $row[$op] = 'ALLOWED'
        if ($op -ne 'write-open') { $bad += "round $i at $at s: $op allowed" }
      } catch {
        $e = $_.Exception
        while ($e.InnerException) { $e = $e.InnerException }
        $row[$op] = ("refused 0x{0:X8}" -f $e.HResult)
        Remove-Item "$other.tmp" -ErrorAction SilentlyContinue
      }
    }
    $rounds += [pscustomobject]$row
    Start-Sleep -Milliseconds 800
  }
  $r = Wait-Cli $run
  $rows = Get-Rows $tsv
  $same = (Test-Path $tsv) -and (Get-FileHash $tsv).Hash -eq (Get-FileHash $tsv0).Hash
  foreach ($x in $rounds) { Write-Host ("  round {0} at {1} s: rename {2}; delete {3}; replace {4}; write-open {5}" -f $x.round, $x.at, $x.rename, $x.delete, $x.replace, $x.'write-open') }
  $tried = @($rounds | Where-Object { $_.rename -ne 'run ended' }).Count
  $writable = @($rounds | Where-Object { $_.'write-open' -eq 'ALLOWED' }).Count
  Add-Result 'D' 'FASTag reads its input; rename, delete, replace by rename' 'refused in every round; run exit 0 with the quiet run''s tags' ("{0} rounds while running; allowed: {1}; exit {2} after {3} s; tags identical {4}" -f $tried, $(if ($bad.Count) { $bad -join '; ' } else { 'none' }), $r.code, $r.seconds, $same) ($tried -gt 0 -and -not $bad.Count -and $r.code -eq 0 -and $same) ([pscustomobject]@{ rounds = $rounds; tail = (Tail $r.text 4) })
  Add-Result 'D-w' 'FASTag reads its input; another program opens it for writing' 'recorded only (std::ifstream shares write)' ("writer could open the input in {0} of {1} rounds" -f $writable, $tried) $true $null

  # --- E (recorded, not judged): another program cuts the input to half its
  # length in place while FASTag reads it (what a writer the share mode lets
  # in can do; the same on POSIX).
  Copy-Item -Force $pristine $big
  $tsvE = Join-Path $d 'cut.tags.tsv'
  $run = Start-Cli @('-in', $big, '-out', $tsvE, '-threads', '1') $d
  Start-Sleep -Milliseconds 2000
  $how = 'the run ended first'
  if (-not $run.p.HasExited) {
    try {
      $h = [IO.FileStream]::new($big, [IO.FileMode]::Open, [IO.FileAccess]::Write, [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
      try { $h.SetLength([long]($h.Length / 2)) } finally { $h.Dispose() }
      $how = "cut to half at $([math]::Round($run.t.Elapsed.TotalSeconds, 1)) s"
    } catch {
      $e = $_.Exception; while ($e.InnerException) { $e = $e.InnerException }
      $how = ("the cut was refused 0x{0:X8} ({1})" -f $e.HResult, $e.Message)
    }
  }
  $r = Wait-Cli $run
  $rowsE = Get-Rows $tsvE
  Add-Result 'E' 'another program cuts the input in place during the run' 'recorded only' ("{0}; exit {1} after {2} s; {3} tag rows (undisturbed: {4})" -f $how, $r.code, $r.seconds, $rowsE, $quietRows) $true (Tail $r.text 4)
  Remove-Item $big, $pristine, "$big.moved" -ErrorAction SilentlyContinue
}

$results | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $Out 'share-lock.json')
if ($env:GITHUB_STEP_SUMMARY) {
  $lines = @('', '### Share locks (release CLI)', '', '| case | situation | expected | observed | |', '|---|---|---|---|---|')
  foreach ($x in $results) { $lines += "| $($x.case) | $($x.what) | $($x.expected) | $($x.observed) | $(if ($x.ok) { 'ok' } else { '**FAIL**' }) |" }
  $lines | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY
}
$failed = @($results | Where-Object { -not $_.ok })
if ($failed.Count) { Write-Host "::error::share-lock cases failed: $(($failed | ForEach-Object case) -join ', ')"; exit 1 }
Write-Host 'share-lock cases: all as expected'
