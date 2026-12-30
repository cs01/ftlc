// MIT License, see LICENSE
// --strict ownership: turns a checked body into the basic blocks of
// strict_own.h, which outlive the tree. Every variable starts out as a Slot at
// the top of its scope, so a loop round leaves the last round's variables and
// enters new ones.

#include "front/strict_own.h"

namespace Ftl {
namespace {

struct OwnLower {
    Parser& p;
    OwnRules& r;
    OwnBody& b;
    u32 cur = 0;
    struct Scope {
        u32 id, block, at; // where its slots go
        Vec<u32> slots;
    };
    Vec<Scope> scopes;
    UnorderedMap<const Var*, u32> slot_of, temp_value;
    UnorderedMap<i64, u32> labels;
    UnorderedSet<const Var*> sized; // variable length arrays: the tree allocates and frees them
    Vec<u32> breaks, continues;
    struct Case {
        Vec<u32> to;
        bool has_default = false;
    };
    Vec<Case*> switches;
    int unsafe = 0;
    u32 result = 0;
    Vec<u32> gotos; // computed ones
    Vec<u32>* made_numbers = nullptr; // the pointers that the number being computed was made from
    const Var* only_returned = nullptr; // a struct that every return returns lives in the caller's place from the start

    OwnLower(Parser& p, OwnRules& r, OwnBody& b) : p(p), r(r), b(b) {}

    // ---- Building

    u32 block() { return b.blocks.push_back({}), u32(b.blocks.size() - 1); }
    OwnIns make(OwnOp op, SrcLoc loc, OwnT ty = {}) const {
        OwnIns i;
        i.op = op, i.loc = loc, i.ty = ty, i.unsafe = unsafe > 0;
        return i;
    }
    u32 put(OwnIns i) {
        i.block = cur;
        b.ins.push_back(std::move(i));
        const u32 id = u32(b.ins.size() - 1);
        b.blocks[cur].ops.push_back(id);
        return id;
    }
    u32 emit(OwnOp op, SrcLoc loc, OwnT ty, std::initializer_list<u32> in = {}) {
        OwnIns i = make(op, loc, ty);
        i.in.assign(in.begin(), in.end());
        return put(std::move(i));
    }
    bool ended() const {
        const auto& ops = b.blocks[cur].ops;
        return !ops.empty() && b.ins[ops.back()].op >= OwnOp::Br;
    }
    void go(u32 to, SrcLoc loc, u32 pass = 0, bool phi = false) {
        if (ended()) return;
        OwnIns i = make(OwnOp::Br, loc);
        i.to.push_back(to), i.pass.push_back({});
        if (phi) i.pass[0].push_back(pass);
        put(std::move(i));
    }
    void stop(SrcLoc loc) {
        emit(OwnOp::Stop, loc, {});
        cur = block();
    }
    void start(u32 to, SrcLoc loc) { go(to, loc), cur = to; }

    u32 slot(OwnSlot s, SrcLoc loc) {
        Scope& at = scopes.back();
        OwnIns i = make(OwnOp::Slot, loc, s.ty);
        i.addr = true, i.block = at.block, i.unsafe = false;
        b.ins.push_back(std::move(i));
        const u32 id = u32(b.ins.size() - 1);
        auto& ops = b.blocks[at.block].ops;
        ops.insert(ops.begin() + at.at++, id);
        // Two scopes may start in one block: the later one has moved along.
        for (Scope& x : scopes)
            if (&x != &at && x.block == at.block && x.at >= at.at) ++x.at;
        if (!s.temp || !s.name.empty()) s.scope = at.id;
        s.pointer = OwnRules::ptr(s.ty);
        s.owned = s.owned || (s.pointer && OwnRules::owned(s.ty));
        b.slots.emplace(id, std::move(s));
        return id;
    }
    void open() {
        b.scope_up.push_back(scopes.empty() ? 0 : scopes.back().id);
        scopes.push_back({u32(b.scope_up.size() - 1), cur, u32(b.blocks[cur].ops.size()), {}});
    }
    void close() { scopes.pop_back(); }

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

    // ---- Addresses

