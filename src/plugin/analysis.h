// MIT License, see LICENSE
// What Plugin::analyze gets: one function body as a control-flow graph of typed
// steps, and the driver that runs an analysis over it. The front end builds the
// graph (front/flow_graph.cpp) only when something asks for it.
//
// Everything is a flat array and an index into it. A step's operands are other
// steps, so an analysis keeps values by step and never walks the tree to find out
// in which order things happen.

#pragma once
#include "front/ast.h"
#include "plugin/plugin.h"

namespace Ftl::Plugin {

inline constexpr u32 no_step = ~0u;

// A handle on what the user wrote: an expression, a statement or a variable of the
// typed tree. Eight bytes and no copy; what it promises is its methods, not the
// tree behind them.
class Node {
    enum Tag : usize { ExprTag = 1, StmtTag = 2, VarTag = 3 };
    usize bits_ = 0;
    template <class T> const T* as(Tag t) const { return (bits_ & 3) == t ? reinterpret_cast<const T*>(bits_ & ~usize{3}) : nullptr; }

   public:
    enum class Kind : u8 {
        None,
        // Expressions. Index is '*(a + i)' that was written 'a[i]'.
        Int, Float, Str, Var, FuncRef, Neg, BitNot, LogNot, Deref, Index, AddrOf,
        Add, Sub, Mul, Div, Rem, Shl, Shr, BitAnd, BitOr, BitXor, Eq, Ne, Lt, Le, Gt, Ge, LogAnd, LogOr,
        Assign, Cond, Call, Cast, Comma, Member, PreInc, PostInc, Asm, Builtin, InitList, StmtExpr,
        // Statements.
        Block, Expr, Decl, If, While, DoWhile, For, Return, Break, Continue, Switch, Case, Empty, Try, Goto, Label,
    };
    Node() = default;
    Node(const Ftl::Expr* e) : bits_(e ? reinterpret_cast<usize>(e) | ExprTag : 0) {}
    Node(const Ftl::Stmt* s) : bits_(s ? reinterpret_cast<usize>(s) | StmtTag : 0) {}
    Node(const Ftl::Var* v) : bits_(v ? reinterpret_cast<usize>(v) | VarTag : 0) {}
    explicit operator bool() const { return bits_ != 0; }
    bool operator==(const Node&) const = default;

