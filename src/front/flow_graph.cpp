// MIT License, see LICENSE
// Lowers one typed body to the control-flow graph of plugin/analysis.h. This is
// the one place that knows in which order FTLC evaluates things; ir/lower.cpp is
// what it has to agree with.

#include "front/parser_impl.h"
#include "plugin/analysis.h"

namespace Ftl {

bool flow_dump = false;

// A call that ends its path. The table's names count only where the function is
// the library's own: a program may define its own 'abort'.
static bool never_returns(const Func* f) {
    if (f->attrs & FnAttr::NoReturn) return true;
    StringView n = interner().name(f->name);
    return Libc::has(n, Libc::Ends) && (f->runtime || n.starts_with("__builtin_"));
}

static bool flow_destroys(const Func* f) {
    return f && f->cls && f->cls->is_struct() && f->cls->sd && (f == f->cls->sd->dtor || f == f->cls->sd->full_dtor);
}

// An array or a function used as a pointer, with no '&' in the source.
static bool flow_decays(const Expr* e) {
    const Type* t = e->a->ty;
    return (t->kind == TypeKind::Array && e->ty->is_ptr() && e->ty->base->kind != TypeKind::Array) || t->kind == TypeKind::Func;
}

namespace Plugin {

Pos Node::pos(SrcLoc at) {
    Pos r;
    if (!at.line) return r;
    r.loc_line = r.line = at.line, r.col = at.col;
    const char* file = nullptr;
    if (u32 line = 0; diag_line_file(at.line, &file, &line)) r.line = line, r.file = file ? StringView(file) : StringView();
    return r;
}

Node::Kind Node::kind() const {
    if (const Ftl::Stmt* s = stmt()) {
        static constexpr Kind of[] = {Kind::Block, Kind::Expr, Kind::Decl, Kind::If, Kind::While, Kind::DoWhile, Kind::For, Kind::Return,
                                      Kind::Break, Kind::Continue, Kind::Switch, Kind::Case, Kind::Empty, Kind::Try, Kind::Goto, Kind::Label};
        static_assert(std::size(of) == usize(StmtKind::Label) + 1);
        return of[usize(s->kind)];
    }
    if (as<Ftl::Var>(VarTag)) return Kind::Var;
    const Ftl::Expr* e = expr();
    if (!e) return Kind::None;
    if (e->kind == ExprKind::Deref) return e->spelled ? Kind::Index : Kind::Deref;
    if (e->kind == ExprKind::Syscall) {
        const AsmOp op = asm_kind(e);
        return op == AsmOp::AsmStmt || op == AsmOp::Blob || op == AsmOp::NakedBlob ? Kind::Asm : Kind::Builtin;
    }
    static constexpr Kind of[] = {
        Kind::Int, Kind::Float, Kind::Str, Kind::Var, Kind::FuncRef, Kind::Neg, Kind::BitNot, Kind::LogNot, Kind::Deref, Kind::AddrOf,
        Kind::Add, Kind::Sub, Kind::Mul, Kind::Div, Kind::Rem, Kind::Shl, Kind::Shr, Kind::BitAnd, Kind::BitOr, Kind::BitXor,
        Kind::Eq, Kind::Ne, Kind::Lt, Kind::Le, Kind::Gt, Kind::Ge, Kind::LogAnd, Kind::LogOr,
        Kind::Assign, Kind::Cond, Kind::Call, Kind::Cast, Kind::Comma, Kind::Member, Kind::PreInc, Kind::PostInc,
        Kind::Builtin, Kind::Builtin, Kind::Builtin, Kind::Builtin, Kind::InitList, Kind::InitList, Kind::StmtExpr, Kind::Builtin};
    static_assert(std::size(of) == usize(ExprKind::Ovf) + 1);
    return of[usize(e->kind)];
}

bool Node::written() const {
    if (const Ftl::Expr* e = expr()) {
        // What the parser makes up has no place in the source, or takes over its operand's.
        if (!e->loc.line) return false;
        switch (e->kind) {
            case ExprKind::Cast: return e->spelled;
            case ExprKind::AddrOf: return !flow_decays(e);
            case ExprKind::Var: return !e->var->is_temp && interner().name(e->var->name) != "__ret";
            // A reference, or a struct parameter, which arrives as the address of a copy.
            case ExprKind::Deref: return e->a->ty->kind != TypeKind::Ref;
            case ExprKind::Call: return !flow_destroys(e->fn);
            default: return true;
        }
    }
    if (const Ftl::Var* v = as<Ftl::Var>(VarTag)) return !v->is_temp;
    return bits_ != 0;
}

// Interim: the only way from an analysis to what --strict recorded about annotations.
class Annotations {
    Parser& p_;

   public:
    explicit Annotations(Parser& p) : p_(p) {}
    const StrictDecl* of(const Ftl::Var* v) const { return p_.strict_ann(v); }
    const StrictDecl* of(const Ftl::Func* f) const { return p_.strict_ann(f); }
    const StrictDecl* of(const StructDef* sd, const Ftl::Field& f) const { return p_.strict_ann(sd, f); }
    const StrictType* result(const Ftl::Func* f) const { return p_.strict_return(f); }
    const StrictType* param(const Ftl::Func* f, usize i) const { return p_.strict_param(f, i); }
    const StrictDecl* cast(const Ftl::Expr* e) const { return p_.strict_cast_ann(e); }
    bool forged(const Ftl::Expr* e) const { return p_.strict_forge(e); }
    // '__unsafe' code says what this points to.
    bool vouched(const Ftl::Expr* e) const {
        const StrictNote* n = p_.strict_forge(e);
        return n && (n->kind == Ann::ForgeSingle || n->kind == Ann::ForgeBidi || n->kind == Ann::ForgeTerminated);
    }
    bool trusted(const Ftl::Stmt* s) const { return p_.strict_in_unsafe(s); }
    // A braced list in which nobody wrote a null pointer.
    bool plain_zeros(const Ftl::Expr* list) const { return p_.strict_.zero_lists.contains(list); }
    // A pointer to a function is a number in the tree.
    const Ftl::Func* function_of(i64 id) const { return p_.func_of_id(id); }
    StrictTables& tables() const { return p_.strict_; }
};

}

struct FlowGraph {
    Vec<Plugin::Block> blocks;
    Vec<Plugin::Element> elements;
    Vec<u32> operands, into;
    Vec<Plugin::Edge> edges;
    Vec<const Var*> locals;
    Vec<const Stmt*> stmts;
    Vec<Plugin::Scope> scopes;

