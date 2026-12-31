# ftlc --strict

An experimental flag for [FTLC](https://github.com/rysana-os/ftlc) that refuses C and C++ code it can't show to be
memory safe. The rules come from [Safe C and Safe C++](https://github.com/safe-c-project/safe-c), a Clang fork.

This is an unofficial fork, not a Rysana release. The work is on the `strict` branch, based on FTLC 0.5.8.

The branch also extends FTLC's plugin system, so a plugin can check the code inside functions:
see [Plugins](#plugins).

**It is a prototype. Code it accepts can still be unsafe.** It accepts some code that Safe C and Safe C++ refuse.

## Examples

### C

#### Reading past the end of an array

Refused:

```c
int sum(const int *__counted_by(n) p, int n) {
    int s = 0;
    for (int i = 0; i <= n; i++) s += p[i];
    return s;
}
```

```
error: cannot prove that 'p[i]' is in bounds; test the index against 0 and the length first [SC0031]
```

Accepted, with `i < n` in place of `i <= n`:

```c
int sum(const int *__counted_by(n) p, int n) {
    int s = 0;
    for (int i = 0; i < n; i++) s += p[i];
    return s;
}
```

#### Freeing twice

Refused:

```c
#include <stdlib.h>

void twice(void) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    free(p);
    free(p);
}
```

```
error: 'p' is freed after it was freed on line 5; use it before that, or get it again after [SC0001]
```

Accepted:

```c
#include <stdlib.h>

void once(void) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    free(p);
}
```

### C++

#### A reference into a vector that then grows

Refused:

```cpp
#include <vector>

int grow(std::vector<int> &v) {
    int &first = v[0];
    v.push_back(1);
    return first;
}
```

```
error: 'v' changes before this borrow of it is last used: 'push_back' may move or free what it holds [SCX0004]
  3 │ int grow(std::vector<int> &v) {
    │                            - given to the function here
  4 │     int &first = v[0];
    │                  ^
  5 │     v.push_back(1);
    │      - changed here
  6 │     return first;
    │            ----- used here
    help: take the borrow after the change, or copy the value
```

Accepted, with the reference taken after the vector grows:

```cpp
#include <vector>

int grow(std::vector<int> &v) {
    v.push_back(1);
    int &first = v[0];
    return first;
}
```

#### Returning a view of a local string

Refused:

```cpp
#include <string>
#include <string_view>

std::string_view name() {
    std::string s = "Ada Lovelace";
    return s;
}
```

```
error: 's' is destroyed while this borrow of it is still used: declare it before what borrows it, or copy the value [SCX0215]
```

Accepted, returning the string itself:

```cpp
#include <string>

std::string name() {
    std::string s = "Ada Lovelace";
    return s;
}
```

#### Indexing a raw pointer

Refused:

```cpp
int third(const int *p) {
    return p[2];
}
```

```
error: nothing checks that this index is inside the array: use std::array, std::vector or std::span [SCX0036]
```

Accepted, with a span, whose index is checked when the program runs:

```cpp
#include <span>

int third(std::span<const int> p) {
    return p[2];
}
```

#### Using a string after moving it

Refused:

```cpp
#include <string>
#include <utility>

std::string twice(std::string s) {
    std::string t = std::move(s);
    return t + s;
}
```

```
error: 's' was moved from and is used again: assign it a new value first, or use the object it moved to [SCX0217]
```

Accepted, with a copy:

```cpp
#include <string>
#include <utility>

std::string twice(std::string s) {
    std::string t = s;
    return t + s;
}
```

Errors end in the code Safe C (`[SC0023]`) or Safe C++ (`[SCX0004]`) gives the mistake. Their
[error pages](https://github.com/safe-c-project/safe-c/blob/main/safe-c-docs/errors.md) show how to fix each one. A rule that Safe C
doesn't have prints no code.

There are also rules for null pointers, uninitialized variables, leaks, tagged unions, locks and unsafe casts.

## How far along it is

Measured against the error lines that Safe C's own test files expect:

| | Expected error lines reported |
|---|---:|
| C | 1,234 of 1,234 (100%) |
| C++ | 838 of 838 (100%) |

Eight more lines aren't counted, because they need macOS functions, OpenMP, Objective-C++ or a Microsoft extension.
[out-of-scope.txt](out-of-scope.txt) lists each one.

Safe C also has larger collections of whole programs. Both compilers judge each one:

| | Same verdict | Accepted, should be refused | Refused, should be accepted |
|---|---:|---:|---:|
| C, 1,940 programs | 1,922 | 5, each with a reason | 13, each with a reason |
| C++, 3,351 programs | 3,316 | 1, a correct program | 34, each with a reason |

The C row is with `--strict-bounds=runtime`, where an index that isn't proven in bounds is accepted.

json11 and argparse, ported to Safe C++, compile with no errors. libhydrogen2, littlefs and md4c, ported to Safe C, do too, but only with
`--strict-bounds=runtime`: they rely on Safe C's run-time bounds checks, which FTLC doesn't have for C yet.

This is a prototype. It has had holes that these numbers didn't show, and probably has more.

`strict/suite.ts` prints the current numbers. A few lines in those tests are refused that should be accepted.

## Try it

The scripts need an arm64 machine (an Apple silicon Mac or arm64 Linux), `podman`, and `bun` for the test runners. The
compiler they build is an arm64 Linux program that runs in a container.

```sh
strict/bootstrap.sh   # once: builds a first compiler with GCC, takes minutes
strict/build.sh       # builds build/ftlc, takes seconds
podman run --rm -v "$PWD:/w" -w /w ftlc-llvm \
  build/ftlc --strict -fsyntax-only FILE.c      # or FILE.cpp
```

`--strict` knows the annotations without an include. Code that other compilers build too includes
[safec.h](include/safec.h), where they expand to nothing. On another machine, build FTLC as
[docs/build.md](../docs/build.md) says and pass the same flags.

## Tests

`strict/gate.sh` runs everything and fails if any test gets worse. It needs a Safe C checkout for the test files:

```sh
git clone https://github.com/safe-c-project/safe-c ~/git/safe-c   # or set SAFE_C_SRC
strict/gate.sh
```

## Plugins

In FTLC 0.5.8 a plugin sees declarations and lists of calls, but not the code inside a function. This branch adds two
fields to a plugin:

| Field | What it does |
|---|---|
| `analyze` | is called with each function's body as a control-flow graph |
| `flags` | names command-line flags that turn the plugin on |

[`src/plugin/analysis.h`](../src/plugin/analysis.h) has the graph, and a `solve` function that runs an analysis over it.
The plugin says what one step does and how two paths combine. `solve` handles the order of the blocks and repeats loops
until the result stops changing.

[`strict/tests/plugins/locks.cpp`](tests/plugins/locks.cpp) is a complete plugin in about 60 lines. It adds
`--check-locks`, which reports a lock that is still held when a function returns:

```c
int early(int n) {
    lock(&a);
    if (n) return 1;   // returns with 'a' locked
    unlock(&a);
    return 0;
}
```

```
error: 'a' is still locked when the function returns
```

To try it, run `strict/build-plugins.sh` and then `strict/plugin-test.sh`.

The null, bounds and ownership rules of `--strict` run on this graph, but they are still compiled into FTLC. The other
rules read the syntax tree. The goal is to move all of them into a plugin. [PLUGIN-API.md](PLUGIN-API.md) has the design and
what is missing.

## Source

The rules are in `src/front/strict_*.cpp`, and the graph is built in `src/front/flow_graph.cpp`. [PLAN.md](PLAN.md)
lists what is left.

## Scope

`--strict` answers one question: is this source code safe as written? Whether the compiler then translates it to machine code
correctly is out of scope.
