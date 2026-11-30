// Common English names of the organisms a species ranking names most often
// (C-m2 of the 1.16.5 UI test). The shipped taxonomy (names.dmp) holds the
// scientific names only, so the GUI keeps this short list, keyed by the
// scientific name as the report writes it. A genus is named for the whole
// genus ("wolves, dogs and jackals"), never for one species in it. A name not listed shows none:
// the ranking is never said in other words than the taxonomy's.

const COMMON: Readonly<Record<string, string>> = {
  // Genera (the ranking's default level).
  Homo: 'humans',
  Mus: 'mice',
  Rattus: 'rats',
  Bos: 'cattle and their wild relatives',
  Sus: 'pigs',
  Ovis: 'sheep',
  Capra: 'goats and ibexes',
  Equus: 'horses, asses and zebras',
  Oryctolagus: 'rabbits',
  Canis: 'wolves, dogs, coyotes and jackals',
  Felis: 'cats',
  Macaca: 'macaques',
  Gallus: 'junglefowl and chickens',
  Danio: 'danios, zebrafish among them',
  Xenopus: 'clawed frogs',
  Drosophila: 'fruit flies',
  Saccharomyces: 'budding yeasts',
  Oryza: 'rice',
  Zea: 'maize and teosintes',
  Triticum: 'wheat',
  Glycine: 'soybeans',
  Brassica: 'cabbages and mustards',
  // Species.
  'Homo sapiens': 'human',
  'Mus musculus': 'house mouse',
  'Rattus norvegicus': 'Norway rat',
  'Bos taurus': 'cattle',
  'Sus scrofa': 'pig',
  'Ovis aries': 'sheep',
  'Capra hircus': 'goat',
  'Equus caballus': 'horse',
  'Oryctolagus cuniculus': 'rabbit',
  'Canis lupus': 'grey wolf and dog',
  'Felis catus': 'cat',
  'Macaca mulatta': 'rhesus macaque',
  'Gallus gallus': 'chicken',
  'Danio rerio': 'zebrafish',
  'Xenopus laevis': 'African clawed frog',
  'Drosophila melanogaster': 'fruit fly',
  'Saccharomyces cerevisiae': "baker's yeast",
  'Arabidopsis thaliana': 'thale cress',
  'Oryza sativa': 'rice',
  'Zea mays': 'maize',
  'Triticum aestivum': 'bread wheat',
  'Glycine max': 'soybean'
}

/// The common name of @p scientific (as the report writes it), or null.
export function commonName(scientific: string): string | null {
  return COMMON[scientific.trim()] ?? null
}
