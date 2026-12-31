// MIT License, see LICENSE
// --strict ownership: reads a body's control-flow graph (plugin/analysis.h) as
// the steps of strict_own.h, which outlive the tree. Blocks, edges and the order
// of evaluation are the graph's. What is decided here is ownership's own view of
// one element: which step an operand is, how a struct moves, what a cast keeps.
//
// A variable's Slot stands where its scope starts, so a loop round leaves the
// last round's variables and enters new ones.

#include "front/strict_own.h"

namespace Ftl {
namespace {

struct OwnLower {
    using Element = Plugin::Element;
    using EK = Element::Kind;
    using Edge = Plugin::Edge;
    static constexpr u32 none = Plugin::no_step;

    Parser& p;
    OwnRules& r;
    OwnBody& b;
    const Plugin::FunctionIn& in;
    u32 cur = none; // the block being read
    bool unsafe = false;

    // By element.
    Vec<u32> val;    // the step that is its value or its address, 0 for none
    Vec<u32> user;   // the element that takes it as an operand
    Vec<bool> quiet; // part of a constant list, which is checked as one value
    // How a struct value is held: at an address, as the result of a call, or as the braced list 'val' that is not written yet.
    enum Held : u8 { At, Made, Listed };
    Vec<Held> held;

    UnorderedMap<const Var*, const Stmt*> decls;
    UnorderedMap<const Var*, u32> slot_of, temp_value, scope_of;
    // A struct temporary that is written once and read once stands for what was written.
    struct Passing {
        u32 writes = 0, reads = 0, others = 0;
        bool argument = false; // its address is an argument, after the call that fills it
        Held held = At;
        u32 val = 0;
        bool stands() const { return writes == 1 && reads == 1 && !others && !argument; }
    };
    UnorderedMap<const Var*, Passing> passing;
    UnorderedSet<const Var*> sized;      // variable length arrays: the tree allocates and frees them
    UnorderedMap<u32, u32> merged_at;    // by Merge of a struct: where its arms put it
    Vec<Pair<u32, u32>> arms;            // Choose steps and the Merge element each waits for
    u32 result = 0;
    const Var* only_returned = nullptr;  // a struct that every return returns lives in the caller's place from the start

    OwnLower(Parser& p, OwnRules& r, OwnBody& b, const Plugin::FunctionIn& in)
        : p(p), r(r), b(b), in(in), val(in.elements.size()), user(in.elements.size(), none), quiet(in.elements.size()), held(in.elements.size()) {}

    // ---- Building

    OwnIns make(OwnOp op, SrcLoc loc, OwnT ty = {}) const {
        OwnIns i;
        i.op = op, i.loc = loc, i.ty = ty, i.unsafe = unsafe;
        return i;
    }
    u32 put(OwnIns i) {
        i.block = cur;
        b.ins.push_back(std::move(i));
        return u32(b.ins.size() - 1);
    }
    u32 emit(OwnOp op, SrcLoc loc, OwnT ty, std::initializer_list<u32> on = {}) {
        OwnIns i = make(op, loc, ty);
        i.in.assign(on.begin(), on.end());
        return put(std::move(i));
    }
    u32 slot(OwnSlot s, u32 scope, SrcLoc loc) {
        OwnIns i = make(OwnOp::Slot, loc, s.ty);
        i.addr = true, i.unsafe = false;
        const u32 id = put(std::move(i));
        if (!s.temp || !s.name.empty()) s.scope = scope;
        s.pointer = OwnRules::ptr(s.ty);
        s.owned = s.owned || (s.pointer && OwnRules::owned(s.ty));
        b.slots.emplace(id, std::move(s));
        return id;
    }
    // Scope 0 is not known. The parameters' scope and the function's own braces end together.
    u32 own_scope(u32 id) const {
        if (id == none) return 0;
        const Stmt* s = in.body.stmt();
        return id == 1 && s && s->kind == StmtKind::Block && s->is_default ? 1 : id + 1;
    }
    // The operand's step, 0 for an operand that is no value.
    u32 of(u32 e) const { return e == none ? 0 : val[e]; }

    // ---- Types

    OwnT ann(const Expr* e, int depth = 0) const {
        const OwnT plain{e->ty, nullptr, 0};
        if (depth > 64) return plain;
        if (const StrictDecl* d = p.strict_cast_ann(e)) return {e->ty, &d->type, 0};
        switch (e->kind) {
            case ExprKind::Var: {
                const StrictDecl* d = p.strict_ann(e->var);
                return OwnRules::of_var(d, e->var->ty->kind == TypeKind::Ref ? e->var->ty->base : e->var->ty);
            }
            case ExprKind::Member: {
                const i32 i = field_of(e);
                if (i < 0) return plain;
                OwnT f = r.field(e->a->ty->sd, usize(i));
                return f;
            }
            case ExprKind::Deref: {
                const Expr* x = e->a;
                while (x->kind == ExprKind::Add || x->kind == ExprKind::Sub) x = x->a->ty->is_ptr() ? x->a : x->b;
                if (x->kind == ExprKind::AddrOf) {
                    OwnT o = ann(x->a, depth + 1);
                    if (o.t->kind == TypeKind::Array && e->ty->kind != TypeKind::Array) o.t = e->ty;
                    return o;
                }
                OwnT o = OwnRules::to(ann(x, depth + 1));
                if (!o.t) return plain;
                return {e->ty, o.s, o.l};
            }
            case ExprKind::Add:
            case ExprKind::Sub:
            case ExprKind::PreInc:
            case ExprKind::PostInc:
            case ExprKind::Assign:
                if (!e->ty->is_ptr()) return plain;
                return ann(e->a->ty->is_ptr() ? e->a : e->b, depth + 1);
            case ExprKind::Comma: return ann(e->b, depth + 1);
            case ExprKind::Cond: return ann(e->b, depth + 1);
            case ExprKind::StmtExpr: return e->a ? ann(e->a, depth + 1) : plain;
            case ExprKind::Cast: {
                if (!e->ty->is_ptr() || !e->a->ty->is_ptr()) return plain;
                OwnT o = ann(e->a, depth + 1);
                return OwnRules::same(o.t, e->ty) ? OwnT{e->ty, o.s, o.l} : plain;
            }
            case ExprKind::AddrOf: {
                // '&*p' is p; '&a[i]' has the elements' annotations one level up, which no type holds.
                return plain;
            }
            case ExprKind::Call:
                if (!e->fn) return plain;
                if (e->fn->dispatcher) {
                    OwnT f = pointer_type(e->args()[e->fn->fp_id], depth);
                    return {e->ty, OwnRules::fn_ptr(f) ? OwnRules::ret(f).s : nullptr, 0};
                }
                return {e->ty, p.strict_return(e->fn), 0};
            default: return plain;
        }
    }
    // The type of a pointer to a function, which arrives as a number.
    OwnT pointer_type(const Expr* e, int depth = 0) const {
        while (e->kind == ExprKind::Cast && !p.strict_cast_ann(e) && !e->ty->is_ptr()) e = e->a;
        return ann(e, depth + 1);
    }
    static i32 field_of(const Expr* e) {
        const StructDef* sd = OwnRules::rec(e->a->ty);
        if (!sd) return -1;
        i32 loose = -1;
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const Field& f = sd->fields[i];
            if (i64(f.offset) != e->ival) continue;
            if (f.ty == e->ty && f.bit_offset == e->bit_offset) return i32(i);
            if (loose < 0 || OwnRules::same(f.ty, e->ty)) loose = i32(i);
        }
        return loose;
    }

