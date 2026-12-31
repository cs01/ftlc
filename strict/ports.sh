#!/bin/bash
# Real C projects that were ported to Safe C, judged by Safe C's driver and by ftlc --strict, line by line, both with
# run-time bounds, which the ports were written for. A line only one of them refuses is printed with its message, and
# one that strict/baseline/ports.txt does not list with a reason makes this fail. strict/ports.ts compares, and holds
# the list of projects. A project that is not on this machine is skipped, and named; one that lacks a file fails.
# Safe C's answers are kept in build/ports/sc, named after the compiler and the sources they are for.
# Usage: SAFECC=path/to/safecc strict/ports.sh [--lines]      (after strict/build.sh; PORTS=dir of the projects)
#        --lines also prints the lines that are listed
top=$(cd "$(dirname "$0")/.." && pwd)
export top PORTS=${PORTS:-$HOME/git} D=$top/build/ports CC=${SAFECC:-safecc}
CC=$(command -v "$CC") || { echo "no Safe C compiler: set SAFECC"; exit 1; }
export SDKROOT=$(xcrun --show-sdk-path)
rm -rf "$D/ours"; mkdir -p "$D/ours" "$D/sc"
bun "$top/strict/ports.ts" list > "$D/files" || exit 1
one() {
  IFS='|' read -r project flags file key <<< "$1"; out=$D/sc/$key; [ -s "$out" ] && exit
  cd "$PORTS/$project" || exit
  perl -e 'alarm 100; exec @ARGV' "$CC" -fsafe-c-bounds=runtime -fsyntax-only -ferror-limit=0 -w $flags "$file" > "$out.new" 2>&1
  echo "exit $?" >> "$out.new"; mv "$out.new" "$out"
}
export -f one
tr '\n' '\0' < "$D/files" | xargs -0 -P 4 -I{} bash -c 'one "$1"' _ {} &
mounts=(); while read -r p; do mounts+=(-v "$PORTS/$p:/g/$p:ro"); done < <(cut -d'|' -f1 "$D/files" | sort -u)
podman run --rm -i --network none "${mounts[@]}" -v "$top:/w" -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
  one() {
    IFS="|" read -r project flags file key <<< "$1"; cd "/g/$project" || exit
    timeout 60 /w/build/ftlc --strict --strict-bounds=runtime -fsyntax-only -ferror-limit=0 -w $flags "$file" > "/w/build/ports/ours/$key" 2>&1
    echo "exit $?" >> "/w/build/ports/ours/$key"
  }
  export -f one; tr "\n" "\0" | xargs -0 -P 4 -I{} bash -c "one \"\$1\"" _ {}' < "$D/files"
wait
exec bun "$top/strict/ports.ts" "$@"
