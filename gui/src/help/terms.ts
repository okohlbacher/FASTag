// The names Help uses for what the app shows, read from where the app keeps
// them, so a renamed group or field is renamed in Help too.
import { uiOf } from '../paramLayout'

/// The Advanced group a setting is in, as the form names it (paramLayout
/// SECTIONS).
export const groupOf = (param: string): string => uiOf(param).section ?? ''

/// The History row menu's actions as the screen names them
/// (shell/HistoryView.tsx), for Help to name them. glossary.test.tsx pins
/// them to that file. The wording rules ask for "Use these settings" and
/// "Show in Finder" (macOS) or "Show in folder" (1.16.5 UI test, m3): the
/// setup track renames them in HistoryView and here together.
export const HISTORY_REVEAL = 'Reveal'
export const HISTORY_USE_SETTINGS = 'Settings into form'