    // ---- Constants

    bool constant(const Expr* e, bool& all_null, bool& known) const {
        switch (e->kind) {
            case ExprKind::Int:
                if (e->ty->is_ptr() && e->ival) {
                    all_null = false;
                    if (!p.strict_named(e)) known = false;
                }
                return true;
            case ExprKind::Float: return true;
            case ExprKind::FuncRef:
            case ExprKind::Str: return all_null = all_null && e->ty->kind == TypeKind::Array, true;
            case ExprKind::Neg:
            case ExprKind::BitNot: return constant(e->a, all_null, known);
            case ExprKind::Cast: return e->ty->kind != TypeKind::Void && constant(e->a, all_null, known);
            case ExprKind::Add:
            case ExprKind::Sub:
            case ExprKind::Mul: return constant(e->a, all_null, known) && constant(e->b, all_null, known);
            case ExprKind::AddrOf: {
                const Expr* x = e->a;
                while (x->kind == ExprKind::Member) x = x->a;
                if (x->kind == ExprKind::Str) return all_null = false, true;
                if (x->kind != ExprKind::Var || !x->var->global || x->var->tls) return false;
                // An address written as itself, so the check of the global sees it.
                return false;
            }
            case ExprKind::InitList:
                for (const Expr* x : e->args())
                    if (!constant(x, all_null, known)) return false;
                return true;
            default: return false;
        }
    }

    // ---- What the graph's operands are

    const Expr* expr(u32 e) const { return in.elements[e].node.expr(); }
    u32 operand(u32 e, usize i = 0) const { return in.operands_of(in.elements[e])[i]; }
    static bool lists_locals(EK k) { return k == EK::ScopeStart || k == EK::ScopeEnd || k == EK::TempEnd; }
    static bool local_temp(const Var* v) { return v->is_temp && !v->global; }
    // A scalar the parser keeps between two steps: it stands for its value.
    bool carries(const Var* v) const { return local_temp(v) && v->ty->is_scalar() && !v->addr_taken && !decls.contains(v); }
    static const Expr* bare(const Expr* e) {
        while (e->kind == ExprKind::Cast) e = e->a;
        return e;
    }
    static bool zero_int(const Expr* e) { return bare(e)->kind == ExprKind::Int && !bare(e)->ival; }
    // The two ways a pointer is compared: as itself, or as the number the parser made of it.
    static const Expr* compared(const Expr* e) {
        if (e->ty->is_ptr()) return e;
        if (e->kind == ExprKind::Cast && e->ty->is_integer() && e->ty->size == 8 && e->a->ty->is_ptr()) return e->a;
        return nullptr;
    }
    static bool compares_pointers(const Expr* e) {
        const Expr *x = compared(e->a), *y = compared(e->b);
        return (x || y) && (x || zero_int(e->a)) && (y || zero_int(e->b));
    }
    // A pointer made a number only so that the element which takes it can compare, subtract or call it.
    bool still_pointer(u32 e) const {
        if (!compared(expr(e)) || user[e] == none) return false;
        for (u32 at = e, u = user[e]; u != none; at = u, u = user[u]) {
            const Expr* x = expr(u);
            const EK k = in.elements[u].kind;
            if (k == EK::Call && x->fn && x->fn->dispatcher) return at == operand(u, x->fn->fp_id);
            if (k != EK::Value || !x) return false;
            if (at == e) {
                if (x->kind >= ExprKind::Eq && x->kind <= ExprKind::Ge) return compares_pointers(x);
                if (x->kind == ExprKind::Sub) return !x->ty->is_ptr() && compared(x->a) && compared(x->b);
                if (x->kind == ExprKind::Syscall) return true;
                if (x->kind == ExprKind::Cast && x->ty->is_ptr()) return !zero_int(x->a);
            }
            if (x->kind != ExprKind::Cast || x->ty->is_ptr()) return false;
        }
        return false;
    }
    u32 number(SrcLoc loc, i64 k = 0) {
        OwnIns i = make(OwnOp::Num, loc, {Types::int_type, nullptr, 0});
        i.k = k;
        return put(std::move(i));
    }
    u32 unknown(const Expr* e) { return emit(OwnOp::None, e->loc, {e->ty, nullptr, 0}); }
    u32 pointer(u32 v, const Expr* e) { return v ? v : unknown(e); }
    u32 scalar(u32 v, const Expr* e, SrcLoc loc) { return v ? v : e->ty->is_ptr() ? unknown(e) : number(loc); }
    u32 load(u32 at, OwnT ty, SrcLoc loc) { return emit(OwnOp::Load, loc, ty, {at}); }
    u32 store(u32 v, u32 at, SrcLoc loc) { return emit(OwnOp::Store, loc, b.ins[v].ty, {v, at}); }
    u32 function(const Func* f, const Expr* e) {
        OwnIns i = make(OwnOp::Fn, e->loc, {e->ty, nullptr, 0});
        i.fn = f;
        return put(std::move(i));
    }
    // A pointer or number as a truth value. 0: nothing is known of it.
    u32 truth(u32 v, const Expr* e) {
        if (!e->ty->is_ptr()) return v;
        OwnIns i = make(OwnOp::Cast, e->loc, {Types::int_type, nullptr, 0});
        i.eq = true;
        i.in.push_back(pointer(v, e));
        return put(std::move(i));
    }

    // ---- Addresses

