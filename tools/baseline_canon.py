#!/usr/bin/env python3
"""Canonical text of one FASTag output, for the baseline-identity harness.

    baseline_canon.py <file> <fastag version> [<openms version>]

Prints the file with only the run-specific values masked, so two runs of the
same FASTag on the same input compare equal byte for byte (cmp), and so a
candidate binary compares equal to the baseline binary exactly when its output
differs in nothing but the masked values. What is masked, by format:

  every text output   the FASTag version string (as a whole token) -> @FASTAG_VERSION@,
                      except where it names a release in the text ("the default
                      since 1.21.3", "removed in 1.21.3"): that is fixed text, the
                      same in every later version, not the running binary's version;
                      the OpenMS version string, if given, -> @OPENMS_VERSION@
  .mzid               creationDate, activityDate; the random OpenMS element ids
                      (PEP_123..., SII_123..., ...) are replaced by a hash of the
                      element's content, references follow them, and sibling
                      elements are sorted, because the writer orders elements by
                      those random ids (two runs of one binary differ otherwise).
                      Two spellings of OpenMS's writer are made one, so a build
                      against OpenMS develop from 8024a93964 (FASTag's pin from
                      1.18) compares with one against 70cebcd144 (1.17 and
                      earlier): a userParam's XML Schema type is in "type"
                      (OpenMS/OpenMS#10984; before, "unitName"), and the
                      0-based "rank" userParam of a SpectrumIdentificationItem,
                      which repeated its 1-based rank attribute, is not written
                      (OpenMS/OpenMS#10969). Only that exact repetition is
                      dropped: a rank userParam of another value stays.
  .idXML              the IdentificationRun date
  .mzML               the completion time and the data-processing software
                      version (exactly what gate.sh masks), plus the index
                      offsets and the file checksum, which move with them
  anything else       compared raw, apart from the version strings

Nothing else is normalised: numbers, column order, row order, line endings and
every other byte must match. Standard library only (Python >= 3.9).
"""
import hashlib
import re
import sys
import xml.etree.ElementTree as ET

RANDOM_ID = re.compile(r"^[A-Za-z]+_[0-9]{6,}(_[0-9]+)*$")
VOLATILE_ATTRS = {"creationDate", "activityDate"}


# A version right after one of these words names a release in fixed text ("the default since 1.21.3",
# "removed in 1.21.3", "as before 1.21.3"). Masking it only when it equals the binary's own version made the
# same text differ between a baseline of that version and any later candidate.
RELEASE_REF = re.compile(r"(?:^|[^0-9A-Za-z])(?:since|before|until|in|from|after|as of) $", re.I)


def token_sub(text, value, mask, keep_release_refs=False):
    """Replace @p value as a whole token (not inside a longer version or number); with @p keep_release_refs,
    not where it follows a RELEASE_REF word."""
    if not value:
        return text
    pat = re.compile(r"(?<![0-9A-Za-z.+-])" + re.escape(value) + r"(?![0-9A-Za-z+-]|\.[0-9])")
    if not keep_release_refs:
        return pat.sub(mask, text)
    return pat.sub(lambda m: m.group(0) if RELEASE_REF.search(text[max(0, m.start() - 8):m.start()]) else mask, text)


def mask_versions(text, fastag_version, openms_version):
    text = token_sub(text, fastag_version, "@FASTAG_VERSION@", keep_release_refs=True)
    if openms_version:
        text = text.replace(openms_version, "@OPENMS_VERSION@")
    return text


MZID_NS = "{http://psidev.info/psi/pi/mzIdentML/1.3}"


def openms_writer_spellings(root):
    """The two OpenMS mzIdentML writer changes between FASTag's OpenMS pins, as the newer writer spells them
    (see the module docstring)."""
    for el in root.iter(MZID_NS + "userParam"):
        u = el.get("unitName")
        # The type OpenMS put in unitName: no unit term beside it (a real unit names its CV and accession).
        if u is not None and u.startswith("xsd:") and el.get("type") is None \
                and el.get("unitAccession") is None and el.get("unitCvRef") is None:
            items = [("type" if a == "unitName" else a, v) for a, v in el.attrib.items()]  # in place: attribute order is kept
            el.attrib.clear()
            el.attrib.update(items)
    for sii in root.iter(MZID_NS + "SpectrumIdentificationItem"):
        rank = sii.get("rank")
        for up in list(sii.findall(MZID_NS + "userParam")):
            if up.get("name") == "rank" and rank is not None and rank.isdigit() and up.get("value") == str(int(rank) - 1):
                sii.remove(up)


