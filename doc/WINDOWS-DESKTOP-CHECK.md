# Windows desktop check (by hand, 10 minutes)

What a CI runner cannot show about the released Windows installer. CI
(`windows-installer-smoke.yml`) already installs the published installer
silently, opens it from the Start menu, takes screenshots, runs the CLI
(also on a Thermo .raw with the runner's .NET moved aside), checks share
locks and uninstalls, on Windows Server 2025 (x64) and Windows 11
on ARM64. This list is the rest, on a real Windows 11 PC.

**Before you start (1 min).** A Windows 11 PC without FASTag. Sign in as a
standard user if you can (or an administrator with UAC on, the default).
Leave Microsoft Defender as it is (real-time protection on). OneDrive signed
in. Best: display scaling at 150 % or more, and a second monitor at another
scaling. Note the Windows version (`winver`) and the FASTag version tested.
Take a screenshot (Win+Shift+S) at each step that looks wrong.

| # | Do | Expect | Note |
|---|---|---|---|
| 1 | Look up Smart App Control: Windows Security > App & browser control > Smart App Control settings (On, Evaluation or Off). Then, in Edge, open the release page and download `FASTag-<version>-gui-windows-x64-setup.exe`. | Edge may say the file "isn't commonly downloaded": choose Keep. The download is about 310 MB. | Smart App Control's state; what Edge said. |
| 2 | Double-click the installer in Downloads. | With Smart App Control On: Windows blocks the unsigned installer outright, with no "Run anyway". Note it, and do the rest on a PC where it is Off or in Evaluation (which blocks nothing); do not turn it off for this check (on some Windows builds it cannot be turned back on without resetting Windows). Otherwise SmartScreen: "Windows protected your PC", publisher unknown (the installer is unsigned). "More info", "Run anyway". The licence page shows the Thermo terms. | Smart App Control's message, if any; SmartScreen text; whether Defender delayed the start (more than ~10 s). |
| 3 | If asked for whom to install, choose "Only for me" (an administrator sees "all users" preselected); keep the rest, Finish. | No UAC prompt for "Only for me". Installs in about a minute. A Start-menu entry "FASTag". | Time taken; any prompt. |
| 4 | Start FASTag from the Start menu. | One window titled FASTag, sharp text (not blurry) at your scaling, fully on screen: the bottom bar with "Continue with Generate tags" above the taskbar (on the CI runners' 1024x768 screen it is under it; the window's frame is 832 px high, so expect the same where the screen is less than about 880 px high after scaling: 1366x768, or 1920x1080 at 125 % or more); the status line reaches "FASTag ready". No console window flashes. | Time to "FASTag ready"; screen size and scaling. |
| 5 | Drag the window to the second monitor, then maximise and restore it. | The layout redraws sharp at the other scaling; nothing is cut off. | Screenshot if not. |
| 6 | Copy `%LOCALAPPDATA%\Programs\FASTag\resources\fastag\examples\Ecoli_MS2_small.mzML` into a folder inside OneDrive (for example `Documents\FASTag-test`). In FASTag choose that file as the input and Run with the defaults. | The run ends with tags; open the results (Tags table); "Show in Explorer" opens the OneDrive folder with `Ecoli_MS2_small.tags.tsv` selected. OneDrive syncs it (no "file in use" error). | Whether OneDrive or Defender showed anything. |
| 7 | Keep the Tags table open. Open the same `.tags.tsv` in Excel (it keeps the file open), then in FASTag Run again with the same input (answer "Overwrite and run"). | With Excel holding the file: the run fails at its end with a message that names the file and says to close the other program; the earlier output is unchanged. After closing Excel, Run again: it succeeds. FASTag's own Tags table never blocks the run. | The exact message. |
| 8 | With the Tags table still open, rename the `.tags.tsv` in Explorer, then delete it. | Explorer allows both; FASTag then says the file changed or is gone, and does not crash. | |
| 9 | Close FASTag (the window's X). Settings > Apps > Installed apps > FASTag > Uninstall. | FASTag ends at once; the uninstall leaves no Start-menu entry and no `%LOCALAPPDATA%\Programs\FASTag`. `%LOCALAPPDATA%\de.openms.fastag` and `%APPDATA%\de.openms.fastag` stay (settings and history, by design). | Anything else left. |
| 10 | Windows Security > Virus & threat protection > Protection history. | No entry about FASTag. | |

Report: the version, Windows build, Smart App Control's state, scaling,
standard user or administrator, and for each row "as expected" or what
happened, with screenshots. A deviation in rows 2, 4, 7 or 9 is a release
issue; rows 5, 6 and 8 are fixable later. A Smart App Control block in row 2
is expected for an unsigned installer (code signing is the fix): report it,
but it is not a release issue.