    u32 var_addr(const Var* v, SrcLoc loc) {
        if (v->global) {
            OwnIns i = make(OwnOp::Global, loc, OwnRules::of_var(p.strict_ann(v), v->ty));
            i.addr = true, i.var = v;
            return put(std::move(i));
        }
        if (auto it = slot_of.find(v); it != slot_of.end()) return it->second;
        // No path in order entered its scope: a jump did. A step no rule knows, so its use is refused.
        if (!v->is_temp) {
            OwnIns i = make(OwnOp::None, loc, {v->ty, nullptr, 0});
            i.addr = true;
            return put(std::move(i));
        }
        OwnSlot s;
        s.var = v, s.ty = OwnRules::of_var(p.strict_ann(v), v->ty), s.temp = true;
        const u32 at = slot(std::move(s), 0, loc);
        slot_of.emplace(v, at);
        return at;
    }
    u32 member(u32 at, OwnT ty, const StructDef* sd, i32 field, SrcLoc loc) {
        OwnIns i = make(OwnOp::Field, loc, ty);
        i.addr = true, i.sd = sd, i.field = field;
        i.in.push_back(at);
        return put(std::move(i));
    }
    // Where an element's object is. A struct value that is nowhere yet gets a place.
    u32 address(u32 e) {
        const Expr* x = expr(e);
        const EK k = in.elements[e].kind;
        if (k == EK::Place || (x->ty->is_struct() ? (k == EK::Load || k == EK::Merge) && held[e] == At && val[e] : x->ty->kind == TypeKind::Array)) return val[e];
        // The value of 'a = b' is not a, but a copy that ends with the statement.
        OwnSlot s;
        s.ty = {x->ty, nullptr, 0}, s.temp = true;
        const u32 at = slot(std::move(s), 0, x->loc);
        if (x->ty->is_struct()) write(e, at);
        else if (val[e]) store(val[e], at, x->loc);
        return at;
    }
    u32 place(u32 i, const Expr* e) {
        const u32 u = user[i];
        const EK by = u == none ? EK::Value : in.elements[u].kind;
        switch (e->kind) {
            case ExprKind::Var: {
                const Var* v = e->var;
                if (temp_value.contains(v) || (carries(v) && (by == EK::Load || by == EK::Store))) return 0;
                if (const Passing* t = passes(v); t && (t->stands() || fills(i))) return 0;
                // '(void)global;' touches nothing.
                if (v->global && by == EK::Load && e->ty->is_struct() && user[u] == none) return 0;
                return var_addr(v, e->loc);
            }
            case ExprKind::Str: {
                if (by == EK::Init) return 0;
                OwnIns s = make(OwnOp::Const, e->loc, {e->ty, nullptr, 0});
                s.addr = true, s.all_null = false;
                return put(std::move(s));
            }
            case ExprKind::FuncRef: return by == EK::Value && u != none && expr(u)->kind == ExprKind::AddrOf ? 0 : function(e->fn, e);
            case ExprKind::Member: return member(address(operand(i)), ann(e), OwnRules::rec(e->a->ty), field_of(e), e->loc);
            default: return of(operand(i)); // '*p' is where p points, and a struct parameter is the reference it arrives as
        }
    }

    // ---- Structs

    Passing* passes(const Var* v) {
        auto it = passing.find(v);
        return it == passing.end() ? nullptr : &it->second;
    }
    // Is this '&tmp' (or the place in it) what a call that returns a struct is told to fill?
    bool fills(u32 e) const {
        u32 u = user[e];
        if (in.elements[e].kind == EK::Place) {
            if (u == none || in.elements[u].kind != EK::Value) return false;
            e = u, u = user[e];
        }
        return u != none && in.elements[u].kind == EK::Call && expr(u)->fn && expr(u)->fn->hidden && operand(u) == e;
    }
    // Writes the struct value of element e to an address.
    void write(u32 e, u32 at) {
        const Expr* x = expr(e);
        const SrcLoc loc = x->loc;
        if (in.elements[e].kind == EK::Place && x->kind == ExprKind::Str) return void(store(emit(OwnOp::Const, loc, {x->ty, nullptr, 0}), at, loc));
        switch (held[e]) {
            case Made: return void(store(val[e], at, loc));
            case Listed: {
                usize next = 0;
                const Span<const u32> on = in.operands_of(in.elements[val[e]]).subspan(1);
                return list(expr(val[e]), b.ins[at].addr ? b.ins[at].ty : OwnRules::to(b.ins[at].ty), at, on, next);
            }
            case At:
                if (val[e] != at) emit(OwnOp::Copy, loc, {x->ty, nullptr, 0}, {at, val[e] ? val[e] : unknown(x)});
                return;
        }
    }
    // Where the arms of a '?:' put a struct: straight into the variable that gets it, if there is one.
    u32 merge_place(u32 merge) {
        if (auto it = merged_at.find(merge); it != merged_at.end()) return it->second;
        const Expr* to = goes_to(merge);
        return to->kind == ExprKind::Var ? var_addr(to->var, to->loc) : result;
    }
    // The variable a struct '?:' is assigned to, or '*__ret'.
    const Expr* goes_to(u32 merge) const {
        const u32 u = user[merge];
        if (u == none || in.elements[u].kind != EK::Store) return nullptr;
        const Expr* to = expr(operand(u));
        return (to->kind == ExprKind::Var && decls.contains(to->var)) || (to->kind == ExprKind::Deref && returns_through(to)) ? to : nullptr;
    }
    static bool returns_through(const Expr* deref) {
        return deref->a->kind == ExprKind::Var && OwnRules::name(deref->a->var) == "__ret";
    }

