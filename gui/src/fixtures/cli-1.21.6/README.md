Mass-shift table (-delta_out) of run 0267_F1_R1_P75412C11_TMT8 of the public
PRIDE data set PXD000865 (sub-project 0267, phosphopeptide-enriched,
TMT-labelled A204; Thermo .raw), written by the FASTag CLI of branch
feat/delta-shifts (#314-#316: the five 1.21.6 columns composition,
composition_error, family, isotope_of, isotope_spectra), built on dax against
OpenMS develop 685e0290. Copied unchanged. Never hand-edited.

  FASTag -in 0267_F1_R1_P75412C11_TMT8.raw -out tags.tsv -fasta uniprot-UP000005640-sp.fasta \
    -recon_out recon.tsv -delta_out delta.tsv -massgap_out massgap.tsv -delta_counts_out delta_counts.tsv \
    -delta_spectra_out delta_spectra.tsv -tag_length 4 -extension 6 -threads 48

| file | md5 | rows | spectra |
|---|---|---|---|
| pxd000865-phospho/0267_F1_R1_P75412C11_TMT8.delta.tsv | 7899d8bb65459c1963eac0d7afc5e1a0 | 622 | 1011 |

Rows the tests read: 309.1295 (Phospho + TMT6plex, family Phospho), 310.1315
(its 13C+1 variant), 389.0985 (Phospho + Phospho + TMT6plex; its unimod column
names Biotin:Thermo-21328@N-term), 309.1235 (ambiguous: Phospho + TMT6plex;Sulfo + TMT6plex).
