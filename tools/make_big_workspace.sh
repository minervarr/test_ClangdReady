#!/bin/sh
# Generates a large synthetic workspace to measure clangd-ready (merge and donor search at scale).
# usage: make_big_workspace.sh DIR [PROJECTS] [FILES_PER_PROJECT]
# Every project has CMakeLists.txt (half of the sources are compiled, half are not: they get synthesized).
set -eu
dir=$1; projects=${2:-300}; files=${3:-70}
mkdir -p "$dir"
i=0
while [ "$i" -lt "$projects" ]; do
  p="$dir/src_P$i"
  mkdir -p "$p/.git" "$p/core" "$p/gui"
  n=0; list=""
  while [ "$n" -lt "$files" ]; do
    sub=core; [ $((n % 3)) -eq 0 ] && sub=gui
    echo "int f${i}_$n() { return $n; }" > "$p/$sub/f$n.cc"
    [ $((n % 2)) -eq 0 ] && list="$list $sub/f$n.cc"
    n=$((n + 1))
  done
  printf 'cmake_minimum_required(VERSION 3.20)\nproject(p%s CXX)\nadd_library(p%s STATIC%s)\n' "$i" "$i" "$list" > "$p/CMakeLists.txt"
  i=$((i + 1))
done