    static bool skipped(const Expr* e) {
        return e->kind == ExprKind::InitList && e->ty && e->ty->kind == TypeKind::Void && e->args().empty();
    }
    static usize leaves(const Expr* e) {
        if (e->kind != ExprKind::InitList) return 1;
        usize n = 0;
        for (const Expr* x : e->args()) n += leaves(x);
        return n;
    }
    // A list of constants is one step, so the elements its leaves became are none.
    void quiet_constants(const Expr* e, Span<const u32> on, usize& next) {
        bool all_null = true, known = true;
        if (e->kind != ExprKind::InitList) return void(++next);
        if (!constant(e, all_null, known)) {
            for (const Expr* x : e->args()) quiet_constants(x, on, next);
            return;
        }
        Vec<u32> work;
        for (const usize end = next + leaves(e); next < end; ++next) work.push_back(on[next]);
        while (!work.empty()) {
            const u32 x = work.back();
            work.pop_back();
            if (x == none || quiet[x] || lists_locals(in.elements[x].kind)) continue;
            quiet[x] = true;
            for (u32 o : in.operands_of(in.elements[x])) work.push_back(o);
        }
    }
    u32 zero(OwnT ty, u32 at, SrcLoc loc) { return store(put(make(ty.t->is_ptr() ? OwnOp::Null : OwnOp::Const, loc, ty)), at, loc); }
    // Writes a braced list. 'on' are the elements of its leaves, from 'next' on.
    void list(const Expr* e, OwnT ty, u32 at, Span<const u32> on, usize& next) {
        const SrcLoc loc = e->loc;
        if (OwnIns c = make(OwnOp::Const, loc, ty); constant(e, c.all_null, c.known)) {
            next += leaves(e);
            return void(store(put(std::move(c)), at, loc));
        }
        const auto& xs = e->args();
        auto one = [&](const Expr* x, OwnT el, u32 to) {
            const SrcLoc l = x->loc.line ? x->loc : loc;
            if (skipped(x)) return void(zero(el, to, loc));
            if (x->kind == ExprKind::InitList) return list(x, el, to, on, next);
            const u32 v = on[next++];
            if (!el.t->is_scalar()) return write(v, to);
            store(val[v] ? val[v] : el.t->is_ptr() ? unknown(x) : number(l), to, l);
        };
        if (ty.t->kind == TypeKind::Array) {
            OwnT el = ty;
            el.t = ty.t->base;
            for (usize i = 0; i < xs.size(); ++i) {
                OwnIns x = make(OwnOp::Elem, xs[i]->loc, el);
                x.addr = true, x.k = i64(i);
                x.in.push_back(at);
                const u32 to = put(std::move(x));
                one(xs[i], el, to);
            }
            // The rest are zeros, which only matters if none was written.
            return;
        }
        const StructDef* sd = OwnRules::rec(ty.t);
        if (!sd) return;
        if (sd->is_union) {
            if (xs.empty()) return void(zero(ty, at, loc));
            for (usize i = 0; i < xs.size() && i < sd->fields.size(); ++i)
                if (!skipped(xs[i])) one(xs[i], r.field(sd, i), member(at, r.field(sd, i), sd, i32(i), xs[i]->loc));
            return;
        }
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const bool given = i < xs.size() && !skipped(xs[i]);
            if (!given && sd->fields[i].in_union) continue;
            const OwnT f = r.field(sd, i);
            const u32 to = member(at, f, sd, i32(i), given && xs[i]->loc.line ? xs[i]->loc : loc);
            if (given) one(xs[i], f, to);
            else zero(f, to, loc);
        }
    }

    // ---- Values

    u32 number_of(const Expr* e) {
        i64 k = 0;
        return p.constant_int(const_cast<Expr*>(e), &k) ? number(e->loc, k) : 0;
    }
    u32 value(u32 i, const Expr* e) {
        const SrcLoc loc = e->loc;
        const bool ptr = e->ty->is_ptr();
        const Span<const u32> on = in.operands_of(in.elements[i]);
        switch (e->kind) {
            case ExprKind::Int:
                if (!ptr) return number(loc, e->ival);
                if (const Func* f = p.strict_named(e)) return function(f, e);
                if (!e->ival) return emit(OwnOp::Null, loc, {e->ty, nullptr, 0});
                {
                    OwnIns c = make(OwnOp::Cast, loc, {e->ty, nullptr, 0});
                    c.number = true;
                    return put(std::move(c));
                }
            case ExprKind::Float: return 0;
            case ExprKind::AddrOf: return address_of(i, e);
            case ExprKind::Add:
            case ExprKind::Sub: {
                if (!ptr) {
                    if (const Expr *l = compared(e->a), *s = compared(e->b); e->kind == ExprKind::Sub && l && s) {
                        const u32 x = pointer(of(on[0]), l), y = pointer(of(on[1]), s);
                        return emit(OwnOp::Diff, loc, {e->ty, nullptr, 0}, {x, y});
                    }
                    return number_of(e);
                }
                const bool left = e->a->ty->is_ptr();
                const Expr* by = left ? e->b : e->a;
                const u32 v = pointer(of(on[!left]), left ? e->a : e->b);
                const OwnIns& from = b.ins[v];
                OwnIns x = make(OwnOp::Elem, loc, {from.addr ? e->ty->base : e->ty, from.ty.s, from.ty.l});
                x.addr = from.addr;
                x.k = by->kind == ExprKind::Int ? by->ival : -1;
                x.in.push_back(v);
                return put(std::move(x));
            }
            case ExprKind::Neg:
            case ExprKind::BitNot:
            case ExprKind::Mul:
            case ExprKind::Rem:
            case ExprKind::Shl:
            case ExprKind::Shr:
            case ExprKind::BitAnd:
            case ExprKind::BitOr:
            case ExprKind::BitXor:
            case ExprKind::Div: return number_of(e);
            case ExprKind::Eq:
            case ExprKind::Ne:
            case ExprKind::Lt:
            case ExprKind::Le:
            case ExprKind::Gt:
            case ExprKind::Ge: {
                if (!compares_pointers(e)) return number(loc);
                const Expr *x = compared(e->a), *y = compared(e->b);
                OwnIns c = make(OwnOp::Cmp, loc, {e->ty, nullptr, 0});
                c.eq = e->kind == ExprKind::Eq, c.ord = e->kind != ExprKind::Eq && e->kind != ExprKind::Ne;
                c.in = {x ? pointer(of(on[0]), x) : emit(OwnOp::Null, loc, {y->ty, nullptr, 0}), 0};
                c.in[1] = y ? pointer(of(on[1]), y) : emit(OwnOp::Null, loc, {x->ty, nullptr, 0});
                return put(std::move(c));
            }
            case ExprKind::LogNot: {
                const u32 v = truth(of(on[0]), e->a);
                return v ? emit(OwnOp::Not, loc, {e->ty, nullptr, 0}, {v}) : 0;
            }
            case ExprKind::StmtExpr: return leaves_scope(i, e);
            case ExprKind::Cast: return cast(i, e);
            case ExprKind::Syscall: {
                OwnIns c = make(OwnOp::Atomic, loc, {e->ty, nullptr, 0});
                const AsmOp op = AsmOp(e->ival & 0xff);
                c.assembly = op == AsmOp::AsmStmt || op == AsmOp::Blob || op == AsmOp::Barrier;
                const usize first = on.size() - e->args().size();
                for (usize k = 0; k < e->args().size(); ++k)
                    if (const Expr* as = compared(e->args()[k])) c.in.push_back(pointer(of(on[first + k]), as));
                const u32 v = put(std::move(c));
                return ptr ? v : 0;
            }
            default: return ptr ? unknown(e) : 0;
        }
    }
    // The value of '({ ... })' outlives its scope, so it is kept in a variable of the scope around it.
    u32 leaves_scope(u32 i, const Expr* e) {
        const u32 v = of(operand(i));
        if (!e->ty->is_ptr()) return v;
        OwnSlot t;
        t.ty = {e->ty, nullptr, 0}, t.name = "({...})", t.temp = true;
        const u32 at = slot(std::move(t), own_scope(std::ranges::find(in.scopes, i, &Plugin::Scope::value)->up), e->loc);
        if (v) store(v, at, e->loc);
        return load(at, {e->ty, nullptr, 0}, e->loc);
    }
    u32 address_of(u32 i, const Expr* e) {
        const Expr* x = e->a;
        if (x->kind == ExprKind::FuncRef) return function(x->fn, e);
        const u32 on = operand(i);
        const Expr* a = argument(i);
        // A struct argument is the address of a copy. What the callee is given is what the copy holds.
        if (a && a->kind == ExprKind::Comma && x->kind == ExprKind::Var && x->var->is_temp && x->ty->is_struct() && !fills(i)) {
            const Passing* t = passes(x->var);
            if (t && t->held == Made && t->val) store(t->val, val[on], a->loc);
            if ((t && t->held == Made && t->val) || x->var->is_temp == Var::call_copy) return load(val[on], {x->ty, nullptr, 0}, a->loc);
        }
        return address(on);
    }
    // The argument that element i is, as written.
    const Expr* argument(u32 i) const {
        const u32 u = user[i];
        if (u == none || in.elements[u].kind != EK::Call) return nullptr;
        const Span<const u32> on = in.operands_of(in.elements[u]);
        for (usize k = 0; k < on.size(); ++k)
            if (on[k] == i) return expr(u)->args()[k];
        return nullptr;
    }

