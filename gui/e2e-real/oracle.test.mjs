// The oracle knows every output (GUI-V-02): each output-file option of the
// manifest and each file product of Outputs & run has an entry, so a new
// output cannot go untested by the visibility specs.
//
//   node --test gui/e2e-real/oracle.test.mjs
import { test } from 'node:test'
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import { OUTPUT_VIEWS, NOT_WRITTEN, expectedViews } from './oracle.mjs'

const gui = fileURLToPath(new URL('..', import.meta.url))
const manifest = JSON.parse(readFileSync(gui + 'src/params.generated.json', 'utf8'))

test('every output-file option of the manifest has a view or is marked as writing nothing', () => {
  const outs = manifest.params.filter((p) => p.type === 'output-file').map((p) => p.name)
  const missing = outs.filter((n) => !(n in OUTPUT_VIEWS) && !(n in NOT_WRITTEN))
  assert.deepEqual(missing, [], `outputs without an oracle entry: ${missing.join(', ')}`)
  // The switches whose report the CLI names from -out (outputs.rs DERIVED).
  for (const n of ['species_out', 'glyco_out', 'census_out', 'census_summary_out']) assert.ok(n in OUTPUT_VIEWS, n)
})

test('every file product of Outputs & run (setup/products.ts) has a view', () => {
  const src = readFileSync(gui + 'src/setup/products.ts', 'utf8')
  const at = src.indexOf('export const PRODUCTS')
  const block = src.slice(at, src.indexOf('\n]\n', at))
  const products = [...block.matchAll(/\{ param: '(\w+)'[^\n]*/g)].map((m) => ({ param: m[1], column: /column: true/.test(m[0]) }))
  assert.ok(products.length >= 20, `parsed ${products.length} products`)
  const files = products.filter((p) => !p.column).map((p) => p.param)
  const missing = files.filter((n) => !(n in OUTPUT_VIEWS))
  assert.deepEqual(missing, [], `products without an oracle entry: ${missing.join(', ')}`)
})

test('expectedViews: idXML/mzid identifications are file rows, mzTab a table; the ranking stands for the census table', () => {
  const v = expectedViews({ out: '/r/a.tags.tsv', recon_id_out: '/r/a.recon.idXML', census_out: '/r/a.census.tsv', census_sorted_out: '/r/a.cs.tsv', label_discovery_out: '/r/x' })
  const by = Object.fromEntries(v.map((e) => [e.param, e]))
  assert.equal(by.recon_id_out.file, true)
  assert.equal(by.recon_id_out.segment, undefined)
  assert.equal(by.census_out, undefined)
  assert.equal(by.census_sorted_out.tab, 'triage')
  assert.equal(by.label_discovery_out, undefined)
  const m = expectedViews({ recon_id_out: '/r/a.recon.mzTab' })
  assert.equal(m[0].segment, 'Identifications (mzTab)')
  assert.equal(expectedViews({ some_new_out: '/r/x.tsv' })[0].unknown, true)
})
