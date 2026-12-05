#!/usr/bin/env python3
"""The app workflows' argument sets: the gui_ref cases of test/spec/matrix.json (1.21 CI gate).

gui/e2e-real/oracle.mjs holds each gui_ref case to the argv the app's build_args sends for that workflow, so these
are the app's defaults. Prints one line per workflow: <gui_ref> TAB <input path> TAB <arguments, space-separated>,
fixtures resolved. A species workflow also gets the given fixture index and the repository's taxonomy dump
(-taxdb, -taxonomy_nodes, -taxonomy_names), the same files for a candidate and a baseline binary.

    workflow_cases.py <source dir> <fixture.taxdb>
"""
import json
import sys


def main():
    src, taxdb = sys.argv[1:3]
    m = json.load(open(src + "/test/spec/matrix.json"))
    fx = {k: v.get("path") for k, v in m["fixtures"].items()}
    for c in m["cases"]:
        ref = c.get("gui_ref")
        if not ref:
            continue
        args = []
        for a in c["args"]:
            if a.startswith("{fixture:"):
                a = src + "/" + fx[a[len("{fixture:"):-1]]
            if " " in a or "\t" in a:
                sys.exit("a workflow argument with a space: %r" % a)
            args.append(a)
        if "-species" in args or "-species_out" in args:
            args += ["-taxdb", taxdb, "-taxonomy_nodes", src + "/data/taxonomy/nodes.dmp",
                     "-taxonomy_names", src + "/data/taxonomy/names.dmp"]
        print("%s\t%s/%s\t%s" % (ref, src, fx[c["in"]], " ".join(args)))


if __name__ == "__main__":
    main()