    // The pointers the number of element e was made from.
    void made_from(u32 e, Vec<u32>& out) const {
        if (e == none) return;
        const Element& x = in.elements[e];
        if (x.kind == EK::Merge) {
            for (u32 k = 0; k < e; ++k)
                if (in.elements[k].kind == EK::Choose && operand(k, 1) == e) made_from(operand(k), out);
            return;
        }
        if (x.kind == EK::Choose || lists_locals(x.kind)) return;
        const Expr* c = x.kind == EK::Value ? x.node.expr() : nullptr;
        if (c && c->kind == ExprKind::Cast && c->a->ty->is_ptr() != c->ty->is_ptr()) {
            if (const u32 v = of(operand(e)); v && !c->ty->is_ptr() && !contains(out, v)) out.push_back(v);
            return;
        }
        for (u32 o : in.operands_of(x)) made_from(o, out);
    }
    u32 convert(u32 v, const Expr* from, const Expr* e) {
        const OwnT ty = ann(e);
        if (!p.strict_cast_ann(e) && OwnRules::same(from->ty, ty.t)) return v;
        OwnIns i = make(OwnOp::Cast, e->loc, ty);
        i.cast_from = from->ty;
        i.in.push_back(v);
        return put(std::move(i));
    }
    u32 cast(u32 i, const Expr* e) {
        const u32 v = of(operand(i));
        const Expr* from = e->a;
        if (e->ty->kind == TypeKind::Void) {
            if (from->ty->is_struct() && operand(i) != none) dropped(operand(i));
            return 0;
        }
        if (e->ty->kind == TypeKind::Bool && from->ty->is_ptr()) return truth(v, from);
        if (e->ty->is_struct()) return held[i] = held[operand(i)], v;
        if (!e->ty->is_ptr()) {
            if (!from->ty->is_ptr() || !v || still_pointer(i)) return v;
            OwnIns c = make(OwnOp::Cast, e->loc, {Types::int_type, nullptr, 0});
            c.eq = true;
            c.in.push_back(v);
            return put(std::move(c)), 0;
        }
        if (from->ty->is_ptr()) return convert(pointer(v, from), from, e);
        if (zero_int(from)) return emit(OwnOp::Null, e->loc, {e->ty, nullptr, 0});
        // A pointer that went through a number the parser made is the same pointer.
        if (const Expr* as = compared(from)) return convert(pointer(v, as), as, e);
        OwnIns c = make(OwnOp::Cast, e->loc, {e->ty, nullptr, 0});
        c.number = true;
        made_from(operand(i), c.in);
        return put(std::move(c));
    }

    // ---- Stores, calls, the arms of '?:'

