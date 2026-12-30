#!/bin/bash
# Every gate, reusing one build: the four runners, then both suites.
# suite.ts scores the C tests and suite-cxx.ts the C++ ones; they read RUN lines differently and are to be made one.
cd "$(dirname "$0")/.." || exit 1
for t in ann flow ban null bounds own cxx; do [ -f strict/$t-test.sh ] && bash strict/$t-test.sh 2>&1 | tail -1; done
bun strict/suite.ts "$@" | tail -5
bun strict/suite-cxx.ts "$@" | grep -E '^cxx|skipped'