    // The tree itself, for code inside the front end. A plugin that needs it is a gap in this class.
    const Ftl::Expr* expr() const { return as<Ftl::Expr>(ExprTag); }
    const Ftl::Stmt* stmt() const { return as<Ftl::Stmt>(StmtTag); }
    // The variable a Var or a Decl names, or the one this is.
    const Ftl::Var* var() const {
        if (const Ftl::Expr* e = expr()) return e->kind == ExprKind::Var ? e->var : nullptr;
        if (const Ftl::Stmt* s = stmt()) return s->kind == StmtKind::Decl ? s->var : nullptr;
        return as<Ftl::Var>(VarTag);
    }
    const Ftl::Func* callee() const {
        const Ftl::Expr* e = expr();
        return e && (e->kind == ExprKind::Call || e->kind == ExprKind::FuncRef) ? e->fn : nullptr;
    }
    StringView name() const { // of the variable or the function; empty for anything else
        const Ftl::Var* v = var();
        const Ftl::Func* f = v ? nullptr : callee();
        return v ? interner().name(v->name) : f ? interner().name(f->name) : StringView();
    }
    const Ftl::Type* type() const {
        if (const Ftl::Expr* e = expr()) return e->ty;
        const Ftl::Var* v = var();
        return v ? v->ty : nullptr;
    }
    i64 value() const { return expr() ? expr()->ival : 0; } // Int; Member: the field's offset in bytes
    SrcLoc loc() const { return expr() ? expr()->loc : stmt() ? stmt()->loc : var() ? var()->loc : SrcLoc{}; }
    Pos pos() const { return pos(loc()); }
    static Pos pos(SrcLoc at);
    Kind kind() const;
    // False for what the front end added: an implicit conversion, a temporary, the
    // '== 0' that '!p' became, a destructor call.
    bool written() const;
};

struct Element {
    // The operands of each kind are in the brackets, always in this order; the
    // order they ran in is the order of the elements.
    enum class Kind : u8 {
        Value,    // [operands] a constant, arithmetic, a comparison, a cast, '&place', ... A StmtExpr is its last value on
                  // the way out of its scope, which ends right after
        Place,    // names an object and reads nothing: a variable [], a member [place], '*p' [value]
        Load,     // [place] reads it. An array or a struct is read as a whole
        Store,    // [place, value]; its own value is what was stored
        Update,   // [place] '++' and '--'
        Init,     // [place, leaves...] a braced list written into the place: every expression in it that is not
                  // itself a list, in order. The place may be a Decl, or no_step for a list nobody names
        Call,     // [arguments...]
        Take,     // [place] a move out that leaves null ('_Take(p)')
        Choose,   // [value or no_step, merge] this path settles the value of the Merge step 'merge', to the operand's
                  // value or, for '&&' and '||', to 'arm'
        Merge,    // [] where the paths of '&&', '||' or '?:' meet: the value they settled
        ScopeStart, // [] a scope is entered: 'locals' are the variables declared in it, in order. In C they live from here,
                  // even where a jump passes their Decl. The variables of braces that begin with a label or a case start
                  // with the scope around them, since a jump passes this too. A path that jumps further in shows no start
        Decl,     // [] the declaration of a local is reached; its initializer follows as a Store or Init
        ScopeEnd, // [] 'locals' end here, in this order
        TempEnd,  // [] 'locals' are temporaries of the full expression that ends here
        Return,   // [value or no_step] every scope has ended
    };
    Kind kind;
    u8 arm = 0;               // Choose: '&&' and '||': the value; '?:': 0 for the first arm, 1 for the second
    bool used : 1 = false;    // it is the operand of exactly one later step, or a block's condition
    bool written : 1 = false; // see Node::written; false too for a Return at the closing brace
    u32 first = 0, count = 0; // in FunctionIn::operands, or in locals for ScopeStart, ScopeEnd and TempEnd
    u32 stmt = no_step;       // in FunctionIn::stmts: the innermost statement this is part of
    Node node;
};

struct Edge {
    enum class Kind : u8 {
        Jump,
        True, False,   // of the block's condition
        Case, Default, // of the block's condition; a switch with no default has a Default edge past it
        Unwind,        // the call that ends the block throws
    };
    u32 from, to;
    Kind kind = Kind::Jump;
    Node label; // Case, Default: the label
    // The first statement that jumps on this way ('break', 'goto', the loop that goes round, the label fallen into), for
    // an analysis that reports where paths meet. In 'if (x) break;' the True edge has it. None at the end of an arm.
    Node by;
    bool unnamed = false; // Default: the cases name every value of the enum, so only a number with no name goes this way
};

// The scopes of the source, outermost first. A variable may point to one of a scope around its own.
struct Scope {
    u32 up = no_step;         // in FunctionIn::scopes
    u32 first = 0, count = 0; // in locals: the variables declared in it
    u32 value = no_step;      // of a '({ ... })': the element that is its value, in the scope around it
};

struct Block {
    u32 first = 0, count = 0;     // elements
    u32 condition = no_step;      // the element the block's edges test
    u32 next = 0, nexts = 0;      // in FunctionIn::edges. [True, False] for a branch; none after a call that does not
                                  // return, a return, or a throw that leaves the function
    u32 prev = 0, prevs = 0;      // in FunctionIn::into: indices of the edges that arrive, from reachable blocks only
    bool loop_head = false;       // an edge arrives from a block that comes later in the order
    bool reachable = true;        // blocks nothing reaches come last; solve skips them unless the analysis has unreached()
};

class Annotations;

struct FunctionIn {
    const Ftl::Func* fn = nullptr; // null for the initializer of a global
    Node body;
    // Entry first, then reverse post-order: a block comes after everything that reaches it except around a loop.
    Span<const Block> blocks;
    Span<const Element> elements; // a block's are contiguous
    Span<const u32> operands;
    Span<const Edge> edges;
    Span<const u32> into;
    Span<const Ftl::Var* const> locals;
    Span<const Ftl::Stmt* const> stmts;
    Span<const Scope> scopes;
    // Interim: --strict's annotations as the front end recorded them. Goes away once
    // attributes on pointer levels and statements reach a plugin.
    Annotations* annotations = nullptr;