    void assign(u32 i, const Expr* e) {
        const u32 to = operand(i), from = operand(i, 1);
        const Expr* lv = expr(to);
        if (lv->kind == ExprKind::Var) {
            const Var* v = lv->var;
            if (sized.contains(v)) return;
            if (lv->ty->is_struct())
                if (Passing* t = passes(v); t && t->stands()) {
                    t->held = held[from], t->val = val[from];
                    held[i] = t->held, val[i] = t->val;
                    return;
                }
            if (carries(v)) {
                val[i] = temp_value[v] = scalar(val[from], lv, e->loc);
                return;
            }
        }
        if (lv->ty->is_struct()) {
            const auto d = lv->kind == ExprKind::Var ? decls.find(lv->var) : decls.end();
            const bool made_here = lv->kind == ExprKind::Var && (lv->var->is_temp || (d != decls.end() && d->second->expr == e)), listed = held[from] == Listed;
            write(from, val[to]), val[i] = val[to];
            // Any other list, but for a view's, is an object of its own whose bytes are copied. What is wrong with its values is said first.
            if (listed && !made_here && !r.view(lv->ty) && r.has_owners({lv->ty, nullptr, 0})) emit(OwnOp::Copy, e->loc, {lv->ty, nullptr, 0}, {val[to], val[to]});
            return;
        }
        val[i] = scalar(val[from], lv, e->loc);
        if (val[to]) store(val[i], val[to], e->loc);
    }
    void update(u32 i, const Expr* e) {
        const u32 at = of(operand(i));
        const u32 v = load(at, ann(e->a), e->loc);
        if (!e->ty->is_ptr()) return void(store(number(e->loc), at, e->loc));
        OwnIns x = make(OwnOp::Elem, e->loc, b.ins[v].ty);
        x.k = 1;
        x.in.push_back(v);
        const u32 n = put(std::move(x));
        store(n, at, e->loc);
        val[i] = e->kind == ExprKind::PreInc ? n : v;
    }
    u32 take(u32 i, const Expr* e) {
        const u32 at = of(operand(i));
        const Expr* lv = expr(operand(i));
        const OwnT ty = lv->kind != ExprKind::Deref ? ann(lv) : b.ins[at].addr ? b.ins[at].ty : OwnRules::to(ann(lv->a));
        OwnIns l = make(OwnOp::Load, e->loc, ty.t ? ty : OwnT{e->ty, nullptr, 0});
        l.take = true, l.in.push_back(at);
        const u32 v = put(std::move(l));
        const u32 z = emit(OwnOp::Null, e->loc, {e->ty, nullptr, 0});
        OwnIns s = make(OwnOp::Store, e->loc, {e->ty, nullptr, 0});
        s.take = true, s.in = {z, at};
        put(std::move(s));
        return v;
    }
    // Is a '?:' of two constant pointers just the one that is not null?
    bool constant_arms(const Expr* e, bool& first_null) const {
        bool k = true, second_null = true;
        first_null = true;
        return e->kind == ExprKind::Cond && e->ty->is_ptr() && constant(e->b, first_null, k) && constant(e->third(), second_null, k);
    }
    void choose(u32 i, const Expr* e) {
        const u32 v = operand(i), merge = operand(i, 1);
        if (v == none) return;
        if (e->ty->is_struct()) return write(v, merge_place(merge));
        if (!e->ty->is_ptr()) return;
        if (bool first_null; constant_arms(e, first_null)) {
            if (in.elements[i].arm == u8(first_null)) val[merge] = pointer(val[v], e);
            return;
        }
        const u32 at = pointer(val[v], in.elements[i].arm ? e->third() : e->b);
        arms.push_back({emit(OwnOp::Choose, e->loc, {}, {at}), merge});
    }
    void merge(u32 i, const Expr* e) {
        if (e->ty->is_struct()) return void(val[i] = merge_place(i));
        if (e->kind != ExprKind::Cond) return void(val[i] = number(e->loc));
        if (!e->ty->is_ptr() || val[i]) return;
        val[i] = put(make(OwnOp::Phi, e->loc, ann(e)));
        for (const auto& [step, at] : arms)
            if (at == i) b.ins[step].k = val[i];
    }

    void call(u32 i, const Expr* e) {
        const Func* fn = e->fn;
        const SrcLoc loc = e->loc;
        const auto& args = e->args();
        const Span<const u32> on = in.operands_of(in.elements[i]);
        if (!fn) return void(val[i] = e->ty->is_ptr() ? unknown(e) : 0);
        const StringView n = OwnRules::name(fn);
        if (n.starts_with("__builtin_expect") && !args.empty()) return void(val[i] = of(on[0]));
        if (n == "__ftl_alloc") return void(val[i] = number(loc));
        // Releases a variable length array: the tree's own call, not the program's.
        if (n == "free" && args.size() == 1 && bare(args[0])->kind == ExprKind::Var && sized.contains(bare(args[0])->var)) return;
        OwnIns c = make(OwnOp::Call, loc);
        if (fn->dispatcher) {
            u32 at = on[fn->fp_id];
            const Expr* fp = args[fn->fp_id];
            while (fp->kind == ExprKind::Cast && !fp->ty->is_ptr()) fp = fp->a, at = operand(at);
            c.in.push_back(pointer(val[at], fp));
            c.cast_from = fp->ty;
        } else {
            c.fn = fn;
        }
        // The first one is where a struct result goes.
        const usize first = fn->hidden;
        for (usize k = first; k < args.size(); ++k) {
            if (fn->dispatcher && k == fn->fp_id) continue;
            const Expr* a = args[k];
            c.in.push_back(wide_copy(a, k < fn->ty->params.size() ? fn->ty->params[k] : nullptr) ? number(a->loc) : scalar(of(on[k]), a, a->loc));
        }
        // C does not say when a struct argument is copied: a lock given back by a later argument may come first.
        if (args.size() > first + 1)
            for (usize k = first; k < args.size(); ++k)
                if (const Expr* g = copied_global(args[k])) load(global_part(g), ann(g), args[k]->loc);
        c.ty = ann(e);
        Passing* into = fn->hidden && args[0]->kind == ExprKind::AddrOf && args[0]->a->kind == ExprKind::Var ? passes(args[0]->a->var) : nullptr;
        if (into && (into->stands() || into->argument)) c.ty = {args[0]->ty->base, nullptr, 0};
        else into = nullptr;
        val[i] = put(std::move(c));
        if (into) into->held = Made, into->val = val[i];
    }
    static const Expr* copied_global(const Expr* a) {
        if (a->kind == ExprKind::Comma && a->a->kind == ExprKind::Assign && a->a->a->kind == ExprKind::Var
            && a->a->a->var->is_temp == Var::call_copy)
            a = a->a->b;
        if (!a->ty->is_struct()) return nullptr;
        const Expr* root = a;
        while (root->kind == ExprKind::Member) root = root->a;
        return root->kind == ExprKind::Var && root->var->global ? a : nullptr;
    }
    u32 global_part(const Expr* e) {
        if (e->kind == ExprKind::Var) return var_addr(e->var, e->loc);
        return member(global_part(e->a), ann(e), OwnRules::rec(e->a->ty), field_of(e), e->loc);
    }
    // A wide integer goes by the address of a copy.
    bool wide_copy(const Expr* a, const Type* want) const {
        const Type* t = want && want->is_ptr() ? want->base : want;
        if (!t || !p.is_i128(const_cast<Type*>(t))) return false;
        const Expr* x = bare(a);
        const Expr* at = x->kind == ExprKind::Comma ? x->b : x;
        return want == t || (at->kind == ExprKind::AddrOf && at->a->kind == ExprKind::Var && at->a->var->is_temp);
    }

