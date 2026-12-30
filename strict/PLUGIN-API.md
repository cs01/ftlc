# Static analysis in FTLC's plugin system: a sketch

Status: sketch, 2026-12-30. Nothing here is built. The checks today live in the front end
(`src/front/strict_*.cpp`, about 8,300 lines) with hooks in 20 parser files.

## What a plugin gets today, and what analysis needs

| Need | Today | Gap |
|---|---|---|
| Declarations, fields, sizes, attributes on declarations | `Program`, `Decl`, `Field`, `Attr` | none |
| Calls per function | `Decl::calls` (callee, argument types, position) | no arguments, no order, no control flow |
| Function bodies | not exposed | **the main gap** |
| Attributes on a pointer level (`int * [[safe::nullable]] p`) | parsed, then dropped | keep them, per level |
| Attributes on statements and blocks (`[[safe::unsafe]] { }`) | parsed, then dropped | keep them on the node |
| What the source wrote before lowering (`a[i]`, casts, `&*p`, inline assembly) | gone by the time the tree exists | "as written" flags on nodes |
| Run on every file, without an attribute or `on.cpp` to switch it on | no (issue 968 asks for it) | a driver flag owned by the plugin |
| Errors, not only warnings, with a rule code | `Diags::error` exists | codes, and no 20-error limit |
| Preconditions | C++26 contracts, checked at run time | hand them to the plugin as expressions |

Measured on the fork: the checks call into the parser at 36 distinct hook points. With the first four gaps closed, the
count that must stay inside the parser drops to the annotation parsing itself, and that goes away too if the
annotations are standard attributes (next section).

## Decision 1: how annotations are spelled

FTLC 0.5.6 already parses every position Safe C needs when the annotation is a standard attribute, in C and in C++
(checked with `build/probe/a.c`): after a `*`, after a declared name, after a parameter list, before a statement or
block, before a declaration. It warns "unknown attribute namespace `safe` (no plugin of that name)" in C++, which is
the plugin system saying where they belong.

Recommendation: **the attribute is the real form; Clang's spellings are a header of macros.**

```c
int * [[safe::nullable]] find(int *p [[safe::counted_by(n)]], size_t n) [[safe::pre(n > 0)]];
[[safe::unsafe]] { raw[i] = 0; }
```

| | Standard attributes `[[safe::x]]` | Clang spellings (`_Nullable`, `__counted_by`) |
|---|---|---|
| Other compilers | ignore them (C23, C++11), so the same file builds anywhere | need `safec.h` to define them away |
| FTLC | routed to the plugin named `safe` by the existing mechanism | 60 reserved tokens and a parser pass in the fork |
| Safe C sources and its test suite | work through `safec.h`: `#define _Nullable [[safe::nullable]]` | work as is |
| C before C23 | `[[ ]]` is accepted by FTLC, GCC and Clang as an extension | work as is |

So nothing is lost: one source file can carry either spelling, and the plugin sees only attributes. Two things do
not fit an attribute and need another form:

- an annotation on an expression (`__unsafe_forge_single(T, p)`, `_Take(p)`): a builtin call the plugin recognizes;
- `__unsafe` inside an expression: same.

## Decision 2: preconditions use contracts where the language has them

`_Pre(cond)` and C++26 `pre(cond)` say the same thing. FTLC has contracts (C++ only, `-std=c++26`), checked at run
time. Proposal:

- In C++, `pre(...)` is the precondition. Under `--strict` the plugin proves it at each call and uses it as a fact in
  the body. `[[safe::pre(...)]]` stays for C.
- `contract_assert(cond)` compiled with the `enforce` semantic is a fact the prover may use after it, because the
  program stops if it is false. That gives a checked way out where today the only way out is `[[safe::unsafe]]`.
  With `ignore` or `observe` it is not a fact, and the plugin has to be told which semantic is in force.
- `post(r: ...)` becomes a fact at the call site once the body is proven to meet it. Not needed for the first cut.

## The API

One new hook, one new input, three additions to what already exists.

