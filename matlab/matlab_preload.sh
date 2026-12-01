#!/bin/bash
# Prints the LD_PRELOAD value that lets Matlab load a library on Linux.
#
#   LD_PRELOAD=$(matlab_preload.sh libvernier_matlab.so /usr/local/MATLAB/R2026a) matlab
#
# Matlab ships its own copies of many system libraries and loads them first. A
# library built against the system versions then fails to load when it, or one
# of its dependencies, needs a symbol version Matlab's copy does not define
# (libstdc++ and libcurl are the usual culprits). Those libraries, and only
# those, are preloaded from the system: preloading the others would hand Matlab
# system copies lacking the MathWorks additions it relies on.
#
# This file is part of the VERNIER Library.
# Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.

set -e

library="$1"
root="$2"
if [ -z "$library" ] || [ -z "$root" ]; then
  echo "usage: $0 <library> <matlabroot>" >&2
  exit 1
fi

# the libraries loaded with ours, by soname
declare -A path
while read -r soname arrow file rest; do
  [ "$arrow" = "=>" ] && [ -n "$file" ] && path["$soname"]="$file"
done < <(LC_ALL=C ldd "$library")

# the versions each of them (and ours) needs from the others, as "soname version"
needs() {
  LC_ALL=C readelf -V "$1" 2>/dev/null | awk '
    /Version definition section/ { file = "" }
    /Version needs section/ { file = "" }
    /File:/ { file = $0; sub(/.*File: /, "", file); sub(/ .*/, "", file) }
    /Name:/ { if (file != "") { name = $0; sub(/.*Name: /, "", name); sub(/ .*/, "", name); print file, name } }'
}

preload=""
for soname in "${!path[@]}"; do
  matlab=""
  for dir in "$root/bin/glnxa64" "$root/sys/os/glnxa64"; do
    [ -e "$dir/$soname" ] && matlab="$dir/$soname" && break
  done
  [ -z "$matlab" ] && continue
  defined=$(LC_ALL=C readelf -V "$matlab" 2>/dev/null | awk '/Version definition section/,/Version needs section/' | grep -o 'Name: [^ ]*' | sed 's/Name: //' | sort -u)
  missing=""
  for file in "$library" "${path[@]}"; do
    while read -r needed version; do
      [ "$needed" = "$soname" ] || continue
      grep -qx "$version" <<<"$defined" || missing="$missing $version"
    done < <(needs "$file")
  done
  if [ -n "$missing" ]; then
    missing=$(tr ' ' '\n' <<<"$missing" | sort -u | tr '\n' ' ')
    echo "preloading ${path[$soname]} for $missing" >&2
    preload="$preload${preload:+:}${path[$soname]}"
  fi
done
echo "$preload"