    u32 var_addr(const Var* v, SrcLoc loc) {
        if (v->global) {
            OwnIns i = make(OwnOp::Global, loc, OwnRules::of_var(p.strict_ann(v), v->ty));
            i.addr = true, i.var = v;
            return put(std::move(i));
        }
        auto it = slot_of.find(v);
        if (it != slot_of.end()) return it->second;
        OwnSlot s;
        s.var = v, s.ty = OwnRules::of_var(p.strict_ann(v), v->ty->kind == TypeKind::Ref ? v->ty->base : v->ty);
        s.temp = v->is_temp;
        if (!s.temp) s.name = String(OwnRules::name(v));
        const u32 at = slot(std::move(s), loc);
        slot_of.emplace(v, at);
        return at;
    }
    u32 addr(const Expr* e) {
        const Quiet q(*this, e);
        switch (e->kind) {
            case ExprKind::Var: return var_addr(e->var, e->loc);
            case ExprKind::Member: {
                const u32 base = addr(e->a);
                OwnIns i = make(OwnOp::Field, e->loc, ann(e));
                i.addr = true, i.sd = OwnRules::rec(e->a->ty), i.field = field_of(e);
                i.in.push_back(base);
                return put(std::move(i));
            }
            case ExprKind::Deref:
                if (e->a->kind == ExprKind::Var && e->a->var->ty->kind == TypeKind::Ref) return var_addr(e->a->var, e->loc);
                return rv(e->a);
            case ExprKind::Comma: return eval(e->a), addr(e->b);
            case ExprKind::Cast: return addr(e->a);
            case ExprKind::Str: {
                OwnIns i = make(OwnOp::Const, e->loc, {e->ty, nullptr, 0});
                i.addr = true, i.all_null = false;
                return put(std::move(i));
            }
            default: {
                // A struct value: give it a place.
                OwnSlot s;
                s.ty = {e->ty, nullptr, 0}, s.temp = true;
                const u32 at = slot(std::move(s), e->loc);
                if (e->ty->is_struct()) aggregate(e, at);
                else if (const u32 v = rv(e)) store(v, at, e->loc);
                return at;
            }
        }
    }
    struct Quiet {
        OwnLower& l;
        bool on;
        template <class T>
        Quiet(OwnLower& l, const T* x) : l(l), on(l.p.strict_in_unsafe(x)) { l.unsafe += on; }
        ~Quiet() { l.unsafe -= on; }
    };

    u32 load(u32 at, OwnT ty, SrcLoc loc) { return emit(OwnOp::Load, loc, ty, {at}); }
    u32 store(u32 v, u32 at, SrcLoc loc) { return emit(OwnOp::Store, loc, b.ins[v].ty, {v, at}); }

    // ---- Values

    void eval(const Expr* e) {
        if (!e) return;
        if (e->ty && e->ty->is_struct()) return discard(e);
        rv(e);
    }
    void discard(const Expr* e) {
        const Quiet q(*this, e);
        switch (e->kind) {
            case ExprKind::Assign:
                if (e->a->kind == ExprKind::Deref && result && e->a->a->kind == ExprKind::Var && OwnRules::name(e->a->a->var) == "__ret") {
                    if (only_returned && e->b->kind == ExprKind::Var && e->b->var == only_returned) return;
                    return aggregate(e->b, result);
                }
                {
                    const u32 at = addr(e->a);
                    return aggregate(e->b, at);
                }
            case ExprKind::Comma:
                if (hidden_call(e)) return void(call(e->a, true));
                eval(e->a);
                return eval(e->b);
            case ExprKind::Var: return;
            default: addr(e);
        }
    }
    // A call that returns a struct is 'f(&tmp, ...), tmp'.
    static bool hidden_call(const Expr* e) {
        return e->kind == ExprKind::Comma && e->a->kind == ExprKind::Call && e->a->fn && e->a->fn->hidden;
    }
    void aggregate(const Expr* e, u32 at) {
        const Quiet q(*this, e);
        const SrcLoc loc = e->loc;
        switch (e->kind) {
            case ExprKind::Comma:
                if (hidden_call(e)) {
                    const u32 v = call(e->a, true);
                    store(v, at, loc);
                    return;
                }
                if (e->a->kind == ExprKind::Assign && e->a->a->kind == ExprKind::Var && e->b->kind == ExprKind::Var
                    && e->a->a->var == e->b->var && e->b->var->is_temp)
                    return aggregate(e->a->b, at);
                eval(e->a);
                return aggregate(e->b, at);
            case ExprKind::InitList: return list(e, b.ins[at].ty, at);
            case ExprKind::Cond: {
                const u32 yes = block(), no = block(), end = block();
                cond(e->a, yes, no);
                cur = yes, aggregate(e->b, at), go(end, loc);
                cur = no, aggregate(e->third(), at), go(end, loc);
                cur = end;
                return;
            }
            case ExprKind::StmtExpr:
                stmt(e->body_stmt());
                if (e->a) aggregate(e->a, at);
                return;
            case ExprKind::Str: {
                OwnIns i = make(OwnOp::Const, loc, {e->ty, nullptr, 0});
                const u32 v = put(std::move(i));
                store(v, at, loc);
                return;
            }
            case ExprKind::Cast:
                if (e->a->ty->is_struct()) return aggregate(e->a, at);
                break;
            case ExprKind::Assign: {
                const u32 to = addr(e->a);
                aggregate(e->b, to);
                emit(OwnOp::Copy, loc, {e->ty, nullptr, 0}, {at, to});
                return;
            }
            default: break;
        }
        const u32 from = addr(e);
        emit(OwnOp::Copy, loc, {e->ty, nullptr, 0}, {at, from});
    }
    static bool skipped(const Expr* e) {
        return e->kind == ExprKind::InitList && e->ty && e->ty->kind == TypeKind::Void && e->args().empty();
    }
    u32 zero(OwnT ty, u32 at, SrcLoc loc) {
        OwnIns i = make(ty.t->is_ptr() ? OwnOp::Null : OwnOp::Const, loc, ty);
        const u32 v = put(std::move(i));
        return store(v, at, loc);
    }
    u32 member(u32 at, const StructDef* sd, usize i, SrcLoc loc) {
        OwnIns x = make(OwnOp::Field, loc, r.field(sd, i));
        x.addr = true, x.sd = sd, x.field = i32(i);
        x.in.push_back(at);
        return put(std::move(x));
    }
    void list(const Expr* e, OwnT ty, u32 at) {
        const SrcLoc loc = e->loc;
        if (OwnIns c = make(OwnOp::Const, loc, ty); constant(e, c.all_null, c.known)) {
            const u32 v = put(std::move(c));
            store(v, at, loc);
            return;
        }
        const auto& xs = e->args();
        auto one = [&](const Expr* x, OwnT el, u32 to) {
            const SrcLoc l = x->loc.line ? x->loc : loc;
            if (skipped(x)) return void(zero(el, to, loc));
            if (x->kind == ExprKind::InitList) return list(x, el, to);
            if (!el.t->is_scalar()) return aggregate(x, to);
            const u32 v = rv(x);
            if (v || el.t->is_ptr()) store(v ? v : unknown(x), to, l);
            else store(number(l), to, l);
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
                if (!skipped(xs[i])) one(xs[i], r.field(sd, i), member(at, sd, i, xs[i]->loc));
            return;
        }
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const bool given = i < xs.size() && !skipped(xs[i]);
            if (!given && sd->fields[i].in_union) continue;
            const u32 to = member(at, sd, i, given && xs[i]->loc.line ? xs[i]->loc : loc);
            if (given) one(xs[i], r.field(sd, i), to);
            else zero(r.field(sd, i), to, loc);
        }
    }