def canon_mzid(text):
    """mzIdentML with content-derived ids and sorted siblings (versions already masked,
    so a masked value never leaks into an id hash)."""
    ET.register_namespace("", "http://psidev.info/psi/pi/mzIdentML/1.3")
    ET.register_namespace("xsi", "http://www.w3.org/2001/XMLSchema-instance")
    root = ET.fromstring(text.encode("utf-8", errors="surrogateescape"))
    tree = ET.ElementTree(root)
    openms_writer_spellings(root)
    by_id = {}
    for el in root.iter():
        i = el.get("id")
        if i is not None:
            by_id.setdefault(i, el)
    memo = {}
    busy = set()

    def key(el):
        k = memo.get(id(el))
        if k is not None:
            return k
        if id(el) in busy:          # a reference cycle: fall back to the tag
            return "<cycle " + el.tag + ">"
        busy.add(id(el))
        attrs = []
        for a, v in sorted(el.attrib.items()):
            if a == "id" and RANDOM_ID.match(v):
                continue
            if a in VOLATILE_ATTRS:
                v = "@MASKED@"
            elif a.endswith("_ref") and v in by_id and RANDOM_ID.match(v):
                v = "#" + digest(key(by_id[v]))
            attrs.append(a + "=" + v)
        kids = sorted(key(c) for c in el)
        k = "<%s %s>%s%s</>" % (el.tag, " ".join(attrs), (el.text or "").strip(), "".join(kids))
        busy.discard(id(el))
        memo[id(el)] = k
        return k

    new_id = {}
    for i, el in by_id.items():
        if RANDOM_ID.match(i):
            new_id[i] = i.split("_", 1)[0] + "_" + digest(key(el))

    def rewrite(el):
        for a, v in list(el.attrib.items()):
            if a == "id" and v in new_id:
                el.set(a, new_id[v])
            elif a in VOLATILE_ATTRS:
                el.set(a, "@MASKED@")
            elif a.endswith("_ref") and v in new_id:
                el.set(a, new_id[v])
        kids = list(el)
        kids.sort(key=key)
        for c in kids:
            el.remove(c)
        for c in kids:
            rewrite(c)
            el.append(c)

    rewrite(root)
    for el in root.iter():          # whitespace-only text and tails are layout, not content
        if el.text is not None and not el.text.strip():
            el.text = None
        el.tail = None
    ET.indent(tree, space=" ")
    return ET.tostring(root, encoding="unicode") + "\n"


def digest(s):
    return hashlib.sha256(s.encode("utf-8")).hexdigest()[:16]


def self_test():
    """The version masks: the running version is masked, a release named in fixed text is not."""
    base = "FASTag 1.21.3\nVersion: 1.21.3\n(kappa 0.5, the default since 1.21.3; off)\nremoved in 1.21.3: use x\n"
    cand = base.replace("FASTag 1.21.3", "FASTag 1.21.4").replace("Version: 1.21.3", "Version: 1.21.4")
    b, c = mask_versions(base, "1.21.3", ""), mask_versions(cand, "1.21.4", "")
    checks = [
        (b == c, "a 1.21.3 baseline and a 1.21.4 candidate with the same fixed text compare equal"),
        ("FASTag @FASTAG_VERSION@\nVersion: @FASTAG_VERSION@\n" in b, "the running version is masked"),
        ("since 1.21.3;" in b and "removed in 1.21.3:" in b, "release references stay"),
        ("Since 1.21.3" in mask_versions("Since 1.21.3", "1.21.3", ""), "case-insensitive"),
        (mask_versions("x 1.21.30 1.21.3.1 v1.21.3 1.21.3", "1.21.3", "") == "x 1.21.30 1.21.3.1 v1.21.3 @FASTAG_VERSION@",
         "whole tokens only, as before"),
        (mask_versions("main 1.21.3", "1.21.3", "") == "main @FASTAG_VERSION@", "a word ending in 'in' is no reference"),
    ]
    bad = [why for ok, why in checks if not ok]
    for why in bad:
        sys.stderr.write("baseline_canon self-test FAILED: %s\n" % why)
    if not bad:
        print("baseline_canon self-test: %d checks passed" % len(checks))
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    if len(sys.argv) < 3:
        sys.stderr.write(__doc__)
        return 2
    path, fastag_version = sys.argv[1], sys.argv[2]
    openms_version = sys.argv[3] if len(sys.argv) > 3 else ""
    low = path.lower()
    with open(path, "rb") as f:
        text = f.read().decode("utf-8", errors="surrogateescape")
    text = mask_versions(text, fastag_version, openms_version)
    if low.endswith(".mzid") and text.strip():   # an empty mzid (no placements) stays empty
        text = canon_mzid(text)
    else:
        if low.endswith(".idxml"):
            text = re.sub(r'(<IdentificationRun date=")[^"]*"', r'\1@MASKED@"', text)
        elif low.endswith(".mzml"):
            text = re.sub(r'(name="completion time" value=")[^"]*"', r'\1@MASKED@"', text)
            text = re.sub(r'(<software id="so_dp_[^"]*" version=")[^"]*"', r'\1@MASKED@"', text)
            text = re.sub(r"(<offset [^>]*>)[0-9]+(</offset>)", r"\1@OFFSET@\2", text)
            text = re.sub(r"(<indexListOffset>)[0-9]+(</indexListOffset>)", r"\1@OFFSET@\2", text)
            text = re.sub(r"(<fileChecksum>)[0-9a-fA-F]+(</fileChecksum>)", r"\1@CHECKSUM@\2", text)
    sys.stdout.buffer.write(text.encode("utf-8", errors="surrogateescape"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