    StringView name() const { return fn ? interner().name(fn->name) : StringView(); }
    Span<const u32> operands_of(const Element& e) const { return operands.subspan(e.first, e.count); }
    Span<const Ftl::Var* const> locals_of(const Element& e) const { return locals.subspan(e.first, e.count); }
    Span<const Edge> next(const Block& b) const { return edges.subspan(b.next, b.nexts); }
};

// Prints the graph (--flow-dump).
void dump(const FunctionIn& f, FILE* to);

// The values of steps whose user has not run yet. They belong to the state, not to
// the analysis: 'f(p, c ? a : b)' reads p in one block and calls in another.
template <class V>
struct Pending {
    Vec<Pair<u32, V>> all; // by step
    auto at(u32 step) {
        return std::lower_bound(all.begin(), all.end(), step, [](const Pair<u32, V>& x, u32 s) { return x.first < s; });
    }
    void set(u32 step, V v) {
        const auto i = at(step);
        if (i != all.end() && i->first == step) i->second = std::move(v);
        else all.insert(i, {step, std::move(v)});
    }
    V* get(u32 step) {
        const auto i = at(step);
        return i != all.end() && i->first == step ? &i->second : nullptr;
    }
    V take(u32 step) {
        const auto i = at(step);
        if (i == all.end() || i->first != step) return {};
        V v = std::move(i->second);
        return all.erase(i), v;
    }
    // All of them at once, for a list of many thousands.
    Vec<V> take(Span<const u32> steps) {
        Vec<V> r;
        r.reserve(steps.size());
        Vec<u32> gone;
        for (u32 s : steps) {
            V* v = get(s);
            r.push_back(v ? std::move(*v) : V());
            gone.push_back(s);
        }
        std::sort(gone.begin(), gone.end());
        std::erase_if(all, [&](const auto& x) { return std::binary_search(gone.begin(), gone.end(), x.first); });
        return r;
    }
    bool operator==(const Pending&) const = default;
};

// Runs a forward analysis to its fixed point. A provides:
//   using State                                          copied where a block has several ways out
//   void step(u32 element, State&, bool settled)         settled: the last visit, the one to report from
//   bool branch(const Block&, const Edge&, State&)       before an edge that tests a condition; false: never taken
//   bool join(State& into, State&& from, const Edge&, bool settled)
//                                                        'from' arrives where 'into' is already: true if 'into' changed;
//                                                        what it says counts only at a loop head
//   constexpr bool in_order                              optional, true: a step depends on nothing but its State, so one
//                                                        pass settles everything
//   State unreached()                                    optional: what blocks that nothing reaches start with; they
//                                                        run once, settled, and nothing of them gets to the others
// What a loop head holds only ever loses facts, so this ends if join does its part;
// the result is false if it did not within the limit, or if a loop that had settled
// changes in the last pass: then what was reported rests on the wrong facts.
//
// Blocks run in order, so all forward edges have arrived before a block runs. A block
// that changes a loop head before it goes back there, so a loop settles before what
// follows it runs; the pass after that is the one to report from. A body with no loop
// takes one.
template <class A>
bool solve(const FunctionIn& f, typename A::State entry, A& a, int limit = 1000) {
    using State = typename A::State;
    const u32 n = u32(f.blocks.size());
    Vec<u32> loops(n + 1); // around each block, first as where they begin and end
    bool last = true, late = false;
    // A graph may leave out blocks nothing reaches, and still list their edges.
    auto each = [&](auto&& of) {
        for (const Block& b : f.blocks)
            for (u32 k = b.next; k < b.next + b.nexts; ++k) of(k, f.edges[k], b.reachable);
    };
    each([&](u32, const Edge& e, bool reachable) {
        if (e.to <= e.from && reachable) last = false, ++loops[e.to], --loops[e.from + 1];
    });
    for (u32 i = 0; i < n; ++i) loops[i + 1] += loops[i];
    Vec<u32> first(n + 2), into(f.edges.size()); // the edges that arrive at each block
    each([&](u32, const Edge& e, bool) { ++first[e.to + 2]; });
    for (u32 i = 0; i < n; ++i) first[i + 2] += first[i + 1];
    each([&](u32 k, const Edge& e, bool) { into[first[e.to + 1]++] = k; });
    // A loop head joins what arrives with what it holds. For any other block an edge keeps what it brought until the
    // block runs, so that when a loop runs again nothing is left of the round before.
    Vec<State> in(n), along(f.edges.size());
    Vec<u8> live(n), taken(f.edges.size());
    Vec<int> rounds(n);
    u32 again = n; // the first loop head that changed behind the block that runs
    auto arrive = [&](const Edge& e, State&& s) {
        bool changed = !live[e.to];
        if (changed) live[e.to] = 1, in[e.to] = std::move(s);
        else changed = a.join(in[e.to], std::move(s), e, last);
        if (!f.blocks[e.to].loop_head || !changed) return;
        if (e.to <= e.from) again = min(again, e.to);
        late |= last;
    };
    auto run = [&](u32 i) {
        const Block& b = f.blocks[i];
        const bool once = last || !loops[i];
        if (!b.reachable) {
            if constexpr (requires { a.unreached(); }) {
                if (!live[i]) live[i] = 1, in[i] = a.unreached();
            }
        } else if (!b.loop_head && i) {
            live[i] = 0;
            for (u32 k = first[i]; k < first[i + 1]; ++k)
                if (const u32 e = into[k]; taken[e]) arrive(f.edges[e], once ? std::move(along[e]) : State(along[e]));
        }
        for (u32 k = b.next; k < b.next + b.nexts; ++k) taken[k] = 0;
        if (!live[i]) return;
        State s = b.loop_head || !i ? State(in[i]) : std::move(in[i]);
        for (u32 e = b.first; e < b.first + b.count; ++e) a.step(e, s, last);
        for (u32 k = b.next; k < b.next + b.nexts; ++k) {
            const Edge& e = f.edges[k];
            if (!b.reachable && (f.blocks[e.to].reachable || e.to <= i)) continue;
            State out = k + 1 < b.next + b.nexts ? State(s) : std::move(s);
            if (b.condition != no_step && e.kind != Edge::Kind::Jump && e.kind != Edge::Kind::Unwind && !a.branch(b, e, out)) continue;
            if (b.reachable && !f.blocks[e.to].loop_head) taken[k] = 1, along[k] = std::move(out);
            else arrive(e, std::move(out));
        }
    };
    live[0] = 1, in[0] = std::move(entry);
    // The analysis may have learned of new places on the way, so this ends with a pass that changes nothing.
    for (bool changed = !last; changed;) {
        changed = false;
        constexpr bool in_order = requires { requires A::in_order; };
        for (u32 i = 0; i < n && f.blocks[i].reachable; ++i) {
            again = n, run(i);
            if (again == n) continue;
            if (++rounds[again] > limit) return false;
            i = again - 1, changed = !in_order;
        }
    }
    last = true;
    for (u32 i = 0; i < n; ++i) run(i);
    return !late;
}

}