```cpp
namespace Ftl::Plugin {

// A function body as the front end typed it. Read-only; valid during the call.
struct Node {
    enum class Kind : u8 { /* Block, If, While, For, Return, Goto, Label, Switch, Case, Decl, ...
                              Var, Member, Deref, AddrOf, Index, Call, Assign, Cast, Binary, Unary, Cond, Literal, Asm, ... */ };
    Kind kind;
    Pos pos;                     // where the user wrote it, through macros
    const Type* type;            // null for statements
    const Decl* decl;            // Var, Member, Call (callee), Decl
    Span<const Node*> kids;      // fixed order per kind, documented with the kind
    Span<const Attr> attrs;      // [[...]] written on this statement, block or declaration
    i64 value;                   // Literal; operator for Binary and Unary
    bool written;                // false: the front end added it (implicit cast, default argument, a[i] turned into *(a+i))
    bool in_system_header;
};

struct Level { Span<const Attr> attrs; };          // one per pointer level, outermost first

struct FunctionIn {
    const Decl& decl;
    const Node* body;                              // null for a declaration without a body
    Span<const Node*> params;                      // Decl nodes
    Span<const Node*> pre, post;                   // contracts and [[ns::pre]], as typed expressions
    u8 contract_semantic;                          // ignore, observe, enforce, quick_enforce
    const Program& program;                        // declarations seen so far
};

// Attribute arguments reach the plugin typed, in the scope where they were written:
//   Attr::exprs  for [[safe::counted_by(n)]], [[safe::pre(n > 0)]]  (n is a sibling parameter or field)
// Type::levels  for attributes after each '*'
// Decl::body    absent: bodies are handed out one at a time, so the whole program is never held in memory

struct Plugin {
    // ... existing members ...
    void (*analyze)(const FunctionIn&, Diags&) = nullptr;   // once per function definition, may run on several threads
    const char* flags[4] = {};                               // driver flags that switch the plugin on for every file: {"--strict"}
    const char* typed_attributes[16] = {};                   // attributes whose arguments the front end should type
};

}
```

- **`analyze`** runs after the body is typed and before code is generated for it. It reports through the same
  `Diags` as `check`. A function is independent of the others, so it can run in parallel and its result can be
  cached by the hash of the body plus the signatures it calls.
- **`check`** (exists) stays as the whole-program step, for what needs every function: a parameter that is tested
  for null by its own function, lock order, link-time agreement of annotations.
- **`written`** replaces most parse-time hooks. The plugin sees `Index` and explicit `Cast` nodes as the user
  wrote them, and `Asm` as a node.
- **`flags`** answers issue 968: `ftlc --strict` means "run the plugin `safe` on every file and make its
  diagnostics errors".
- **Library knowledge** uses the existing `support_headers`: the plugin ships annotated declarations of libc
  (`malloc` returns `[[safe::owned]]`, and so on).

What the front end must not do for the plugin: decide anything. It keeps what was written and types it. Every
verdict is the plugin's.

## Overlap with what exists

| | FTLC contracts | KRAMPUS (`chadbrewbaker/krampus`) | `--strict` |
|---|---|---|---|
| What it is | C++26 `pre`, `post`, `contract_assert` | plugin: warnings on C, C++ and assembly | Safe C's rules as errors |
| Checked | at run time | compile time, heuristic; `--prove` asks z3 about the assembly | compile time, refuse unless proven |
| Finds | a violated condition when it happens | unbounded copies (`strcpy`), `alloca`, recursion, ignored results (`fclose`), stack misuse in assembly | null, bounds, ownership, lifetimes, type punning, locks |
| Uses of the plugin API | none | `check` with `Decl::calls`; assembly through `__import` | none yet (in the front end) |
| Annotations | the conditions themselves | none | about 60 |
| Sound | yes, for what is written | no, and does not claim it | the goal |

- **With contracts: one shared piece.** Preconditions. See decision 2.
- **With KRAMPUS: almost none in rules, a lot in plumbing.** It is a bug finder over call names; we are a type
  system over annotations. Two of its rules exist on our side as bans (`gets`, `strcpy`-style copies with no
  length). It would gain the most from `analyze`: today it sees a call's callee and argument types but not whether
  the result is used, so it re-reads source text for that.
