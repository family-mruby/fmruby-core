#!/bin/bash
# Run every golden case against the host BASIC runner and compare the output.
#
# A case is a pair test/golden/NNN_name.bas + NNN_name.expected; the runner
# output (stdout) must match .expected byte for byte. Optional companions:
#   NNN_name.input  lines handed to INPUT / LINPUT
#   NNN_name.keys   characters queued for INKEY$
#   NNN_name.rerun  name of a program the case SAVEs; it is listed, run again
#                   (saving itself once more) and listed again
#
# Usage: run_golden.sh [runner-binary] [case-filter]
#   runner-binary  default: $BASIC_RUNNER or test/build/basic_runner
#   case-filter    substring; only matching case names run
set -u

here="$(cd "$(dirname "$0")" && pwd)"
runner="${1:-${BASIC_RUNNER:-$here/build/basic_runner}}"
filter="${2:-}"

if [ ! -x "$runner" ]; then
  echo "runner not found: $runner (build it with 'rake basic:test')" >&2
  exit 2
fi

pass=0
fail=0
failed_cases=""

for bas in "$here"/golden/*.bas; do
  [ -e "$bas" ] || continue
  name="$(basename "$bas" .bas)"
  case "$name" in
    *"$filter"*) ;;
    *) continue ;;
  esac

  expected="$here/golden/$name.expected"
  if [ ! -f "$expected" ]; then
    echo "FAIL $name (no .expected file)"
    fail=$((fail + 1))
    failed_cases="$failed_cases $name"
    continue
  fi

  input="$here/golden/$name.input"
  keys="$here/golden/$name.keys"
  actual="$(mktemp)"

  # SAVE writes inside one directory, fresh for every case so a file from one
  # case cannot leak into the next.
  progdir="$here/build/programs"
  rm -rf "$progdir"
  mkdir -p "$progdir"
  export BASIC_PROGRAM_DIR="$progdir"

  # A case named *_roundtrip also has its listing re-crunched and compared
  # (see roundtrip() in the runner).
  case "$name" in
    *roundtrip) export BASIC_ROUNDTRIP=1 ;;
    *) unset BASIC_ROUNDTRIP ;;
  esac
  if [ -f "$keys" ]; then
    # INKEY$ key script; an absent .input still needs a placeholder argument.
    [ -f "$input" ] || input=/dev/null
    "$runner" "$bas" "$input" "$keys" >"$actual" 2>/dev/null </dev/null
  elif [ -f "$input" ]; then
    "$runner" "$bas" "$input" >"$actual" 2>/dev/null
  else
    "$runner" "$bas" >"$actual" 2>/dev/null </dev/null
  fi

  # A case with NNN_name.rerun saved a program under the name in that file:
  # the saved text and the output of running it again are part of the
  # expectation, so SAVE -> load -> run has to behave the same.
  rerun="$here/golden/$name.rerun"
  if [ -f "$rerun" ]; then
    saved="$progdir/$(head -n 1 "$rerun").bas"
    {
      echo "SAVED|"
      cat "$saved" 2>/dev/null
      echo "RERUN|"
      "$runner" "$saved" 2>/dev/null </dev/null
      # The rerun saved it again under the same name: SAVE and reload has
      # to be a fixed point, so this is the same text as SAVED.
      echo "RESAVED|"
      cat "$saved" 2>/dev/null
    } >>"$actual"
  fi

  # Byte for byte comparison: trailing newlines are part of the expectation.
  if cmp -s "$expected" "$actual"; then
    echo "PASS $name"
    pass=$((pass + 1))
  else
    echo "FAIL $name"
    diff -u "$expected" "$actual" | sed 's/^/    /'
    fail=$((fail + 1))
    failed_cases="$failed_cases $name"
  fi
  rm -f "$actual"
done

echo "---"
echo "golden: $pass passed, $fail failed"
if [ "$fail" -ne 0 ]; then
  echo "failed:$failed_cases"
  exit 1
fi
exit 0
