// The wording rules of the app's text (1.16.5 UI test, fix brief "Wording
// rules"), as a lint over the source: the strings a user reads are found in
// the syntax tree (JSX text, the user-facing JSX attributes, and string
// literals that read as prose, every string a JSX element shows), and each is
// checked against the rules below. Text inside <code>, <kbd>, <pre> or Help's
// <C> is a command-line block: it may name a flag and say CLI; every other
// rule still applies there. Test-only: wording.test.ts runs it over gui/src.

import { parseAst } from 'rolldown/parseAst'

export interface WordingRule {
  id: string
  /// What to write instead, for the report.
  fix: string
  re: RegExp
  /// Allowed in a command-line block (<code>, <kbd>, <pre>, <C>).
  codeOk?: true
}

/// The manifest's option names, which a flag rule matches as "-name".
export function wordingRules(optionNames: readonly string[]): WordingRule[] {
  const names = [...optionNames].sort((a, b) => b.length - a.length).map((n) => n.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'))
  return [
    { id: 'cli', fix: 'say "command line", or name the field', re: /\bCLI\b/, codeOk: true },
    {
      id: 'flag',
      fix: 'name the field in words; a flag only in a marked command-line detail',
      // A dash right after a space, an opening bracket or quote, or at the
      // start, then a letter: any option (-max_evalue, tar's -xzf), not the
      // hyphen of "N-term" or "Lys-C", nor "−0.98" or a list's "- ".
      re: new RegExp(`(?:^|[\\s(\\[{<“"'‘\`])--?(?:${names.join('|')})(?![\\w-])|(?:^|[\\s(\\[{<“"'‘\`])--?[A-Za-z][A-Za-z0-9_]*\\b`),
      codeOk: true
    },
    { id: 'unimod', fix: 'Unimod', re: /UniMod/ },
    // British spelling, as the UI mostly has it; an option name
    // (tolerance_by_analyzer) is not text.
    { id: 'analyzer', fix: 'analyser', re: /(?<![\w_])[Aa]nalyzer/ },
    { id: 'e-notation', fix: '"2.4 × 10⁻⁵", or "< 10⁻³⁰⁰" below the smallest value', re: /(?<![\w.])(?:\d+(?:\.\d+)?|\.\d+)[eE][-+]?\d+(?!\w)/ },
    { id: 'percent', fix: '"20.9 %" (number, space, %)', re: /\d%(?![A-Za-z])/ },
    { id: 'labeled', fix: 'labelled, labelling', re: /\blabel(?:ed|ing)\b/i },
    { id: 'color', fix: 'colour', re: /\bcolor(?:s|ed|ing)?\b/i },
    // The target wording; rename a History label in shell/HistoryView.tsx
    // and help/terms.ts together, or Help and the screen disagree.
    { id: 'reveal', fix: 'revealLabel(): "Show in Finder" (macOS), "Show in Explorer" (Windows), "Show in folder" (Linux)', re: /\bReveal\b/ },
    { id: 'settings-into-form', fix: '"Use these settings" (with help/terms.ts)', re: /Settings into form/ }
  ]
}

export interface WordingHit {
  file: string
  line: number
  rule: string
  text: string
}

/// Programs whose argument arrays are command lines, not text.
const PROGRAMS = /^(?:FASTag(?:\.exe)?|DIAspeXtract(?:\.exe)?|buildtaxdb|msconvert|ThermoRawFileParser|comet|tar|cmake)$/

/// Calls that start a program: their array arguments are command lines.
const SPAWN_CALLS = new Set(['spawn', 'spawnSync', 'execFile', 'execFileSync', 'exec', 'execSync', 'Command', 'sidecar', 'runCli'])

/// Names of a variable or key that holds a command's arguments.
const ARGV_NAME = /^(?:argv|args|arguments|cmd|command|commandLine)$|(?:Args|Argv)$/

/// Object keys whose value a screen shows (a menu item's or a chart's
/// label): a single word there is text too.
const LABEL_KEYS = new Set(['label', 'name', 'title', 'text', 'note', 'hint', 'tip', 'tooltip', 'caption', 'heading', 'summary', 'message', 'placeholder', 'ariaLabel'])

/// Style properties: a value such as '20%' is CSS, not text.
const STYLE_KEYS = /^(?:offset|stopColor|x|y|x1|x2|y1|y2|cx|cy|r|width|height|min[A-Z]\w*|max[A-Z]\w*|left|right|top|bottom|inset|flex\w*|grid\w*|margin\w*|padding\w*|transform|background\w*|font\w*|lineHeight|gap|opacity|border\w*|translate|scale)$/

/// JSX attributes a user reads.
const UI_ATTRS = new Set(['title', 'aria-label', 'aria-description', 'aria-valuetext', 'aria-roledescription', 'placeholder', 'alt', 'label', 'summary', 'caption', 'description', 'more', 'tip', 'question', 'text', 'note', 'hint'])
/// Elements whose text is a command-line block.
const CODE_ELEMENTS = new Set(['code', 'kbd', 'pre', 'C', 'samp'])
/// Calls whose string arguments are not text: module paths, matching, DOM.
const NOT_TEXT_CALLS = new Set(['require', 'import', 'querySelector', 'querySelectorAll', 'getElementById', 'matches', 'closest', 'test', 'match', 'replace', 'split', 'startsWith', 'endsWith', 'includes', 'indexOf', 'invoke', 'getItem', 'setItem', 'removeItem', 'addEventListener', 'removeEventListener', 'emit', 'listen', 'RegExp', 'getPropertyValue', 'setProperty', 'removeProperty'])

type Node = { type: string; start: number; end: number; [k: string]: unknown }

/// Prose: two words of letters at least, so keys, paths, class names and
/// single tokens are not checked.
const prose = (s: string): boolean =>
  /[A-Za-z]{2,}[^\S\n]+[A-Za-z(]/.test(s) || /\d%/.test(s) || /\bCLI\b/.test(s) || /\d[eE][-+]?\d/.test(s)

function elementName(n: Node): string {
  const o = (n.openingElement as Node | undefined)?.name as Node | undefined
  if (!o) return ''
  if (o.type === 'JSXIdentifier') return String(o.name)
  if (o.type === 'JSXMemberExpression') return String((o.property as Node).name)
  return ''
}

function classOf(n: Node): string {
  const attrs = ((n.openingElement as Node | undefined)?.attributes as Node[] | undefined) ?? []
  for (const a of attrs) {
    if (a.type !== 'JSXAttribute') continue
    const nm = (a.name as Node).name
    const v = a.value as Node | null
    if (nm === 'className' && v && v.type === 'Literal') return String(v.value)
  }
  return ''
}

/// The text a user reads in @p source, each with its line, and whether it
/// is in a command-line block.
export function uiStrings(source: string, file = 'x.tsx'): { line: number; text: string; code: boolean }[] {
  const lang = file.endsWith('.tsx') ? 'tsx' : 'ts'
  const ast = parseAst(source, { lang }) as unknown as Node
  // Names a JSX expression reads ({args[0]}, {opts}): an array kept under
  // such a name is shown, so it is never a command line.
  const shownNames = new Set<string>()
  const collect = (n: unknown, inJsx: boolean): void => {
    if (Array.isArray(n)) return n.forEach((c) => collect(c, inJsx))
    if (!n || typeof n !== 'object') return
    const node = n as Node
    if (typeof node.type !== 'string') return
    const here = inJsx || node.type === 'JSXExpressionContainer'
    if (here && node.type === 'Identifier') shownNames.add(String(node.name))
    for (const [k, v] of Object.entries(node)) if (k !== 'type' && v && typeof v === 'object') collect(v, here)
  }
  collect(ast, false)
  const lineAt = (pos: number): number => source.slice(0, pos).split('\n').length
  const out: { line: number; text: string; code: boolean }[] = []
  // attr: inside a prop that is not text: its JSX is shown, its strings
  // (offset="20%", a class name) are not.
  // argv: inside an array literal, where a bare option is a command's argument.
  type Ctx = { code: boolean; skip: boolean; ui: boolean; attr?: boolean; argv?: boolean; argvName?: boolean }
  const push = (pos: number, text: string, code: boolean): void => {
    const t = text.replace(/\s+/g, ' ').trim()
    if (t !== '') out.push({ line: lineAt(pos), text: t, code })
  }
  // A string a JSX element shows (ctx.ui) is text whatever its length;
  // elsewhere only prose is.
  // A bare option name ('-max_evalue') is text unless it is an argument of a
  // command (an array element): kept in a constant, it may be shown.
  const bareOption = (s: string, ctx: Ctx): boolean => !ctx.argv && /^--?[A-Za-z][A-Za-z0-9_-]*$/.test(s)
  const isText = (s: string, ctx: Ctx): boolean => !ctx.skip && !ctx.attr && (ctx.ui ? /[A-Za-z%]/.test(s) : prose(s) || bareOption(s, ctx))
  // The children of an element or fragment: a number shown just before
  // "%" ({pct}% or {pct}{'%'}) reads as "0%".
  const children = (kids: Node[], ctx: Ctx): void => {
    const pct = (k: Node | undefined): boolean =>
      !!k &&
      ((k.type === 'JSXText' && /^%/.test(String(k.value))) ||
        (k.type === 'JSXExpressionContainer' && (k.expression as Node)?.type === 'Literal' && /^%/.test(String((k.expression as Node).value))))
    kids.forEach((k, i) => {
      const prev = kids[i - 1]
      // The number is an expression, not a literal such as {' '}.
      const pe = prev?.type === 'JSXExpressionContainer' ? (prev.expression as Node) : undefined
      const number = !!pe && pe.type !== 'JSXEmptyExpression' && (pe.type !== 'Literal' || typeof pe.value === 'number')
      if (pct(k) && number && !ctx.skip) {
        const v = k.type === 'JSXText' ? String(k.value) : String((k.expression as Node).value)
        push(k.start, `0${v}`, ctx.code)
      } else walk(k, ctx)
    })
  }
  const walk = (n: unknown, ctx: Ctx): void => {
    if (Array.isArray(n)) {
      for (const c of n) walk(c, ctx)
      return
    }
    if (!n || typeof n !== 'object') return
    const node = n as Node
    if (typeof node.type !== 'string') return
    switch (node.type) {
      case 'ImportDeclaration':
      case 'ExportAllDeclaration':
      case 'TSLiteralType':
      case 'TSTypeAnnotation':
      case 'TSTypeAliasDeclaration':
      case 'TSInterfaceDeclaration':
        return
      case 'JSXElement': {
        const name = elementName(node)
        const code = ctx.code || CODE_ELEMENTS.has(name) || /\b(cli|flag)\b/.test(classOf(node))
        walk(node.openingElement, { ...ctx, code, ui: false, attr: false })
        children((node.children as Node[]) ?? [], { ...ctx, code, ui: true, attr: false })
        return
      }
      case 'JSXFragment':
        children((node.children as Node[]) ?? [], { ...ctx, ui: true, attr: false })
        return
      case 'JSXAttribute': {
        const nm = String((node.name as Node).name ?? '')
        // Another prop is not text, but JSX passed through it is shown.
        if (!UI_ATTRS.has(nm)) {
          // Its own value (offset="20%", width={`${w}%`}) is not text; objects,
          // arrays and JSX passed through it are checked (a chart's labels).
          const v = node.value as Node | null
          const e = v?.type === 'JSXExpressionContainer' ? (v.expression as Node) : v
          const own = (x: Node | undefined): boolean =>
            !x ||
            x.type === 'Literal' ||
            x.type === 'TemplateLiteral' ||
            (x.type === 'ConditionalExpression' && own(x.consequent as Node) && own(x.alternate as Node)) ||
            (x.type === 'LogicalExpression' && own(x.right as Node))
          if (!e || own(e)) return
          walk(e, { ...ctx, ui: false, attr: false })
          return
        }
        const v = node.value as Node | null
        if (v && v.type === 'Literal' && typeof v.value === 'string') {
          push(v.start, v.value, ctx.code)
          return
        }
        walk(v, { ...ctx, skip: false, ui: true, attr: false })
        return
      }
      case 'JSXText':
        if (!ctx.skip) push(node.start, String(node.value), ctx.code)
        return
      case 'Literal':
        if (typeof node.value === 'string' && isText(node.value, ctx)) push(node.start, node.value, ctx.code)
        return
      case 'TemplateLiteral': {
        // An interpolation reads as a number: `${share}%` is "0%".
        const s = (node.quasis as Node[]).map((q) => String((q.value as { cooked?: string; raw: string }).cooked ?? (q.value as { raw: string }).raw)).join('0')
        if (isText(s, ctx)) push(node.start, s, ctx.code)
        walk(node.expressions, ctx)
        return
      }
      case 'ArrayExpression': {
        // A command line: a known program first (['DIAspeXtract', '-in',
        // x], also as a path), or an array named as arguments (argv, args,
        // cmd) or passed to a call. Any other array may be shown.
        const els = (node.elements as (Node | null)[]) ?? []
        const first = els[0]
        const prog = !!first && first.type === 'Literal' && typeof first.value === 'string' && PROGRAMS.test(String(first.value).split(/[\\/]/).pop() ?? '')
        walk(node.elements, { ...ctx, argv: !ctx.ui && (prog || !!ctx.argvName) })
        return
      }
      case 'ConditionalExpression':
      case 'LogicalExpression':
        // Both branches of a shown value are shown; the test is not.
        walk(node.test, { ...ctx, ui: false })
        walk([node.consequent, node.alternate, node.left, node.right].filter((x) => x && x !== node.test), ctx)
        return
      case 'VariableDeclarator': {
        const id = node.id as Node
        const nm = id?.type === 'Identifier' ? String(id.name) : ''
        // Shown in JSX: text, whatever the name or the first element says.
        if (shownNames.has(nm)) {
          walk(node.init, { ...ctx, argvName: false, ui: true })
          return
        }
        walk(node.init, ARGV_NAME.test(nm) ? { ...ctx, argvName: true } : { ...ctx, argvName: false })
        return
      }
      case 'CallExpression':
      case 'NewExpression': {
        const callee = node.callee as Node
        const nm = callee.type === 'Identifier' ? String(callee.name) : callee.type === 'MemberExpression' ? String((callee.property as Node).name ?? '') : ''
        walk(callee, ctx)
        walk(node.arguments, NOT_TEXT_CALLS.has(nm) ? { ...ctx, skip: true } : SPAWN_CALLS.has(nm) ? { ...ctx, argvName: true } : ctx)
        return
      }
      case 'BinaryExpression':
        // A comparison with a string is matching, not text.
        if (['===', '!==', '==', '!='].includes(String(node.operator))) return
        break
      case 'Property': {
        // The key is not text; the value may be, unless it is a style.
        const key = node.key as Node
        const kn = key.type === 'Identifier' ? String(key.name) : key.type === 'Literal' ? String(key.value) : ''
        // A style value is not text; JSX under such a key still is.
        const val = node.value as Node
        const lit = (x: Node | undefined): boolean =>
          !!x &&
          (x.type === 'Literal' ||
            x.type === 'TemplateLiteral' ||
            (x.type === 'ConditionalExpression' && lit(x.consequent as Node) && lit(x.alternate as Node)) ||
            (x.type === 'LogicalExpression' && lit(x.right as Node)))
        if (STYLE_KEYS.test(kn) && lit(val)) return
        walk(node.value, LABEL_KEYS.has(kn) ? { ...ctx, ui: true, attr: false } : ARGV_NAME.test(kn) ? { ...ctx, argvName: true } : ctx)
        return
      }
      case 'SwitchCase':
        walk(node.consequent, ctx)
        return
    }
    for (const [k, v] of Object.entries(node)) {
      if (k === 'type' || k === 'start' || k === 'end' || k === 'range' || k === 'loc') continue
      if (v && typeof v === 'object') walk(v, ctx)
    }
  }
  walk(ast, { code: false, skip: false, ui: false })
  return out
}

/// The rule breaches of @p source.
export function wordingHits(source: string, file: string, rules: WordingRule[]): WordingHit[] {
  const hits: WordingHit[] = []
  for (const s of uiStrings(source, file)) for (const r of rules) if (!(s.code && r.codeOk) && r.re.test(s.text)) hits.push({ file, line: s.line, rule: r.id, text: s.text })
  return hits
}
