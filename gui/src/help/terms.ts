// The names Help uses for what the app shows, read from where the app keeps
// them, so a renamed group or field is renamed in Help too.
import { uiOf } from '../paramLayout'

/// The Advanced group a setting is in, as the form names it (paramLayout
/// SECTIONS).
export const groupOf = (param: string): string => uiOf(param).section ?? ''

/// One name per action (1.16.5 UI test, m3; fix brief "One name per
/// quantity"): the History row menu and Help use these. "Show in Finder"
/// (macOS) or "Show in folder" is app/paths revealLabel.
export const USE_SETTINGS = 'Use these settings'
