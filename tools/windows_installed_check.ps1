<#
  Installs the Windows desktop app (the NSIS installer) silently for -Scope
  (AllUsers: %ProgramFiles%\FASTag, needs an elevated shell; CurrentUser:
  %LOCALAPPDATA%\Programs\FASTag, or an earlier per-user install's folder)
  and runs the CLI the app bundles exactly where the installer put it, the way the
  app starts it: no console window (CREATE_NO_WINDOW), OPENMS_DATA_PATH and
  FASTAG_TAXONOMY_DIR pointing into the installed resources, OPENBLAS_NUM_THREADS=1,
  and on an ARM64 host MIMALLOC_DISABLE_REDIRECT=1 (gui/src-tauri/src/fastag.rs cli_env).

    windows_installed_check.ps1 -Installer <setup.exe> [-Scope AllUsers|CurrentUser]
                                [-Out <dir>] [-Keep] [-DirOut <file>]
                                [-ThermoRaw <file.raw>] [-RequireTaxonomyIndex]
                                [-TaxonomyManifest <manifest.json>] [-FtzSha256 <hex>]

  -DirOut: a file the install folder is written to (for the steps after).
  -RequireTaxonomyIndex: the installed app must carry the k-mer index, as a
  release does: each file -TaxonomyManifest pins (default: the newest
  data\taxonomy\manifests\*.json beside this script) a regular file with
  the manifest's size and sha256, in resources\fastag\share\FASTag\taxonomy.
  The index may be there packed (tax_k7.ftz, what a release ships, with no
  tax_k7.taxdb): then its bytes must have the sha256 -FtzSha256 pins (default:
  the environment variable TAXDB_FTZ_SHA256), its header must record the
  pinned size and sha256 of tax_k7.taxdb, and a species run of the installed
  CLI on the bundled fixture, with a fresh empty cache folder
  (FASTAG_TAXDB_CACHE), must unpack it and write a species report.

  Checks, each with the exit code printed in hex (0xC0000142 is
  STATUS_DLL_INIT_FAILED, 0xC0000135 STATUS_DLL_NOT_FOUND):
    - the installed app itself (fastag.exe with FASTAG_SELFTEST_OUT) runs its
      start-up probe of the bundled CLI -- the GUI's own resolution,
      environment and spawn path -- and reports the CLI ran;
    - FASTag.exe --help exits 0 and prints "Version: X.Y.Z";
    - FASTag.exe -write_ini writes the INI the Setup page is built from;
    - a tagging run on the bundled fixture exits 0 and writes tags;
    - the Thermo reader (1.15.2): its licence, notices and the .NET runtime
      are installed, --help carries RawFileReader's notice, and with
      -ThermoRaw <file.raw> (or FASTAG_THERMO_SMOKE_RAW) the installed CLI
      reads that .raw through the bundled runtime.
  Exactly one Apps entry must remain, in -Scope. Uninstalls afterwards unless
  -Keep, and checks that no file, folder, Apps entry or shortcut is left
  (windows_install_lib.ps1). Exits 1 on the first failure.
#>
param(
  [Parameter(Mandatory = $true)][string]$Installer,
  [ValidateSet('AllUsers', 'CurrentUser')][string]$Scope = 'AllUsers',
  [string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'fastag-installed-check'),
  [switch]$Keep,
  [string]$DirOut = '',
  [string]$ThermoRaw = $env:FASTAG_THERMO_SMOKE_RAW,
  [switch]$RequireTaxonomyIndex,
  [string]$TaxonomyManifest = '',
  [string]$FtzSha256 = $env:TAXDB_FTZ_SHA256
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'windows_install_lib.ps1')
New-Item -ItemType Directory -Force $Out | Out-Null

$install = Install-Fastag $Installer @("/$Scope") $Scope
$Dest = $install.Dir
if ($DirOut) { Set-Content -Path $DirOut -Value $Dest -Encoding utf8 }
$R = Join-Path $Dest 'resources\fastag'
$exe = Join-Path $R 'bin\FASTag.exe'
if (-not (Test-Path $exe)) { Fail "no bundled CLI at $exe (installed: $((Get-ChildItem $Dest -Name) -join ', '))" }
# The notices and the example data travel with the installed app
# (tools/check_bundle_notices.sh checks the same on macOS and Linux).
foreach ($f in @('LICENSE', 'THIRD-PARTY-NOTICES.txt', 'GUI-THIRD-PARTY-NOTICES.txt', 'examples\Ecoli_MS2_small.mzML',
                 'LICENSES\ThermoRawFileReader-License.doc', 'LICENSES\ThermoRawFileReader-License.txt',
                 'share\OpenMS\openms_thermo_bridge\managed\ThermoFisher.CommonCore.RawFileReader.dll')) {
  if (-not (Test-Path (Join-Path $R $f))) { Fail "the installed app has no resources\fastag\$f" }
}
$taxdb = Join-Path $R 'share\FASTag\taxonomy\tax_k7.taxdb'
# The installers ship the index packed (tax_k7.ftz, `buildtaxdb --pack`); its
# header records the size and sha256 of the tax_k7.taxdb it decodes to.
$taxftz = Join-Path $R 'share\FASTag\taxonomy\tax_k7.ftz'
$packed = (-not (Test-Path $taxdb)) -and (Test-Path $taxftz) -and (Get-Item $taxftz).Length -gt 0
if ($RequireTaxonomyIndex) {
  # A packed install carries the .ftz alone: FASTag uses it and ignores a
  # .taxdb beside it, which this check must never be the one to validate.
  if ((Test-Path $taxdb) -and (Test-Path $taxftz)) { Fail "the installed app carries both tax_k7.ftz and tax_k7.taxdb (FASTag uses the .ftz and ignores the .taxdb)" }
  if (-not $packed -and (-not (Test-Path $taxdb) -or (Get-Item $taxdb).Length -eq 0)) { Fail "the installed app has no resources\fastag\share\FASTag\taxonomy\tax_k7.taxdb or tax_k7.ftz (-species would fail)" }
  if (-not $TaxonomyManifest) {
    $mans = Join-Path $PSScriptRoot '..\data\taxonomy\manifests'
    $TaxonomyManifest = Get-ChildItem -Path $mans -Filter '*.json' -ErrorAction SilentlyContinue | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
  }
  if (-not $TaxonomyManifest -or -not (Test-Path $TaxonomyManifest)) { Fail "no taxonomy manifest to check the installed index against (-TaxonomyManifest, or data\taxonomy\manifests beside tools\)" }
  $pin = Get-Content -Raw $TaxonomyManifest | ConvertFrom-Json
  foreach ($f in $pin.files.PSObject.Properties) {
    $p = Join-Path $R "share\FASTag\taxonomy\$($f.Name)"
    if ($packed -and $f.Name -eq 'tax_k7.taxdb') {
      $it = Get-Item -LiteralPath $taxftz -Force -ErrorAction SilentlyContinue
      if (-not $it -or $it.PSIsContainer -or ($it.Attributes -band [IO.FileAttributes]::ReparsePoint)) { Fail "the installed app's taxonomy has no regular file tax_k7.ftz" }
      $h = New-Object byte[] 160
      $fs = [IO.File]::OpenRead($taxftz); try { $n = $fs.Read($h, 0, 160) } finally { $fs.Close() }
      if ($n -ne 160 -or [Text.Encoding]::ASCII.GetString($h, 0, 4) -ne 'FTZ1' -or [BitConverter]::ToUInt32($h, 4) -ne 1) { Fail "the installed tax_k7.ftz is not a packed taxonomy index" }
      $comp = [uint64]0; for ($i = 0; $i -lt 4; $i++) { $comp += [BitConverter]::ToUInt64($h, 96 + 16 * $i) }
      if ((160 + $comp) -ne [uint64]$it.Length) { Fail "the installed tax_k7.ftz is $($it.Length) bytes, its sections add up to $(160 + $comp) (truncated?)" }
      $ib = [BitConverter]::ToUInt64($h, 40)
      $isha = -join ($h[56..87] | ForEach-Object { $_.ToString('x2') })
      if ($ib -ne [uint64]$f.Value.bytes) { Fail "the installed tax_k7.ftz packs a $ib-byte tax_k7.taxdb, $(Split-Path -Leaf $TaxonomyManifest) pins $($f.Value.bytes)" }
      if ($isha -ne $f.Value.sha256) { Fail "the installed tax_k7.ftz packs tax_k7.taxdb sha256 $isha, $(Split-Path -Leaf $TaxonomyManifest) pins $($f.Value.sha256)" }
      if (-not $FtzSha256) { Fail "no pinned sha256 of the packed tax_k7.ftz (-FtzSha256 or TAXDB_FTZ_SHA256)" }
      $zsha = (Get-FileHash -LiteralPath $taxftz -Algorithm SHA256).Hash.ToLowerInvariant()
      if ($zsha -ne $FtzSha256.ToLowerInvariant()) { Fail "the installed tax_k7.ftz has sha256 $zsha, the pinned packed file $FtzSha256" }
      Write-Host "taxonomy: tax_k7.ftz, $($it.Length) bytes, sha256 as pinned, packs tax_k7.taxdb with the pinned sha256"
      continue
    }
    $it = Get-Item -LiteralPath $p -Force -ErrorAction SilentlyContinue
    if (-not $it -or $it.PSIsContainer -or ($it.Attributes -band [IO.FileAttributes]::ReparsePoint)) { Fail "the installed app's taxonomy has no regular file $($f.Name)" }
    if ($it.Length -ne [int64]$f.Value.bytes) { Fail "the installed $($f.Name) is $($it.Length) bytes, $(Split-Path -Leaf $TaxonomyManifest) pins $($f.Value.bytes)" }
    $got = (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($got -ne $f.Value.sha256) { Fail "the installed $($f.Name) has sha256 $got, $(Split-Path -Leaf $TaxonomyManifest) pins $($f.Value.sha256)" }
    Write-Host "taxonomy: $($f.Name), $($it.Length) bytes, sha256 as pinned"
  }
}
$guiNotices = Join-Path $R 'GUI-THIRD-PARTY-NOTICES.txt'
$n = (Get-Item $guiNotices).Length
if ($n -lt 200000) { Fail "GUI-THIRD-PARTY-NOTICES.txt is only $n bytes" }
foreach ($want in @('^tauri ', '^wry ', '^react ', 'IBM Plex', 'NSIS', '^\[T1\] used by', 'used by: .*NSIS bzip2 compression module', 'associated library "libbzip2", are copyright')) {
  if (-not (Select-String -Path $guiNotices -Pattern $want -Quiet)) { Fail "GUI-THIRD-PARTY-NOTICES.txt has no line matching '$want'" }
}
if (Select-String -Path (Join-Path $R 'THIRD-PARTY-NOTICES.txt') -Pattern 'licence text not found' -Quiet) { Fail 'THIRD-PARTY-NOTICES.txt lists a licence without its text' }
foreach ($want in @('Thermo RawFileReader -- licence terms for end users', 'may not redistribute the', '.NET runtime (dotnet/', 'opentims v1.2.0b4')) {
  if (-not (Select-String -Path (Join-Path $R 'THIRD-PARTY-NOTICES.txt') -Pattern $want -SimpleMatch -Quiet)) { Fail "THIRD-PARTY-NOTICES.txt lacks '$want'" }
}
if (-not (Get-ChildItem (Join-Path $R 'bin\dotnet\host\fxr') -Recurse -Filter 'hostfxr.dll' -ErrorAction SilentlyContinue)) { Fail 'no .NET runtime (bin\dotnet\host\fxr\*\hostfxr.dll) in the installed app' }
$exSha = (Get-FileHash (Join-Path $R 'examples\Ecoli_MS2_small.mzML') -Algorithm SHA256).Hash.ToLower()
if ($exSha -ne '30717211f2a832e281604a4cdc12d13d74f484d9fb51a5d94a62f80713c16f6e') { Fail "examples\Ecoli_MS2_small.mzML has sha256 $exSha" }
Write-Host "notices: GUI-THIRD-PARTY-NOTICES.txt $n bytes, THIRD-PARTY-NOTICES.txt $((Get-Item (Join-Path $R 'THIRD-PARTY-NOTICES.txt')).Length) bytes; example data present"
$dlls = (Get-ChildItem (Join-Path $R 'bin') -Filter *.dll).Count
Write-Host "installed to $Dest; bundled CLI $exe with $dlls DLLs beside it"
Write-Host ("host: {0}, process arch {1}, native {2}" -f [Environment]::OSVersion.VersionString, $env:PROCESSOR_ARCHITECTURE, (Get-CimInstance Win32_Processor | Select-Object -First 1).Name)

# Windows on ARM64 (the x64 app runs emulated): the GUI disables the mimalloc
# CRT redirection for its CLI children, as cli_env() does.
$arm64 = (Get-CimInstance Win32_Processor | Select-Object -First 1).Architecture -eq 12
Write-Host "ARM64 host: $arm64"
$script:TaxCache = $null   # FASTAG_TAXDB_CACHE for Invoke-Cli, set by the packed-index species run

# The app's own start-up probe, through its own code (fastag.rs self_test).
$selftest = Join-Path $Out 'selftest.json'
Remove-Item $selftest -ErrorAction SilentlyContinue
$gui = Join-Path $Dest 'fastag.exe'
$env:FASTAG_SELFTEST_OUT = $selftest
$g = Start-Process -FilePath $gui -PassThru
$null = $g.Handle  # keeps ExitCode readable after the exit
Remove-Item Env:FASTAG_SELFTEST_OUT
if (-not $g.WaitForExit(180000)) { $g.Kill(); Fail 'the app did not finish its self-test within 180 s' }
$sj = if (Test-Path $selftest) { Get-Content $selftest -Raw } else { '(no self-test output)' }
Write-Host ("app self-test: exit {0}; {1}" -f $g.ExitCode, ($sj -replace '\s+', ' '))
if ($g.ExitCode -ne 0) { Fail "the installed app could not run its bundled CLI: $sj" }

function Invoke-Cli([string]$label, [string[]]$argv) {
  $psi = New-Object System.Diagnostics.ProcessStartInfo
  $psi.FileName = $exe
  $psi.Arguments = ($argv | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
  $psi.UseShellExecute = $false
  $psi.CreateNoWindow = $true
  $psi.RedirectStandardOutput = $true
  $psi.RedirectStandardError = $true
  $psi.WorkingDirectory = $Out
  $psi.EnvironmentVariables['OPENMS_DATA_PATH'] = (Join-Path $R 'share\OpenMS')
  $tax = Join-Path $R 'share\FASTag\taxonomy'
  if ((Test-Path (Join-Path $tax 'tax_k7.taxdb')) -or (Test-Path (Join-Path $tax 'tax_k7.ftz'))) { $psi.EnvironmentVariables['FASTAG_TAXONOMY_DIR'] = $tax }
  $psi.EnvironmentVariables['OPENBLAS_NUM_THREADS'] = '1'
  if ($script:TaxCache) { $psi.EnvironmentVariables['FASTAG_TAXDB_CACHE'] = $script:TaxCache }
  # The installed app's own .NET runtime (bin\dotnet), never this runner's.
  $psi.EnvironmentVariables.Remove('DOTNET_ROOT')
  if ($arm64) { $psi.EnvironmentVariables['MIMALLOC_DISABLE_REDIRECT'] = '1' }
  $proc = [System.Diagnostics.Process]::Start($psi)
  $so = $proc.StandardOutput.ReadToEndAsync(); $se = $proc.StandardError.ReadToEndAsync()
  if (-not $proc.WaitForExit(600000)) { $proc.Kill(); Fail "$label timed out" }
  $code = $proc.ExitCode
  $text = $so.Result + $se.Result
  Write-Host ("{0}: exit {1} (0x{1:X8})" -f $label, $code)
  if ($code -ne 0) {
    Write-Host $text.Substring(0, [Math]::Min(3000, $text.Length))
    Fail ("{0}: the bundled FASTag.exe exited 0x{1:X8}" -f $label, $code)
  }
  return $text
}

$help = Invoke-Cli 'FASTag.exe --help' @('--help')
$ver = [regex]::Match($help, 'Version:\s*([0-9][^\s,]*)')
if (-not $ver.Success) { Fail '--help printed no "Version:"' }
Write-Host "version $($ver.Groups[1].Value)"
if (-not $help.Contains('RawFileReader reading tool. Copyright')) { Fail '--help lacks the RawFileReader notice' }

$ini = Join-Path $Out 'defaults.ini'
Invoke-Cli 'FASTag.exe -write_ini' @('-write_ini', $ini) | Out-Null
if (-not (Select-String -Path $ini -Pattern 'fragment_tolerance' -Quiet)) { Fail "-write_ini wrote no parameters to $ini" }

$mz = Join-Path $R 'share\OpenMS\examples\ID\Ecoli_MS2_small.mzML'
$tsv = Join-Path $Out 'installed.tags.tsv'
Invoke-Cli 'FASTag.exe tagging run' @('-in', $mz, '-out', $tsv, '-threads', '2') | Out-Null
$rows = (Get-Content $tsv | Measure-Object -Line).Lines
if ($rows -lt 2) { Fail "the tagging run wrote $rows lines to $tsv" }
Write-Host "tagging run: $rows lines in $tsv"

# The packed index as the installed app ships it: a species run with a fresh,
# empty cache folder unpacks it there and writes a report (no tax_k7.taxdb in
# the install to fall back on).
if ($RequireTaxonomyIndex -and $packed) {
  $script:TaxCache = Join-Path $Out 'taxdb-cache'
  Remove-Item -Recurse -Force $script:TaxCache -ErrorAction SilentlyContinue
  $sp = Join-Path $Out 'installed.species.tsv'
  $log = Invoke-Cli 'FASTag.exe species run (packed index, empty cache)' @('-in', $mz, '-out', (Join-Path $Out 'installed.sp.tsv'),
    '-species', '-species_out', $sp, '-tag_length', '7', '-extension', '2', '-fragment_tolerance', '0.3', '-fragment_tolerance_unit', 'Da', '-threads', '2')
  if ($log -notmatch 'into the cache') { Write-Host $log; Fail 'the species run did not unpack the packed index into the fresh cache' }
  $lines = if (Test-Path $sp) { (Get-Content $sp | Measure-Object -Line).Lines } else { 0 }
  if ($lines -lt 2) { Fail "the species run wrote $lines lines to $sp" }
  $cached = @(Get-ChildItem $script:TaxCache -Filter 'tax_k7-*.taxdb' -ErrorAction SilentlyContinue)
  if ($cached.Count -ne 1) { Fail "the cache folder holds $($cached.Count) unpacked images, expected one" }
  Write-Host "species run from the packed index: $lines report lines, unpacked to $($cached[0].Name)"
  Remove-Item -Recurse -Force $script:TaxCache -ErrorAction SilentlyContinue
  $script:TaxCache = $null
}

if ($ThermoRaw) {
  if (-not (Test-Path $ThermoRaw)) { Fail "-ThermoRaw $ThermoRaw does not exist" }
  $rawLog = Invoke-Cli 'FASTag.exe on a Thermo .raw' @('-in', $ThermoRaw, '-out', (Join-Path $Out 'installed.raw.tsv'), '-threads', '2')
  $m = [regex]::Match($rawLog, 'Thermo \.raw input: ([1-9][0-9]*) scans indexed')
  if (-not $m.Success) { Write-Host $rawLog; Fail 'the installed CLI read no scans from the .raw' }
  Write-Host "Thermo .raw through the installed app: $($m.Groups[1].Value) scans indexed"
} else {
  Write-Host '::warning::no -ThermoRaw given: the installed Thermo reader was not run'
}

if (-not $Keep) { Uninstall-Fastag $install }
Write-Host "installed-app check passed ($Scope, $Dest)"
