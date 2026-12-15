#!/usr/bin/env python3
"""Amendment 3's release source check (directag-bench-2), run on the Mac in a clone of okohlbacher/FASTag.

    srccheck_1231.py [REPO] > srccheck-v1.23.1.txt

PASS only if (1) `git diff MERGE v1.23.1 -- <PATHS>` changes nothing but CMakeLists.txt's project(FASTag VERSION ...)
line (1.23.0 -> 1.23.1) and .github/env/openms-prebuilt.sha256, and (2) v1.23.1's ci.yml has exactly one OPENMS_REF,
cabcbfec42b1d0c00a3f45edaea995f180acfbc9 (dc0950082b's value, so (1) implies it; checked anyway). Any binary, mode,
rename, new or deleted file outside openms-prebuilt.sha256 fails.
"""
import hashlib
import os
import re
import subprocess
import sys
import time

REPO = sys.argv[1] if len(sys.argv) > 1 else '.'
MERGE = 'dc0950082b253c0761947d4f65873703283f891a'
TAG = os.environ.get('SRCCHECK_TAG', 'v1.23.1')   # override only to test the script; session_1231.sh requires v1.23.1
REF = 'cabcbfec42b1d0c00a3f45edaea995f180acfbc9'
PATHS = ['src', 'include', 'cmake', 'CMakeLists.txt', 'data', 'tools', '.github/env', '.github/workflows', '.github/scripts']
FREE = '.github/env/openms-prebuilt.sha256'
BUMP = ('CMakeLists.txt', ['project(FASTag VERSION 1.23.0 LANGUAGES CXX)'], ['project(FASTag VERSION 1.23.1 LANGUAGES CXX)'])
HEADER_OK = ('index ', '--- ', '+++ ')


def git(*a):
    return subprocess.run(['git', '-c', 'color.ui=never', '-C', REPO, *a], check=True, capture_output=True, text=True).stdout


def verdict(diff, ci):
    bad, st = [], {'cur': None, 'head': False, 'minus': [], 'plus': []}

    def flush():
        m, p = st['minus'], st['plus']
        if (m or p) and st['cur'] != FREE and (st['cur'], m, p) != BUMP:
            bad.append(f"{st['cur']}: -{m} +{p}")
        st['minus'], st['plus'] = [], []

    for ln in diff.splitlines():
        if ln.startswith('diff --git '):
            flush(); st['cur'] = ln.split(' b/', 1)[1]; st['head'] = True
        elif st['head'] and not ln.startswith('@@'):
            if not ln.startswith(HEADER_OK) and st['cur'] != FREE:
                bad.append(f"{st['cur']}: {ln}")        # Binary files, mode, new/deleted file, rename, similarity
        elif ln.startswith('@@'):
            flush(); st['head'] = False
        elif ln.startswith('-'):
            st['minus'].append(ln[1:])
        elif ln.startswith('+'):
            st['plus'].append(ln[1:])
        elif not ln.startswith((' ', '\\')):
            bad.append(f"{st['cur']}: unparsed line {ln!r}")
    flush()
    refs = re.findall(r'^\s*OPENMS_REF:\s*(\S+)', ci, re.M)
    if refs != [REF]:
        bad.append(f'OPENMS_REF in ci.yml: {refs}')
    return bad


def demo():
    hd = 'diff --git a/{f} b/{f}\nindex 1..2 100644\n--- a/{f}\n+++ b/{f}\n'
    v = hd.format(f='CMakeLists.txt') + '@@ -9 +9 @@\n-' + BUMP[1][0] + '\n+' + BUMP[2][0] + '\n'
    pin = hd.format(f=FREE) + '@@ -1 +1,2 @@\n x\n+abc  key\n'
    ci = f'env:\n  OPENMS_REF: {REF}\n  # OPENMS_REF: old\n'
    assert verdict('', ci) == [] and verdict(v + pin, ci) == []
    src = hd.format(f='src/FASTag.cpp')
    assert verdict(v + src + '@@ -1 +1 @@\n-// pin of 1.22.0-1.23.0\n+// pin of 1.22.0-1.23.1\n', ci)  # not a version field
    assert verdict(v + src + '@@ -1,0 +1 @@\n+++n;\n', ci)                                        # '++n;' added
    assert verdict(v + src + '@@ -1 +0,0 @@\n---n;\n', ci)                                        # '--n;' removed
    assert verdict('diff --git a/data/x.gz b/data/x.gz\nindex 1..2 100644\nBinary files a/data/x.gz and b/data/x.gz differ\n', ci)
    assert verdict('diff --git a/src/a.sh b/src/a.sh\nold mode 100644\nnew mode 100755\n', ci)
    assert verdict('diff --git a/src/omp.h b/src/omp.h\nnew file mode 100644\nindex 0..e69\n', ci)
    assert verdict(hd.format(f='.github/workflows/ci.yml') + '@@ -1,0 +1 @@\n+  export GLIBC_TUNABLES=x\n', ci)
    assert verdict(v, ci.replace(REF, 'efc0382897'))                                              # wrong pin
    assert verdict(v, ci + f'  OPENMS_REF: {REF}\n')                                              # two pins


if __name__ == '__main__':
    demo()
    rng = f'{MERGE}...{TAG}'
    diff = git('diff', '--no-ext-diff', '--no-textconv', '--no-renames', MERGE, TAG, '--', *PATHS)
    ci = git('show', f'{TAG}:.github/workflows/ci.yml')
    bad = verdict(diff, ci)
    me = hashlib.sha256(open(__file__, 'rb').read()).hexdigest()
    print(f'release source check (amendment 3), {time.strftime("%Y-%m-%d %H:%M:%S %Z")}, on the Mac from a clone of okohlbacher/FASTag')
    print(f'srccheck_1231.py sha256 {me}')
    print(f'{TAG} = {git("rev-parse", TAG + "^{commit}").strip()} (tag object {git("rev-parse", TAG).strip()})\n')
    print(f'$ git log --left-right --oneline {rng}\n{git("log", "--left-right", "--oneline", rng)}')
    print(f'files changed, all paths:\n{git("diff", "--name-status", "--no-renames", MERGE, TAG)}')
    refl = re.findall(r'^\s*OPENMS_REF:.*$', ci, re.M)
    print(f"OPENMS_REF of {TAG}'s ci.yml: {refl}\n")
    print(f'$ git diff {MERGE} {TAG} -- {" ".join(PATHS)}\n{diff}')
    print('RELEASE SOURCE CHECK: ' + ('PASS' if not bad else 'FAIL'))
    for b in bad:
        print('  ' + b)
    sys.exit(1 if bad else 0)
