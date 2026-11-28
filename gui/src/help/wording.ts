// The wording rules of the app's text (1.16.5 UI test, fix brief "Wording
// rules"), as a lint over the source: the strings a user reads are found in
// the syntax tree (JSX text, the user-facing JSX attributes, and string
// literals that read as prose), and each is checked against the rules below.
// Text inside <code>, <kbd>, <pre> or Help's <C> is a command-line block and
// may name a flag. Test-only: wording.test.ts runs it over gui/src.

import { parseAst } from 'rolldown/parseAst'

export interface WordingRule {
  id: string
  /// What to write instead, for the report.
  fix: string
  re: RegExp
}

/// The manifest's option names, which a flag rule matches as "-name".
export function wordingRules(optionNames: readonly string[]): WordingRule[] {
  const names = [...optionNames].sort((a, b) => b.length - a.length).map((n) => n.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'))
  return [
    { id: 'cli', fix: 'say "command line", or name the field', re: /\bCLI\b/ },
    {
      id: 'flag',
      fix: 'name the field in words; a flag only in a marked command-line detail',
      // A dash right after a space, an opening bracket or quote, or at the
      // start: not the hyphen of "N-term" or "Lys-C".
      re: new RegExp(`(?:^|[\\s(“"'‘])-(?:${names.join('|')})(?![\\w-])|(?:^|[\\s(“"'‘])-[a-z][a-z0-9]*_[a-z0-9_]+\\b`)
    },
    { id: 'unimod', fix: 'Unimod', re: /UniMod/ },
    // British spelling, as the UI mostly has it; an option name
    // (tolerance_by_analyzer) is not text.
    { id: 'analyzer', fix: 'analyser', re: /(?<![\w_])[Aa]nalyzer/ },
    { id: 'e-notation', fix: '"2.4 × 10⁻⁵", or "< 10⁻³⁰⁰" below the smallest value', re: /\d(?:\.\d+)?e[-+]?\d/ },
    { id: 'percent', fix: '"20.9 %" (number, space, %)', re: /\d%(?![A-Za-z])/ },
    { id: 'reveal', fix: '"Show in Finder" on macOS, "Show in folder" elsewhere', re: /\bReveal\b/ },
    { id: 'settings-into-form', fix: '"Use these settings"', re: /Settings into form/ }
  ]
}

export interface WordingHit {
  file: string
  line: number
  rule: string
  text: string
}

/// JSX attributes a user reads.
const UI_ATTRS = new Set(['title', 'aria-label', 'aria-description', 'placeholder', 'alt', 'label', 'summary', 'caption', 'description', 'more', 'tip', 'question', 'text', 'note', 'hint'])
/// Elements whose text is a command-line block.
const CODE_ELEMENTS = new Set(['code', 'kbd', 'pre', 'C', 'samp'])
/// Calls whose string arguments are not text: module paths, matching, DOM.
const NOT_TEXT_CALLS = new Set(['require', 'import', 'querySelector', 'querySelectorAll', 'getElementById', 'matches', 'closest', 'test', 'match', 'replace', 'split', 'startsWith', 'endsWith', 'includes', 'indexOf', 'invoke', 'getItem', 'setItem', 'removeItem', 'addEventListener', 'removeEventListener', 'emit', 'listen', 'RegExp'])

type Node = { type: string; start: number; end: number; [k: string]: unknown }

/// Prose: two words of letters at least, so keys, paths, class names and
/// single tokens are not checked.
const prose = (s: string): boolean => /[A-Za-z]{2,}[^\S\n]+[A-Za-z(]/.test(s) || /\d%/.test(s) || /\bCLI\b/.test(s) || /\de[-+]?\d/.test(s)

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

/// The text a user reads in @p source, each with its line.
export function uiStrings(source: string, file = 'x.tsx'): { line: number; text: string }[] {
  const lang = file.endsWith('.tsx') ? 'tsx' : 'ts'
  const ast = parseAst(source, { lang }) as unknown as Node
  const lineAt = (pos: number): number => source.slice(0, pos).split('\n').length
  const out: { line: number; text: string }[] = []
  const push = (pos: number, text: string): void => {
    const t = text.replace(/\s+/g, ' ').trim()
    if (t !== '') out.push({ line: lineAt(pos), text: t })
  }
  const walk = (n: unknown, ctx: { code: boolean; skip: boolean }): void => {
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
        walk(node.openingElement, { ...ctx, code })
        walk(node.children, { ...ctx, code })
        return
      }
      case 'JSXAttribute': {
        const nm = String((node.name as Node).name ?? '')
        if (!UI_ATTRS.has(nm)) return
        const v = node.value as Node | null
        if (v && v.type === 'Literal' && typeof v.value === 'string') {
          if (!ctx.code) push(v.start, v.value)
          return
        }
        walk(v, { ...ctx, skip: false })
        return
      }
      case 'JSXText':
        if (!ctx.code && !ctx.skip) push(node.start, String(node.value))
        return
      case 'Literal':
        if (typeof node.value === 'string' && !ctx.code && !ctx.skip && prose(node.value)) push(node.start, node.value)
        return
      case 'TemplateLiteral': {
        if (!ctx.code && !ctx.skip) {
          const s = (node.quasis as Node[]).map((q) => String((q.value as { cooked?: string; raw: string }).cooked ?? (q.value as { raw: string }).raw)).join('…')
          if (prose(s)) push(node.start, s)
        }
        walk(node.expressions, ctx)
        return
      }
      case 'CallExpression':
      case 'NewExpression': {
        const callee = node.callee as Node
        const nm = callee.type === 'Identifier' ? String(callee.name) : callee.type === 'MemberExpression' ? String((callee.property as Node).name ?? '') : ''
        walk(callee, ctx)
        walk(node.arguments, NOT_TEXT_CALLS.has(nm) ? { ...ctx, skip: true } : ctx)
        return
      }
      case 'BinaryExpression':
        // A comparison with a string is matching, not text.
        if (['===', '!==', '==', '!='].includes(String(node.operator))) return
        break
      case 'Property':
        // The key is not text; the value may be.
        walk(node.value, ctx)
        return
      case 'SwitchCase':
        walk(node.consequent, ctx)
        return
    }
    for (const [k, v] of Object.entries(node)) {
      if (k === 'type' || k === 'start' || k === 'end' || k === 'range' || k === 'loc') continue
      if (v && typeof v === 'object') walk(v, ctx)
    }
  }
  walk(ast, { code: false, skip: false })
  return out
}

/// The rule breaches of @p source.
export function wordingHits(source: string, file: string, rules: WordingRule[]): WordingHit[] {
  const hits: WordingHit[] = []
  for (const s of uiStrings(source, file)) for (const r of rules) if (r.re.test(s.text)) hits.push({ file, line: s.line, rule: r.id, text: s.text.length > 160 ? `${s.text.slice(0, 157)}…` : s.text })
  return hits
}