    u32 number(SrcLoc loc) { return emit(OwnOp::Num, loc, {Types::int_type, nullptr, 0}); }
    u32 number(SrcLoc loc, i64 k) {
        OwnIns i = make(OwnOp::Num, loc, {Types::int_type, nullptr, 0});
        i.k = k, i.known = true;
        return put(std::move(i));
    }
    u32 unknown(const Expr* e) { return emit(OwnOp::None, e->loc, {e->ty, nullptr, 0}); }
    u32 phi(OwnT ty, SrcLoc loc) {
        OwnIns i = make(OwnOp::Phi, loc, ty);
        i.block = cur;
        b.ins.push_back(std::move(i));
        const u32 id = u32(b.ins.size() - 1);
        b.blocks[cur].phis.push_back(id);
        return id;
    }
    u32 convert(u32 v, const Expr* from, const Expr* e, OwnT ty) {
        if (!v) return v;
        const bool annotated = p.strict_cast_ann(e);
        if (!annotated && OwnRules::same(from->ty, ty.t)) return v;
        OwnIns i = make(OwnOp::Cast, e->loc, ty);
        i.cast_from = from->ty;
        i.in.push_back(v);
        return put(std::move(i));
    }

    // The two ways a pointer is compared: as itself, or as the number the parser made of it.
    static const Expr* compared(const Expr* e) {
        if (e->ty->is_ptr()) return e;
        if (e->kind == ExprKind::Cast && e->ty->is_integer() && e->ty->size == 8 && e->a->ty->is_ptr()) return e->a;
        return nullptr;
    }
    static bool zero_int(const Expr* e) {
        while (e->kind == ExprKind::Cast) e = e->a;
        return e->kind == ExprKind::Int && !e->ival;
    }
    u32 pointer(const Expr* e) {
        const u32 v = rv(e);
        return v ? v : unknown(e);
    }

