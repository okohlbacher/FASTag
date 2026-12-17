// The output-path helpers (P1 PR c moved them out of App.tsx). The stripExt
// test moved here from App.test.tsx ("run/batch orchestration"), which drove
// it through the input picker; that wiring stays covered by the App-level
// tests that pick an input and read the Output field.

import { describe, expect, it } from 'vitest'
import { defaultOut, defaultSpeciesOut, dirName, notSpectraInput, notSpectraNote, stripExt } from './paths'

describe('output paths', () => {
  it('stripExt keeps dotted directories intact on both slash flavors', () => {
    expect(defaultOut('/runs.2026/sample')).toBe('/runs.2026/sample.tags.tsv')
    expect(defaultOut('C:\\runs.2026\\sample')).toBe('C:\\runs.2026\\sample.tags.tsv')
    expect(defaultOut('/d/x.mzML')).toBe('/d/x.tags.tsv')
    expect(stripExt('/runs.2026/sample')).toBe('/runs.2026/sample')
    expect(stripExt('C:\\runs.2026\\sample.mzML')).toBe('C:\\runs.2026\\sample')
  })

  it('the species report goes beside -out when no path is given', () => {
    expect(defaultSpeciesOut('/d/a.tags.tsv')).toBe('/d/a.tags.species.tsv')
  })

  it('dirName keeps the separator, of either flavor', () => {
    expect(dirName('/d/a.mzML')).toBe('/d/')
    expect(dirName('C:\\d\\a.mzML')).toBe('C:\\d\\')
    expect(dirName('a.mzML')).toBe('')
  })
})

// D. Tabb, 2026-12-16: 1.24 reads gzip-compressed mzML and MGF; other
// compressed spectra are named with their compression.
describe('compressed inputs', () => {
  it('run.mzML.gz is named run, as run.mzML is', () => {
    expect(defaultOut('/d/run01.mzML.gz')).toBe('/d/run01.tags.tsv')
    expect(defaultOut('C:\\d\\run01.MGF.GZ')).toBe('C:\\d\\run01.tags.tsv')
    expect(defaultOut('/d/run.d.zip')).toBe('/d/run.tags.tsv')
  })

  it('says why a picked or dropped file is not an input', () => {
    for (const ok of ['/d/a.mzML', '/d/a.mzML.gz', '/d/a.mgf.GZ', '/d/run.d.zip', '/d/a.raw', '/d/run.d/']) expect(notSpectraInput(ok)).toBeNull()
    expect(notSpectraInput('/d/a.mzML.bz2')).toBe('a.mzML.bz2 is bzip2-compressed; FASTag reads .mzML.gz and .mgf.gz, or uncompressed files: decompress it first.')
    expect(notSpectraInput('/d/a.mzpeak.gz')).toMatch(/^a\.mzpeak\.gz is gzip-compressed;/)
    expect(notSpectraInput('/d/a.raw.zip')).toMatch(/^a\.raw\.zip is zip-compressed;/)
    expect(notSpectraInput('/d/a.mzML.zst')).toMatch(/^a\.mzML\.zst is zstd-compressed;/)
    expect(notSpectraInput('/d/data.zip')).toBe('data.zip is not a timsTOF .d.zip archive: of the .zip files, FASTag reads only those.')
    expect(notSpectraInput('/d/human.fasta.gz')).toBe('human.fasta.gz is not a spectra file: of the .gz files, FASTag reads .mzML.gz and .mgf.gz.')
  })

  // Review of PR 384: a folder of compressed files is one note, not a
  // sentence per file.
  it('says it once for many files: a sentence per reason, naming the files', () => {
    expect(notSpectraNote([])).toBeNull()
    expect(notSpectraNote(['/d/a.mzML', '/d/b.mgf.gz'])).toBeNull()
    expect(notSpectraNote(['/d/a.mzML', '/d/b.mzML.bz2'])).toBe(notSpectraInput('/d/b.mzML.bz2'))
    expect(notSpectraNote(['/d/a.mzML.bz2', '/d/b.mgf.bz2', '/d/c.mzML.zip', '/d/x.zip', '/d/y.zip', '/d/h.fasta.gz'])).toBe(
      'a.mzML.bz2 and b.mgf.bz2 are bzip2-compressed, c.mzML.zip is zip-compressed; FASTag reads .mzML.gz and .mgf.gz, or uncompressed files: decompress them first. ' +
        'x.zip and y.zip are not timsTOF .d.zip archives: of the .zip files, FASTag reads only those. ' +
        'h.fasta.gz is not a spectra file: of the .gz files, FASTag reads .mzML.gz and .mgf.gz.'
    )
    const many = Array.from({ length: 7 }, (_, i) => `C:\\runs\\r${i}.mzML.xz`)
    expect(notSpectraNote(many)).toBe('r0.mzML.xz, r1.mzML.xz, r2.mzML.xz, r3.mzML.xz and 3 more are xz-compressed; FASTag reads .mzML.gz and .mgf.gz, or uncompressed files: decompress them first.')
  })
})
