<#
  The visibility specs (visibility.test.mjs) against an INSTALLED Windows app
  and its bundled CLI (test-matrix.yml job gui-windows).

    run-windows.ps1 -App <install dir>\fastag.exe -Out <dir> [-Fresh]

  tauri-driver must be on PATH; msedgedriver.exe is fetched for the
  WebView2 runtime this machine has (the versions must match; one folder per
  runtime version). -Fresh (CI) empties the app's settings and history
  first, as after a fresh install; without it (a workstation) they are left
  alone, and the specs' runs are added to History. Only the processes this
  script started are stopped at the end.
#>
param(
  [Parameter(Mandatory = $true)][string]$App,
  [Parameter(Mandatory = $true)][string]$Out,
  [switch]$Fresh
)
$t0 = Get-Date
$ErrorActionPreference = 'Stop'
$GUI = Split-Path $PSScriptRoot -Parent
$REPO = Split-Path $GUI -Parent
New-Item -ItemType Directory -Force $Out | Out-Null
$key = 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}'
$wv = (Get-ItemProperty $key -ErrorAction SilentlyContinue).pv
if (-not $wv) { $wv = (Get-ItemProperty ($key -replace 'WOW6432Node\\', '') -ErrorAction SilentlyContinue).pv }
if (-not $wv) { throw 'no WebView2 runtime version in the registry' }
$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'win64' }
$drv = Join-Path $Out "edgedriver-$wv"
if (-not (Test-Path "$drv\msedgedriver.exe")) {
  New-Item -ItemType Directory -Force $drv | Out-Null
  Invoke-WebRequest "https://msedgedriver.microsoft.com/$wv/edgedriver_$arch.zip" -OutFile "$drv\d.zip"
  Expand-Archive "$drv\d.zip" -DestinationPath $drv -Force
}
Write-Host "WebView2 $wv; msedgedriver $arch"
$env:FASTAG_APP = (Resolve-Path $App).Path
$env:E2E_OUT = $Out
$env:E2E_MZML = Join-Path $REPO 'test\fixtures\Ecoli_MS2_small.mzML'
$env:E2E_FASTA = Join-Path $REPO 'test\fixtures\Ecoli_shortlist.fasta'
$env:E2E_REFUSED = Join-Path $REPO 'test\fixtures\dia_like.mzML'
# A release installer carries the taxonomy index.
$tax = Join-Path (Split-Path $env:FASTAG_APP -Parent) 'resources\fastag\share\FASTag\taxonomy'
if ((Test-Path "$tax\tax_k7.ftz") -or (Test-Path "$tax\tax_k7.taxdb")) { $env:E2E_SPECIES = '1' }
if ($Fresh) { Remove-Item -Recurse -Force "$env:APPDATA\de.openms.fastag", "$env:LOCALAPPDATA\de.openms.fastag" -ErrorAction SilentlyContinue }
$log = Join-Path $Out 'tauri-driver.log'
$d = Start-Process tauri-driver -ArgumentList '--port', '4444', '--native-driver', "$drv\msedgedriver.exe" -PassThru -NoNewWindow -RedirectStandardOutput $log -RedirectStandardError "$log.err"
try {
  $up = $false
  for ($i = 0; $i -lt 100 -and -not $up; $i++) {
    if ($d.HasExited) { break }
    try { Invoke-RestMethod http://127.0.0.1:4444/status | Out-Null; $up = $true } catch { Start-Sleep -Milliseconds 200 }
  }
  # Ours that answered: another driver on the port would answer for a dead one.
  if ($up -and $d.HasExited) { $up = $false }
  if (-not $up) { Get-Content $log, "$log.err" -ErrorAction SilentlyContinue; throw 'tauri-driver did not come up' }
  Push-Location $GUI
  node --test --test-concurrency=1 --test-reporter=spec e2e-real/visibility.test.mjs
  $code = $LASTEXITCODE
  Pop-Location
} finally {
  # Only what this run started: tauri-driver and its descendants (msedgedriver,
  # the app, the app's CLI), found by parent process id before it stops.
  $all = @(Get-CimInstance Win32_Process)
  $mine = @($d.Id)
  do {
    $more = @($all | Where-Object { $mine -contains $_.ParentProcessId -and $mine -notcontains $_.ProcessId } | ForEach-Object { $_.ProcessId })
    $mine += $more
  } while ($more.Count)
  [array]::Reverse($mine)
  $mine | ForEach-Object { Stop-Process -Id $_ -Force -ErrorAction SilentlyContinue }
}
exit $code
