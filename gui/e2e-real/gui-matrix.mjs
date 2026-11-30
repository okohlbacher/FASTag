#!/usr/bin/env node
// This platform's part of the GUI matrix (.github/workflows/gui-matrix.yml,
// doc/TEST-SPEC.md 6.6), locally:
//
//   cd gui && npm run test:gui-matrix -- [--fastag <CLI>] [--app <app>] [--skip-e2e]
//
//   macOS    the CLI's real outputs of every workflow (test/spec/specrun.py
//            --tier fast --replay-out), the replay of them on the e2e build
//            (Chromium; WebKit only with E2E_WEBKIT=1 on a Mac, see
//            e2e-web/playwright.config.ts), then the whole e2e-web suite (--skip-e2e
//            leaves it out). --fastag: the CLI (default: FASTag on PATH).
//   Linux    the visibility specs on the debug app (built here when missing)
//            with --fastag as FASTAG_BIN; needs tauri-driver and
//            WebKitWebDriver, and xvfb-run when no display is set.
//   Windows  the visibility specs on the installed app (--app, default
//            %LOCALAPPDATA%\Programs\FASTag\fastag.exe); needs tauri-driver.
//
// Species and Characterize need the taxonomy index beside the CLI
// (share-FASTag-taxonomy) or FASTAG_TAXONOMY_DIR. On macOS the replay then
// insists on a run of every workflow: without the index, its replay-set test
// fails (pass a CLI that has it). On Linux they run only with --species.
// The app's settings stay as they are: macOS runs no app, Linux uses a
// throwaway XDG folder, and on Windows run-windows.ps1 runs without -Fresh,
// so FASTag's settings and History are kept (the runs are added to it).
// macOS also needs cargo (the Rust build_args) unless --js-argv.
import { spawnSync } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const GUI = resolve(dirname(fileURLToPath(import.meta.url)), '..')
const REPO = resolve(GUI, '..')
const args = process.argv.slice(2)
const opt = (name) => {
  const i = args.indexOf(name)
  return i >= 0 ? args[i + 1] : undefined
}
const run = (cmd, argv, env = {}, cwd = GUI) => {
  console.log(`\n> ${cmd} ${argv.join(' ')}`)
  // A shell only for npm/npx (.cmd shims on Windows); everything else gets its
  // arguments as they are, so paths with spaces stay one argument.
  const shim = process.platform === 'win32' && ['npm', 'npx'].includes(cmd)
  const r = shim
    ? spawnSync([cmd, ...argv.map((x) => (/[\s"]/.test(x) ? `"${x.replace(/"/g, '\\"')}"` : x))].join(' '), { cwd, stdio: 'inherit', env: { ...process.env, ...env }, shell: true })
    : spawnSync(cmd, argv, { cwd, stdio: 'inherit', env: { ...process.env, ...env } })
  return r.status ?? 1
}
const which = (name) => {
  const r = spawnSync(process.platform === 'win32' ? 'where' : 'which', [name], { encoding: 'utf8' })
  return r.status === 0 ? r.stdout.split(/\r?\n/)[0].trim() : null
}

let rc = 0
if (process.platform === 'darwin') {
  const fastag = opt('--fastag') ?? process.env.FASTAG ?? which('FASTag')
  if (!fastag) throw new Error('no CLI: pass --fastag <FASTag>')
  const replay = mkdtempSync(join(tmpdir(), 'fastag-replay-'))
  rc ||= run('python3', [join(REPO, 'test/spec/specrun.py'), '--fastag', fastag, '--tier', 'fast', '--replay-out', replay, '--work', join(replay, '..', 'fastag-replay-work')], {}, REPO)
  rc ||= run('npm', ['run', 'build:e2e'])
  rc ||= run('node', ['--test', 'e2e-real/oracle.test.mjs'])
  // The shipped argv builder for the live replay, when cargo is there.
  // Built every time (incremental), and a failed build stops the run: no silent
  // fall-back to the JavaScript spelling of the argv (--js-argv asks for it).
  const ba = join(GUI, 'src-tauri/target/debug/examples/build_args')
  if (!args.includes('--js-argv')) {
    if (!which('cargo')) throw new Error('cargo is needed for the Rust build_args (or pass --js-argv)')
    rc ||= run('cargo', ['build', '--example', 'build_args'], {}, join(GUI, 'src-tauri'))
  }
  rc ||= run('npx', ['playwright', 'test', '-c', 'e2e-real'], { REPLAY_DIR: replay, E2E_PORT: process.env.E2E_PORT || '4183', ...(args.includes('--js-argv') ? {} : { BUILD_ARGS: ba }) })
  if (!args.includes('--skip-e2e')) rc ||= run('npx', ['playwright', 'test', '-c', 'e2e-web', '--retries', '1'])
  console.log(`\nreplay outputs: ${replay}`)
} else if (process.platform === 'linux') {
  const fastag = opt('--fastag') ?? process.env.FASTAG_BIN ?? which('FASTag')
  if (!fastag) throw new Error('no CLI: pass --fastag <FASTag>')
  // The app runs only the CLI of its own version (decision 19): say so here
  // rather than through every spec.
  const want = JSON.parse(readFileSync(join(GUI, 'package.json'), 'utf8')).version
  const said = spawnSync(fastag, ['--version'], { encoding: 'utf8' }).stdout ?? ''
  const got = /^FASTag (\S+)/m.exec(said)?.[1]
  if (got?.split('+')[0] !== want) throw new Error(`the CLI ${fastag} is FASTag ${got ?? '(no version)'}; the app is ${want}: pass --fastag with the CLI of the app's version`)
  const app = opt('--app') ?? join(GUI, 'src-tauri/target/debug/fastag')
  if (!existsSync(app)) rc ||= run('npx', ['tauri', 'build', '--debug', '--no-bundle'])
  // Species and Characterize only with --species (the CLI has the index).
  const env = { FASTAG_BIN: fastag, FASTAG_APP: app, E2E_SPECIES: args.includes('--species') ? '1' : (process.env.E2E_SPECIES ?? '') }
  rc ||= process.env.DISPLAY
    ? run('bash', ['e2e-real/run-linux.sh'], env)
    : run('dbus-run-session', ['--', 'xvfb-run', '-a', '-s', '-screen 0 1440x900x24', 'bash', 'e2e-real/run-linux.sh'], env)
} else if (process.platform === 'win32') {
  const app = opt('--app') ?? join(process.env.LOCALAPPDATA ?? '', 'Programs', 'FASTag', 'fastag.exe')
  if (!existsSync(app)) throw new Error(`no installed app at ${app}: pass --app <fastag.exe>`)
  // Not -Fresh: a workstation keeps its FASTag settings and History.
  rc ||= run('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', join(GUI, 'e2e-real', 'run-windows.ps1'), '-App', app, '-Out', mkdtempSync(join(tmpdir(), 'fastag-e2e-real-'))])
} else {
  throw new Error(`no GUI matrix for ${process.platform}`)
}
process.exit(rc)
