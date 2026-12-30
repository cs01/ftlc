# ftlc --strict

An experimental flag for [FTLC](https://github.com/rysana-os/ftlc) that refuses C and C++ code it can't show to be
memory safe. The rules come from [Safe C and Safe C++](https://github.com/safe-c-project/safe-c), a Clang fork.

This is an unofficial fork, not a Rysana release. The work is on the `strict` branch, based on FTLC 0.5.8.

**It is a prototype. Code it accepts can still be unsafe.** It accepts some code that Safe C and Safe C++ refuse.

## What it refuses

```c
int sum(const int *__counted_by(n) p, int n) {
    int s = 0;
    for (int i = 0; i <= n; i++) s += p[i];
    return s;
}
```

```
error: cannot prove that 'p[i]' is in bounds; test the index against 0 and the length first
```

With `i < n` it compiles.

```cpp
int grow(std::vector<int> &v) {
    int &first = v[0];
    v.push_back(1);
    return first;
}
```

```
error: this borrows from 'v', which is changed before the borrow is last used: take the borrow after the change, or copy the value
```

It also has rules for null pointers, uninitialized variables, ownership (leaks, double free, use after free), tagged
unions, locks and unsafe casts.

## How far along it is

Measured against the error lines that Safe C's own test files expect:

| | Expected error lines reported |
|---|---:|
| C | 1,222 of 1,238 (98.7%) |
| C++ | 803 of 842 (95.4%) |

`strict/suite.ts` prints the current numbers. A few lines in those tests are refused that should be accepted.

## Try it

The scripts need an arm64 machine (an Apple silicon Mac or arm64 Linux), `podman`, and `bun` for the test runners. The
compiler they build is an arm64 Linux program that runs in a container.

```sh
strict/bootstrap.sh   # once: builds a first compiler with GCC, takes minutes
strict/build.sh       # builds build/ftlc, takes seconds
podman run --rm -v "$PWD:/w" -w /w ftlc-llvm \
  build/ftlc --strict -fsyntax-only -include strict/include/safec.h FILE.c
```

For C++, leave out `-include strict/include/safec.h`. On another machine, build FTLC as [docs/build.md](../docs/build.md)
says and pass the same flags.

## Tests

`strict/gate.sh` runs everything and fails if any test gets worse. It needs a Safe C checkout for the test files:

```sh
git clone https://github.com/safe-c-project/safe-c ~/git/safe-c   # or set SAFE_C_SRC
strict/gate.sh
```

## How it works

- The rules are in `src/front/strict_*.cpp`.
- The null and ownership rules run on a control-flow graph of each function (`src/plugin/analysis.h`). Plugins can use
  the same graph through a new `analyze` hook. The other rules still read the syntax tree.
- [PLUGIN-API.md](PLUGIN-API.md) describes the hook. [PLAN.md](PLAN.md) lists what is left.
