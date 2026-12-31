# `ftlc --strict`: Safe C's checks in FTLC

Goal: `ftlc --strict` refuses every program Safe C refuses and accepts what it accepts. Nothing is checked at
run time, so what the compiler can't prove is an error (Safe C's `-fsafe-c-bounds=proven`, plus its null,
ownership, lifetime and "no way around the checks" rules).

## The number

`strict/gate.sh` is the gate: it fails when a runner fails or any suite unit is worse than `strict/baseline/suite.tsv`,
and prints today's score. The tables below are history, typed by hand; the gate's last line is the current number.

| Date | Exact tests | Refused lines caught | Wrongly refused lines |
|---|---|---|---|
| 2026-12-30, before any check | 13 of 106 | 39 of 496 | 41 |
| 2026-12-30, annotations read and kept | 15 of 106 | 40 of 496 | 7 |

`strict/build.sh` builds `build/ftlc` in the container (4 s). `--show NAME` prints one test's misses.
`strict/ann-test.sh` checks what is recorded for each annotation, by comparing `--strict-dump` with
`strict/tests/ann/NAME.c.expect` (`--update` rewrites those).

## The whole suite

`bun strict/suite.ts` (4 s) scores every Safe C and Safe C++ test that states verdicts with `-verify`: Sema,
Frontend (ownership, lifetimes, libraries) and CIR for C, SemaCXX for C++. `--suite`, `--filter`, `--show` narrow it.

| Date | Suite | Units | Exact | Refused lines caught | Wrongly refused |
|---|---|---|---|---|---|
| 2026-12-30, null rules in | sema | 113 | 29 | 149 of 503 | 14 |
| | frontend | 211 | 30 | 36 of 632 | 63 |
| | cir | 23 | 7 | 7 of 97 | 10 |
| | cxx | 122 | 2 | 63 of 849 | 190 |
| | all | 469 | 68 | 255 of 2,081 | 277 |

| 2026-12-30, all families in, on FTLC 0.5.7 | sema | 113 | 112 | 503 of 503 | 1 |
| | frontend | 214 | 210 | 622 of 638 | 3 |
| | cir | 23 | 23 | 97 of 97 | 0 |
| | cxx | 122 | 69 | 675 of 841 | 6 |

`strict/gate.sh` fails on any regression; `strict/all.sh` only prints scores. `strict/gate.sh --update` records a
better result. Checked 2026-12-30 that the gate goes red with a compiler that accepts everything, with ownership
off, and with one planted error per file.

Passing the suite is not the goal. Most `Sema` tests run Safe C with ownership and other rules off, and the
suites mirror each test's settings. `strict/lax-c.sh` compares against the real Safe C driver with every rule
on: any line it refuses and `--strict` accepts is a bug. First run: 70 such lines in 19 of 202 files.
`strict/corpus.sh` does the same for whole programs: the 1,957 of Safe C's own corpora, in both bounds modes. Each program
the two disagree on is in `strict/baseline/corpus.txt` with its reason, and an entry that is no longer needed fails too.

What is left, in order:
1. Never laxer than Safe C: `strict/lax-c.sh` to zero, then the same for C++ against `safec++`.
2. The missed C++ lines: proven bounds on containers, pmr, callables, view classes.
3. The missed C lines are all macOS-only headers or calls; the wrong refusals are FTLC limits (24-byte pointers, no `getlogin_r`).
4. Known stricter than Safe C: a hand-written declaration of `memset` and the like is refused; Safe C accepts one that matches the builtin.
   A function of the program named like one of the C library with another type (`void pause(void)`) keeps the library's type in FTLC, with or without `--strict`, so it is told to return a value (`safe-c-register-asm.c`).
5. The plugin port, `strict/PLUGIN-API.md`: graph and null done, ownership in progress, then bounds and annotations as attributes.
6. `--strict` on `src/unity.cpp` does not finish in 40 s.

