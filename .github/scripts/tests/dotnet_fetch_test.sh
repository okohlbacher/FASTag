#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# dotnet-fetch.sh with a stub curl and a pin file of its own: the archive is
# taken only with its pinned SHA-512, also when RUNNER_TEMP holds a backslash
# (D:\a\_temp on Windows: sha512sum then prefixes its output with "\", which
# broke windows.yml run 47290227604), and --check reads the workflows.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
SCRIPT="$HERE/../dotnet-fetch.sh"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; sed 's/^/     /' "$W/out" 2>/dev/null; }
sha512() { if command -v sha512sum >/dev/null; then sha512sum | cut -d' ' -f1; else shasum -a 512 | cut -d' ' -f1; fi; }

# The archive: what dotnet-install would unpack.
mkdir -p "$W/src/shared/Microsoft.NETCore.App/8.0.34" "$W/bin"
echo runtime > "$W/src/shared/Microsoft.NETCore.App/8.0.34/marker"
tar -czf "$W/archive.tar.gz" -C "$W/src" .
F=dotnet-runtime-8.0.34-linux-x64.tar.gz
# curl stub: copies the archive to -o, logs the URL.
cat > "$W/bin/curl" <<EOF
#!/usr/bin/env bash
o=""; u=""
while [ \$# -gt 0 ]; do case "\$1" in -o) o=\$2; shift 2 ;; -*) shift ;; *) u=\$1; shift ;; esac; done
echo "\$u" >> "$W/urls"
cp "$W/archive.tar.gz" "\$o"
EOF
chmod +x "$W/bin/curl"
echo "$(sha512 < "$W/archive.tar.gz")  $F" > "$W/pins"
echo "$(printf '%0128d' 0)  $F" > "$W/badpins"

run() {  # pins tempdir dest
  PATH="$W/bin:$PATH" DOTNET_PINS="$1" RUNNER_TEMP="$2" RUNNER_OS=Linux RUNNER_ARCH=X64 \
    bash "$SCRIPT" runtime 8.0.34 "$3" > "$W/out" 2>&1
}

mkdir -p "$W/plain"
run "$W/pins" "$W/plain" "$W/rt1" && [ -f "$W/rt1/shared/Microsoft.NETCore.App/8.0.34/marker" ] \
  && grep -qx "https://builds.dotnet.microsoft.com/dotnet/Runtime/8.0.34/$F" "$W/urls" \
  && ok "the pinned archive: unpacked, from Microsoft's URL" || bad "the pinned archive: unpacked"

mkdir -p "$W/a\\b"
run "$W/pins" "$W/a\\b" "$W/a\\b/rt2" && [ -f "$W/a\\b/rt2/shared/Microsoft.NETCore.App/8.0.34/marker" ] \
  && ok "RUNNER_TEMP with a backslash (Windows): accepted" || bad "RUNNER_TEMP with a backslash (Windows): accepted"

run "$W/badpins" "$W/a\\b" "$W/rt3"; rc=$?
[ "$rc" = 1 ] && [ ! -e "$W/rt3" ] && grep -q 'refusing it' "$W/out" \
  && ok "another digest: refused, nothing unpacked" || bad "another digest: refused (exit $rc)"

: > "$W/empty"
run "$W/empty" "$W/plain" "$W/rt4"; rc=$?
[ "$rc" = 1 ] && grep -q 'has no SHA-512' "$W/out" && ok "no pin: refused" || bad "no pin: refused (exit $rc)"

bash "$SCRIPT" --check > "$W/out" 2>&1 && [ "$(grep -c '^pinned ' "$W/out")" -ge 8 ] \
  && ok "--check: every archive of ci.yml and windows.yml pinned" || bad "--check"

echo "dotnet_fetch_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