    Plugin::FunctionIn view(const Func* fn, Plugin::Node body, Plugin::Annotations* notes) const {
        return {fn, body, blocks, elements, operands, edges, into, locals, stmts, scopes, notes};
    }
};

// Whether a switch has a case for every value of its enum.
bool Parser::covers_enum(const Stmt* s) const {
    // C's enums are integer types that the table knows; an integer promotion hides either kind.
    const auto values = [&](const Type* t) {
        while (t->kind == TypeKind::Ref) t = t->base;
        const auto* all = enum_scope(t);
        return all || !t->unq ? all : enum_scope(t->unq);
    };
    const Expr* e = s->expr;
    while (e->kind == ExprKind::Cast && e->a && !values(e->ty)) e = e->a;
    const auto* all = values(e->ty);
    return all && !all->empty() && std::ranges::all_of(*all, [&](auto& v) {
        return std::ranges::any_of(s->list(), [&](const Stmt* c) { return v.second >= c->case_value && v.second <= c->case_hi(); });
    });
}

// How control gets to a body's closing brace, a branch on a constant going one way.
Parser::ReachesEnd Parser::reaches_end(const FlowGraph& g) const {
    if (g.blocks.empty()) return ReachesEnd::Never;
    Vec<u8> seen(g.blocks.size(), 0); // 1: only by an unnamed value, 2: otherwise
    Vec<u32> work{0};
    seen[0] = 2;
    auto at_end = ReachesEnd::Never;
    while (!work.empty()) {
        const u32 i = work.back();
        work.pop_back();
        const Plugin::Block& b = g.blocks[i];
        if (b.count)
            if (const Plugin::Element& last = g.elements[b.first + b.count - 1]; last.kind == Plugin::Element::Kind::Return && !last.node)
                at_end = max(at_end, seen[i] == 2 ? ReachesEnd::Yes : ReachesEnd::Unnamed);
        const Expr* c = b.condition == Plugin::no_step ? nullptr : g.elements[b.condition].node.expr();
        const bool constant = c && c->kind == ExprKind::Int;
        for (u32 k = b.next; k < b.next + b.nexts; ++k) {
            const Plugin::Edge& e = g.edges[k];
            if (constant && e.kind == (c->ival ? Plugin::Edge::Kind::False : Plugin::Edge::Kind::True)) continue;
            const u8 way = e.unnamed ? 1 : seen[i];
            if (seen[e.to] < way) seen[e.to] = way, work.push_back(e.to);
        }
    }
    return at_end;
}

struct Parser::FlowBuilder {
    using Element = Plugin::Element;
    using EK = Element::Kind;
    using Edge = Plugin::Edge;
    using Node = Plugin::Node;
    static constexpr u32 none = Plugin::no_step;

    Parser& p;
    const Func* f;
    FlowGraph& g;

    // Only '!', '&&', '||' and casts to bool are seen through, as Safe C does; '(p != 0) == 1' and '?:' stay values.
    bool as_written = false;
    // The two ways out of a '&&' or '||' meet again before anything is decided by it, as in Safe C's ownership check:
    // what an operand says of a pointer holds in the operands after it, not in the branches.
    bool whole_tests = false;

    // As built: steps of all blocks mixed, put in order by finish().
    Vec<Element> steps;
    Vec<u32> step_block;
    Vec<u32> condition; // by block
    Vec<Edge> edges;
    Vec<const Var*> locals;
    u32 cur = 0;
    u32 in_stmt = none;

    struct Scope {
        u32 id;
        Vec<const Var*> vars;
        u32 start = none;  // its ScopeStart
        usize starts_with; // the open scope whose start its variables have: itself, or one around it that no jump into this one passes
        Vec<const Var*> starts;
    };
    Vec<Scope> scopes;
    struct Target {
        u32 block;
        usize depth; // scopes that stay open on the way there
    };
    Vec<Target> breaks, continues, handlers;
    struct Switch {
        u32 head;
        bool has_default;
    };
    Vec<Switch> switches;
    const Stmt* switch_body = nullptr;
    struct Label {
        u32 block, scope;
    };
    UnorderedMap<i64, Label> labels;
    // A jump forward leaves scopes that are known only once its label is.
    struct Jump {
        i64 label;
        Vec<Pair<u32, Vec<const Var*>>> open; // innermost first
        u32 block;
        bool computed;
        const Stmt* by;
    };
    Vec<Jump> jumps;

    // Temporaries of the full expression being built. One that a later full expression
    // names too has the scope's lifetime (a reference was bound to it, or the parser
    // carries a value from one statement to the next), unless all that expression does
    // is run its destructor: then it ends there.
    Vec<const Var*> temps;
    UnorderedSet<const Var*> declared, kept, late;
    UnorderedMap<const Var*, u32> temp_home;
    UnorderedMap<u32, u32> ends_of; // the full expression each TempEnd closes
    const Var* destroyed = nullptr;
    u32 full_id = 0, full_last = 0;

    // ---- Building

    u32 block() { return condition.push_back(none), u32(condition.size() - 1); }
    u32 add(EK kind, Node node, std::initializer_list<u32> in = {}) { return add(kind, node, in.begin(), in.size()); }
    u32 add(EK kind, Node node, const u32* in, usize n) {
        Element e{.kind = kind, .written = node.written(), .first = u32(g.operands.size()), .count = u32(n), .stmt = in_stmt, .node = node};
        for (usize i = 0; i < n; ++i) {
            g.operands.push_back(in[i]);
            if (in[i] != none && !(kind == EK::Choose && i == 1)) steps[in[i]].used = true;
        }
        steps.push_back(e), step_block.push_back(cur);
        return u32(steps.size() - 1);
    }
    u32 add_locals(EK kind, const Vec<const Var*>& vars) {
        const u32 at = add(kind, Node());
        steps[at].first = u32(locals.size()), steps[at].count = u32(vars.size());
        locals.insert(locals.end(), vars.rbegin(), vars.rend());
        return at;
    }
    static bool lists_locals(EK k) { return k == EK::ScopeStart || k == EK::ScopeEnd || k == EK::TempEnd; }
    void edge(u32 to, Edge::Kind kind = Edge::Kind::Jump, Node label = {}) { edges.push_back({cur, to, kind, kind == Edge::Kind::Jump ? Node{} : label, kind == Edge::Kind::Jump ? label : Node{}}); }
    // What follows a jump is unreachable unless something names the new block.
    void jump(u32 to, Node by = {}) { edge(to, Edge::Kind::Jump, by), cur = block(); }

