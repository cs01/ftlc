#!/bin/bash
# Never laxer: the real Safe C compiler (driver mode, every rule on) against ftlc --strict with its defaults,
# error lines per file. A line Safe C refuses and --strict accepts is a bug. Prints counts; scratch output in $D.
T=$HOME/git/safe-c-release-0.5.26/src/clang/test
C=$HOME/git/safe-c-release-0.5.26/src/build/bin/clang
D=/private/tmp/claude-501/s/382439318764/scratchpad/dif
rm -rf $D/sc $D/ft; mkdir -p $D/sc $D/ft
cd $T
ls Sema/safe-c-*.c Frontend/safe-c-*.c | while read f; do grep -q 'split-file' $f || echo $f; done > $D/files.txt
one() { f=$1; n=$(echo $f | tr / _); perl -e 'alarm 30; exec @ARGV' $C -fsafe-c -fsyntax-only -ferror-limit=0 -I $(dirname $f) -I $(dirname $f)/Inputs $f 2>&1 | grep -E "^$f:[0-9]+:[0-9]+: error" | cut -d: -f2 | sort -un > $D/sc/$n; }
export -f one; export C D
xargs -P 4 -I{} bash -c 'one {}' < $D/files.txt
cd $HOME/git/ftlc-strict
podman run --rm -i --network none -v $PWD:/w -v $T:/t:ro -v $D:/d -w /t -e FTLC_NOCACHE=1 ftlc-llvm bash -c 'while read f; do n=$(echo $f | tr / _); timeout 30 /w/build/ftlc --strict -fsyntax-only -ferror-limit=0 -I /w/strict/include -I $(dirname $f) -I $(dirname $f)/Inputs -include /w/strict/include/safec.h $f 2>&1 | grep -E "^$f:[0-9]+:[0-9]+: error" | cut -d: -f2 | sort -un > /d/ft/$n; done' < $D/files.txt
cd $D; tot=0; lax=0; strict=0; laxf=0
for n in $(ls sc); do a=$(comm -23 sc/$n ft/$n | wc -l); b=$(comm -13 sc/$n ft/$n | wc -l); t=$(wc -l < sc/$n); tot=$((tot+t)); lax=$((lax+a)); strict=$((strict+b)); [ $a -gt 0 ] && { laxf=$((laxf+1)); echo "$a $n"; }; done | sort -rn > lax-files.txt
for n in $(ls sc); do a=$(comm -23 sc/$n ft/$n | wc -l); b=$(comm -13 sc/$n ft/$n | wc -l); t=$(wc -l < sc/$n); tot=$((tot+t)); lax=$((lax+a)); strict=$((strict+b)); done
echo "files $(wc -l < files.txt)  safe-c error lines $tot  ftlc misses $lax  ftlc extra $strict  files with a miss $(wc -l < lax-files.txt)"
head -12 lax-files.txt
