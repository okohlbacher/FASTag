<#
  The RELEASED Windows installer as a user meets it, on a machine with a
  desktop session (windows-installer-smoke.yml: GitHub-hosted runners, whose
  desktop is interactive; also usable by hand on a spare Windows machine
  WITHOUT FASTag installed: it installs and uninstalls). One phase per call,
  so a workflow shows each in its own step; the phases share -Out.

    windows_desktop_smoke.ps1 -Phase screen    -Out <dir> -Screen 1920x1080   (CI only: sets the display mode)
    windows_desktop_smoke.ps1 -Phase install   -Out <dir> -Installer <setup.exe> [-Version X.Y.Z]
    windows_desktop_smoke.ps1 -Phase inspect   -Out <dir> [-Version X.Y.Z]
    windows_desktop_smoke.ps1 -Phase launch    -Out <dir>
    windows_desktop_smoke.ps1 -Phase close     -Out <dir>
    windows_desktop_smoke.ps1 -Phase cli       -Out <dir>
    windows_desktop_smoke.ps1 -Phase raw       -Out <dir> -Raw <file.raw> [-HideMachineDotnet]
    windows_desktop_smoke.ps1 -Phase uninstall -Out <dir>

  screen     sets the primary display to -Screen (a mode its adapter lists;
             the runners start at 1024x768), for a desktop of a usual size.
  install    /S /CurrentUser (what a standard user gets); one Apps entry, per user.
  inspect    the files, the Start-menu shortcut (target, folder), the Apps
             entry (version, publisher, uninstall strings), the bundled CLI's
             --version as a user types it (no environment set), the WebView2
             runtime, the Authenticode state (unsigned, as every release), the
             screen.
  launch     opens the Start-menu shortcut through the desktop shell
             (explorer.exe, as a double-click does; Invoke-Item if the shell
             starts nothing), waits for the main window (the app's visible
             top-level window titled FASTag), then for "FASTag ready" in
             the window's UI Automation tree (the WebView rendered and the
             app's probe of its CLI passed), and saves desktop and window
             screenshots (screens\*.png).
  close      closes the window as a user does (WM_CLOSE) and waits for the
             app and its WebView2 processes to end.
  cli        one tagging run of the bundled CLI on the bundled example, as
             typed in a terminal (no environment set).
  raw        a Thermo .raw on a machine without .NET, as typed in a
             terminal (no DOTNET_ROOT, DOTNET_ROOT_X64 or DOTNET_ROOT_ARM64):
             first the CLI as installed, which must read it through the
             install's own runtime (resources\fastag\bin\dotnet: exit 0,
             "Thermo .raw input: N scans indexed"); then with that runtime
             moved aside for the run (and back), which must refuse it: exit 6
             (ILLEGAL_PARAMETERS), "this build cannot read Thermo .raw files:
             no .NET 8 (or newer) runtime was found (looked in ...)", no
             output written. The machine's .NET runtimes (the default and the
             registered install locations, dotnet on PATH, the per-user
             folders) are listed first. With no DOTNET_ROOT the CLI looks
             only in %ProgramFiles%\dotnet: with a .NET 8 (or newer) there,
             the second run is skipped (the CLI would read the .raw); .NET
             elsewhere does not stop the refusal. -HideMachineDotnet (CI
             only, needs an elevated shell) moves them all aside for the
             phase and back, and then fails if one is still visible. Every
             folder moved aside is moved back, also when one cannot be; one
             left renamed (<folder>.hidden-by-smoke) fails the phase.
  uninstall  <install>\uninstall.exe /S (windows_install_lib.ps1: no file,
             folder, Apps entry or shortcut may stay), then lists what stays
             by design (app data, the install-location key) and anything else
             named FASTag.

  Each phase writes <Out>\<phase>.json and adds lines to the job summary
  ($env:GITHUB_STEP_SUMMARY) when there is one. Exits 1 on the first failure.

  Shells: the phases install, inspect, launch, close, cli, raw and uninstall
  run in Windows PowerShell 5.1, which every Windows 10 and 11 PC has
  (windows-installer-smoke.yml runs them all in it on its two 1024x768
  legs). PowerShell 7 runs screen, install, inspect, cli, raw and uninstall
  (the 1920x1080 leg); launch and close are tested in 5.1 only (they use UI
  Automation from the .NET Framework). By hand on a stock PC, which allows no
  scripts by default, from the repository folder:
    Unblock-File tools\*.ps1     (if the files came as a download)
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\windows_desktop_smoke.ps1 -Phase install -Out $env:TEMP\smoke -Installer <setup.exe>
  and the same for inspect, launch, close, cli, raw (with -Raw) and uninstall.
#>
param(
  [Parameter(Mandatory = $true)][ValidateSet('screen', 'install', 'inspect', 'launch', 'close', 'cli', 'raw', 'uninstall')][string]$Phase,
  [Parameter(Mandatory = $true)][string]$Out,
  [string]$Installer = '',
  [string]$Version = '',
  [string]$Screen = '',
  [string]$Raw = '',
  [switch]$HideMachineDotnet,
  [int]$WindowSeconds = 120,
  [int]$ReadySeconds = 120
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'windows_install_lib.ps1')
New-Item -ItemType Directory -Force $Out | Out-Null
$Screens = Join-Path $Out 'screens'
New-Item -ItemType Directory -Force $Screens | Out-Null
$StateFile = Join-Path $Out 'state.json'