Not scored: CodeGen tests (they check generated code, and here nothing is generated for the checks) and Apple's
973 `BoundsSafety` tests (run-time wide pointers).

## Where the code goes

- `src/front/strict.cpp`: `Parser::strict_check_function`, called once per function body from
  `parse_decls.cpp`, runs each rule family. Null, bounds and ownership run on the flow graph
  (`flow_graph.cpp`), the others walk the typed AST (`Stmt`, `Expr` in `front/ast.h`).
- Annotations come in through `strict/include/safec.h`, which spells each one as a `__ftl_ann_` token when
  `__FTLC_STRICT__` is defined (`--strict` defines it). `strip_attributes` in `parser.cpp` takes the tokens out,
  `strict_ann.cpp` puts them on the declaration they belong to, and an annotation nothing took is an error.
- Checkers ask through the `strict_*` queries next to `strict_check_function` in `parser_impl.h`. The list of
  annotations and the record types are in `strict_ann.h`.
- Errors use `error(loc, ...)`, which does not stop the parse.

## Order

Each step is done when its tests move in the table and none regress.

1. **Read the annotations.** `_Nullable`, `_Nonnull`, `__counted_by(n)`, `__sized_by`, `__ended_by`,
   `__null_terminated`, `__single`, `_Owned`, `_Static`, `__unsafe`, `__bounds_proven`, `_Pre`. Keep them on the
   variable, field, parameter and return type. Fix the 41 wrongly refused lines (qualifier after `*`, tagged
   unions, atomics builtins, test headers).
2. **Things with no safe use.** Inline assembly, casts that read memory as another type, unions that mix
   pointers, addresses of packed fields, `va_arg`, calls through unprototyped functions. About 90 lines.
3. **Null.** Nonnull by default; `_Nullable` must be tested before use. Flow-sensitive over `if`, `&&`, `||`,
   early return, loops. About 110 lines.
4. **Bounds, proven.** Constant index into an array, loop index with a known range, `__counted_by` buffers,
   `_Pre` conditions at call sites, single pointers not indexed. About 80 lines.
5. **Lifetimes and ownership.** Address of a local stored or returned, `_Owned` freed once and not used after,
   leaks, "may keep the pointer". Safe C runs these on ClangIR; here they run on the AST with a CFG built for it.
6. **The rest of the C tests**, by count: threads and locks, tagged unions, libc strings, format strings.
7. **Safe C++** (`clang/test/SemaCXX/safe-cxx-*.cpp`, 123 tests): a second column in the table.
8. **Safe C's other gates** as inputs: holes (must refuse), corpus verdicts (must accept).

## Rules of the work

- Refuse unless proven: an unknown construct in `--strict` is an error, never a pass.
- A check lands with the tests it moves; the harness is the judge, not hand-written cases.
- This tree is a local branch of rysana-os/ftlc. Nothing is pushed anywhere.

## Error codes

A `--strict` error ends in the code Safe C (`[SC0023]`) or Safe C++ (`[SCX0095]`) gives the same mistake, so its pages
on each code serve here too. The code is an argument where the error is reported, not a lookup by text.

- C++: done. `strict/codes.sh` fails when the two compilers give a line different codes and
  `strict/baseline/codes.txt` doesn't list it, or when it compared too few lines.
- C: done, with the same helper (`with_code` in `src/front/strict_codes.h`) and the same check. Of 1,762 lines that both
  compilers refuse, 1,738 share a code (98.6%). The other 24 are listed: each compiler reported another mistake of the
  same line first, or Safe C words a missing terminator as a conversion.
- An ordinary error of the front end (an undeclared name, an `int` stored in a pointer) has no code.

## Speed: after correctness

Measured 2026-12-30 on generated files of small functions (compile to an object, best of 9, busy machine, compilers
built with -O1), in milliseconds:

