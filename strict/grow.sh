#!/bin/bash
# Large programs of one shape each, whose check once took time that grew with the square or the cube of their size.
# Each has a second, far more than it needs. Runs in the container: strict/grow.sh [the compiler]
set -u
cc=${1:-/w/build/ftlc} d=$(mktemp -d) bad=0
export FTLC_NOCACHE=1
many() { for ((i = 0; i < $1; i++)); do printf "${2//@/$i}\n"; done; }
{ echo 'struct e { const char *_Nullable name; int v; }; int f(int x) { const struct e t[] = {'; many 1500 '{"n", x},'; echo '}; return x >= 0 && x < 1500 ? t[x].v : 0; }'; } > $d/values-that-wait.c
{ echo 'int first() { int r = 0; __unsafe { r = 1; } return r; }'; many 12000 'int f@(int x) { return int(unsigned(x)); }'; } > $d/early-unsafe.cpp
{ echo 'const int *_Nullable const t[] = {'; many 60000 '(const int *)0,'; echo '};'; } > $d/table.c
{ printf '#include <vector>\nvoid f(std::vector<int> &v) {\n'; many 4000 'v.push_back(@);'; echo '}'; } > $d/temporaries.cpp
{ printf '#include <vector>\nint g(int x);\nvoid f(std::vector<int> &v) {\ntry {\n'; many 700 'std::vector<int> v@{g(@)}; v.push_back(g(@));'; echo '} catch (int) { v.clear(); } }'; } > $d/calls-in-try.cpp
{ printf '#include <vector>\nint g(const int &x, int y);\nint f(std::vector<int> &v) {\nreturn '; many 300 'g(v[0], '; echo 1; many 300 ')'; echo '; }'; } > $d/arguments-that-wait.cpp
{ printf '#include <vector>\nint f(std::vector<int> &v) {\nint n = 0;\nfor (;;) { switch (v.size()) {\n'; many 1500 'case @: { std::vector<int> w@; if (n) break; n += 1; continue; }'; echo 'default: return n; } } }'; } > $d/ways-out.cpp
for f in $d/*; do
    e=; [[ $f == *.cpp ]] && e=-std=c++20
    s=$(date +%s%N)
    timeout 10 $cc --strict $e -include /w/strict/include/safec.h -fsyntax-only -w $f > $d.out 2>&1; rc=$?
    ms=$((($(date +%s%N) - s) / 1000000))
    # A program that is not checked to the end says nothing about how long that takes.
    if [ $rc -gt 1 ] || grep -q 'undeclared\|expected ' $d.out || { ((ms > 1000)); }; then bad=1; echo "grow: ${f##*/}: $ms ms, exit $rc: $(head -1 $d.out | cut -c1-160)"; fi
    [ -n "${SHOW:-}" ] && echo "${f##*/} $ms ms exit $rc $(grep -c error: $d.out)"
done
((bad)) || echo "grow: ok: 7 programs"
exit $bad
