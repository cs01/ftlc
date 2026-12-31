#!/bin/bash
# The programs of Safe C++'s own collections (clang/utils/safe-cxx), against ftlc --strict. spike/bad must be refused, spike/good
# and spike/trap accepted; the others are as Safe C++ judges them, which strict/baseline/cxx-corpus-safecxx.tsv keeps with the
# compiler's version. A program judged wrongly makes this fail unless strict/baseline/cxx-corpus.txt lists it:
# 'file reason', or 'file' alone for one nobody has looked at yet. A listed program that is right now also fails, so that the
# list only gets shorter.
# Usage: strict/cxx-corpus.sh              (after strict/build.sh)
#        strict/cxx-corpus.sh --update     takes what is right now off the list; adds nothing
#        strict/cxx-corpus.sh --judge      asks Safe C++ ($SAFECXX) again
#        strict/cxx-corpus.sh --causes     also groups what is judged wrongly without a reason, by message
# FTLC names another compiler of build/. What --strict says about each program is left in build/cxx-corpus/our.
set -u
top=$(cd "$(dirname "$0")/.." && pwd)
export FTLC=${FTLC:-ftlc} T=${SAFE_C_SRC:-$HOME/git/safe-c}/clang/utils/safe-cxx STD=${SAFE_C_SRC:-$HOME/git/safe-c}/safe-cxx-std D=$top/build/cxx-corpus
answers=$top/strict/baseline/cxx-corpus-safecxx.tsv known=$top/strict/baseline/cxx-corpus.txt mode=${1:-}
[ -d "$T/spike/bad" ] || { echo "no programs in $T"; exit 1; }
mkdir -p "$D"; mkdir -p "$D/our"; find "$D/our" -type f -delete; cd "$T" || exit 1
ls p4415/*.cpp ports/*/*.cpp replay/cases/*/*.cpp spike/{bad,good,trap}/*.cpp > "$D/files"

if [ "$mode" = --judge ]; then
  safecxx=${SAFECXX:-$(command -v safec++)}; export safecxx
  [ -x "$safecxx" ] || { echo "no Safe C++ compiler at $safecxx"; exit 1; }
  rm -rf "$D/ref"; mkdir "$D/ref"
  judge() {
    x=$(sed -n 's|^// flags: ||p' "$1" | head -1); o=$D/ref/${1//\//_}
    perl -e 'alarm 60; exec @ARGV' "$safecxx" -std=c++23 -fsafe-c-bounds=runtime -fsyntax-only -w -ferror-limit=0 -isystem spike/include -isystem "$STD" -I"$(dirname "$1")" $x "$1" > "$o" 2>&1
    case $? in 0) v=accepted ;; 1) v=refused; grep -q ' error: .*\[SCX' "$o" || v=invalid ;; *) v=died ;; esac
    printf '%s\t%s\t%s\n' "$1" $v "$(grep -m1 -o ' error: .*' "$o" | cut -c9-160)"
  }
  export -f judge
  { echo "# $("$safecxx" --version | sed -n 2p)"; grep -v '^spike/' "$D/files" | xargs -P 4 -I{} bash -c 'judge {}' | sort; } > "$D/answers" && mv "$D/answers" "$answers"
fi

podman run --rm -i --network none -v "$top:/w" -v "$T:/u:ro" -v "$STD:/std:ro" -w /u -e FTLC_NOCACHE=1 -e FTLC=$FTLC ftlc-llvm bash -c '
  one() {
    x=$(sed -n "s|^// flags: ||p" "$1" | head -1); o=/w/build/cxx-corpus/our/${1//\//_}
    timeout 30 /w/build/$FTLC --strict -std=c++23 -fsyntax-only -w -ferror-limit=0 -isystem spike/include -isystem /std -I"$(dirname "$1")" $x "$1" > "$o" 2>&1
    echo "rc $?" >> "$o"
  }
  export -f one; xargs -P 4 -I{} bash -c "one {}"' < "$D/files"

awk -v known="$known" -v answers="$answers" -v files="$D/files" -v D="$D" -v mode="$mode" '
  function wrong(f, how, message) {
    if (why[f] != "") { reasons++; return }
    count[how]++; print f > (D "/wrong")
    if (f in listed) old++; else { fresh++; print how ": " f "  " substr(message, 1, 150) }
    gsub(/\x27[^\x27]*\x27/, "X", message); sub(/^.*error: /, "", message); cause[how "  " substr(message, 1, 110)]++; example[how "  " substr(message, 1, 110)] = f
  }
  BEGIN {
    printf "" > (D "/wrong")
    while ((getline l < known) > 0) if (l !~ /^#/ && l != "") { f = l; sub(/ .*/, "", f); listed[f] = 1; why[f] = l == f ? "" : substr(l, length(f) + 2) }
    while ((getline l < answers) > 0) { split(l, k, "\t"); if (l !~ /^#/) { want[k[1]] = k[2]; says[k[1]] = k[3] } }
    while ((getline f < files) > 0) {
      n = f; gsub(/\//, "_", n); n = D "/our/" n
      errors = 0; coded = 0; first = ""; rc = "none"; missing = 0
      while ((getline l < n) > 0) {
        if (l ~ / error: /) { errors++; if (first == "") first = l; if (l ~ /\[SCX/) coded++; if (l ~ /file not found/) missing = 1 }
        if (l ~ /^rc /) rc = substr(l, 4)
      }
      close(n)
      right = f ~ /^spike\/bad/ ? "refused" : f ~ /^spike/ ? "accepted" : want[f]
      if (right != "refused" && right != "accepted" || missing) { skipped++; if (right == "") print "Safe C++ has not judged " f ": run with --judge"; continue }
      judged++; kind[right]++
      is = rc == "0" ? "accepted" : rc == "1" || rc == "2" ? "refused" : "died"
      if (is == right) { ok++; if (is == "refused" && !coded) plain++; if (f in listed) { stale++; print f > (D "/stale") } }
      else wrong(f, is == "died" ? "the compiler died" : is " wrongly", is == "refused" ? first : says[f])
    }
    if (mode == "--causes") { sort = "sort -rn"; for (c in cause) printf "%4d %s | %s\n", cause[c], c, example[c] | sort; close(sort) }
    printf "cxx-corpus: %d programs, %d right, %d accepted wrongly, %d refused wrongly, %d more listed with a reason; %d refused by an ordinary error alone, %d not judged\n",
      judged, ok, count["accepted wrongly"], count["refused wrongly"], reasons, plain, skipped
    if (stale) print stale " listed programs are right now: run with --update"
    if (fresh) print fresh " judged wrongly that the list does not have"
    exit (fresh > 0 || (stale > 0 && mode != "--update") || count["the compiler died"] > 0 || kind["refused"] < 2600 || kind["accepted"] < 500)
  }'
rc=$?
[ "$mode" = --update ] && [ -s "$D/stale" ] && { grep -vxFf "$D/stale" "$known" > "$D/list"; grep -vE "^($(paste -sd'|' "$D/stale")) " "$D/list" > "$known"; }
rm -f "$D/stale"
exit $rc