    // ---- Scopes

    void open(bool jumped_into = false) {
        const usize at = scopes.size();
        const u32 id = u32(g.scopes.size());
        g.scopes.push_back({scopes.empty() ? none : scopes.back().id});
        scopes.push_back({id, {}, add(EK::ScopeStart, Node()), jumped_into && at ? scopes[at - 1].starts_with : at, {}});
    }
    void leave(usize depth) {
        for (usize i = scopes.size(); i-- > depth;)
            if (!scopes[i].vars.empty()) add_locals(EK::ScopeEnd, scopes[i].vars);
    }
    void close() {
        leave(scopes.size() - 1);
        const Scope& s = scopes.back();
        steps[s.start].first = u32(locals.size()), steps[s.start].count = u32(s.starts.size());
        locals.insert(locals.end(), s.starts.begin(), s.starts.end());
        Plugin::Scope& out = g.scopes[s.id];
        out.first = u32(locals.size());
        for (const Var* v : s.vars)
            if (declared.contains(v)) locals.push_back(v), ++out.count;
        scopes.pop_back();
    }
    void declare(const Var* v) {
        if (v->global || !declared.insert(v).second) return;
        scopes.back().vars.push_back(v);
        scopes[scopes.back().starts_with].starts.push_back(v);
    }
    void name_temp(const Var* v) {
        if (!v->is_temp || v->global || declared.contains(v)) return;
        auto [it, fresh] = temp_home.try_emplace(v, full_id);
        if (!fresh && it->second != full_id) {
            if (v != destroyed) kept.insert(v);
            else if (late.insert(v), !contains(temps, v)) temps.push_back(v);
        }
        if (fresh) temps.push_back(v), scopes.back().vars.push_back(v);
    }

    // ---- Expressions

    static const Expr* bare(const Expr* e) {
        while (e->kind == ExprKind::Cast) e = e->a;
        return e;
    }
    static bool zero(const Expr* e) { return bare(e)->kind == ExprKind::Int && !bare(e)->ival; }
    static bool expects(const Expr* e) {
        if (e->kind != ExprKind::Call || !e->fn || e->args().empty() || !Builtin::first(interner().name(e->fn->name))) return false;
        for (usize i = 1; i < e->args().size(); ++i)
            if (const ExprKind k = bare(e->args()[i])->kind; k != ExprKind::Int && k != ExprKind::Float) return false;
        return true;
    }
    // What is left of a condition without the wrappers that keep its truth value or turn it round.
    const Expr* truth(const Expr* e, bool& flip) const {
        for (;;) {
            if (e->kind == ExprKind::LogNot) e = e->a, flip = !flip;
            else if (as_written && ((e->kind == ExprKind::Eq && !e->spelled) || e->kind == ExprKind::Ne
                                    || (e->kind == ExprKind::Cast && e->spelled && e->ty->kind != TypeKind::Bool))) return e;
            else if ((e->kind == ExprKind::Eq || e->kind == ExprKind::Ne) && zero(e->b)) flip ^= e->kind == ExprKind::Eq, e = e->a;
            else if (expects(e)) e = e->args()[0];
            else if (e->kind == ExprKind::Cast && !p.strict_forge(e) && !p.strict_cast_ann(e) && e->ty->is_scalar() && e->a->ty->is_scalar()
                     && (e->ty->kind == TypeKind::Bool || (!e->a->ty->is_float() && !e->ty->is_float() && e->ty->size >= e->a->ty->size)))
                e = e->a;
            else return e;
        }
    }

    void branch(u32 v, u32 yes, u32 no) {
        condition[cur] = v;
        if (v != none) steps[v].used = true;
        edge(yes, Edge::Kind::True), edge(no, Edge::Kind::False);
        cur = block();
    }
    void operands_of(const Expr* x, u32 yes, u32 no) {
        const u32 rest = block();
        if (x->kind == ExprKind::LogAnd) cond(x->a, rest, no);
        else cond(x->a, yes, rest);
        cur = rest;
        cond(x->b, yes, no);
    }
    bool decided(const Expr* x) const {
        i64 k;
        return p.constant_int(const_cast<Expr*>(x), &k);
    }
    // Goes to 'yes' or 'no'. A constant, '&&', '||' and '?:' become edges however they are wrapped.
    void cond(const Expr* e, u32 yes, u32 no) {
        bool flip = false;
        const Expr* x = truth(e, flip);
        if (flip) swap(yes, no);
        switch (x->kind) {
            case ExprKind::Int: return jump(x->ival ? yes : no);
            case ExprKind::LogAnd:
            case ExprKind::LogOr:
                if (whole_tests && !decided(x)) break;
                return operands_of(x, yes, no);
            case ExprKind::Cond: {
                if (as_written || (whole_tests && !decided(x))) break;
                const u32 l = block(), r = block();
                cond(x->a, l, r);
                cur = l, cond(x->b, yes, no);
                cur = r, cond(x->third(), yes, no);
                return;
            }
            case ExprKind::Comma: return value(x->a), cond(x->b, yes, no);
            case ExprKind::AddrOf: // 'assert(!"text")': text is never null
                if (x->a->kind == ExprKind::Str) return jump(yes);
                break;
            default: break;
        }
        // Left as written: '!p' and 'p != 0' stay a comparison.
        if (flip) swap(yes, no);
        const u32 v = value(e);
        branch(v, yes, no);
    }

    u32 choose(const Expr* e) {
        const u32 meet = block(), yes = block(), no = block();
        const u32 back = exchange(cur, meet);
        const bool valued = e->ty->kind != TypeKind::Void;
        const u32 merge = valued ? add(EK::Merge, e) : none;
        cur = back;
        const bool arms = e->kind == ExprKind::Cond;
        // Safe C's rules look at both arms of a pointer, whatever the condition is.
        if (arms && as_written && e->ty->is_ptr() && bare(e->a)->kind == ExprKind::Int) branch(value(e->a), yes, no);
        else if (arms) cond(e->a, yes, no);
        else operands_of(e, yes, no);
        for (int i = 0; i < 2; ++i) {
            cur = i ? no : yes;
            const u32 v = !arms ? none : value(i ? e->third() : e->b);
            // The merge step is built before its arms, so the arms' values are not its operands.
            if (valued) steps[add(EK::Choose, e, {v, merge})].arm = arms ? u8(i) : u8(!i);
            jump(meet);
        }
        cur = meet;
        return merge;
    }