function Save-State($s) { $s | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 $StateFile }
function Get-State {
  if (-not (Test-Path $StateFile)) { Fail "no ${StateFile}: run -Phase install first" }
  # UTF-8 with or without a BOM: 5.1 writes one, 7 does not, and 5.1 reads a
  # file without one in the ANSI code page unless told.
  return (Get-Content -Raw -Encoding UTF8 $StateFile | ConvertFrom-Json)
}
function Save-Record([string]$name, $rec) {
  $rec | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $Out "$name.json")
}
function Summary([string]$line) {
  Write-Host $line
  if ($env:GITHUB_STEP_SUMMARY) { $line | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
}
# The Start-menu shortcuts named FASTag (per user and all users).
function Get-StartShortcuts {
  $roots = @("$env:APPDATA\Microsoft\Windows\Start Menu\Programs", "$env:ProgramData\Microsoft\Windows\Start Menu\Programs")
  return , @($roots | Where-Object { Test-Path $_ } | ForEach-Object { Get-ChildItem $_ -Recurse -Filter 'FASTag*.lnk' -ErrorAction SilentlyContinue } | ForEach-Object FullName)
}
function Get-DesktopShortcuts {
  return , @(@("$env:USERPROFILE\Desktop", "$env:PUBLIC\Desktop") | Where-Object { Test-Path $_ } | ForEach-Object { Get-ChildItem $_ -Filter 'FASTag*.lnk' -ErrorAction SilentlyContinue } | ForEach-Object FullName)
}
function Read-Shortcut([string]$lnk) {
  $sh = New-Object -ComObject WScript.Shell
  $l = $sh.CreateShortcut($lnk)
  return [ordered]@{ path = $lnk; target = $l.TargetPath; arguments = $l.Arguments; workingDirectory = $l.WorkingDirectory; icon = $l.IconLocation }
}
function Get-WebView2 {
  $key = 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}'
  $r = [ordered]@{}
  foreach ($k in @("HKLM:\SOFTWARE\WOW6432Node\$($key.Substring(9))", "HKLM:\$key", "HKCU:\$key")) {
    $pv = (Get-ItemProperty $k -ErrorAction SilentlyContinue).pv
    if ($pv) { $r[$k] = $pv }
  }
  return $r
}
# Processes whose executable lies in @p Dir, with their parents' names.
function Show-Procs([string]$Dir) {
  foreach ($p in (Get-InstallProcesses $Dir)) {
    $parent = Get-CimInstance Win32_Process -Filter "ProcessId=$($p.ParentProcessId)" -ErrorAction SilentlyContinue
    Write-Host ("  pid {0} {1} (parent {2} {3})" -f $p.ProcessId, $p.ExecutablePath, $p.ParentProcessId, $(if ($parent) { $parent.Name } else { '(gone)' }))
  }
}
# The CLI as typed in a terminal: no OPENMS_DATA_PATH, no app environment;
# on ARM64 the x64 CLI needs MIMALLOC_DISABLE_REDIRECT=1 (README), as a user
# there sets once with setx. @p unset: more variables the run must not see.
function Invoke-UserCli([string]$exe, [string[]]$argv, [string]$cwd, [int]$seconds = 600, [string[]]$unset = @()) {
  $psi = New-Object System.Diagnostics.ProcessStartInfo
  $psi.FileName = $exe
  $psi.Arguments = ($argv | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
  $psi.UseShellExecute = $false
  $psi.RedirectStandardOutput = $true
  $psi.RedirectStandardError = $true
  $psi.WorkingDirectory = $cwd
  foreach ($v in @('OPENMS_DATA_PATH', 'FASTAG_TAXONOMY_DIR', 'FASTAG_TAXDB_CACHE', 'DOTNET_ROOT') + $unset) { $psi.EnvironmentVariables.Remove($v) }
  if (Test-Arm64) { $psi.EnvironmentVariables['MIMALLOC_DISABLE_REDIRECT'] = '1' }
  $t = [Diagnostics.Stopwatch]::StartNew()
  $proc = [System.Diagnostics.Process]::Start($psi)
  $so = $proc.StandardOutput.ReadToEndAsync(); $se = $proc.StandardError.ReadToEndAsync()
  if (-not $proc.WaitForExit($seconds * 1000)) { $proc.Kill(); Fail "$exe $($psi.Arguments) did not end within $seconds s" }
  $proc.WaitForExit()
  return [pscustomobject]@{ code = $proc.ExitCode; out = $so.Result; err = $se.Result; seconds = [math]::Round($t.Elapsed.TotalSeconds, 1) }
}
function Test-Arm64 { return (Get-CimInstance Win32_Processor | Select-Object -First 1).Architecture -eq 12 }

# The machine's .NET runtimes, where the .NET host looks for one when no
# DOTNET_ROOT is set (the default and the registered install locations) and
# where installs put one (dotnet on PATH, the per-user folders): each folder
# with a hostfxr or a Microsoft.NETCore.App, shortest first.
function Get-MachineDotnet {
  $dirs = @("$env:ProgramFiles\dotnet", "${env:ProgramFiles(x86)}\dotnet", "$env:LOCALAPPDATA\Microsoft\dotnet", "$env:USERPROFILE\.dotnet")
  foreach ($view in @('HKLM:\SOFTWARE\dotnet\Setup\InstalledVersions', 'HKLM:\SOFTWARE\WOW6432Node\dotnet\Setup\InstalledVersions')) {
    foreach ($k in @(Get-ChildItem $view -ErrorAction SilentlyContinue)) {
      $loc = (Get-ItemProperty $k.PSPath -ErrorAction SilentlyContinue).InstallLocation
      if ($loc) { $dirs += $loc }
    }
  }
  foreach ($c in @(Get-Command dotnet.exe -All -CommandType Application -ErrorAction SilentlyContinue)) { $dirs += (Split-Path -Parent $c.Source) }
  $found = @()
  foreach ($d in $dirs) {
    if (-not $d) { continue }
    $d = $d.TrimEnd('\')
    if ($found -contains $d) { continue }
    if ((Test-Path -LiteralPath (Join-Path $d 'host\fxr')) -or (Test-Path -LiteralPath (Join-Path $d 'shared\Microsoft.NETCore.App'))) { $found += $d }
  }
  return , @($found | Sort-Object Length)
}
# Whether the CLI's own check finds a .NET runtime when no DOTNET_ROOT is
# set: on Windows it looks only in %ProgramFiles%\dotnet, for a hostfxr and
# a Microsoft.NETCore.App 8 or newer (src/ThermoInput.cpp, nethostRoots()
# and runtimeLookedIn()). With none there it refuses a .raw, whatever other
# .NET the machine has.
function Test-CliFindsDotnet {
  $d = Join-Path $env:ProgramFiles 'dotnet'
  if (-not @(Get-ChildItem -Force -LiteralPath (Join-Path $d 'host\fxr') -ErrorAction SilentlyContinue).Count) { return $false }
  return [bool]@(Get-ChildItem -Force -LiteralPath (Join-Path $d 'shared\Microsoft.NETCore.App') -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^\d+' -and [int]$Matches[0] -ge 8 }).Count
}
# Renames @p Path to @p NewName, retried (a scanner may hold a file for a
# moment).
function Rename-Retried([string]$Path, [string]$NewName) {
  for ($i = 1; ; $i++) {
    try { Rename-Item -LiteralPath $Path -NewName $NewName; return }
    catch {
      if ($i -ge 5) { Show-Procs $Path; throw "cannot rename $Path to ${NewName}: $($_.Exception.Message)" }
      Start-Sleep -Seconds 2
    }
  }
}
# Renames @p Dir to <Dir>.hidden-by-smoke; Restore-Aside renames it back
# (nothing to do when it is back already).
function Move-Aside([string]$Dir) {
  $name = (Split-Path -Leaf $Dir) + '.hidden-by-smoke'
  Rename-Retried $Dir $name
  Write-Host "moved aside: $Dir -> $name"
  return [pscustomobject]@{ from = $Dir; to = (Join-Path (Split-Path -Parent $Dir) $name) }
}
function Restore-Aside($m) {
  if ((Test-Path -LiteralPath $m.from) -and -not (Test-Path -LiteralPath $m.to)) { return }
  Rename-Retried $m.to (Split-Path -Leaf $m.from)
  Write-Host "moved back: $($m.from)"
}

# Screenshots: the whole desktop (what a user sees) and the window alone
# (PrintWindow, also when covered). Only the user32 calls are compiled (no
# System.Drawing types in C#, so the same code builds in Windows PowerShell
# 5.1 and PowerShell 7); the drawing is done here.
function Initialize-Shots {
  Add-Type -AssemblyName System.Drawing
  Add-Type -AssemblyName System.Windows.Forms
  if ('FastagWin' -as [type]) { return }
  Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class FastagWin {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint cmd);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
  [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int attr, out RECT r, int size);
  [StructLayout(LayoutKind.Sequential)] struct RECT { public int Left, Top, Right, Bottom; }
  public static void Aware() { try { SetProcessDPIAware(); } catch { } }
  public static int[] Rect(IntPtr h) { RECT r; if (!GetWindowRect(h, out r)) return new int[] { 0, 0, 0, 0 }; return new int[] { r.Left, r.Top, r.Right - r.Left, r.Bottom - r.Top }; }
  // The visible frame (DWMWA_EXTENDED_FRAME_BOUNDS): GetWindowRect includes
  // the invisible resize borders.
  public static int[] Frame(IntPtr h) {
    RECT r; if (DwmGetWindowAttribute(h, 9, out r, Marshal.SizeOf(typeof(RECT))) != 0) return Rect(h);
    return new int[] { r.Left, r.Top, r.Right - r.Left, r.Bottom - r.Top };
  }
  public static uint ForegroundPid() { uint pid; GetWindowThreadProcessId(GetForegroundWindow(), out pid); return pid; }
  public static string Title(IntPtr h) { var sb = new StringBuilder(512); GetWindowText(h, sb, sb.Capacity); return sb.ToString(); }
  // The visible, unowned top-level windows of @p pid (GW_OWNER is 4).
  public static List<IntPtr> Windows(uint pid) {
    var r = new List<IntPtr>();
    EnumWindows(delegate(IntPtr h, IntPtr l) {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && IsWindowVisible(h) && GetWindow(h, 4) == IntPtr.Zero) r.Add(h);
      return true;
    }, IntPtr.Zero);
    return r;
  }
  // The first of them whose title contains @p title (ordinal: "FASTag" does
  // not match the single-instance plugin's helper "de.openms.fastag-siw").
  // Not named Main: Windows PowerShell 5.1's compiler warns that a Main
  // has the wrong signature for an entry point, and Add-Type fails on it.
  public static IntPtr FindMain(uint pid, string title) {
    foreach (var h in Windows(pid)) if (Title(h).IndexOf(title, StringComparison.Ordinal) >= 0) return h;
    return IntPtr.Zero;
  }
}
'@
}
function Save-Desktop([string]$path) {
  Initialize-Shots
  [FastagWin]::Aware()
  $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  try {
    $g.CopyFromScreen($b.Left, $b.Top, 0, 0, $b.Size)
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  } catch {
    Write-Host "::warning::desktop screenshot $(Split-Path -Leaf $path) failed: $($_.Exception.Message)"
  } finally { $g.Dispose(); $bmp.Dispose() }
  return "$($b.Width)x$($b.Height) at $($b.Left),$($b.Top)"
}
function Save-Window([IntPtr]$h, [string]$path) {
  Initialize-Shots
  [FastagWin]::Aware()
  $r = [FastagWin]::Rect($h)
  if ($r[2] -le 0 -or $r[3] -le 0) { return $false }
  $bmp = New-Object System.Drawing.Bitmap $r[2], $r[3]
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  try {
    $dc = $g.GetHdc()
    $ok = [FastagWin]::PrintWindow($h, $dc, 2)
    $g.ReleaseHdc($dc)
    if ($ok) { $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png) }
    return $ok
  } finally { $g.Dispose(); $bmp.Dispose() }
}

