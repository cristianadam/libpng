#!/bin/sh
# Front-end tier is the gate (ownership=false); ownership tier counted, not gated.
# Warnings are NOT suppressed (-w removed): only -Wunused-unsafe is silenced.
# Errors always fail.
#
# Toolchain lookup (portable, for CI): $SAFEC if set, else `safecc` on PATH,
# else the newest ~/Tools/safe-c-*/bin/safecc.  If none is found the check
# SKIPS gracefully (exit 0) so commits without the toolchain are not blocked;
# set SAFEC_REQUIRED=1 to turn a missing toolchain into a failure instead.
# Usage: scripts/safe-c/safe-c-check.sh [file.c ...]  (default: all core files)
set -u
export SDKROOT="${SDKROOT:-$(xcrun --show-sdk-path 2>/dev/null || true)}"

if [ -n "${SAFEC:-}" ]; then
  SAFECC="$SAFEC"
elif command -v safecc >/dev/null 2>&1; then
  SAFECC=$(command -v safecc)
else
  # Newest toolchain directory wins; set SAFEC= explicitly when several
  # versions are kept side by side (the glob can otherwise pick a stale one).
  SAFECC=$(ls -d "$HOME"/Tools/safe-c-*/bin/safecc 2>/dev/null | sort -V | tail -1)
fi

if [ -z "$SAFECC" ] || [ ! -x "$SAFECC" ]; then
  if [ "${SAFEC_REQUIRED:-0}" = "1" ]; then
    echo "safecc not found (set SAFEC= or SAFEC_REQUIRED=0 to skip)" >&2
    exit 2
  fi
  echo "safe-c-check: safecc not found -- SKIPPED (set SAFEC= to run the gate)"
  exit 0
fi

cd "$(dirname "$0")/../.."
[ -f pnglibconf.h ] || cp pnglibconf.h.prebuilt pnglibconf.h
if [ $# -gt 0 ]; then files="$@"; else files="png.c pngerror.c pngget.c pngmem.c pngpread.c pngread.c pngrio.c pngrtran.c pngrutil.c pngset.c pngsimd.c pngtrans.c pngwrite.c pngwio.c pngwtran.c pngwutil.c"; fi
fail=0
for f in $files; do
  out=$("$SAFECC" -fsafe-c -fsyntax-only -ferror-limit=0 -Wno-unused-unsafe -I. -mllvm -safe-c-ownership=false "$f" 2>&1)
  fe=$(printf '%s\n' "$out" | grep -c 'error:')
  fw=$(printf '%s\n' "$out" | grep -c 'warning:')
  ow=$("$SAFECC" -fsafe-c -fsyntax-only -ferror-limit=0 -Wno-unused-unsafe -I. "$f" 2>&1 | grep -c 'error:')
  echo "$f front-end:$fe warnings:$fw ownership:$ow"
  [ "$fe" -ne 0 ] && fail=1
done
exit $fail