    u32 rv(const Expr* e) {
        const Quiet q(*this, e);
        const SrcLoc loc = e->loc;
        const bool ptr = e->ty->is_ptr();
        switch (e->kind) {
            case ExprKind::Int:
                if (!ptr) return number(loc, e->ival);
                if (const Func* f = p.strict_named(e)) {
                    OwnIns i = make(OwnOp::Fn, loc, {e->ty, nullptr, 0});
                    i.fn = f;
                    return put(std::move(i));
                }
                if (!e->ival) return emit(OwnOp::Null, loc, {e->ty, nullptr, 0});
                {
                    OwnIns i = make(OwnOp::Cast, loc, {e->ty, nullptr, 0});
                    i.number = true;
                    return put(std::move(i));
                }
            case ExprKind::FuncRef: {
                OwnIns i = make(OwnOp::Fn, loc, {e->ty, nullptr, 0});
                i.fn = e->fn;
                return put(std::move(i));
            }
            case ExprKind::Float: return 0;
            case ExprKind::Str: return addr(e);
            case ExprKind::Var:
                if (auto it = temp_value.find(e->var); it != temp_value.end()) return it->second;
                [[fallthrough]];
            case ExprKind::Member:
            case ExprKind::Deref: {
                if (e->ty->kind == TypeKind::Array || e->ty->is_struct()) return addr(e);
                const u32 at = addr(e);
                return at ? load(at, ann(e), loc) : 0;
            }
            case ExprKind::AddrOf: {
                if (e->a->kind == ExprKind::Deref) return rv(e->a->a);
                if (const Func* f = e->a->kind == ExprKind::FuncRef ? e->a->fn : nullptr) {
                    OwnIns i = make(OwnOp::Fn, loc, {e->ty, nullptr, 0});
                    i.fn = f;
                    return put(std::move(i));
                }
                return addr(e->a);
            }
            case ExprKind::Add:
            case ExprKind::Sub: {
                if (!ptr) {
                    const Expr *l = compared(e->a), *s = compared(e->b);
                    if (e->kind == ExprKind::Sub && l && s) {
                        const u32 x = pointer(l), y = pointer(s);
                        return emit(OwnOp::Diff, loc, {e->ty, nullptr, 0}, {x, y});
                    }
                    eval(e->a), eval(e->b);
                    return number_of(e);
                }
                const bool left = e->a->ty->is_ptr();
                const u32 v = pointer(left ? e->a : e->b);
                const Expr* by = left ? e->b : e->a;
                eval(by);
                const OwnIns& from = b.ins[v];
                OwnT ty = from.addr ? OwnT{e->ty->base, from.ty.s, from.ty.l} : OwnT{e->ty, from.ty.s, from.ty.l};
                OwnIns i = make(OwnOp::Elem, loc, ty);
                i.addr = from.addr;
                i.k = by->kind == ExprKind::Int ? by->ival : -1;
                i.in.push_back(v);
                return put(std::move(i));
            }
            case ExprKind::PreInc:
            case ExprKind::PostInc: {
                const u32 at = addr(e->a);
                const u32 v = load(at, ann(e->a), loc);
                if (!ptr) return store(number(loc), at, loc), 0;
                OwnIns i = make(OwnOp::Elem, loc, b.ins[v].ty);
                i.k = 1;
                i.in.push_back(v);
                const u32 n = put(std::move(i));
                store(n, at, loc);
                return e->kind == ExprKind::PreInc ? n : v;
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
            case ExprKind::Div: return eval(e->a), eval(e->b), number_of(e);
            case ExprKind::Eq:
            case ExprKind::Ne:
            case ExprKind::Lt:
            case ExprKind::Le:
            case ExprKind::Gt:
            case ExprKind::Ge: {
                const Expr *x = compared(e->a), *y = compared(e->b);
                if (!x && !y) return eval(e->a), eval(e->b), number(loc);
                const bool xz = !x && zero_int(e->a), yz = !y && zero_int(e->b);
                if ((!x && !xz) || (!y && !yz)) return eval(e->a), eval(e->b), number(loc);
                const u32 l = xz ? emit(OwnOp::Null, loc, {y->ty, nullptr, 0}) : pointer(x);
                const u32 s = yz ? emit(OwnOp::Null, loc, {x->ty, nullptr, 0}) : pointer(y);
                OwnIns i = make(OwnOp::Cmp, loc, {e->ty, nullptr, 0});
                i.eq = e->kind == ExprKind::Eq, i.ord = e->kind != ExprKind::Eq && e->kind != ExprKind::Ne;
                i.in = {l, s};
                return put(std::move(i));
            }
            case ExprKind::LogNot: {
                const u32 v = truth(e->a);
                return v ? emit(OwnOp::Not, loc, {e->ty, nullptr, 0}, {v}) : 0;
            }
            case ExprKind::LogAnd:
            case ExprKind::LogOr: {
                const u32 rest = block(), end = block();
                const bool both = e->kind == ExprKind::LogAnd;
                cond(e->a, both ? rest : end, both ? end : rest);
                cur = rest;
                truth(e->b);
                go(end, loc);
                cur = end;
                return number(loc);
            }
            case ExprKind::Cond: {
                bool n1 = true, k1 = true, n2 = true, k2 = true;
                if (ptr && constant(e->b, n1, k1) && constant(e->third(), n2, k2)) {
                    truth(e->a);
                    const u32 x = pointer(e->b), y = pointer(e->third());
                    return n1 ? y : x;
                }
                const u32 yes = block(), no = block(), end = block();
                cond(e->a, yes, no);
                cur = yes;
                const u32 x = ptr ? pointer(e->b) : (eval(e->b), 0u);
                go(end, loc, x, ptr);
                cur = no;
                const u32 y = ptr ? pointer(e->third()) : (eval(e->third()), 0u);
                go(end, loc, y, ptr);
                cur = end;
                return ptr ? phi(ann(e), loc) : 0;
            }
            case ExprKind::Assign: return assign(e);
            case ExprKind::Comma:
                eval(e->a);
                return rv(e->b);
            case ExprKind::StmtExpr: {
                // Its value outlives the block, so it is read before the block's variables end.
                if (!e->a) return stmt(e->body_stmt()), 0;
                return statement_value(e);
            }
            case ExprKind::Cast: return cast(e);
            case ExprKind::Call: return call(e, false);
            case ExprKind::Syscall: {
                OwnIns i = make(OwnOp::Atomic, loc, {e->ty, nullptr, 0});
                const AsmOp op = AsmOp(e->ival & 0xff);
                i.assembly = op == AsmOp::AsmStmt || op == AsmOp::Blob || op == AsmOp::Barrier;
                for (usize k = 0; k < e->args().size(); ++k) {
                    const Expr* a = e->args()[k];
                    const Expr* as = compared(a);
                    const u32 v = as ? pointer(as) : rv(a);
                    if (as) i.in.push_back(v);
                }
                const u32 v = put(std::move(i));
                return ptr ? v : 0;
            }
            case ExprKind::InitList: {
                for (const Expr* a : e->args()) eval(a);
                return 0;
            }
            default: break;
        }
        eval(e->a), eval(e->b), eval(e->third());
        for (const Expr* a : e->args()) eval(a);
        return ptr ? unknown(e) : 0;
    }
    u32 number_of(const Expr* e) {
        i64 k = 0;
        if (p.constant_int(const_cast<Expr*>(e), &k)) return number(e->loc, k);
        return 0;
    }
    u32 statement_value(const Expr* e) {
        const Stmt* s = e->body_stmt();
        const bool ptr = e->ty->is_ptr();
        u32 at = 0;
        if (ptr) {
            OwnSlot t;
            t.ty = {e->ty, nullptr, 0}, t.name = "({...})", t.temp = true;
            at = slot(std::move(t), e->loc);
        }
        open();
        body(s);
        const u32 v = rv(e->a);
        if (ptr && v) store(v, at, e->loc);
        close();
        return ptr ? load(at, {e->ty, nullptr, 0}, e->loc) : v;
    }

    // A pointer or number as a truth value. 0: nothing is known of it.
    u32 truth(const Expr* e) {
        const Quiet q(*this, e);
        const u32 v = rv(e);
        if (!e->ty->is_ptr()) return v;
        OwnIns i = make(OwnOp::Cast, e->loc, {Types::int_type, nullptr, 0});
        i.eq = true;
        i.in.push_back(v ? v : unknown(e));
        return put(std::move(i));
    }
    void cond(const Expr* e, u32 yes, u32 no) {
        const Quiet q(*this, e);
        i64 k = 0;
        if (!e->ty->is_ptr() && p.constant_int(const_cast<Expr*>(e), &k)) return go(k ? yes : no, e->loc);
        const u32 v = truth(e);
        if (ended()) return;
        OwnIns i = make(OwnOp::If, e->loc);
        i.in.push_back(v);
        i.to = {yes, no}, i.pass.resize(2);
        put(std::move(i));
    }

    u32 assign(const Expr* e) {
        const Expr* lv = e->a;
        if (lv->kind == ExprKind::Var && lv->var->is_temp && lv->ty->is_scalar() && !lv->var->addr_taken && !lv->var->global) {
            const u32 v = rv(e->b);
            temp_value[lv->var] = v ? v : lv->ty->is_ptr() ? unknown(e->b) : number(e->loc);
            return temp_value[lv->var];
        }
        // The value first, as C's own order leaves open and a compiler does.
        u32 v = rv(e->b);
        if (!v) v = lv->ty->is_ptr() ? unknown(e->b) : number(e->loc);
        const u32 at = addr(lv);
        if (at) store(v, at, e->loc);
        return v;
    }

    // '_Take(lv)' arrives as a cast around a statement expression that keeps the address of lv.
    const Expr* taken(const Expr* e) const {
        while (e->kind == ExprKind::Cast) e = e->a;
        if (e->kind != ExprKind::StmtExpr) return nullptr;
        const Expr* out = nullptr;
        auto look = [&](auto& self, const Stmt* s) -> void {
            if (!s || out) return;
            if (s->kind == StmtKind::Decl && s->expr && s->expr->kind == ExprKind::Assign && s->expr->b->ty->is_ptr()) out = s->expr->b;
            else
                for (const Stmt* x : s->list()) self(self, x);
        };
        look(look, e->body_stmt());
        return out;
    }
    u32 take(const Expr* place, const Expr* e) {
        const u32 at = rv(place);
        const OwnT ty = place->kind == ExprKind::AddrOf ? ann(place->a) : b.ins[at].addr ? b.ins[at].ty : OwnRules::to(ann(place));
        OwnIns l = make(OwnOp::Load, e->loc, ty.t ? ty : OwnT{e->ty, nullptr, 0});
        l.take = true, l.in.push_back(at);
        const u32 v = put(std::move(l));
        const u32 z = emit(OwnOp::Null, e->loc, {e->ty, nullptr, 0});
        OwnIns s = make(OwnOp::Store, e->loc, {e->ty, nullptr, 0});
        s.take = true, s.in = {z, at};
        put(std::move(s));
        return v;
    }
    u32 cast(const Expr* e) {
        if (const StrictNote* n = p.strict_forge(e); n && n->kind == Ann::Take)
            if (const Expr* at = taken(e)) return take(at, e);
        const bool ptr = e->ty->is_ptr();
        if (e->ty->kind == TypeKind::Void) {
            if (e->a->ty->is_ptr() || e->a->ty->is_scalar()) return void(rv(e->a)), 0;
            return eval(e->a), 0;
        }
        if (e->ty->kind == TypeKind::Bool && e->a->ty->is_ptr()) return truth(e->a);
        if (!ptr) {
            const u32 v = rv(e->a);
            if (!e->a->ty->is_ptr() || !v) return v;
            if (made_numbers) made_numbers->push_back(v);
            OwnIns i = make(OwnOp::Cast, e->loc, {Types::int_type, nullptr, 0});
            i.eq = true;
            i.in.push_back(v);
            return put(std::move(i)), 0;
        }
        if (!e->a->ty->is_ptr()) {
            if (zero_int(e->a)) return emit(OwnOp::Null, e->loc, {e->ty, nullptr, 0});
            // A pointer that went through a number the parser made is the same pointer.
            if (const Expr* as = compared(e->a); as && !as->ty->is_struct()) return convert(pointer(as), as, e, ann(e));
            Vec<u32> from;
            Vec<u32>* outer = exchange(made_numbers, &from);
            rv(e->a);
            made_numbers = outer;
            OwnIns i = make(OwnOp::Cast, e->loc, {e->ty, nullptr, 0});
            i.number = true;
            for (u32 v : from)
                if (!contains(i.in, v)) i.in.push_back(v);
            return put(std::move(i));
        }
        return convert(pointer(e->a), e->a, e, ann(e));
    }

    u32 call(const Expr* e, bool into) {
        const Func* fn = e->fn;
        const SrcLoc loc = e->loc;
        if (!fn) {
            const u32 fp = rv(e->a);
            (void)fp;
            for (const Expr* a : e->args()) eval(a);
            return e->ty->is_ptr() ? unknown(e) : 0;
        }
        const auto& args = e->args();
        const StringView n = OwnRules::name(fn);
        if (n.starts_with("__builtin_expect") && !args.empty()) {
            const u32 v = rv(args[0]);
            for (usize i = 1; i < args.size(); ++i) eval(args[i]);
            return v;
        }
        if (n == "__ftl_alloc") return number(loc);
        OwnIns c = make(OwnOp::Call, loc);
        if (fn->dispatcher) {
            const Expr* fp = args[fn->fp_id];
            while (fp->kind == ExprKind::Cast && !fp->ty->is_ptr()) fp = fp->a;
            c.in.push_back(pointer(fp));
            c.cast_from = fp->ty;
        } else {
            c.fn = fn;
        }
        const usize first = into ? 1 : fn->hidden;
        for (usize k = first; k < args.size(); ++k) {
            if (fn->dispatcher && k == fn->fp_id) continue;
            const Expr* a = args[k];
            c.in.push_back(argument(a, k < fn->ty->params.size() ? fn->ty->params[k] : nullptr));
        }
        // C does not say when a struct argument is copied: a lock given back by a later argument may come first.
        if (args.size() > first + 1)
            for (usize k = first; k < args.size(); ++k)
                if (const Expr* g = copied_global(args[k])) load(addr(g), ann(g), args[k]->loc);
        c.ty = into ? OwnT{struct_result(fn, args), nullptr, 0} : ann(e);
        const u32 v = put(std::move(c));
        if (never_returns(fn) || n == "__builtin_trap" || n == "__builtin_unreachable") stop(loc);
        return v;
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
    static const Type* struct_result(const Func* fn, const Vec<Expr*>& args) {
        (void)fn;
        return args[0]->ty->base;
    }
    u32 argument(const Expr* a, const Type* want) {
        // A struct is passed as the address of a copy.
        if (want && want->kind == TypeKind::Ref) want = want->base;
        // A wide integer goes by address of a copy.
        if (const Type* t = want && want->is_ptr() ? want->base : want; t && p.is_i128(const_cast<Type*>(t))) {
            const Expr* x = a;
            while (x->kind == ExprKind::Cast) x = x->a;
            const Expr* at = x->kind == ExprKind::Comma ? x->b : x;
            if (want == t || (at->kind == ExprKind::AddrOf && at->a->kind == ExprKind::Var && at->a->var->is_temp)) return eval(x), number(a->loc);
        }
        if (a->kind == ExprKind::Comma && a->ty->is_ptr() && a->b->kind == ExprKind::AddrOf && a->b->a->kind == ExprKind::Var
            && a->b->a->var->is_temp && a->b->a->ty->is_struct()
            && (hidden_call(a) || (a->a->kind == ExprKind::Assign && a->b->a->var->is_temp == Var::call_copy))) {
            const Expr* var = a->b->a;
            const u32 at = var_addr(var->var, a->loc);
            if (hidden_call(a)) {
                const u32 v = call(a->a, true);
                store(v, at, a->loc);
            } else {
                aggregate(a->a->b, at);
            }
            return load(at, {var->ty, nullptr, 0}, a->loc);
        }
        const u32 v = rv(a);
        if (!v) return a->ty->is_ptr() ? unknown(a) : number(a->loc);
        return v;
    }

    // ---- Statements

    void body(const Stmt* s) {
        if (s->kind != StmtKind::Block) return stmt(s);
        const Quiet q(*this, s);
        for (const Stmt* x : s->list()) stmt(x);
    }
    static bool jumped_into(const Stmt* s) {
        const auto& l = s->list();
        return !l.empty() && l[0] && (l[0]->kind == StmtKind::Case || l[0]->kind == StmtKind::Label);
    }
    static bool only_decls(const Stmt* s) {
        for (const Stmt* x : s->list())
            if (x && x->kind != StmtKind::Decl) return false;
        return true;
    }
    void scoped(const Stmt* s) {
        if (!s) return;
        open(), stmt(s), close();
    }
    // Where the block being built got to.
    SrcLoc last(SrcLoc otherwise) const {
        const auto& ops = b.blocks[cur].ops;
        for (usize i = ops.size(); i-- > 0;)
            if (b.ins[ops[i]].op != OwnOp::Slot && b.ins[ops[i]].loc.line) return b.ins[ops[i]].loc;
        return otherwise;
    }
    void loop(const Stmt* s, const Expr* c, const Stmt* inside, const Expr* step, bool test_first) {
        const u32 head = block(), in = block(), again = block(), out = block();
        go(test_first ? head : in, s->loc);
        cur = head;
        if (c) cond(c, in, out);
        else go(in, s->loc);
        cur = in;
        breaks.push_back(out), continues.push_back(again);
        scoped(inside);
        breaks.pop_back(), continues.pop_back();
        go(again, s->loc);
        cur = again;
        if (step) eval(step);
        go(head, s->loc);
        cur = out;
    }
    void stmt(const Stmt* s) {
        if (!s) return;
        const Quiet q(*this, s);
        switch (s->kind) {
            case StmtKind::Block: {
                const bool plain = only_decls(s) || jumped_into(s);
                if (!plain) open();
                for (const Stmt* x : s->list()) stmt(x);
                if (!plain) close();
                return;
            }
            case StmtKind::Expr:
                // Releases a variable length array: the tree's own call, not the program's.
                if (const Expr* e = s->expr; e->kind == ExprKind::Call && e->fn && OwnRules::name(e->fn) == "free" && e->args().size() == 1) {
                    const Expr* a = e->args()[0];
                    while (a->kind == ExprKind::Cast) a = a->a;
                    if (a->kind == ExprKind::Var && sized.contains(a->var)) return;
                }
                return eval(s->expr);
            case StmtKind::Decl: return declare(s);
            case StmtKind::If: {
                open();
                stmt(s->init);
                const u32 yes = block(), no = block(), end = s->else_stmt() ? block() : no;
                cond(s->expr, yes, no);
                cur = yes, scoped(s->body), go(end, last(s->body->loc));
                if (s->else_stmt()) cur = no, scoped(s->else_stmt()), go(end, last(s->else_stmt()->loc));
                cur = end;
                close();
                return;
            }
            case StmtKind::While:
                open(), stmt(s->init), loop(s, s->expr, s->body, nullptr, true), close();
                return;
            case StmtKind::DoWhile: return loop(s, s->expr, s->body, nullptr, false);
            case StmtKind::For:
                open(), stmt(s->init), loop(s, s->expr, s->body, s->step_expr(), true), close();
                return;
            case StmtKind::Return: {
                if (s->expr) {
                    if (s->expr->ty->kind == TypeKind::Void) {
                        eval(s->expr);
                    } else if (s->expr->ty->is_struct()) {
                        aggregate(s->expr, result);
                    } else if (s->expr->kind == ExprKind::Var && s->expr->var->is_temp && !temp_value.contains(s->expr->var)) {
                    } else {
                        u32 v = rv(s->expr);
                        if (!v) v = s->expr->ty->is_ptr() ? unknown(s->expr) : number(s->loc);
                        if (result) store(v, result, s->loc);
                    }
                }
                ret(s->loc);
                return;
            }
            case StmtKind::Break:
                if (!breaks.empty()) go(breaks.back(), s->loc);
                cur = block();
                return;
            case StmtKind::Continue:
                if (!continues.empty()) go(continues.back(), s->loc);
                cur = block();
                return;
            case StmtKind::Switch: {
                open();
                stmt(s->init);
                const u32 v = rv(s->expr);
                const u32 out = block(), head = cur, at = u32(b.ins.size());
                OwnIns i = make(OwnOp::Switch, s->loc);
                i.in.push_back(v);
                put(std::move(i));
                cur = block();
                Case c;
                switches.push_back(&c), breaks.push_back(out);
                (void)head;
                body(s->body);
                go(out, s->loc);
                switches.pop_back(), breaks.pop_back();
                if (!c.has_default) c.to.push_back(out);
                b.ins[at].pass.resize(c.to.size());
                b.ins[at].to = std::move(c.to);
                cur = out;
                close();
                return;
            }
            case StmtKind::Case: {
                const u32 at = block();
                if (!switches.empty()) {
                    switches.back()->to.push_back(at);
                    switches.back()->has_default |= s->is_default;
                }
                return start(at, s->loc);
            }
            case StmtKind::Goto:
                if (s->expr) {
                    rv(s->expr);
                    b.labels_taken = true;
                    gotos.push_back(emit(OwnOp::Switch, s->loc, {}, {0}));
                } else {
                    go(label(s->label), s->loc);
                }
                cur = block();
                return;
            case StmtKind::Label: return start(label(s->label), s->loc);
            case StmtKind::Try:
                for (const Stmt* x : s->list()) stmt(x);
                return stmt(s->body);
            case StmtKind::Empty: return;
        }
    }
    u32 label(i64 l) {
        auto it = labels.find(l);
        if (it != labels.end()) return it->second;
        const u32 at = block();
        labels.emplace(l, at);
        return at;
    }
    void ret(SrcLoc loc) {
        if (ended()) return void(cur = block());
        OwnIns i = make(OwnOp::Ret, loc);
        if (result) {
            const u32 v = load(result, b.ins[result].ty, loc);
            i.in.push_back(v);
        }
        i.unsafe = unsafe > 0;
        put(std::move(i));
        cur = block();
    }

    void declare(const Stmt* s) {
        const Var* v = s->var;
        if (!v) return eval(s->expr);
        if (v->global) return;
        if (s->expr && s->expr->kind == ExprKind::Comma && s->expr->b->kind == ExprKind::Assign && s->expr->b->b->kind == ExprKind::Call
            && s->expr->b->b->fn && OwnRules::name(s->expr->b->b->fn) == "__ftl_alloc") {
            sized.insert(v);
            eval(s->expr->a);
            // An array of its element: the variable itself holds no pointer the program set.
            OwnSlot a;
            a.var = v, a.name = String(OwnRules::name(v)), a.ty = {v->ty->base, nullptr, 0};
            temp_value[v] = slot(std::move(a), s->loc);
            return;
        }
        OwnSlot n;
        n.var = v, n.ty = OwnRules::of_var(p.strict_ann(v), v->ty), n.temp = v->is_temp;
        n.name = String(OwnRules::name(v));
        const Expr* init = s->expr && s->expr->kind == ExprKind::Assign && s->expr->a->kind == ExprKind::Var && s->expr->a->var == v
            ? s->expr->b : nullptr;
        if (init && OwnRules::ptr(n.ty) && OwnRules::kind(n.ty) == OwnKind::None && fresh_owner(init)) n.owned = n.inferred = true;
        const u32 at = v == only_returned && result ? result : slot(std::move(n), s->loc);
        slot_of[v] = at;
        if (!s->expr) return;
        if (init) {
            if (init->ty->is_struct()) return aggregate(init, at);
            u32 x = rv(init);
            if (!x) x = v->ty->is_ptr() ? unknown(init) : number(s->loc);
            store(x, at, s->expr->loc);
        } else if (s->expr->kind == ExprKind::InitList) {
            list(s->expr, b.ins[at].ty, at);
        } else if (s->expr->kind == ExprKind::Str) {
            const u32 x = put(make(OwnOp::Const, s->loc, b.ins[at].ty));
            store(x, at, s->loc);
        } else {
            eval(s->expr);
        }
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

    // The local struct that every return returns, if there is one.
    void find_returned(const Expr* e, bool& mixed) {
        if (!e) return;
        if (e->kind == ExprKind::Assign && e->a->kind == ExprKind::Deref && e->a->a->kind == ExprKind::Var && OwnRules::name(e->a->a->var) == "__ret") {
            const Var* v = e->b->kind == ExprKind::Var && !e->b->var->is_temp && !e->b->var->global && !contains(b.f->params, e->b->var) ? e->b->var : nullptr;
            mixed |= !v || (only_returned && only_returned != v);
            only_returned = v;
        }
        find_returned(e->a, mixed), find_returned(e->b, mixed);
    }
    void find_returned(const Stmt* s, bool& mixed) {
        if (!s) return;
        find_returned(s->expr, mixed);
        find_returned(s->init, mixed), find_returned(s->body, mixed), find_returned(s->else_stmt(), mixed);
        for (const Stmt* x : s->list()) find_returned(x, mixed);
    }

    void function(const Stmt* s, SrcLoc end) {
        const Func* f = b.f;
        b.end = end;
        b.ins.push_back({}); // 0 is no step
        b.scope_up.push_back(0);
        cur = block();
        open();
        const Type* rt = f->ty->base;
        if (f->hidden && !f->ty->params.empty()) rt = f->ty->params[0]->base;
        b.ret = {rt, p.strict_return(f), 0};
        if (rt && rt->kind != TypeKind::Void) {
            OwnSlot x;
            x.ty = {rt, p.strict_return(f), 0}, x.temp = true, x.result = true;
            result = slot(std::move(x), f->loc);
        }
        if (f->hidden) {
            bool mixed = false;
            find_returned(s, mixed);
            if (mixed) only_returned = nullptr;
        }
        i32 n = 0;
        for (const Var* v : f->params) {
            if (OwnRules::name(v) == "__ret" && f->hidden) continue;
            if (usize(n) + f->hidden >= f->ty->params.size()) break; // where '...' is kept has no declared type
            OwnSlot x;
            x.var = v, x.name = String(OwnRules::name(v)), x.param = n, x.ty = r.param(f, usize(n));
            const u32 at = slot(std::move(x), v->loc.line ? v->loc : f->loc);
            slot_of[v] = at;
            OwnIns a = make(OwnOp::Arg, f->loc, b.ins[at].ty);
            a.k = n++;
            const u32 arg = put(std::move(a));
            b.args.push_back(arg);
            store(arg, at, f->loc);
        }
        body(s);
        if (!ended()) {
            if (result && !OwnRules::ptr(b.ins[result].ty)) {
                store(number(end), result, end);
            }
            ret(end);
        }
        for (u32 g : gotos)
            for (const auto& [l, at] : labels) b.ins[g].to.push_back(at), b.ins[g].pass.push_back({});
        close();
        for (OwnBlock& x : b.blocks)
            if (x.ops.empty() || b.ins[x.ops.back()].op < OwnOp::Br) {
                cur = u32(&x - b.blocks.data());
                emit(OwnOp::Stop, end, {});
            }
    }
};

}
}