switch ($Phase) {
  'screen' {
    if ($Screen -notmatch '^(\d+)x(\d+)$') { Fail "-Screen $Screen is not WIDTHxHEIGHT" }
    $w = [int]$Matches[1]; $hgt = [int]$Matches[2]
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class FastagDisplay {
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  public struct DEVMODE {
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
    public short dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
    public int dmFields, dmPositionX, dmPositionY, dmDisplayOrientation, dmDisplayFixedOutput;
    public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
    public short dmLogPixels;
    public int dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
    public int dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight;
  }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDisplaySettings(string dev, int mode, ref DEVMODE dm);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int ChangeDisplaySettings(ref DEVMODE dm, int flags);
  static DEVMODE New() { var d = new DEVMODE(); d.dmSize = (short)Marshal.SizeOf(typeof(DEVMODE)); return d; }
  public static string Current() { var d = New(); EnumDisplaySettings(null, -1, ref d); return d.dmPelsWidth + "x" + d.dmPelsHeight; }
  public static List<string> Modes() {
    var r = new List<string>(); var d = New();
    for (int i = 0; EnumDisplaySettings(null, i, ref d); i++) { var m = d.dmPelsWidth + "x" + d.dmPelsHeight; if (!r.Contains(m)) r.Add(m); }
    return r;
  }
  // DISP_CHANGE_SUCCESSFUL is 0; CDS_UPDATEREGISTRY (1) keeps it for the session.
  public static int Set(int w, int h) {
    var d = New(); EnumDisplaySettings(null, -1, ref d);
    d.dmPelsWidth = w; d.dmPelsHeight = h; d.dmFields = 0x80000 | 0x100000;
    return ChangeDisplaySettings(ref d, 1);
  }
}
'@
    $before = [FastagDisplay]::Current()
    $modes = [FastagDisplay]::Modes()
    Write-Host "display: $before; modes: $($modes -join ', ')"
    $rc = [FastagDisplay]::Set($w, $hgt)
    Start-Sleep -Seconds 2
    $after = [FastagDisplay]::Current()
    Save-Record 'screen' ([ordered]@{ before = $before; wanted = $Screen; result = $rc; after = $after; modes = $modes })
    Summary "- display: $before -> $after (ChangeDisplaySettings $rc; wanted $Screen)"
    if ($after -ne "${w}x${hgt}") { Fail "the display is $after, not $Screen (ChangeDisplaySettings returned $rc; modes: $($modes -join ', '))" }
  }

  'install' {
    if (-not $Installer -or -not (Test-Path $Installer)) { Fail "-Installer $Installer is not a file" }
    $admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
    Write-Host ("host: {0}; {1}; elevated: {2}; user {3}" -f (Get-CimInstance Win32_OperatingSystem).Caption, [Environment]::OSVersion.VersionString, $admin, $env:USERNAME)
    if ((Show-FastagInstalls 'before').Count) { Fail 'FASTag is already installed here: this check installs and uninstalls, run it on a machine without FASTag' }
    $sha = (Get-FileHash -Algorithm SHA256 $Installer).Hash.ToLowerInvariant()
    $sig = Get-AuthenticodeSignature $Installer
    Write-Host "installer: $(Split-Path -Leaf $Installer), $((Get-Item $Installer).Length) bytes, sha256 $sha, Authenticode $($sig.Status)"
    $t = [Diagnostics.Stopwatch]::StartNew()
    $i = Install-Fastag $Installer @('/CurrentUser') 'CurrentUser'
    $secs = [math]::Round($t.Elapsed.TotalSeconds, 1)
    Save-State ([ordered]@{ dir = $i.Dir; key = $i.Key; uninstall = $i.Uninstall; scope = $i.Scope; version = $i.Version; installer = $Installer })
    Save-Record 'install' ([ordered]@{ installer = (Split-Path -Leaf $Installer); bytes = (Get-Item $Installer).Length; sha256 = $sha; authenticode = "$($sig.Status)"; seconds = $secs; dir = $i.Dir; scope = $i.Scope; version = $i.Version; elevated = $admin })
    Summary "- install (/S /CurrentUser): $secs s, $($i.Scope) $($i.Version) in ``$($i.Dir)``; installer Authenticode: $($sig.Status)"
  }

  'inspect' {
    $s = Get-State
    $rec = [ordered]@{}
    $bad = @()
    # Files.
    $files = @(Get-ChildItem $s.dir -Recurse -Force -File)
    $bytes = ($files | Measure-Object Length -Sum).Sum
    $rec.files = $files.Count; $rec.bytes = $bytes
    foreach ($f in @('fastag.exe', 'uninstall.exe', 'resources\fastag\bin\FASTag.exe', 'resources\fastag\examples\Ecoli_MS2_small.mzML', 'resources\fastag\LICENSE')) {
      if (-not (Test-Path (Join-Path $s.dir $f))) { $bad += "no $f in the install" }
    }
    $tax = @(Get-ChildItem (Join-Path $s.dir 'resources\fastag\share\FASTag\taxonomy') -Filter 'tax_k7.*' -ErrorAction SilentlyContinue | ForEach-Object { "$($_.Name) $($_.Length)" })
    $rec.taxonomy = $tax
    Summary ("- files: {0} files, {1:N1} MiB; taxonomy index: {2}" -f $files.Count, ($bytes / 1MB), $(if ($tax.Count) { $tax -join ', ' } else { 'none' }))
    # The Start-menu shortcut: one, to the installed app.
    $lnks = Get-StartShortcuts
    $rec.startMenu = @($lnks | ForEach-Object { Read-Shortcut $_ })
    $desk = Get-DesktopShortcuts
    $rec.desktop = @($desk | ForEach-Object { Read-Shortcut $_ })
    if ($lnks.Count -ne 1) { $bad += "$($lnks.Count) Start-menu shortcuts named FASTag: $($lnks -join '; ')" }
    $want = Join-Path $s.dir 'fastag.exe'
    foreach ($l in $rec.startMenu) {
      Summary "- Start menu: ``$($l.path)`` -> ``$($l.target)`` (start in ``$($l.workingDirectory)``)"
      if ($l.target -ne $want) { $bad += "the Start-menu shortcut points to $($l.target), not $want" }
    }
    Summary "- desktop shortcuts: $(if ($rec.desktop.Count) { ($rec.desktop | ForEach-Object { $_.path }) -join ', ' } else { 'none' })"
    # The Apps entry.
    $k = Get-ItemProperty $s.key
    $rec.apps = [ordered]@{ DisplayName = $k.DisplayName; DisplayVersion = $k.DisplayVersion; Publisher = $k.Publisher; DisplayIcon = $k.DisplayIcon;
      InstallLocation = $k.InstallLocation; UninstallString = $k.UninstallString; QuietUninstallString = $k.QuietUninstallString; EstimatedSize = $k.EstimatedSize; NoModify = $k.NoModify; NoRepair = $k.NoRepair }
    Summary "- Apps entry: $($k.DisplayName) $($k.DisplayVersion), publisher '$($k.Publisher)', quiet uninstall: $([bool]$k.QuietUninstallString), size $($k.EstimatedSize) KiB"
    if ($Version -and $k.DisplayVersion -ne $Version) { $bad += "the Apps entry says $($k.DisplayVersion), the release is $Version" }
    # The bundled CLI as typed in a terminal.
    $cli = Join-Path $s.dir 'resources\fastag\bin\FASTag.exe'
    $v = Invoke-UserCli $cli @('--version') $Out 120
    $rec.cliVersion = [ordered]@{ exit = $v.code; out = ($v.out + $v.err).Trim() }
    Summary ("- bundled CLI ``FASTag.exe --version``: exit {0}: {1}" -f $v.code, (($v.out + $v.err).Trim() -split "`n" | Select-Object -First 1))
    if ($v.code -ne 0) { $bad += ("FASTag.exe --version exited 0x{0:X8}" -f $v.code) }
    if ($Version -and ($v.out + $v.err) -notmatch [regex]::Escape($Version)) { $bad += "FASTag.exe --version does not print $Version" }
    # WebView2 runtime, signatures, screen.
    $wv = Get-WebView2
    $rec.webview2 = $wv
    Summary "- WebView2 runtime: $(if ($wv.Count) { ($wv.GetEnumerator() | ForEach-Object { "$($_.Value) ($($_.Key))" }) -join '; ' } else { 'NOT FOUND' })"
    if (-not $wv.Count) { $bad += 'no WebView2 runtime registered' }
    $rec.authenticode = [ordered]@{}
    foreach ($f in @('fastag.exe', 'uninstall.exe', 'resources\fastag\bin\FASTag.exe')) { $rec.authenticode[$f] = "$((Get-AuthenticodeSignature (Join-Path $s.dir $f)).Status)" }
    Summary "- Authenticode: $(($rec.authenticode.GetEnumerator() | ForEach-Object { "$($_.Key) $($_.Value)" }) -join ', ')"
    Initialize-Shots
    [FastagWin]::Aware()
    $scr = @([System.Windows.Forms.Screen]::AllScreens | ForEach-Object { "$($_.DeviceName) $($_.Bounds.Width)x$($_.Bounds.Height)$(if ($_.Primary) { ' primary' })" })
    $rec.screens = $scr
    $rec.os = "$((Get-CimInstance Win32_OperatingSystem).Caption) $([Environment]::OSVersion.Version)"
    $rec.arch = "$env:PROCESSOR_ARCHITECTURE (ARM64 host: $(Test-Arm64))"
    $rec.shell = @(Get-Process explorer -ErrorAction SilentlyContinue | ForEach-Object { "explorer pid $($_.Id) session $($_.SessionId)" })
    $rec.session = (Get-Process -Id $PID).SessionId
    # What is on the desktop before FASTag starts (a first-sign-in screen
    # would cover it).
    $rec.windows = @(Get-Process | Where-Object { $_.MainWindowHandle -ne [IntPtr]::Zero } | ForEach-Object { "$($_.ProcessName): '$($_.MainWindowTitle)'" })
    Summary "- windows on the desktop before the launch: $(if ($rec.windows.Count) { $rec.windows -join '; ' } else { 'none' })"
    Summary "- host: $($rec.os), $($rec.arch); screens: $($scr -join ', '); desktop shell: $(if ($rec.shell.Count) { $rec.shell -join ', ' } else { 'none' }); this session: $($rec.session)"
    Save-Record 'inspect' $rec
    if ($bad.Count) { foreach ($b in $bad) { Write-Host "::error::$b" }; exit 1 }
  }

  'launch' {
    $s = Get-State
    $app = Join-Path $s.dir 'fastag.exe'
    $lnk = (Get-StartShortcuts) | Select-Object -First 1
    if (-not $lnk) { Fail 'no Start-menu shortcut to launch' }
    if ((Get-InstallProcesses $s.dir).Count) { Fail 'FASTag already runs' }
    Initialize-Shots
    [FastagWin]::Aware()   # physical pixels for every window, screen and UI Automation rectangle below
    $rec = [ordered]@{ shortcut = $lnk }
    # As a double-click: the desktop shell opens the shortcut.
    $t = [Diagnostics.Stopwatch]::StartNew()
    Start-Process -FilePath "$env:WINDIR\explorer.exe" -ArgumentList ('"' + $lnk + '"')
    $rec.via = 'explorer.exe'
    $p = $null
    while (-not $p -and $t.Elapsed.TotalSeconds -lt 20) {
      Start-Sleep -Milliseconds 250
      $p = Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -ieq $app } | Select-Object -First 1
    }
    if (-not $p) {
      Write-Host '::warning::explorer.exe started no FASTag within 20 s; opening the shortcut with Invoke-Item (ShellExecute) instead'
      $rec.via = 'Invoke-Item (explorer.exe started nothing in 20 s)'
      Invoke-Item -LiteralPath $lnk
      while (-not $p -and $t.Elapsed.TotalSeconds -lt 60) {
        Start-Sleep -Milliseconds 250
        $p = Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -ieq $app } | Select-Object -First 1
      }
    }
    if (-not $p) { Save-Desktop ((Join-Path $Screens 'no-process.png')) | Out-Null; Fail 'the shortcut started no FASTag process' }
    $parent = Get-CimInstance Win32_Process -Filter "ProcessId=$($p.ParentProcessId)" -ErrorAction SilentlyContinue
    $rec.pid = $p.ProcessId; $rec.parent = $(if ($parent) { $parent.Name } else { '(gone)' }); $rec.commandLine = $p.CommandLine
    $rec.processSeconds = [math]::Round($t.Elapsed.TotalSeconds, 1)
    Write-Host "FASTag pid $($p.ProcessId) after $($rec.processSeconds) s, parent $($rec.parent), '$($p.CommandLine)'"
    # The main window: a visible top-level window of the app titled FASTag.
    # Not Process.MainWindowHandle: that can be the single-instance plugin's
    # helper window ('de.openms.fastag-siw', 16x16), which may come first
    # (run 49801853396, windows-11-arm).
    $proc = Get-Process -Id $p.ProcessId
    $null = $proc.Handle
    $h = [IntPtr]::Zero
    while ($t.Elapsed.TotalSeconds -lt $WindowSeconds) {
      $proc.Refresh()
      if ($proc.HasExited) { break }
      $h = [FastagWin]::FindMain([uint32]$p.ProcessId, 'FASTag')
      if ($h -ne [IntPtr]::Zero) { break }
      Start-Sleep -Milliseconds 250
    }
    if ($proc.HasExited) { Save-Desktop ((Join-Path $Screens 'exited.png')) | Out-Null; Fail ("FASTag exited 0x{0:X8} before it showed a window" -f $proc.ExitCode) }
    if ($h -eq [IntPtr]::Zero) {
      Save-Desktop ((Join-Path $Screens 'no-window.png')) | Out-Null; Show-Procs $s.dir
      foreach ($w in [FastagWin]::Windows([uint32]$p.ProcessId)) { Write-Host ("  window of the app: '{0}' frame {1}" -f [FastagWin]::Title($w), ([FastagWin]::Frame($w) -join ',')) }
      Fail "no visible window titled FASTag within $WindowSeconds s"
    }
    $rec.windowSeconds = [math]::Round($t.Elapsed.TotalSeconds, 1)
    $rec.title = [FastagWin]::Title($h)
    $rec.processMainWindow = $proc.MainWindowTitle
    $rec.visible = [FastagWin]::IsWindowVisible($h); $rec.minimized = [FastagWin]::IsIconic($h)
    $rec.rect = [FastagWin]::Rect($h)
    try { $rec.windowDpi = [FastagWin]::GetDpiForWindow($h) } catch { $rec.windowDpi = 'n/a' }
    # Does the window fit the screen's work area (the screen less the
    # taskbar)? Physical pixels on both sides (Aware above).
    $rec.frame = [FastagWin]::Frame($h)
    $wa = [System.Windows.Forms.Screen]::FromHandle($h).WorkingArea
    $rec.workArea = @($wa.Left, $wa.Top, $wa.Width, $wa.Height)
    $below = ($rec.frame[1] + $rec.frame[3]) - $wa.Bottom
    $right = ($rec.frame[0] + $rec.frame[2]) - $wa.Right
    $rec.beyondWorkArea = @($right, $below)
    Summary ("- launch through the Start-menu shortcut ({0}): process after {1} s (parent {2}), window '{3}' after {4} s, visible {5}, frame {6} (x,y,w,h; {7} dpi) in the work area {8}" -f $rec.via, $rec.processSeconds, $rec.parent, $rec.title, $rec.windowSeconds, $rec.visible, ($rec.frame -join ','), $rec.windowDpi, ($rec.workArea -join ','))
    if ($below -gt 0 -or $right -gt 0) { Summary ("- **the window does not fit the work area**: {0} px beyond its right edge, {1} px below its bottom (under the taskbar)" -f [math]::Max(0, $right), [math]::Max(0, $below)); Write-Host ("::warning::the FASTag window extends {0} px below and {1} px right of the work area ({2})" -f $below, $right, ($rec.workArea -join ',')) }
    if ($rec.title -cnotmatch 'FASTag') { Write-Host "::error::the main window is titled '$($rec.title)'" }
    [FastagWin]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 500
    $fg = Get-Process -Id ([FastagWin]::ForegroundPid()) -ErrorAction SilentlyContinue
    $rec.foreground = $(if ($fg) { "$($fg.ProcessName) '$($fg.MainWindowTitle)'" } else { '(none)' })
    $rec.desktopShot = Save-Desktop ((Join-Path $Screens '1-window.png'))
    # "FASTag ready": the WebView rendered the app and its CLI probe passed.
    # Chromium builds its UI Automation tree once a client asks.
    $ready = $null
    $names = @()
    try {
      Add-Type -AssemblyName UIAutomationClient
      Add-Type -AssemblyName UIAutomationTypes
      $root = [System.Windows.Automation.AutomationElement]::FromHandle($h)
      while (-not $ready -and $t.Elapsed.TotalSeconds -lt ($rec.windowSeconds + $ReadySeconds)) {
        try {
          $all = $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
          $names = @($all | ForEach-Object { $_.Current.Name } | Where-Object { $_ })
          $ready = $names | Where-Object { $_ -match 'FASTag ready' } | Select-Object -First 1
          # The Setup page's main action (its footer, bottom right): on
          # screen above the taskbar, or not.
          $go = $all | Where-Object { $_.Current.Name -match '^Continue with' } | Select-Object -First 1
          if ($go) { $b = $go.Current.BoundingRectangle; $rec.action = [ordered]@{ name = $go.Current.Name; rect = @([int]$b.X, [int]$b.Y, [int]$b.Width, [int]$b.Height); offscreen = $go.Current.IsOffscreen } }
        } catch { Write-Host "UI Automation: $($_.Exception.Message)" }
        if (-not $ready) { Start-Sleep -Seconds 2 }
      }
      $rec.uiaElements = $names.Count
      $rec.uiaSample = @($names | Select-Object -First 40)
    } catch {
      $rec.uia = "not available: $($_.Exception.Message)"
      Write-Host "::warning::UI Automation not available: $($_.Exception.Message)"
    }
    $rec.readySeconds = if ($ready) { [math]::Round($t.Elapsed.TotalSeconds, 1) } else { $null }
    $rec.ready = "$ready"
    Start-Sleep -Milliseconds 500
    $rec.desktopShot2 = Save-Desktop ((Join-Path $Screens '2-ready.png'))
    $rec.windowShot = Save-Window $h (Join-Path $Screens '3-window-only.png')
    $kids = @(Get-CimInstance Win32_Process | Where-Object { $_.ParentProcessId -eq $p.ProcessId } | ForEach-Object { "$($_.Name) $($_.ProcessId)" })
    $rec.children = $kids
    $wv = @(Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'" | Where-Object { $_.CommandLine -match 'de\.openms\.fastag' })
    $rec.webviewProcesses = $wv.Count
    Summary ("- UI Automation: {0} named elements; 'FASTag ready': {1}; children of the app: {2}; WebView2 processes with the app's profile: {3}; foreground: {4}" -f $rec.uiaElements, $(if ($ready) { "after $($rec.readySeconds) s ('$ready')" } else { 'NOT SEEN' }), ($kids -join ', '), $wv.Count, $rec.foreground)
    if ($rec.action) {
      $hidden = $rec.action.rect[1] + $rec.action.rect[3] -gt $wa.Bottom
      $rec.action.belowWorkArea = $hidden
      Summary ("- the Setup page's button '{0}' at {1}: {2}" -f $rec.action.name, ($rec.action.rect -join ','), $(if ($hidden) { '**under the taskbar** (below the work area)' } else { 'within the work area' }))
      if ($hidden) { Write-Host "::warning::the Setup page's '$($rec.action.name)' button is below the work area (under the taskbar) on this $($wa.Width)x$($wa.Height) work area" }
    }
    Save-Record 'launch' $rec
    $st = Get-State; $st | Add-Member -Force NoteProperty pid $p.ProcessId; Save-State $st
    if ($rec.title -cnotmatch 'FASTag') { exit 1 }
    if (-not $ready) { Write-Host "::error::the window never showed 'FASTag ready' in $ReadySeconds s (screens\2-ready.png shows what it showed; named elements: $(($names | Select-Object -First 15) -join ' | '))"; exit 1 }
  }

  'close' {
    $s = Get-State
    $rec = [ordered]@{}
    # The app the launch started; after a failed launch, whatever runs from
    # the install (so the uninstall is not blocked by it).
    $id = $s.pid
    if (-not $id) {
      $app = Join-Path $s.dir 'fastag.exe'
      $id = (Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -ieq $app } | Select-Object -First 1).ProcessId
    }
    $p = if ($id) { Get-Process -Id $id -ErrorAction SilentlyContinue } else { $null }
    if (-not $p) { Fail "FASTag$(if ($id) { " (pid $id)" }) is not running before the close" }
    $null = $p.Handle
    # WM_CLOSE to the window titled FASTag (as the launch found it, not
    # Process.MainWindowHandle, which can be the single-instance helper);
    # Process.CloseMainWindow (the same message) only when there is none.
    Initialize-Shots
    $h = [FastagWin]::FindMain([uint32]$p.Id, 'FASTag')
    $t = [Diagnostics.Stopwatch]::StartNew()
    if ($h -ne [IntPtr]::Zero) {
      $rec.to = "'$([FastagWin]::Title($h))'"
      $rec.sent = [FastagWin]::PostMessage($h, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    } else {
      $rec.to = "Process.CloseMainWindow ('$($p.MainWindowTitle)'; no visible window titled FASTag)"
      $rec.sent = $p.CloseMainWindow()
    }
    if (-not $p.WaitForExit(30000)) {
      Save-Desktop ((Join-Path $Screens '4-close-refused.png')) | Out-Null
      Show-Procs $s.dir
      Fail 'FASTag did not end within 30 s of closing its window (screens\4-close-refused.png)'
    }
    $rec.exit = $p.ExitCode; $rec.seconds = [math]::Round($t.Elapsed.TotalSeconds, 1)
    function Get-Left {
      $l = @()
      $mine = Get-InstallProcesses $s.dir
      foreach ($x in $mine) { $l += $x }
      foreach ($x in @(Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'" | Where-Object { $_.CommandLine -match 'de\.openms\.fastag' })) { $l += $x }
      return , $l
    }
    while ((Get-Left).Count -and $t.Elapsed.TotalSeconds -lt 60) { Start-Sleep -Milliseconds 500 }
    $left = Get-Left
    $rec.leftProcesses = @($left | ForEach-Object { "$($_.Name) $($_.ProcessId)" })
    Summary ("- close (WM_CLOSE to {4}): app exit {0} after {1} s; processes left after {2:N0} s: {3}" -f $rec.exit, $rec.seconds, $t.Elapsed.TotalSeconds, $(if ($left.Count) { $rec.leftProcesses -join ', ' } else { 'none' }), $rec.to)
    Save-Record 'close' $rec
    if ($rec.exit -ne 0) { Fail ("FASTag exited 0x{0:X8} after its window was closed" -f $rec.exit) }
    if ($left.Count) { Fail "processes still running 60 s after the close: $($rec.leftProcesses -join ', ')" }
  }

  'cli' {
    $s = Get-State
    $cli = Join-Path $s.dir 'resources\fastag\bin\FASTag.exe'
    $mz = Join-Path $s.dir 'resources\fastag\examples\Ecoli_MS2_small.mzML'
    $work = Join-Path $Out 'cli'
    New-Item -ItemType Directory -Force $work | Out-Null
    Copy-Item $mz $work
    $in = Join-Path $work 'Ecoli_MS2_small.mzML'
    $tsv = Join-Path $work 'Ecoli_MS2_small.tags.tsv'
    $r = Invoke-UserCli $cli @('-in', $in, '-out', $tsv, '-threads', '2') $work 600
    $rows = if (Test-Path $tsv) { @(Get-Content $tsv | Where-Object { $_ -and -not $_.StartsWith('#') }).Count - 1 } else { 0 }
    ($r.out + $r.err) | Set-Content -Encoding utf8 (Join-Path $work 'run.log')
    Save-Record 'cli' ([ordered]@{ exit = $r.code; seconds = $r.seconds; rows = $rows; log = (($r.out + $r.err) -split "`n" | Select-Object -Last 15) })
    Summary ("- bundled CLI, one tagging run on the bundled example (no environment set): exit {0} in {1} s, {2} tag rows" -f $r.code, $r.seconds, $rows)
    if ($r.code -ne 0 -or $rows -le 0) { Write-Host ($r.out + $r.err); Fail ("the tagging run failed: exit 0x{0:X8}, {1} rows" -f $r.code, $rows) }
  }

  'raw' {
    $s = Get-State
    if (-not $Raw -or -not (Test-Path -LiteralPath $Raw)) { Fail "-Raw $Raw is not a file" }
    $cli = Join-Path $s.dir 'resources\fastag\bin\FASTag.exe'
    $bundled = Join-Path $s.dir 'resources\fastag\bin\dotnet'
    if (-not (Test-Path -LiteralPath (Join-Path $bundled 'host\fxr'))) { Fail "the install carries no .NET runtime ($bundled\host\fxr)" }
    $work = Join-Path $Out 'raw'
    New-Item -ItemType Directory -Force $work | Out-Null
    $in = Join-Path $work (Split-Path -Leaf $Raw)
    Copy-Item -LiteralPath $Raw $in -Force
    # As typed in a terminal on a machine without .NET: no DOTNET_ROOT of any
    # architecture (Invoke-UserCli drops DOTNET_ROOT itself).
    $noRoots = @('DOTNET_ROOT_X64', 'DOTNET_ROOT_ARM64', 'DOTNET_ROOT(x86)')
    $rec = [ordered]@{ raw = (Split-Path -Leaf $Raw); bytes = (Get-Item -LiteralPath $Raw).Length }
    $bad = @()
    $moved = @()
    $stuck = @()
    try {
      if ($HideMachineDotnet) {
        foreach ($d in (Get-MachineDotnet)) { if (Test-Path -LiteralPath $d) { $moved += Move-Aside $d } }
      }
      $rec.movedAside = @($moved | ForEach-Object { $_.from })
      $left = Get-MachineDotnet
      $rec.machineDotnet = $left
      Summary ("- Thermo .raw ``{0}``; the machine's .NET: {1}{2}" -f $rec.raw, $(if ($left.Count) { $left -join ', ' } else { 'none' }), $(if ($moved.Count) { " (moved aside for this phase: $($rec.movedAside -join ', '))" } else { '' }))
      if ($left.Count -and $HideMachineDotnet) { $bad += "a .NET runtime is still there: $($left -join ', ')" }
      if (-not $bad.Count) {
        # As installed: the install's own runtime must serve.
        $tsv = Join-Path $work 'as-installed.tsv'
        $a = Invoke-UserCli $cli @('-in', $in, '-out', $tsv, '-threads', '2') $work 600 $noRoots
        $log = $a.out + $a.err
        $log | Set-Content -Encoding utf8 (Join-Path $work 'as-installed.log')
        $m = [regex]::Match($log, 'Thermo \.raw input: ([1-9][0-9]*) scans indexed')
        $rec.asInstalled = [ordered]@{ exit = $a.code; seconds = $a.seconds; scans = $(if ($m.Success) { [int]$m.Groups[1].Value } else { 0 }); log = @($log -split "`r?`n" | Select-Object -Last 15) }
        Summary ("- the .raw as installed (the install's runtime, bin\dotnet): exit {0} in {1} s, {2} scans indexed" -f $a.code, $a.seconds, $rec.asInstalled.scans)
        if ($a.code -ne 0 -or -not $m.Success) { Write-Host $log; $bad += ("the installed CLI did not read the .raw: exit 0x{0:X8}, {1} scans indexed" -f $a.code, $rec.asInstalled.scans) }
        if (Test-CliFindsDotnet) {
          Write-Host "::warning::$env:ProgramFiles\dotnet has a .NET 8 (or newer) runtime, where the CLI looks for one: the run without the install's runtime is skipped (the CLI would read the .raw)"
          $rec.withoutRuntime = 'skipped: %ProgramFiles%\dotnet has a .NET 8 (or newer) runtime'
        } else {
          # Without the install's runtime too: no .NET where the CLI looks
          # (another .NET of the machine does not count), a refusal.
          $tsv = Join-Path $work 'without-runtime.tsv'
          $moved += Move-Aside $bundled   # back in the finally below, first
          $b = Invoke-UserCli $cli @('-in', $in, '-out', $tsv, '-threads', '2') $work 120 $noRoots
          $log = $b.out + $b.err
          $log | Set-Content -Encoding utf8 (Join-Path $work 'without-runtime.log')
          $why = @($log -split "`r?`n" | Where-Object { $_ -match 'this build cannot read Thermo \.raw files: no \.NET 8 \(or newer\) runtime was found \(looked in ' }) | Select-Object -First 1
          $rec.withoutRuntime = [ordered]@{ exit = $b.code; seconds = $b.seconds; output = (Test-Path -LiteralPath $tsv); message = "$why"; log = @($log -split "`r?`n" | Select-Object -Last 15) }
          Summary ("- the .raw without the install's runtime (bin\dotnet moved aside): exit {0}, output written: {1}; ``{2}``" -f $b.code, $rec.withoutRuntime.output, $(if ($why) { $why.Trim() } else { '(no refusal)' }))
          if ($b.code -ne 6 -or -not $why -or $rec.withoutRuntime.output) { Write-Host $log; $bad += ("without a .NET runtime the CLI must refuse the .raw (exit 6, 'no .NET 8 (or newer) runtime was found', no output): exit 0x{0:X8}, output {1}" -f $b.code, $rec.withoutRuntime.output) }
        }
      }
    } finally {
      # Every folder back, each tried also when one fails; one left renamed
      # fails the phase.
      [array]::Reverse($moved)
      foreach ($x in $moved) {
        try { Restore-Aside $x } catch { Write-Host "::error::$($_.Exception.Message)" }
      }
      $stuck = @($moved | Where-Object { (Test-Path -LiteralPath $_.to) -or -not (Test-Path -LiteralPath $_.from) } | ForEach-Object { $_.from })
      if ($stuck.Count) { $rec.notMovedBack = $stuck; Write-Host "::error::not moved back (still <folder>.hidden-by-smoke): $($stuck -join ', ')" }
    }
    Save-Record 'raw' $rec
    if ($bad.Count -or $stuck.Count) { foreach ($x in $bad) { Write-Host "::error::$x" }; exit 1 }
  }

  'uninstall' {
    $s = Get-State
    $i = [pscustomobject]@{ Scope = $s.scope; Key = $s.key; Dir = $s.dir; Version = $s.version; Uninstall = $s.uninstall }
    Uninstall-Fastag $i @()
    # Everything named FASTag that stays (the app data and the install
    # location key stay by design: a silent uninstall never deletes them).
    $left = [ordered]@{}
    foreach ($d in @("$env:APPDATA\de.openms.fastag", "$env:LOCALAPPDATA\de.openms.fastag", "$env:LOCALAPPDATA\Programs\FASTag", "$env:ProgramFiles\FASTag", "$env:LOCALAPPDATA\FASTag")) {
      if (Test-Path $d) {
        $f = @(Get-ChildItem $d -Recurse -Force -File -ErrorAction SilentlyContinue)
        $left[$d] = ("{0} files, {1:N1} MiB; top: {2}" -f $f.Count, (($f | Measure-Object Length -Sum).Sum / 1MB), ((Get-ChildItem $d -Force -Name) -join ', '))
      }
    }
    foreach ($k in @('HKCU:\Software\openms\FASTag', 'HKLM:\SOFTWARE\openms\FASTag', 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\FASTag')) {
      if (Test-Path $k) { $left[$k] = "(default) = $((Get-Item $k).GetValue(''))" }
    }
    foreach ($l in (Get-StartShortcuts) + (Get-DesktopShortcuts)) { $left[$l] = 'shortcut' }
    foreach ($tmp in @(Get-ChildItem $env:TEMP -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -match 'fastag' })) { $left[$tmp.FullName] = 'temp' }
    Summary '- uninstall (/S): no file, folder, Apps entry or shortcut of the install left; what stays:'
    foreach ($e in $left.GetEnumerator()) { Summary "  - ``$($e.Key)``: $($e.Value)" }
    if (-not $left.Count) { Summary '  - nothing' }
    Save-Record 'uninstall' $left
  }
}
