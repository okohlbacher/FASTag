#!/usr/bin/env python3
# Writes nonascii_userparam.mzML: the first spectra of Ecoli_MS2_small.mzML,
# each with one userParam whose NAME holds a non-ASCII character.
#
#   make_nonascii_fixture.py <Ecoli_MS2_small.mzML> <out.mzML>
#
# Since OpenMS/OpenMS#11046 (FASTag's pin since 1.22.0) OpenMS refuses a whole
# mzML when one userParam name holds a byte >= 0x80; FASTag's own mzML reader
# does not. test/nonascii_userparam_cli_test.sh runs FASTag on this file with
# and without -out_spectra. The run header and the spectra are the source's,
# byte for byte, but for: the XML declaration (UTF-8, as the name is written
# in UTF-8), the spectrumList count, the added userParam
# `Column temperature (°C)` = 40 in every spectrum (after its last
# spectrum-level userParam, where a vendor trailer value would be), no
# chromatogram list, and a new exact index (offsets at each `<spectrum`,
# SHA-1 file checksum).
#
# Copyright (c) 2026 Oliver Kohlbacher and contributors
# SPDX-License-Identifier: BSD-3-Clause
import hashlib
import re
import sys

N = 6  # spectra kept
NAME = "Column temperature (°C)".encode("utf-8")

src, out = sys.argv[1], sys.argv[2]
d = open(src, "rb").read()

head_end = d.find(b"\t\t<spectrumList ")
head = d[:head_end].replace(b'encoding="ISO-8859-1"', b'encoding="UTF-8"', 1)
list_line = d[head_end:d.find(b"\n", head_end) + 1]
list_line = re.sub(rb'count="\d+"', b'count="%d"' % N, list_line)

spectra = []
pos = head_end
for i in range(N):
    b = d.find(b"\t\t\t<spectrum ", pos)
    e = d.find(b"</spectrum>\n", b) + len(b"</spectrum>\n")
    s = d[b:e]
    # After the last spectrum-level userParam (before <scanList>).
    at = s.find(b"\t\t\t\t<scanList")
    s = s[:at] + b'\t\t\t\t<userParam name="' + NAME + b'" type="xsd:string" value="40"/>\n' + s[at:]
    spectra.append(s)
    pos = e

body = bytearray(head + list_line)
offsets = []
for s in spectra:
    sid = re.search(rb'<spectrum id="([^"]*)"', s).group(1)
    offsets.append((sid, len(body) + 3))  # past the three tabs
    body += s
body += b"\t\t</spectrumList>\n\t</run>\n</mzML>\n"
index_at = len(body)
body += b'<indexList count="1">\n\t<index name="spectrum">\n'
for sid, off in offsets:
    body += b'\t\t<offset idRef="' + sid + b'">%d</offset>\n' % off
body += b"\t</index>\n</indexList>\n"
body += b"<indexListOffset>%d</indexListOffset>\n" % index_at
body += b"<fileChecksum>"
body += hashlib.sha1(bytes(body)).hexdigest().encode() + b"</fileChecksum>\n</indexedmzML>\n"
open(out, "wb").write(bytes(body))
