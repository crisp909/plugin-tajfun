#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Renders every bundled preset with tajfun-render and fails on silence, clipping or a broken number:
#
#   tools/check-presets.sh <tajfun-render> <tajfun.clap> <out folder>
set -eu
[ $# -eq 3 ] || { echo "usage: $0 <tajfun-render> <tajfun.clap> <out folder>" >&2; exit 2; }
render=$1 clap=$2 out=$3
mkdir -p "$out"
keys=$(sed -n 's/^ *{"\([a-z0-9-]*\)",.*/\1/p' "$(dirname "$0")/../src/presets.cpp")
[ -n "$keys" ] || { echo "no presets found" >&2; exit 1; }
fail=0
for k in $keys; do
  peak=$("$render" "$clap" "$out/$k.wav" 4 --preset "$k" --seq 48,55,60,63@0.25+0.2 2>&1 | sed -n 's/^peak //p' | tail -1)
  case "$peak" in
    ''|nan|-nan|inf) echo "FAIL $k: no peak ($peak)"; fail=1; continue ;;
  esac
  if awk "BEGIN { exit !($peak < 0.01) }"; then echo "FAIL $k: silent (peak $peak)"; fail=1
  elif awk "BEGIN { exit !($peak > 1.0) }"; then echo "FAIL $k: clips (peak $peak)"; fail=1
  else echo "ok   $k (peak $peak)"; fi
done
exit $fail