    // The parser returns a temporary nothing was put in where the source returns no value.
    bool returns_nothing(u32 i) const {
        const Expr* e = expr(i);
        return e->kind == ExprKind::Var && e->var->is_temp && !e->ty->is_struct() && !temp_value.contains(e->var) && user[i] != none
            && in.elements[user[i]].kind == EK::Return;
    }
    // A list nobody takes is written all the same: what it holds is lost there.
    void dropped(u32 e) {
        if (held[e] == Listed) address(e);
    }
    void read(u32 i, const Expr* e) {
        const u32 at = of(operand(i));
        if (e->kind == ExprKind::Var) {
            if (e->var->ty->kind == TypeKind::Ref) return void(val[i] = at);
            if (auto it = temp_value.find(e->var); it != temp_value.end()) return void(val[i] = it->second);
            if (const Passing* t = passes(e->var); t && t->stands()) {
                val[i] = t->val, held[i] = t->held;
                if (user[i] == none) dropped(i);
                return;
            }
            if (returns_nothing(i)) return;
            if (carries(e->var)) return void(val[i] = load(var_addr(e->var, e->loc), ann(e), e->loc));
        }
        if (e->ty->kind == TypeKind::Array || e->ty->is_struct()) return void(val[i] = at);
        val[i] = at ? load(at, ann(e), e->loc) : 0;
    }

    // ---- Variables

    void start(const Var* v, u32 scope) {
        auto it = decls.find(v);
        if (it == decls.end()) return; // a parameter, or a compound literal, which gets its place when it is written
        const Stmt* s = it->second;
        const Expr* e = s->expr;
        if (e && e->kind == ExprKind::Comma && e->b->kind == ExprKind::Assign && e->b->b->kind == ExprKind::Call && e->b->b->fn
            && OwnRules::name(e->b->b->fn) == "__ftl_alloc") {
            sized.insert(v);
            // An array of its element: the variable itself holds no pointer the program set.
            OwnSlot a;
            a.var = v, a.name = String(OwnRules::name(v)), a.ty = {v->ty->base, nullptr, 0};
            temp_value[v] = slot(std::move(a), scope, s->loc);
            return;
        }
        OwnSlot n;
        n.var = v, n.ty = OwnRules::of_var(p.strict_ann(v), v->ty), n.temp = v->is_temp;
        n.name = String(OwnRules::name(v));
        const Expr* init = e && e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && e->a->var == v ? e->b : nullptr;
        if (init && OwnRules::ptr(n.ty) && OwnRules::kind(n.ty) == OwnKind::None && fresh_owner(init)) n.owned = n.inferred = true;
        slot_of[v] = v == only_returned && result ? result : slot(std::move(n), scope, s->loc);
    }
    // A pointer with no annotation that starts out as an owner is one.
    bool fresh_owner(const Expr* e) const {
        while (e->kind == ExprKind::Cast) {
            if (const StrictNote* n = p.strict_forge(e); n && n->kind == Ann::Take) return true;
            if (!e->a->ty->is_ptr()) return false;
            e = e->a;
        }
        if (e->kind != ExprKind::Call || !e->fn) return false;
        if (e->fn->dispatcher) return OwnRules::owned(ann(e));
        return OwnRules::owned(r.ret(e->fn)) || r.returns_owner(e->fn);
    }

    // ---- The walk

    void element(u32 i) {
        const Element& s = in.elements[i];
        const Expr* e = s.node.expr();
        if (quiet[i]) return;
        unsafe = e ? p.strict_in_unsafe(e) : s.node.stmt() && p.strict_in_unsafe(s.node.stmt());
        switch (s.kind) {
            case EK::Place: return void(val[i] = place(i, e));
            case EK::Load: return read(i, e);
            case EK::Value: return void(val[i] = value(i, e));
            case EK::Store: return assign(i, e);
            case EK::Update: return update(i, e);
            case EK::Take: return void(val[i] = take(i, e));
            case EK::Call: return call(i, e);
            case EK::Choose: return choose(i, e);
            case EK::Merge: return merge(i, e);
            case EK::Init: {
                const u32 at = operand(i);
                held[i] = Listed, val[i] = i;
                if (at == none) return;
                const Expr* lv = expr(at);
                const Var* v = lv ? (lv->kind == ExprKind::Var ? lv->var : nullptr) : in.elements[at].node.var();
                if (Passing* t = lv && v ? passes(v) : nullptr; t && t->stands()) return void((t->held = Listed, t->val = i));
                const u32 to = lv ? val[at] : slot_of[v];
                if (e->kind == ExprKind::InitList) write(i, to);
                else store(put(make(OwnOp::Const, in.elements[at].node.loc(), b.ins[to].ty)), to, in.elements[at].node.loc());
                held[i] = At, val[i] = to;
                return;
            }
            case EK::ScopeStart:
                for (const Var* v : in.locals_of(s)) start(v, scope_of[v]);
                return;
            case EK::Return: return returns(i, s.node.stmt());
            case EK::ScopeEnd: return ends(i);
            case EK::Decl:
            case EK::TempEnd: return;
        }
    }
    void ends(u32 i) {
        const Plugin::Block& at = in.blocks[cur == none ? 0 : cur];
        for (u32 k = i + 1; k < at.first + at.count; ++k)
            if (in.elements[k].kind == EK::Return) return;
        for (const Var* v : in.locals_of(in.elements[i]))
            if (auto it = slot_of.find(v); it != slot_of.end() && !v->ty->is_scalar()) emit(OwnOp::End, b.ins[it->second].loc, {}, {it->second});
    }
    void returns(u32 i, const Stmt* s) {
        const SrcLoc loc = s ? s->loc : b.end;
        const u32 v = operand(i);
        if (v != none) {
            const Expr* e = s->expr;
            if (e->ty->is_struct()) write(v, result);
            else if (result && !returns_nothing(v)) store(scalar(val[v], e, loc), result, loc);
        } else if (!s && result && !OwnRules::ptr(b.ins[result].ty)) {
            store(number(loc), result, loc);
        }
        OwnIns x = make(OwnOp::Ret, loc);
        if (result) x.in.push_back(load(result, b.ins[result].ty, loc));
        put(std::move(x));
    }
    // Do both ways out of a block only settle one value? Then nothing is decided by what it tested.
    bool settles_value(const Plugin::Block& x) const {
        const Expr* merged = nullptr;
        for (const Edge& e : in.next(x)) {
            const Plugin::Block& to = in.blocks[e.to];
            const Element* last = to.count ? &in.elements[to.first + to.count - 1] : nullptr;
            if (!last || last->kind != EK::Choose || (merged && merged != last->node.expr())) return false;
            merged = last->node.expr();
        }
        bool first_null;
        return merged && (merged->kind == ExprKind::LogAnd || merged->kind == ExprKind::LogOr || constant_arms(merged, first_null));
    }
    void block(u32 at) {
        const Plugin::Block& x = in.blocks[at];
        cur = x.reachable ? at : none;
        Plugin::Block out = x;
        out.first = u32(b.ins.size());
        for (u32 i = x.first; i < x.first + x.count; ++i) element(i);
        if (x.condition != none && x.nexts) {
            // Two ways out: what the value says of a pointer holds on each.
            const Expr* e = expr(x.condition);
            unsafe = p.strict_in_unsafe(e);
            const bool two = in.edges[x.next].kind == Edge::Kind::True;
            const u32 v = two ? truth(val[x.condition], e) : val[x.condition];
            OwnIns t = make(two ? OwnOp::If : OwnOp::Switch, e->loc);
            t.in.push_back(v);
            t.settles = two && settles_value(x);
            if (i64 k = 0; two && !e->ty->is_ptr() && p.constant_int(const_cast<Expr*>(e), &k)) t.k = k ? 1 : -1;
            put(std::move(t));
        }
        out.count = u32(b.ins.size()) - out.first;
        if (x.reachable) b.blocks.push_back(out);
    }