    template <class F>
    u32 statement_value(const Expr* e, F&& last) {
        // Its value is read before the block's variables end.
        const u32 outer = in_stmt;
        const Vec<const Var*> mine = exchange(temps, {});
        const u32 id = full_id;
        open();
        const Stmt* s = e->body_stmt();
        if (s && s->kind == StmtKind::Block)
            for (const Stmt* x : s->list()) stmt(x);
        else stmt(s);
        temps = mine, full_id = id, in_stmt = outer;
        u32 v = e->a ? last(e->a) : none;
        if (v != none && e->ty->is_scalar()) g.scopes[scopes.back().id].value = v = add(EK::Value, e, {v});
        close();
        return v;
    }

    // C keeps a compound literal until its block ends; every other temporary goes with the full expression.
    void compound_literal(const Expr* comma) {
        const Expr *set = comma->a, *get = comma->b;
        if (p.cxx() || set->kind != ExprKind::Assign || set->a->kind != ExprKind::Var || get->kind != ExprKind::Var || set->a->var != get->var) return;
        const Var* v = get->var;
        if (v->is_temp && v->is_temp != Var::call_copy && !v->global && (set->b->kind == ExprKind::InitList || v->addr_taken || !v->ty->is_scalar()))
            declare(v);
    }

    u32 place(const Expr* e) {
        switch (e->kind) {
            case ExprKind::Var: return name_temp(e->var), add(EK::Place, e);
            case ExprKind::Str:
            case ExprKind::FuncRef: return add(EK::Place, e);
            case ExprKind::Member: return add(EK::Place, e, {place(e->a)});
            case ExprKind::Deref: return add(EK::Place, e, {value(e->a)});
            case ExprKind::Comma: return compound_literal(e), value(e->a), place(e->b);
            case ExprKind::StmtExpr: return statement_value(e, [&](const Expr* x) { return place(x); });
            default: return value(e);
        }
    }

    u32 value(const Expr* e) {
        if (!e) return none;
        switch (e->kind) {
            case ExprKind::Var:
            case ExprKind::Member:
            case ExprKind::Deref: return add(EK::Load, e, {place(e)});
            case ExprKind::Str:
            case ExprKind::FuncRef: return place(e);
            case ExprKind::AddrOf: return add(EK::Value, e, {place(e->a)});
            case ExprKind::Comma: return compound_literal(e), value(e->a), value(e->b);
            case ExprKind::StmtExpr: return statement_value(e, [&](const Expr* x) { return value(x); });
            case ExprKind::LogAnd:
            case ExprKind::LogOr:
            case ExprKind::Cond: return choose(e);
            case ExprKind::PreInc:
            case ExprKind::PostInc: return add(EK::Update, e, {place(e->a)});
            case ExprKind::InitList: return list(e, none);
            case ExprKind::Call: return call(e);
            case ExprKind::Cast:
                if (const Expr* from = taken(e)) return add(EK::Take, e, {place(from)});
                return add(EK::Value, e, {value(e->a)});
            case ExprKind::Assign: {
                if (e->b->kind == ExprKind::InitList) return list(e->b, place(e->a));
                const u32 v = value(e->b);
                return add(EK::Store, e, {place(e->a), v});
            }
            default: break;
        }
        SmallVec<u32, 8> in;
        for (const Expr* x : {e->a, e->b})
            if (x) in.push_back(value(x));
        for (const Expr* x : e->args()) in.push_back(value(x));
        return add(EK::Value, e, in.data(), in.size());
    }

    void leaves(const Expr* list, Vec<u32>& in) {
        for (const Expr* x : list->args())
            if (x->kind == ExprKind::InitList) leaves(x, in);
            else in.push_back(value(x));
    }
    u32 list(const Expr* e, u32 at) {
        Vec<u32> in{at};
        leaves(e, in);
        return add(EK::Init, e, in.data(), in.size());
    }

    // '_Take(lv)' arrives as a cast around a statement expression that keeps the address of lv.
    const Expr* taken(const Expr* e) const {
        const StrictNote* n = p.strict_forge(e);
        if (!n || n->kind != Ann::Take) return nullptr;
        const Expr* lv = nullptr;
        auto look = [&](auto& self, const Stmt* s) -> void {
            if (!s || lv) return;
            if (s->kind == StmtKind::Decl && s->expr && s->expr->kind == ExprKind::Assign && s->expr->b->ty->is_ptr()) {
                const Expr* x = s->expr->b;
                if (x->kind == ExprKind::AddrOf) return void(lv = x->a);
                // The parser turned '&a[i]' and '&*pp' into 'a + i' and 'pp'.
                Expr* d = p.mk(ExprKind::Deref, x->ty->base, x->loc);
                d->a = const_cast<Expr*>(x);
                lv = d;
                return;
            }
            for (const Stmt* x : s->list()) self(self, x);
        };
        const Expr* body = bare(e);
        if (body->kind == ExprKind::StmtExpr) look(look, body->body_stmt());
        return lv && lv->ty->is_ptr() ? lv : nullptr;
    }