- **Its `--prove`** works on generated assembly with an SMT solver. Ours works on the typed tree with linear
  facts. They answer different questions (is the machine code bounded, versus does the source follow the rules)
  and can run side by side.

## Moving `--strict` onto it

| Step | What moves | Fork hooks left |
|---|---|---|
| 0 (today) | nothing | 36 |
| 1 | `Node` view over FTLC's `Stmt`/`Expr`, `analyze` hook, `flags`. Null, bounds and ownership walks read `Node` in place of `Expr`. | annotation parsing, bans at parse time |
| 2 | Attributes per pointer level and on statements, typed arguments. `safec.h` maps Clang spellings to `[[safe::x]]`. `strict_ann.cpp` becomes a reader of `Attr`. | bans at parse time |
| 3 | `written` flags, `Asm` node, pragma and attribute lists. Bans read the tree. | none: the fork is a plugin directory |

Gate at every step: `bun strict/suite.ts` gives the same per-line verdicts before and after, and plain builds stay
byte-identical.

Order matters: do it after the two running tracks (ownership, Safe C++) merge, or they are rewritten twice.

## Open questions

1. Namespace: `safe::`? It is short and says what it is; it also claims a common word.
2. Does FTLC want `Node` to be its own `Expr`/`Stmt` (zero cost, but the plugin API then moves whenever the AST
   does) or a stable view (a copy per function, a few percent of parse time)? Recommendation: stable view, built
   only when a plugin with `analyze` is in use.
3. Contracts in C: should FTLC accept `pre(...)` on C functions under a flag, so there is one spelling?
4. Run-time checks: Safe C can insert bounds checks where it cannot prove. `--strict` proves or refuses. With
   contracts in the compiler, "prove or insert a `contract_assert`" becomes possible. Wanted?

## Revision, 2026-12-30: hand over a control-flow graph, as Clang's analyses get

The tree alone is the wrong shape. Three of the four rule families already rebuild control flow by hand: the null and
bounds walks each join states at merges and repeat loops to a fixed point, and ownership lowers every body to its own
graph of loads, stores, calls and joins (`strict_own_lower.cpp`). Clang's thread safety, uninitialized-variable and
lifetime analyses all run on `clang::CFG` for the same reason.

```cpp
struct Element {                 // one step, in the order it is evaluated
    enum class Kind : u8 { Eval, Decl, ScopeEnd, TempEnd, Call, Return };
    Kind kind;
    const Node* node;            // the typed expression or declaration, as in the tree view
};
struct Block {
    Span<const Element> elements;
    const Node* condition;       // null unless the block ends in a branch
    Span<const Block*> next;     // [true, false] for a branch; cases for a switch; one for a jump
    Span<const Block*> prev;
    bool loop_head;
};
struct FunctionIn {
    // ... as above ...
    Span<const Block*> blocks;   // entry first, reverse post-order
};

// The driver every analysis would otherwise write: worklist, join, widening at loop heads.
template <class State> void solve(const FunctionIn&, State entry,
                                  void (*step)(const Element&, State&),
                                  void (*branch)(const Node& condition, bool taken, State&),
                                  bool (*join)(State& into, const State& from));   // true if 'into' changed
```

- **What the graph settles once:** evaluation order, `&&`, `||` and `?:` as edges, `break`, `continue`, `goto`,
  `switch`, calls that do not return, where each scope and each temporary ends.
- **What Clang learned late and this has from the start:** scope ends and temporary ends as elements. Clang added
  `CFGScopeEnd`, `CFGLifetimeEnds` and temporary destructors years after the CFG; lifetime rules need all three.
- **The tree stays reachable** through `Element::node`, because the flat rules ask what the user wrote (a cast, an
  attribute, inline assembly), which a graph does not keep.
- **It is the stable layer.** A small graph of typed steps changes far less often than the front end's tree, and it is
  close to the command language of the Lean model, so the same lowering feeds the checker and the comparison against
  the model.

This answers open question 2: neither FTLC's own tree nor a copy of it, but a graph built per function when an
analysis plugin is in use, with nodes that point back into the tree.
