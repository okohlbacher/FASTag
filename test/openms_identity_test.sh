#!/usr/bin/env bash
# openms_identity_test.sh SRC: .github/scripts/openms-identity.sh gives one identity for one environment wherever it
# lives. The release candidate compares the build job's identity with the test job's; on the Studio they run on two
# runners whose conda environments have different paths (FASTag.noindex, FASTag-test.noindex), and the header line
# of `micromamba list --explicit` names that path. Checks: (1) the same packages under two prefixes and in another
# order give the same identity, and `check` passes; (2) a changed package gives another identity, and `check` fails.
# Skips (77) without python3.
set -uo pipefail
SRC=${1:?usage: openms_identity_test.sh SRC}
S="$(cd "$SRC" && pwd)/.github/scripts/openms-identity.sh"
command -v python3 >/dev/null || { echo "skip: no python3"; exit 77; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
mkdir -p "$T/w/openms-install/lib" && echo lib > "$T/w/openms-install/lib/libOpenMS.txt"
cat > "$T/mm" <<'EOF'
#!/usr/bin/env bash
# fake micromamba: list -p PREFIX --explicit --md5
echo "List of packages in environment: \"$3\""
echo "# This file may be used to create an environment using:"
echo "@EXPLICIT"
if [ -n "${MM_REVERSE:-}" ]; then
  echo "https://conda.anaconda.org/conda-forge/osx-arm64/zlib-1.3.1-h8359307_2.conda#369964e85dc26bfe78f41399b366c435"
  echo "https://conda.anaconda.org/conda-forge/osx-arm64/boost-1.86.0-h${MM_BOOST:-1}.conda#0123456789abcdef0123456789abcdef"
else
  echo "https://conda.anaconda.org/conda-forge/osx-arm64/boost-1.86.0-h${MM_BOOST:-1}.conda#0123456789abcdef0123456789abcdef"
  echo "https://conda.anaconda.org/conda-forge/osx-arm64/zlib-1.3.1-h8359307_2.conda#369964e85dc26bfe78f41399b366c435"
fi
EOF
chmod +x "$T/mm"
rec() { # rec ROLE PREFIX [env...]
  local role=$1 prefix=$2; shift 2
  (cd "$T/w" && env "$@" MAMBA_EXE="$T/mm" CONDA_PREFIX="$prefix" DOTNET_RUNTIME_VERSION=8.0.34 GITHUB_OUTPUT=/dev/null \
    GITHUB_STEP_SUMMARY=/dev/null bash "$S" record macos-arm64 "$role" "clang 18" > /dev/null) || fail "record $role $prefix"
}
id() { sed -n 's/^identity=//p' "$T/w/openms-identity/macos-arm64-$1.txt"; }
# (1) same packages, two runner prefixes, other order
rec build /Users/u/gh-runners/FASTag.noindex/home/micromamba/envs/fastag
rec test /Users/u/gh-runners/FASTag-test.noindex/home/micromamba/envs/fastag MM_REVERSE=1
[ -n "$(id build)" ] && [ "$(id build)" = "$(id test)" ] || fail "same packages, other prefix: build $(id build) test $(id test)"
grep -q 'List of packages' "$T/w/openms-identity/macos-arm64-build.env.txt" && fail "the env list keeps the path header"
bash "$S" check "$T/w/openms-identity" macos-arm64 > /dev/null || fail "check refused equal environments"
# (2) one package differs
rec test /Users/u/gh-runners/FASTag-test.noindex/home/micromamba/envs/fastag MM_BOOST=2
[ "$(id build)" != "$(id test)" ] || fail "a changed package kept the identity"
bash "$S" check "$T/w/openms-identity" macos-arm64 > /dev/null 2>&1 && fail "check passed different environments"
echo "openms_identity_test: passed (path-independent; a changed package is caught)"
