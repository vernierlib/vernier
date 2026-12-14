#!/bin/bash
# Prints the LD_PRELOAD value that lets Matlab load a library on Linux.
#
#   LD_PRELOAD=$(matlab_preload.sh pyvernier.cpython-312-x86_64-linux-gnu.so /usr/local/MATLAB/R2026a) matlab
#
# Matlab ships its own copies of many system libraries and loads them first. A
# library built against the system versions then fails to load when it, or one
# of its dependencies, needs a symbol that Matlab's copy does not define, an
# older libstdc++ or a libcurl without the OpenSSL symbol versions being the
# usual culprits. Those libraries, and only those, are preloaded from the
# system: preloading the others would hand Matlab system copies lacking the
# MathWorks additions it relies on.
#
# This file is part of the VERNIER Library.
# Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

set -e
export LC_ALL=C

library="$1"
root="$2"
if [ -z "$library" ] || [ -z "$root" ]; then
  echo "usage: $0 <library> <matlabroot>" >&2
  exit 1
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# the libraries loaded with ours, by soname
declare -A path
while read -r soname arrow file rest; do
  [ "$arrow" = "=>" ] && [ -n "$file" ] && path["$soname"]="$file"
done < <(ldd "$library")

# dynamic symbols as name@version (the version left out when there is none)
symbols() {
  nm -D "$1" --with-symbol-versions "$2" 2>/dev/null | awk '{print $NF}' | sed 's/@@/@/' | sort -u
}

# everything ours and the libraries loaded with it need from somewhere
for file in "$library" "${path[@]}"; do
  symbols --undefined-only "$file"
done | sort -u > "$tmp/needed"

preload=""
for soname in "${!path[@]}"; do
  matlab=""
  for dir in "$root/bin/glnxa64" "$root/sys/os/glnxa64"; do
    [ -e "$dir/$soname" ] && matlab="$dir/$soname" && break
  done
  [ -z "$matlab" ] && continue
  symbols --defined-only "${path[$soname]}" > "$tmp/system"
  symbols --defined-only "$matlab" > "$tmp/matlab"
  # needed, provided by the system copy, not by Matlab's
  comm -12 "$tmp/needed" "$tmp/system" | comm -23 - "$tmp/matlab" > "$tmp/missing"
  if [ -s "$tmp/missing" ]; then
    echo "preloading ${path[$soname]} for $(wc -l < "$tmp/missing") symbols, e.g. $(head -1 "$tmp/missing")" >&2
    preload="$preload${preload:+:}${path[$soname]}"
  fi
done
echo "$preload"
