#!/bin/bash
# Builds build/ftlc-plugins (arm64 Linux): the compiler with every plugin of
# plugins/build.sh and the ones in strict/tests/plugins. It leaves out the
# recorded runtime code of plugins/build.sh, which makes ftlc faster but takes
# a training run. Usage: strict/build-plugins.sh     (after strict/build.sh)
set -eu
top=$(cd "$(dirname "$0")/.." && pwd)
exec podman run --rm --network none -v "$top:/w" -w /w ftlc-llvm bash -c '
set -eu
mkdir -p build/plugins
{ printf "#include \"%s\"\n" data/json.cpp data/csv.cpp data/toml.cpp sql/sql.cpp regex/re.cpp si/si.cpp soa/soa.cpp layout/layout.cpp
  for f in strict/tests/plugins/*.cpp; do echo "#include \"$PWD/$f\""; done; } > build/plugins/ftlc_plugins.inc
build/ftlc -std=c++23 -O1 -DFTL_ARCH_A64 -DFTL_OS_LINUX -fsigned-char -DFTLC_PLUGINS -Isrc -Ibuild/plugins -Iplugins -Ibuild/gen/a64-linux \
  src/unity.cpp -static -o build/ftlc-plugins.new
mv build/ftlc-plugins.new build/ftlc-plugins
build/ftlc-plugins --plugins | grep -w locks
'