| File | FTLC 0.5.8 | This branch, flag off | `--strict` |
|---|---:|---:|---:|
| C++, headers only | 3.9 | 4.4 | 5.1 |
| C++, 8,000 functions | 81 | 90 | 322 |
| C, 8,000 functions | 37 | 42 | 1,296 |

- Time grows in line with the number of functions, from 1,000 to 8,000.
- Generated files mislead. On 18 files of five ported C projects (`-fsyntax-only`, 2026-12-31) the bounds rules are about a
  quarter of the time, and what cost most was work that grew with the square of the file: looking back through the
  whole file for an `__unsafe`, and taking the values of a large table one by one. Both are gone: 860 ms became 693,
  against 261 without `--strict`. A C++ file of 8,000 functions with one early `__unsafe` took 1,895 ms and takes 169.
- `strict/grow.sh`, part of the gate, checks four large programs whose time once grew with the square or cube of their size.
  Still growing faster than the program (time at 2N over time at N), and left alone because ordinary code is far below these sizes: 1,000 pointer
  variables that all equal one parameter (0.7 s), a struct of 1,000 pointers each stored to (0.14 s), a list of 2,000 strings in one
  expression (0.24 s), a condition of 400 parts (0.13 s).
- What is left is spread out: about a fifth is memory calls. Next would be the ownership rules' state (`OwnTable`), the
  largest single cost in `md4c.c`, the slowest of those files.
- With the flag off the cost should be zero, and it measures 0 to 5 ms on most files. Find out on a quiet machine whether that
  is real: look for work done without testing `strict_safe`.

## Structure: rules, not cases

A hole is fixed by naming the property the rule enforces and computing it in one place. A fact about a library function,
attribute or builtin is a row in a table, and what isn't in the table is refused. No rule tests for one spelling.

Measured 2026-12-30, about 25,000 lines in all. In order:

1. Tags and initialization (`strict_tags.cpp`, `strict_init.cpp`) still walk the tree. Move them to the flow graph.
2. The C++ flow has its own loops and joins, which the flow graph has once.

Done for bounds, 2026-12-30: one file of 4,108 lines became five of 3,992, on the flow graph. Each uses only the ones above it.

| File | Lines | Holds |
|---|---|---|
| `strict_prove.h` | 817 | the prover: sums, limits, differences, and what follows from them. No places, no graph |
| `strict_bounds.h` | 626 | places, pointers and their lengths, what a declaration says, and what is forgotten when one changes |
| `strict_bounds_rules.h` | 584 | what each use requires, and its errors |
| `strict_bounds_pairs.h` | 297 | a pointer and its count change together |
| `strict_bounds.cpp` | 1,668 | what each step and edge of the graph makes true or forgets |

One rule each: `changes` says what a write may have changed, `follows` what a decided condition shows, `as_string` that a
buffer keeps its terminator while a call reads it. Still long: `as_string` and `beside`, because Safe C refuses seven
different ways for the terminator to be lost, each with its own message.

Done for C++, 2026-12-30: what a library function does and what a library class is are the two tables of
`strict_cxx_lib.cpp`, which also translate FTLC's built-in forms of library calls. A call is one record (`CxxSite`) that
named steps read. `callee()` works out the operator once. `strict/count-names.ts` keeps library names out of rule code, and
`strict/lib-notes.ts` compares the tables with Safe C++'s `safecxx-std.apinotes`: each difference is in
`strict/lib-notes.txt` with its reason. API notes next to a header are read by `CxxNotes`; a key it has no rule for is an error.

Each step has to leave every verdict the same (`strict/diff-base.sh`) and remove more lines than it adds.

## Messages: show where the borrow breaks

FTLC's own `-Witerator-invalidation` points at the borrow, the change and the use. C++ `--strict` errors show the same three
places since 2026-12-30, and only one of the two is printed. `strict/tests/cxx/messages` has the wanted text. For a borrow
that came in as a parameter, the error is where the function borrows from it again or uses it. Safe C++ puts that error at
the parameter, so `suite.ts` compares the parameter's line, which the error also shows.