    // 'a = b' and 'a += b' of a class run the right side first; every other call its arguments in order.
    static bool assigns(const Func* f) {
        StringView n = interner().name(f->method ? f->method : f->name);
        const usize at = n.rfind("operator");
        if (at == StringView::npos || !n.ends_with('=')) return false;
        n = n.substr(at + 8);
        return n != "==" && n != "!=" && n != "<=" && n != ">=";
    }
    u32 call(const Expr* e) {
        const auto& args = e->args();
        const Func* fn = e->fn;
        Vec<u32> in(args.size());
        if (!fn) {
            value(e->a);
            for (usize i = 0; i < args.size(); ++i) in[i] = value(args[i]);
            return add(EK::Call, e, in.data(), in.size());
        }
        const usize h = fn->hidden;
        if (fn->wrapper_dispatch && args.size() > h + 2) {
            if (h) in[0] = value(args[0]);
            for (usize i = h + 1; i < args.size(); ++i) in[i] = value(args[i]);
            in[h] = value(args[h]);
        } else if (p.cxx() && args.size() == h + (fn->method ? 1u : 2u) && !args.empty() && !e->op_by_name && assigns(fn)) {
            in.back() = value(args.back());
            for (usize i = 0; i + 1 < args.size(); ++i) in[i] = value(args[i]);
        } else {
            if (flow_destroys(fn) && !args.empty() && args[0]->kind == ExprKind::AddrOf && args[0]->a->kind == ExprKind::Var) destroyed = args[0]->a->var;
            for (usize i = 0; i < args.size(); ++i) in[i] = value(args[i]);
            destroyed = nullptr;
        }
        const u32 v = add(EK::Call, e, in.data(), in.size());
        // 'throw' and a rethrow are a call to the throw point, after what they store.
        const bool throws = fn == p.throw_point_, ends = throws || never_returns(fn);
        // The parser gives a call that may throw the cleanup to run then, 0 if there is nothing to clean up.
        // Outside a 'try' only a throw shows it: an edge out of every call would lead nowhere.
        if (throws && handlers.empty()) {
            if (e->b && e->b->kind != ExprKind::Int) value(e->b);
            leave(0);
            cur = block();
        } else if ((e->b || throws) && !handlers.empty()) {
            const u32 next = block(), out = block();
            if (!ends) edge(next);
            edge(out, Edge::Kind::Unwind);
            cur = out;
            if (e->b && e->b->kind != ExprKind::Int) value(e->b);
            leave(handlers.back().depth);
            edge(handlers.back().block);
            cur = next;
        } else if (ends) {
            cur = block();
        }
        return v;
    }

    // ---- Full expressions

    void end_temps(const Vec<const Var*>& mine) {
        if (!mine.empty()) ends_of[add_locals(EK::TempEnd, mine)] = full_id;
    }
    u32 full(const Expr* e) {
        if (!e) return none;
        const Vec<const Var*> outer = exchange(temps, {});
        const u32 id = exchange(full_id, ++full_last);
        const u32 v = value(e);
        end_temps(temps);
        temps = outer, full_id = id;
        return v;
    }
    void full_cond(const Expr* e, u32 yes, u32 no) {
        const Vec<const Var*> outer = exchange(temps, {});
        const u32 id = exchange(full_id, ++full_last);
        const u32 y = block(), n = block();
        cond(e, y, n);
        cur = y, end_temps(temps), edge(yes);
        cur = n, end_temps(temps), edge(no);
        temps = outer, full_id = id;
    }

    // ---- Statements

    void scoped(const Stmt* s) { open(), stmt(s), close(); }
    void loop(const Stmt* s, const Expr* c, const Stmt* body, const Expr* step, bool test_first) {
        const u32 head = block(), in = block(), again = block(), out = block();
        jump(test_first ? head : in, s);
        cur = head;
        if (c) full_cond(c, in, out);
        else jump(in, s);
        cur = in;
        breaks.push_back({out, scopes.size()}), continues.push_back({again, scopes.size()});
        scoped(body);
        breaks.pop_back(), continues.pop_back();
        jump(again, s);
        cur = again;
        full(step);
        jump(head, s);
        cur = out;
    }
    void go(const Vec<Target>& to, const Stmt* by) {
        if (!to.empty()) leave(to.back().depth), edge(to.back().block, Edge::Kind::Jump, by);
        cur = block();
    }

    void stmt(const Stmt* s) {
        if (!s) return;
        g.stmts.push_back(s);
        const u32 outer = exchange(in_stmt, u32(g.stmts.size() - 1));
        run(s);
        in_stmt = outer;
    }
    void run(const Stmt* s) {
        switch (s->kind) {
            case StmtKind::Block:
                // Only braces are a scope: 'int a, b;' is a block of two declarations too.
                if (s->is_default) open(s == switch_body || jumped_into(s));
                for (const Stmt* x : s->list()) stmt(x);
                if (s->is_default) close();
                return;
            case StmtKind::Expr: return void(full(s->expr));
            case StmtKind::Decl: return decl(s);
            case StmtKind::If: {
                const u32 yes = block(), no = block(), end = block();
                open(), stmt(s->init);
                full_cond(s->expr, yes, no);
                cur = yes, scoped(s->body), jump(end);
                cur = no, scoped(s->else_stmt()), jump(end);
                cur = end;
                return close();
            }
            case StmtKind::While: return open(), stmt(s->init), loop(s, s->expr, s->body, nullptr, true), close();
            case StmtKind::DoWhile: return loop(s, s->expr, s->body, nullptr, false);
            case StmtKind::For: return open(), stmt(s->init), loop(s, s->expr, s->body, s->step_expr(), true), close();
            case StmtKind::Return: {
                const u32 v = full(s->expr);
                leave(0);
                add(EK::Return, s, {s->expr && s->expr->ty->kind != TypeKind::Void ? v : none});
                cur = block();
                return;
            }
            case StmtKind::Break: return go(breaks, s);
            case StmtKind::Continue: return go(continues, s);
            case StmtKind::Switch: {
                const u32 out = block();
                open(), stmt(s->init);
                const u32 v = full(s->expr);
                condition[cur] = v;
                if (v != none) steps[v].used = true;
                switches.push_back({cur, false}), breaks.push_back({out, scopes.size()});
                cur = block();
                // A case is a jump into the body, so what the body declares starts with the switch.
                switch_body = s->body;
                open(true), stmt(s->body), close();
                jump(out, s);
                const Switch sw = switches.back();
                switches.pop_back(), breaks.pop_back();
                cur = sw.head;
                if (!sw.has_default) edge(out, Edge::Kind::Default), edges.back().unnamed = p.covers_enum(s);
                cur = out;
                return close();
            }
            case StmtKind::Case: {
                const u32 at = block();
                jump(at, s);
                if (!switches.empty()) {
                    switches.back().has_default |= s->is_default;
                    cur = switches.back().head;
                    edge(at, s->is_default ? Edge::Kind::Default : Edge::Kind::Case, s);
                }
                cur = at;
                return;
            }
            case StmtKind::Goto: {
                full(s->expr);
                Jump j{s->expr ? 0 : s->label, {}, cur, s->expr != nullptr, s};
                for (usize i = scopes.size(); i-- > 0;) j.open.push_back({scopes[i].id, scopes[i].vars});
                jumps.push_back(std::move(j));
                cur = block();
                return;
            }
            case StmtKind::Label: {
                const u32 at = block();
                labels.insert_or_assign(s->label, Label{at, scopes.back().id});
                jump(at, s);
                cur = at;
                return;
            }
            case StmtKind::Try: return attempt(s);
            case StmtKind::Empty: return;
        }
    }

