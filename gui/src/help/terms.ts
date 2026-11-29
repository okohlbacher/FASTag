// The names Help uses for what the app shows, read from where the app keeps
// them, so a renamed group or field is renamed in Help too.
import { uiOf } from '../paramLayout'

/// The Advanced group a setting is in, as the form names it (paramLayout
/// SECTIONS).
export const groupOf = (param: string): string => uiOf(param).section ?? ''

/// The History row menu's actions as Help names them: "Use these settings",
/// and app/paths revealLabel() ("Show in Finder", "Show in Explorer", "Show
/// in folder") for the file manager (1.16.5 UI test, m3; the setup track's
/// HistoryView uses the same names). glossary.test.tsx pins them to
/// shell/HistoryView.tsx once that file uses them.
export const HISTORY_USE_SETTINGS = 'Use these settings'
