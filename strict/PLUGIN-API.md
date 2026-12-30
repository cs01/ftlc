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

## Step 1 as built, 2026-12-30

The graph, the driver, `analyze` and `flags` exist, and the null rules run on them. Code: `src/plugin/analysis.h`
(what a plugin sees), `src/front/flow_graph.cpp` (the lowering). `--flow-dump` prints the graph.
`strict/tests/flow/*.expect` say what it is for 111 functions, and `strict/tests/plugins/locks.cpp` is an analysis
that uses only the public types.

### What the sketch got wrong

| Sketch | Built | Why |
|---|---|---|
| `Element { Eval, Decl, ScopeEnd, TempEnd, Call, Return }` over whole expressions | one element for each read, store, call and operation, with its operands as indices of earlier elements | with whole expressions every analysis still walks the tree inside an element, so it still decides evaluation order |
| values found through `Node` | values belong to an element | the parser uses one node twice (`p[i++] += 2` reads and writes through the same nodes), so a node is not a value |
| `&&`, `\|\|` and `?:` as edges | edges, and also `Choose` and `Merge` elements | `ok = p && q` needs the value after the paths meet |
| no word about values read in one block and used in another | `Pending<V>` in the state | `f(p, c ? 1 : 2)` reads `p` before a branch and calls after it. Kept in the state, such a value is joined and invalidated like everything else |
| `next`, `prev`: spans of pointers | `Edge { from, to, kind, label }` in one flat array, `into` for the way back | a case edge needs its label, an exception edge its kind, and a block may have two edges to the same place |
| `branch(condition, taken, state)` returns nothing | returns false if the edge is never taken | a null check of a constant, or of a value one arm has settled |
| `solve` with three function pointers | a template over a struct with `step`, `branch`, `join` | an analysis has tables of its own, and the loop then has no indirect calls |
| nothing about when to report | `step(..., settled)` | errors may come only from the last visit, when the loops have settled |
| worklist | sweeps in reverse post-order; only loop heads keep a state | a body with no loop is visited once |
| `Node` is a struct with kids, a copy of the tree | `Node` is an 8-byte handle with methods | nothing to build per node, and the tree behind it can change |
| `decl`, `params`, `pre`, `post`, `contract_semantic`, `program` in `FunctionIn` | `fn` and `annotations` | they need step 2 (attributes) first |

### What the graph does not show

- **Exceptions** have edges only inside a `try`. Outside, a `throw` ends its path (with the destructors it runs),
  and other calls have no edge out of the function.
- **C++ destructors** are the calls the parser wrote into the tree, marked not `written`. An explicit `p->~T()` looks
  the same. The hidden steps of `catch` are there too, as reads and stores of `__ftl_exc_*`.
- **Temporaries** end where their last full expression does, or with the scope if a reference was bound to them. A
  destructor run at the end of a condition is shown before the branch.
- **Arguments** run left to right. FTLC does so on arm64; on x86-64 it may run them right to left.
- **A cast to the same type** is dropped by the parser. Only C-style casts are marked `written`; `static_cast` and
  the other named ones are not yet.
- **A backward `goto` past a declaration** in the same scope shows no scope end; the `Decl` that follows starts the
  variable again.
- **Constant conditions** are not steps: `if (0)` has no edge, and its arm is unreachable.

### What the null rules showed

They run in the compiler, not as a registered plugin, through the same `FunctionIn` and `Diags`. The gates use
`build/ftlc`, which has no plugins, and null has three entry points that are not function bodies: initializers of
globals (now a graph of one block), braced lists, and the check at the end of the file.

- Every verdict in the suites is the same.
- The old walk had a hole: in `f(&p, p)`, with a second parameter that is `_Nonnull`, it marked `p` nonnull after the
  call had stored a new value in it. The port refuses the read that follows (`strict/tests/null/settle.c`).
- The right side of an assignment runs before the left, as FTLC runs it. The old walk had it the other way round, so
  two errors on one line can come in another order.

### What step 2 needs

- `Annotations` in `FunctionIn` is the interim part. Null asks it for: the annotations of a variable, a field, a
  function's result and parameters, and a cast; whether a statement is `__unsafe`; whether a braced list spells
  null. With attributes for each pointer level and on statements, all but the last become attribute reads.
- Two tables go across functions: which parameters a body takes null in, and arguments that wait for a body later
  in the file. That is a result `analyze` returns for each function and `check` reads at the end. There is no way to
  pass one yet.
- `Node` needs fields (member name, record), parameter and pointer types, and the text of an expression for messages.
  `strict_null.cpp` still reads the tree for these through `Node::expr()`.

## Step 2, first half: ownership on the graph, 2026-12-30