    static bool jumped_into(const Stmt* block) {
        const auto& l = block->list();
        return !l.empty() && l[0] && (l[0]->kind == StmtKind::Case || l[0]->kind == StmtKind::Label);
    }

    void decl(const Stmt* s) {
        const Var* v = s->var;
        if (!v) return void(full(s->expr));
        declare(v); // before its initializer, which may name it
        const u32 at = add(EK::Decl, s);
        const Expr* e = s->expr;
        if (!e) return;
        if (v->ty->kind == TypeKind::Ref) extended(e);
        if (e->kind != ExprKind::InitList && e->kind != ExprKind::Str) return void(full(e));
        const Vec<const Var*> outer = exchange(temps, {});
        const u32 id = exchange(full_id, ++full_last);
        if (e->kind == ExprKind::InitList) list(e, at);
        else add(EK::Init, e, {at, value(e)});
        end_temps(temps);
        temps = outer, full_id = id;
    }
    // The temporary a reference is bound to lives as long as the reference.
    void extended(const Expr* e) {
        while (e) switch (e->kind) {
                case ExprKind::Var:
                    if (e->var->is_temp) kept.insert(e->var);
                    return;
                case ExprKind::Cast:
                case ExprKind::AddrOf:
                case ExprKind::Member: e = e->a; break;
                case ExprKind::Comma:
                case ExprKind::Assign: e = e->b; break;
                case ExprKind::Cond: extended(e->b), e = e->third(); break;
                default: return;
            }
    }

    void attempt(const Stmt* s) {
        const u32 land = block(), after = block();
        handlers.push_back({land, scopes.size()});
        scoped(s->body);
        handlers.pop_back();
        jump(after);
        cur = land;
        for (const Stmt* h : s->list()) {
            const u32 match = block(), next = block();
            if (h->expr) full_cond(h->expr, match, next);
            else jump(match);
            cur = match;
            open(), stmt(h->init), stmt(h->body), close();
            jump(after);
            cur = next;
        }
        if (const Expr* c = s->try_cleanup(); c && c->kind != ExprKind::Int) value(c);
        // No handler matched: on to the next one out, or out of the function.
        if (!handlers.empty()) leave(handlers.back().depth), edge(handlers.back().block, Edge::Kind::Unwind);
        else leave(0);
        cur = after;
    }

    void place_jumps() {
        for (const Jump& j : jumps) {
            auto to = [&](const Label& l) {
                const u32 from = exchange(cur, j.computed ? block() : j.block);
                for (const auto& [scope, vars] : j.open) {
                    u32 s = l.scope;
                    while (s != none && s != scope) s = g.scopes[s].up;
                    if (s == scope) break; // the label is inside it, so inside every scope around it
                    if (!vars.empty()) add_locals(EK::ScopeEnd, vars);
                }
                edge(l.block, Edge::Kind::Jump, j.by);
                if (j.computed) edges.push_back({j.block, cur});
                cur = from;
            };
            if (!j.computed) {
                if (auto it = labels.find(j.label); it != labels.end()) to(it->second);
                continue;
            }
            // It may reach any label whose address the function takes.
            for (u32 l : f->rare.get().label_addrs)
                if (auto it = labels.find(l); it != labels.end()) to(it->second);
        }
    }

    // ---- The graph as handed out