    // What has to be known of an element before it is reached.
    void look_ahead() {
        for (const Plugin::Scope& s : in.scopes)
            for (const Var* v : in.locals.subspan(s.first, s.count)) scope_of[v] = own_scope(u32(&s - in.scopes.data()));
        for (u32 i = 0; i < in.elements.size(); ++i) {
            const Element& e = in.elements[i];
            if (e.kind == EK::Decl) decls.emplace(e.node.var(), e.node.stmt());
            if (lists_locals(e.kind)) continue;
            const Span<const u32> on = in.operands_of(e);
            for (usize k = 0; k < on.size(); ++k)
                if (on[k] != none && !(e.kind == EK::Choose && k)) user[on[k]] = i;
            if (usize next = 0; e.kind == EK::Init && e.node.expr()->kind == ExprKind::InitList) quiet_constants(e.node.expr(), on.subspan(1), next);
        }
        bool mixed = false;
        for (u32 i = 0; i < in.elements.size(); ++i) {
            const Element& e = in.elements[i];
            const Expr* x = e.node.expr();
            if (e.kind == EK::Store && b.f->hidden && expr(operand(i))->kind == ExprKind::Deref && returns_through(expr(operand(i)))) {
                const Var* v = x->b->kind == ExprKind::Var && !x->b->var->is_temp && !x->b->var->global && !contains(b.f->params, x->b->var) ? x->b->var : nullptr;
                mixed |= !v || (only_returned && only_returned != v);
                only_returned = v;
            }
            if (e.kind != EK::Place || x->kind != ExprKind::Var || !local_temp(x->var) || !x->ty->is_struct() || decls.contains(x->var)) continue;
            Passing& t = passing[x->var];
            const u32 u = user[i];
            const EK by = u == none ? EK::Value : in.elements[u].kind;
            if (by == EK::Load) ++t.reads;
            else if (((by == EK::Store || by == EK::Init) && operand(u) == i) || fills(i)) ++t.writes;
            else if (const Expr* a = u == none ? nullptr : argument(u); a && a->kind == ExprKind::Comma && a->a->kind == ExprKind::Call && a->a->fn && a->a->fn->hidden) t.argument = true;
            else ++t.others;
        }
        if (mixed) only_returned = nullptr;
    }

    void run(SrcLoc end) {
        const Func* f = b.f;
        look_ahead();
        b.end = end;
        b.ins.reserve(in.elements.size() + in.elements.size() / 2 + 8);
        b.ins.push_back({}); // 0 is no step
        b.scope_up.assign(in.scopes.size() + 1, 0);
        for (u32 i = 0; i < in.scopes.size(); ++i)
            if (const u32 to = own_scope(i), up = own_scope(in.scopes[i].up); to != up) b.scope_up[to] = up;
        const Type* rt = f->ty->base;
        if (f->hidden && !f->ty->params.empty()) rt = f->ty->params[0]->base;
        b.ret = {rt, p.strict_return(f), 0};
        if (rt && rt->kind != TypeKind::Void) {
            OwnSlot x;
            x.ty = b.ret, x.temp = true, x.result = true;
            result = slot(std::move(x), 0, f->loc);
        }
        // These steps come before the graph: a loop may start at its first block.
        i32 n = 0;
        for (const Var* v : f->params) {
            if (OwnRules::name(v) == "__ret" && f->hidden) {
                temp_value[v] = result;
                continue;
            }
            OwnSlot x;
            x.var = v, x.name = String(OwnRules::name(v));
            if (usize(n) + f->hidden >= f->ty->params.size()) { // where '...' is kept: no argument a rule could name
                x.ty = OwnRules::of_var(p.strict_ann(v), v->ty);
                slot_of[v] = slot(std::move(x), 1, f->loc);
                continue;
            }
            x.param = n, x.ty = r.param(f, usize(n));
            const u32 at = slot(std::move(x), 1, v->loc.line ? v->loc : f->loc);
            slot_of[v] = at;
            OwnIns a = make(OwnOp::Arg, f->loc, b.ins[at].ty);
            a.k = n++;
            const u32 arg = put(std::move(a));
            b.args.push_back(arg);
            store(arg, at, f->loc);
        }
        // A place for each struct '?:' that goes to no variable: both arms write it, so neither can start it.
        for (u32 i = 0; i < in.elements.size(); ++i)
            if (in.elements[i].kind == EK::Merge && expr(i)->ty->is_struct() && !goes_to(i)) {
                OwnSlot s;
                s.ty = {expr(i)->ty, nullptr, 0}, s.temp = true;
                merged_at[i] = slot(std::move(s), 0, expr(i)->loc);
            }
        b.entry = u32(b.ins.size());
        for (u32 i = 0; i < in.blocks.size(); ++i) block(i);
        UnorderedSet<u64> printed;
        for (usize i = b.ins.size(); i-- > b.entry;)
            if (OwnIns& c = b.ins[i]; c.op == OwnOp::Call && c.fn && Libc::Runtime::printf_part(OwnRules::name(c.fn)))
                c.k = printed.insert(u64{c.loc.line} << 32 | c.loc.col).second;
        b.edges.assign(in.edges.begin(), in.edges.end());
        for (Edge& e : b.edges) b.edge_locs.push_back(e.by.loc()), e.label = e.by = {};
    }
};

}
}
