#!/bin/bash
# Every gate, reusing one build: the runners, then the four suites.
cd "$(dirname "$0")/.." || exit 1
for t in ann flow ban null bounds own cxx; do [ -f strict/$t-test.sh ] && bash strict/$t-test.sh 2>&1 | tail -1; done
bun strict/suite.ts "$@" | tail -7