Ownership, lifetimes, locks and threads now read the same graph as the null rules and run through `solve`. Their own
blocks, branches, scope stack and solver loop are gone. What is left of the lowering
(`src/front/strict_own_lower.cpp`) is an adapter: it turns elements into ownership's steps, once for each function,
because the rules run at the end of the file, after the tree and the graph of a body are gone. `OwnBody` keeps the
shared blocks and edges, with each block's range pointing at its own steps, and hands them to `solve` as a
`FunctionIn`.

### What the API gained

| Added | Why |
|---|---|
| `ScopeStart` element, with the scope's locals | a lifetime begins at the top of the scope, not at the `Decl`: `goto` can enter below it, and a `switch` body can skip it |
| `Scope { up, first, count, value }`, `FunctionIn::scopes` | "does `q` outlive `a`" is a question about the scope tree, not about one path |
| `Scope::value`: the element that is the value of a `({ ... })` | the value leaves the scope it was made in, so it is checked against the scope around it |
| `Edge::by`, the first statement that jumps on this way | a lock still held at a `break` or `goto` can be reported there, not where the paths meet. A block that only jumps on is skipped, so in `if (x) break;` it is the `true` edge that has it, and a case edge needs its label as well |
| `join(into, from, edge, settled)` | the message names the branch that differs, and a join that must be refused is reported in the last sweep only |
| `solve` returns false if a loop head still changes in the last sweep | a join that depends on order would otherwise pass without a word. Ownership and null refuse the function (`strict/tests/plugins/unsettled.cpp`) |
| a body whose first block is a loop head joins what it started with once | it was joined again in every sweep, through an edge that does not exist |

### What stayed in ownership, and why

- **Struct values.** The graph shows a struct copy as one element with its type. Which fields are owners is
  ownership's question, so it expands the members. A struct temporary that is written once and read once is passed on
  without a place of its own.
- **`Choose` and `Merge`** become a phi for a pointer and a shared place for a struct.
- **Splitting paths** (`own_split`) copies blocks of `OwnBody`. No other family needs it yet.
- **Pool results.** The rule asks what every `return` gives back, so it needs all of them visited before it can
  report. It runs `solve` once with reports off. This is the general case of an analysis with a question about the
  whole body; if a second one appears, `solve` should offer a `finish(states)` call instead.

### What the old lowering got wrong

Each has a test in `strict/tests/own/values.c`.

| Old verdict | Program |
|---|---|
| accepted, a double free | `*s = (struct owner){0, q}` with a borrow `q`: the fields behind a pointer were written with the pointer's type |
| accepted, a dangling pointer | `{ again:; int a; q = &a; ... }`: a block that starts with a label opened no scope |
| refused | `&s` of a struct parameter, and `__int128` parameters: a parameter that arrives by reference had no origin |
| refused | `*s = (struct owner){0, q}` with an owner `q`: the owner was never seen to move |

One thing moved that no test suite shows. When two paths disagree about a lock, the error is at the one that arrives
second. The old worklist took the last arm first, and the graph runs in source order, so the same refusal can be at
the other arm.

Both versions still accept an owner in an unnamed struct that is thrown away: `(void)(struct owner){0, malloc(4)}`.
That is a leak, not a use of freed memory.

### What bounds needs next

`strict_bounds.cpp` still walks the tree, with `loop`, `arrive`, `split` and lists for `break` and `continue`.

1. **Widening once for each head and sweep.** `loop` joins everything that comes back (the end of the body and each
   `continue`) and widens the sum once. `solve` calls `join` for each edge, so a loop with a `continue` would widen
   twice and lose limits it keeps now. `solve` should collect what arrives at a head and call `widen(old, arrived)`
   once. Null and ownership can leave it out: their states only have finitely many steps down.
2. **When it settles.** `loop` settles an inner loop in each round of the outer one; `solve` sweeps the whole body.
   Widening is not monotone, so the limits found can differ. This is the likely source of changed verdicts: port it
   behind a comparison of all messages (`strict/diff-base.sh`).
3. **Giving up without refusing.** After 60 rounds `loop` drops every fact, which is always right. `solve` returns
   false. `widen` needs the number of the sweep, so that it can do the same.
4. **The end of a full expression.** `sweep()` forgets the values of finished expressions, and the size of the state
   depends on it. The graph marks such an end only where a temporary dies.
5. **Names for values.** `visits` counts how often a round has met an `Expr`, to tell two reads through one node
   apart. An element's index does that already.
6. **Annotations with expressions** (`__counted_by(n)`): the count is a tree over fields and parameters, evaluated in
   the state of the call. It stays the family's own, as in the null rules' use of `Annotations`.

The C++ rules (`strict_cxx_flow.cpp`) have a third solver. Its `loop` stops after 6 rounds whether or not the state
has settled, and says nothing. It should come before bounds: `solve` reports a loop that does not settle.