    void finish() {
        const usize n = condition.size();
        // Temporaries end in one place: with the full expression, with a later one that destroys them, or with the scope.
        for (usize i = 0; i < steps.size(); ++i) {
            Element& e = steps[i];
            if (e.kind != EK::ScopeEnd && e.kind != EK::TempEnd) continue;
            u32 k = 0;
            for (u32 j = e.first; j < e.first + e.count; ++j) {
                const Var* v = locals[j];
                const bool temp = !declared.contains(v), scope = !temp || kept.contains(v);
                const bool here = e.kind == EK::ScopeEnd ? scope : !scope && !(late.contains(v) && temp_home[v] == ends_of[u32(i)]);
                if (here) locals[e.first + k++] = v;
            }
            e.count = k;
        }
        auto empty = [&](const Element& e) { return lists_locals(e.kind) && !e.count; };

        // Steps and edges by block, in the order they were made.
        Vec<u32> step_at(n + 1), edge_at(n + 1);
        for (usize i = 0; i < steps.size(); ++i)
            if (!empty(steps[i])) ++step_at[step_block[i] + 1];
        for (const Edge& e : edges) ++edge_at[e.from + 1];
        for (usize i = 0; i < n; ++i) step_at[i + 1] += step_at[i], edge_at[i + 1] += edge_at[i];
        Vec<u32> step_of(step_at[n]), edge_of(edges.size());
        {
            Vec<u32> s = step_at, d = edge_at;
            for (u32 i = 0; i < steps.size(); ++i)
                if (!empty(steps[i])) step_of[s[step_block[i]]++] = i;
            for (u32 i = 0; i < edges.size(); ++i) edge_of[d[edges[i].from]++] = i;
        }
        auto count = [](const Vec<u32>& at, u32 b) { return at[b + 1] - at[b]; };

        // A block that only jumps on is not one. A ring of them is an empty endless loop, and stays.
        Vec<u32> goes(n);
        Vec<Node> by(n); // the first statement that jumps on the way through it
        for (u32 i = 0; i < n; ++i) {
            goes[i] = i;
            if (count(step_at, i) || count(edge_at, i) != 1) continue;
            if (const Edge& e = edges[edge_of[edge_at[i]]]; e.kind == Edge::Kind::Jump) goes[i] = e.to, by[i] = e.by;
        }
        Vec<u32> chain;
        for (u32 i = 0; i < n; ++i) {
            u32 x = i;
            for (chain.clear(); goes[x] != x; x = goes[x]) {
                if (chain.size() == n) {
                    goes[x] = x;
                    break;
                }
                chain.push_back(x);
            }
            Node next;
            for (usize k = chain.size(); k-- > 0;) {
                const u32 y = chain[k];
                if (y == x) continue;
                if (!by[y]) by[y] = next;
                next = by[y], goes[y] = x;
            }
        }
        for (Edge& e : edges) {
            if (goes[e.to] != e.to && !e.by) e.by = by[e.to];
            e.to = goes[e.to];
        }
        const u32 entry = goes[0];

        // Post-order with the last way out first, so that the order reads like the source.
        Vec<u8> seen(n);
        Vec<u32> arrivals(n), order, dead;
        Vec<PlainPair<u32, u32>> work;
        auto visit_all = [&](u32 from, Vec<u8>& seen, Vec<u32>& order) {
            auto visit = [&](u32 b) { seen[b] = 1, work.push_back({b, count(edge_at, b)}); };
            visit(from);
            while (!work.empty()) {
                auto& [b, left] = work.back();
                if (!left) {
                    order.push_back(b), work.pop_back();
                    continue;
                }
                const u32 to = edges[edge_of[edge_at[b] + --left]].to;
                ++arrivals[to];
                if (!seen[to]) visit(to);
            }
        };
        ++arrivals[entry];
        visit_all(entry, seen, order);
        std::ranges::reverse(order);
        const usize live = order.size();
        // What nothing reaches has an order of its own.
        Vec<u8> met = seen;
        const Vec<u32> arrived = arrivals;
        for (u32 b = n; b-- > 0;)
            if (!met[b] && goes[b] == b) visit_all(b, met, dead);
        arrivals = arrived;
        std::ranges::reverse(dead);
        for (u32 b : dead) {
            bool real = false;
            for (u32 k = step_at[b]; k < step_at[b + 1]; ++k) {
                const Element& e = steps[step_of[k]];
                real |= !lists_locals(e.kind) && e.kind != EK::Merge && !(e.kind == EK::Return && !e.node);
            }
            if (real) order.push_back(b);
        }

        // A block that only one jump reaches continues the block before it.
        Vec<u32> joined(n, none), index(n, none);
        auto follows = [&](u32 b) -> u32 {
            if (!seen[b] || count(edge_at, b) != 1) return none;
            const Edge& e = edges[edge_of[edge_at[b]]];
            return e.kind == Edge::Kind::Jump && arrivals[e.to] == 1 && e.to != b ? e.to : none;
        };
        for (usize i = 0; i < live; ++i)
            if (const u32 to = follows(order[i]); to != none) joined[to] = order[i];

        Vec<u32> new_step(steps.size(), none);
        g.elements.reserve(step_of.size());
        for (usize i = 0; i < order.size(); ++i) {
            u32 b = order[i];
            if (joined[b] != none) continue;
            Plugin::Block out;
            out.first = u32(g.elements.size()), out.reachable = i < live;
            for (;; b = follows(b)) {
                index[b] = u32(g.blocks.size());
                for (u32 k = step_at[b]; k < step_at[b + 1]; ++k)
                    new_step[step_of[k]] = u32(g.elements.size()), g.elements.push_back(steps[step_of[k]]);
                if (follows(b) == none) break;
            }
            out.count = u32(g.elements.size()) - out.first;
            out.condition = condition[b];
            out.next = edge_at[b], out.nexts = count(edge_at, b); // as built, until every block has its number
            g.blocks.push_back(out);
        }
        for (u32& s : g.operands)
            if (s != none) s = new_step[s];
        for (Plugin::Scope& s : g.scopes)
            if (s.value != none) s.value = new_step[s.value];
        for (u32 i = 0; i < g.blocks.size(); ++i) {
            Plugin::Block& b = g.blocks[i];
            if (b.condition != none) b.condition = new_step[b.condition];
            const u32 at = b.next, k = b.nexts;
            b.next = u32(g.edges.size());
            for (u32 j = at; j < at + k; ++j) {
                Edge e = edges[edge_of[j]];
                e.from = i, e.to = index[e.to];
                if (e.to == none) continue; // from one dead block to another that holds nothing
                g.edges.push_back(e);
                if (b.reachable) ++g.blocks[e.to].prevs, g.blocks[e.to].loop_head |= e.to <= i;
            }
            b.nexts = u32(g.edges.size()) - b.next;
        }
        u32 sum = 0;
        for (Plugin::Block& b : g.blocks) b.prev = sum, sum += exchange(b.prevs, 0);
        g.into.resize(sum);
        for (u32 i = 0; i < g.edges.size(); ++i)
            if (g.blocks[g.edges[i].from].reachable) {
                Plugin::Block& b = g.blocks[g.edges[i].to];
                g.into[b.prev + b.prevs++] = i;
            }
        g.locals = std::move(locals);
    }

    void function(const Stmt* body) {
        cur = block();
        open();
        for (usize i = f->hidden; i < f->params.size(); ++i) declare(f->params[i]);
        // The hidden ones hold the caller's objects: they are named, and no scope ends them.
        for (usize i = 0; i < f->hidden && i < f->params.size(); ++i) declared.insert(f->params[i]);
        stmt(body);
        close();
        add(EK::Return, Node(), {none});
        place_jumps();
        finish();
    }
    // The initializer of a global, as a body that returns it.
    void initializer(const Expr* e) {
        cur = block();
        open();
        const u32 v = full(e);
        close();
        add(EK::Return, Node(), {v});
        finish();
    }
};

void Parser::flow_function(Func* f, Stmt* body) {
    if (soft_depth > 0 || !f || !body || in_runtime()) return;
    FlowGraph g;
    FlowBuilder{*this, f, g}.function(body);
    Plugin::Annotations notes(*this);
    const Plugin::FunctionIn in = g.view(f, body, &notes);
    if (flow_dump && !diag_line_in_system_header(f->loc.line)) Plugin::dump(in, stdout);
    for (const Plugin::Plugin* pl : analyzers_) {
        Plugin::Diags out;
        out.plugin = pl;
        pl->analyze(in, out);
        Plugin::report(pl, out.messages, f->loc);
    }
}

// ---- --flow-dump

namespace Plugin {
namespace {

struct FlowPrinter {
    const FunctionIn& f;
    FILE* to;
    UnorderedMap<const Ftl::Var*, u32> temps;
    String o;