Error codes, 2026-12-30: done for both languages. C agrees on 1,738 of 1,762 lines and C++ on 858 of 901; the rest are
listed in `baseline/codes.txt`.

## The C++ suite

All 838 refused lines are matched since 2026-12-30. The suite only holds what someone thought of; the corpora in
`clang/utils/safe-c` and `clang/utils/safe-cxx` are the next measure, then a real project.

## Found with Safe C's playground examples (2026-12-30)

8 of 11 give the same error lines as Safe C. The others:

- `assert(p && "text"); p->n = 1;` is refused although `assert` has just tested `p`: a false error on ordinary code.
- When a class that holds a borrow is refused for lacking lifetime parameters, its locals and temporaries are not refused
  again (late-init.cpp 78, 81). The program is refused either way.
- After a non-null member is given a value that may be null, reading through it is not a second error
  (smart-pointer-contracts.cpp 25). The program is refused either way.

## Beyond the suites (2026-12-30)

Whole programs from Safe C's and Safe C++'s other collections, judged by both compilers:

| | Programs | Refused by both | Refused only by the reference | Refused only by `--strict` |
|---|---:|---:|---:|---:|
| C (`utils/safe-c`) | 1,957 | 1,626 | 52 | 19 |
| C++, `spike/bad` | 2,556 | 2,123 | 432 | |
| C++, `spike/good` and `trap` | 303 | | | 85 |
| C++, `replay` | 472 | 137 | 7 | 78 |

json11, ported to Safe C++, has 9 errors under `--strict` and none under Safe C++.

## Real C projects (2026-12-30)

Ports to Safe C, both compilers in run-time bounds mode. FTLC doesn't insert those checks for C yet, so for `--strict` this only says
that the other rules pass: with `--strict-bounds=runtime` a bad index is accepted and runs on. The default mode refuses it. libhydrogen2, littlefs' lfs_util.c and xxhash.c have no error under
either. Files clean under Safe C with errors under `--strict`: lfs.c 28, md4c.c 84, md4c-html.c 35, entity.c 31. Most come from one
cause: a project's own copy of safec.h is taken for a redefinition. Next: strict/ports.sh as a gate, then those files at 0.

## Nine classes of attack (2026-12-30)

From section 9.1 of ZedPL's language-debugging-checklist: 68 small programs that each do something wrong, through Safe C, Safe C++
and `--strict`. Found in `--strict`: C memory from malloc, unset struct fields and unset arrays keep old bytes (Safe C zeroes them),
run-time bounds mode builds without the checks, and a declaration skipped by a switch counts as set. Next: a deeper round for Safe C
and one for Milo.

## Run-time checks: a separate project (2026-12-30)

`--strict` is about static checks. Run-time checks are for the FTLC team to decide on; this is what is there today.

The option is `-fhardened`, and `--strict` turns it on for C++. Measured on arm64 Linux, one mistake each:

| Stopped by `-fhardened` | Goes on, or ends in a segmentation fault |
|---|---|
| `[]` of vector, string, string_view, span, array, deque, bitset | `*` of an empty `unique_ptr` or `expected` |
| `front` and `back` of an empty vector or list, `top` of an empty priority_queue | `pop_back` of an empty vector |
| `*` of an empty optional | `erase(end())`, `*end()`, `begin()` of an empty map, an iterator moved too far |
| `remove_prefix` past the end | `std::sort` with a comparison that is no ordering |
| | `[]` of a plain array or of `unique_ptr<T[]>` |

libc++'s hardening (https://libcxx.llvm.org/Hardening.html) is a good model. Its fast mode has two groups of checks, both constant time:
valid-element-access and valid-input-range. The first covers most of the right column; iterators need bounded iterators, which change the
ABI. For C, `--strict-bounds=runtime` only turns the static bounds rule down, so ports can be compared with Safe C in that mode.