    void name(const Ftl::Var* v) {
        const StringView n = interner().name(v->name);
        if (!v->is_temp && !n.empty()) return void(o += n);
        o += "tmp" + std::to_string(temps.try_emplace(v, u32(temps.size())).first->second);
    }
    void step(u32 i) { o += i == no_step ? String("-") : "%" + std::to_string(i); }
    void steps(Span<const u32> in) {
        for (u32 i : in) o += ' ', step(i);
    }
    static const char* op(Node::Kind k) {
        using K = Node::Kind;
        switch (k) {
            case K::Neg: return "neg";
            case K::BitNot: return "not";
            case K::LogNot: return "lognot";
            case K::AddrOf: return "addr";
            case K::Add: return "add";
            case K::Sub: return "sub";
            case K::Mul: return "mul";
            case K::Div: return "div";
            case K::Rem: return "rem";
            case K::Shl: return "shl";
            case K::Shr: return "shr";
            case K::BitAnd: return "and";
            case K::BitOr: return "or";
            case K::BitXor: return "xor";
            case K::Eq: return "eq";
            case K::Ne: return "ne";
            case K::Lt: return "lt";
            case K::Le: return "le";
            case K::Gt: return "gt";
            case K::Ge: return "ge";
            case K::Asm: return "asm";
            case K::Builtin: return "builtin";
            case K::InitList: return "list";
            case K::StmtExpr: return "leave";
            default: return "value";
        }
    }
    void member(const Ftl::Expr* e) {
        if (const StructDef* sd = e->a->ty->sd)
            for (int exact = 1; exact >= 0; --exact)
                for (const Ftl::Field& x : sd->fields)
                    if (x.name && i64(x.offset) == e->ival && x.bit_offset == e->bit_offset && (!exact || Types::unqual(x.ty) == Types::unqual(e->ty)))
                        return o += ".", void(o += interner().name(x.name));
        o += "." + std::to_string(e->ival);
    }
    void element(const Element& e) {
        using K = Element::Kind;
        const Ftl::Expr* x = e.node.expr();
        const bool scope = e.kind == K::ScopeStart || e.kind == K::ScopeEnd || e.kind == K::TempEnd;
        const Span<const u32> in = scope ? Span<const u32>() : f.operands_of(e);
        switch (e.kind) {
            case K::Value:
                if (x->kind == ExprKind::Int) return void(o += "int " + std::to_string(x->ival));
                if (x->kind == ExprKind::Float) return void(o += "float");
                if (x->kind == ExprKind::Cast) o += "cast " + Types::display(x->ty);
                else o += op(e.node.kind());
                return steps(in);
            case K::Place:
                o += "place ";
                if (x->kind == ExprKind::Var) return name(x->var);
                if (x->kind == ExprKind::Str) return void(o += "string");
                if (x->kind == ExprKind::FuncRef) return void(o += interner().name(x->fn->name));
                step(in[0]);
                if (x->kind == ExprKind::Member) return member(x);
                o += e.node.kind() == Node::Kind::Index ? "[]" : "->";
                return;
            case K::Load: return o += "load", steps(in);
            case K::Store: return o += "store", steps(in);
            case K::Update: return o += x->ival < 0 ? "decrement" : "increment", steps(in);
            case K::Init: return o += "init", steps(in);
            case K::Call: return o += "call ", o += x->fn ? interner().name(x->fn->name) : "?", steps(in);
            case K::Take: return o += "take", steps(in);
            case K::Choose:
                o += "choose ", step(in[1]), o += " = ";
                return in[0] == no_step && x->kind != ExprKind::Cond ? void(o += std::to_string(e.arm)) : step(in[0]);
            case K::Merge: return void(o += "merge");
            case K::Decl: return o += "decl ", name(e.node.var());
            case K::ScopeStart:
            case K::ScopeEnd:
            case K::TempEnd:
                o += e.kind == K::ScopeStart ? "start scope" : e.kind == K::ScopeEnd ? "end scope" : "end temporaries";
                for (const Ftl::Var* v : f.locals_of(e)) o += ' ', name(v);
                return;
            case K::Return: return o += "return", in[0] == no_step ? void() : steps(in);
        }
    }
    void run() {
        o += "function " + String(f.name()) + "\n";
        for (u32 i = 0; i < f.blocks.size(); ++i) {
            const Block& b = f.blocks[i];
            o += "b" + std::to_string(i) + ":";
            for (u32 k = 0; k < b.prevs; ++k) o += (k ? ", b" : " from b") + std::to_string(f.edges[f.into[b.prev + k]].from);
            if (b.loop_head) o += " (loop)";
            if (!b.reachable) o += " (unreachable)";
            o += "\n";
            u32 line = 0;
            for (u32 k = b.first; k < b.first + b.count; ++k) {
                const Element& e = f.elements[k];
                o += "  ", step(k);
                o += e.written || e.kind == Element::Kind::ScopeStart || e.kind == Element::Kind::ScopeEnd || e.kind == Element::Kind::TempEnd ? " " : " ~";
                element(e);
                if (const SrcLoc at = e.node.loc(); at.line && at.line != line) o += "  ; line " + std::to_string(Node::pos(at).line), line = at.line;
                o += "\n";
            }
            if (b.condition != no_step)
                o += b.nexts && f.edges[b.next].kind != Edge::Kind::True ? "  switch " : "  if ", step(b.condition), o += "\n";
            for (const Edge& e : f.next(b)) {
                using K = Edge::Kind;
                o += "  ";
                if (e.kind == K::Case) {
                    const Ftl::Stmt* s = e.label.stmt();
                    o += "case " + std::to_string(s->case_value);
                    if (s->case_hi() != s->case_value) o += "..." + std::to_string(s->case_hi());
                    o += " ";
                } else if (e.kind != K::Jump) {
                    o += e.kind == K::True ? "true " : e.kind == K::False ? "false " : e.kind == K::Default ? "default " : "throws ";
                }
                if (const Ftl::Stmt* by = e.by.stmt()) {
                    if (by->kind == StmtKind::Break) o += "break ";
                    if (by->kind == StmtKind::Continue) o += "continue ";
                    if (by->kind == StmtKind::Goto) o += "goto ";
                }
                o += "-> b" + std::to_string(e.to) + "\n";
            }
        }
        std::fwrite(o.data(), 1, o.size(), to);
    }
};

}

void dump(const FunctionIn& f, FILE* to) { FlowPrinter{f, to, {}, {}}.run(); }

}
}
