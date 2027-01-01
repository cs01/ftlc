// MIT License, see LICENSE
// --strict: what the bounds rules know and how they name it: places, pointers, and what declarations say of them.
//
// The rules are three layers, each a struct on top of the one before: BoundsBase here, BoundsRules (strict_bounds_rules.h),
// which refuses, and StrictBounds (strict_bounds.cpp), which says what each step of the flow graph does. Under them is
// Prover (strict_prove.h), which knows only numbers.

#pragma once
#include "front/parser_impl.h"
#include "front/strict_prove.h"
#include "plugin/analysis.h"

namespace Ftl {

namespace {

struct Cell {
    enum Kind : u8 { Root, Field, Deref };
    u32 up = 0;
    Kind kind = Root;
    bool followed = false; // what a test shows of it holds until a store or a call that may reach it
    bool through = false;  // a pointer is on the way here
    u64 off = 0;
    const Var* var = nullptr;
    const StructDef* sd = nullptr;
    const StrictType* type = nullptr;
    int level = 0;
    const Type* ty = nullptr;
    Vec<u32> kids;
};

// Whose memory a pointer was given: a fresh allocation is no one else's.
enum class Mem : u8 { Any, Param, Alloc };

struct PtrInfo {
    u32 at;
    u32 obj = 0;  // the place it points to
    u32 base = 0; // names the buffer
    u32 local = 0;
    Mem mem = Mem::Any;
    u32 from = 0;
    enum Unit : u8 { Elements, Bytes, Neither } unit = Elements; // what Off and Cnt count; Neither: they say nothing
    bool operator==(const PtrInfo&) const = default;
};

// A terminator is known to lie in the buffer 'base': at byte 'pos', or (without
// one) somewhere at or after its start provided 'cond' is not negative.
struct Zero {
    u32 base, pos, cond;
    bool operator==(const Zero&) const = default;
};
struct Ptr {
    enum Kind : u8 { None, Null, Single, Terminated, Wide, Unsafe };
    Lin off, cnt; // bytes
    const StructDef* sd = nullptr; // the field it was taken from
    u64 field = 0;
    const StrictType* type = nullptr;
    const Func* fn = nullptr; // a function by name
    u32 obj = 0, base = 0, local = 0, from = 0;
    int level = 0;
    Kind kind = None;
    bool known = false;    // off and cnt are
    bool literal = false;  // a string literal, or a constant array that ends in zero
    bool no_length = false;
    bool counted = false;
    bool ended = false;    // a '__null_terminated' array
    Mem mem = Mem::Any;
    bool operator==(const Ptr&) const = default;
};

struct Lv {
    const StructDef* sd = nullptr;
    u64 field = 0;
    const StrictType* type = nullptr;
    u32 at = 0;
    u32 local = 0; // the variable it is a part of
    u32 from = 0;
    int level = 0;
    Mem from_mem = Mem::Any;
    bool in_string = false; // reached through a string, whose terminator a store could be over
    bool operator==(const Lv&) const = default;
};

struct Val {
    Lin n = unknown();
    Ptr p;
    Lv at;               // a place, or where a struct was read from
    bool placed = false; // 'at' is what it is
    // One arm of a '?:', until both are done: whether it runs at all, and whether it is a counted pointer by its name.
    bool runs = false, by_name = false;
    bool operator==(const Val&) const = default;
};

// What a value says once it is known to be true or false.
struct Test {
    enum Op : u8 { True, Eq, Lt, Le } op = True; // a; a == b; a < b; a <= b
    bool flip = false;                           // the value is the opposite
    bool by_call = false;                        // a call's result says how a and b compare, as memcmp's does
    bool as_unsigned = false;                    // 128-bit numbers, known by their value read as signed
    Lin a = unknown(), b = lin(0);
    u32 text_a = 0, text_b = 0; // the string whose next character this side is
    u32 base = 0;               // side a is the byte at 'off' of this buffer: 0 there is a terminator
    Lin off;
    bool operator==(const Test&) const = default;
};

// Lengths from before the first of the assignments that replace a pointer and its count.
struct Frozen {
    u32 at;
    Lin cnt;
};

// What a declaration says of a pointer.
struct Said {
    const Expr* count = nullptr;
    const StrictNote* note = nullptr; // where a length or another terminator than 0 is written
    i64 unit = 1;
    Ptr::Kind kind = Ptr::None;
    bool unknown = false;  // a length we can't read
    bool or_null = false;
    bool single_written = false;
    bool by_default = false; // nothing written says its bounds
    const StrictType* type = nullptr; // where it was said, for what the levels inside say
    int level = -1;
};

// A pointer that was assigned before its count, or a count before it: checked at the last assignment of the group.
struct Postponed {
    const Expr* until;
    Said s;
    Ptr p;
    u32 parent;
    SrcLoc loc;
    const Expr* src;
};

struct BoundsState : Facts {
    Vec<Zero> zeros;
    Vec<PtrInfo> ptrs; // sorted by place
    Vec<Frozen> frozen;
    Vec<Postponed> postponed;
    Plugin::Pending<Val> vals;
    Plugin::Pending<Test> tests; // of the values that are one
    u32 stmt = Plugin::no_step;  // the statement of the last step
};

struct Effects {
    Vec<const Var*> reads, writes;
    Vec<Pair<const StructDef*, u64>> field_reads, field_writes;
    bool mem_read = false, mem_write = false;
};

const Expr* bare(const Expr* e) {
    while (e->kind == ExprKind::Cast) e = e->a;
    return e;
}
bool left_out(const Expr* e) { return e->kind == ExprKind::InitList && e->ty && e->ty->kind == TypeKind::Void && e->args().empty(); }

u64 field_key(const Field& f) { return u64{f.offset} << 8 | (f.bit_width ? f.bit_offset + 1u : 0u); }
u64 field_key(const Expr* m) { return u64(m->ival) << 8 | (m->bit_width ? m->bit_offset + 1u : 0u); }

bool same(const Expr* a, const Expr* b) {
    if (a->kind != b->kind) return false;
    switch (a->kind) {
        case ExprKind::Var: return a->var == b->var;
        case ExprKind::Int: return a->ival == b->ival;
        case ExprKind::Member: return a->ival == b->ival && a->bit_offset == b->bit_offset && same(a->a, b->a);
        case ExprKind::Deref:
        case ExprKind::AddrOf:
        case ExprKind::Cast: return same(a->a, b->a);
        case ExprKind::Add:
        case ExprKind::Sub:
        case ExprKind::Mul: return same(a->a, b->a) && same(a->b, b->b);
        default: return false;
    }
}

// For the order of operands: what the compiler works out itself has no effects, and what printf and its kin are
// lowered to writes only to the buffer __ftl_sink_open is given.
bool no_effects(StringView n) {
    return Libc::has(n, Libc::WritesNothing) || n.starts_with("__builtin_") || Libc::Runtime::prints(n);
}

}

struct Parser::BoundsBase : Prover {
    Parser& p;
    Func* f;
    BoundsState* st = nullptr;
    bool proven = false; // every access, not only what a '_Pre' asks of callers

    Vec<Cell> places{Cell{}};
    UnorderedMap<const Var*, u32> roots;

    UnorderedMap<const Var*, u8> var_kinds; // Ptr::Kind of a local that says nothing itself
    UnorderedSet<const Var*> one_element;   // given a pointer to one element, and nothing after
    UnorderedSet<const Var*> escapes, assigned, written;
    UnorderedSet<const Var*> decays; // an array of it is used as a pointer, which reaches no other part of it
    bool reached(const Var* v) const { return escapes.contains(v) || decays.contains(v); }
    UnorderedSet<const Var*> newly, stale; // given null or new memory; given anything else

    // ---- Errors

    bool settled = false; // the last visit, the one that reports
    bool quiet = false;   // in '__unsafe' code
    UnorderedSet<u64> told;
    void at_state(BoundsState& s) { Prover::st = st = &s; }

    bool fresh(SrcLoc loc) { return settled && told.insert(u64{loc.line} << 32 | loc.col).second; }
    // A rule about how pointers are declared and converted holds on every line, reached or not, and in '__unsafe' code
    // too: those words change what a pointer is, not what is allowed.
    void flat(SrcLoc loc, SafeC code, const char* msg) {
        if (fresh(loc)) strict_error(loc, code, msg);
    }
    // What '__unsafe' is there to allow.
    template <class T, class... Ts>
    void made_up(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (!quiet && fresh(loc)) strict_error(loc, code, fmt, a, as...);
    }
    template <class T, class... Ts>
    void flat(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (fresh(loc)) strict_error(loc, code, fmt, a, as...);
    }
    template <class T, class... Ts>
    void unproven(SrcLoc loc, SafeC code, FmtFor<T, Ts...> fmt, const T& a, const Ts&... as) {
        if (st->live && !quiet && fresh(loc)) strict_error(loc, code, fmt, a, as...);
    }

    static String of_name(u32 sym) { return String(interner().name(sym)); }
    String text(const Expr* e, int depth = 0) const {
        e = bare(e);
        if (depth > 6) return "...";
        auto side = [&](const Expr* x) {
            const ExprKind k = bare(x)->kind;
            const bool sum = k == ExprKind::Add || k == ExprKind::Sub, group = sum || k == ExprKind::BitAnd || k == ExprKind::LogOr;
            const String s = text(x, depth + 1);
            const bool alone = e->kind == ExprKind::LogAnd || e->kind == ExprKind::LogOr ? k != ExprKind::LogOr : (sum && x == e->a && e->kind == ExprKind::Add);
            return group && !alone && !bare(x)->ty->is_ptr() ? "(" + s + ")" : s;
        };
        auto two = [&](const char* op) { return side(e->a) + op + side(e->b); };
        switch (e->kind) {
            case ExprKind::Var: return e->var->name && !e->var->is_temp ? of_name(e->var->name) : String("...");
            case ExprKind::Int: return std::to_string(e->ival);
            case ExprKind::Str: return "\"...\"";
            case ExprKind::Member: {
                String name = "...";
                if (e->a->ty->sd)
                    for (const Field& x : e->a->ty->sd->fields)
                        if (field_key(x) == field_key(e) && x.name) { name = of_name(x.name); break; }
                if (e->a->kind == ExprKind::Deref && !index_of(e->a)) {
                    const bool by_value = e->a->a->ty->kind == TypeKind::Ref;
                    return text(e->a->a, depth + 1) + (by_value ? "." : "->") + name;
                }
                return text(e->a, depth + 1) + "." + name;
            }
            case ExprKind::Deref:
                if (index_of(e)) return text(e->a, depth);
                return "*" + text(e->a, depth + 1);
            case ExprKind::AddrOf:
                return e->a->ty->kind == TypeKind::Array || e->a->kind == ExprKind::Str ? text(e->a, depth + 1) : "&" + text(e->a, depth + 1);
            case ExprKind::Add:
                if (e->ty->is_ptr() && e->a->ty->is_ptr()) {
                    const Expr* by = bare(e->b);
                    const i64 size = max<i64>(e->ty->base->size, 1);
                    String i = by->kind == ExprKind::Mul && by->b->kind == ExprKind::Int ? text(by->a, depth + 1)
                        : by->kind == ExprKind::Int ? std::to_string(by->ival / size) : text(by, depth + 1);
                    return text(e->a, depth + 1) + "[" + i + "]";
                }
                return two(" + ");
            case ExprKind::Sub: return two(" - ");
            case ExprKind::Mul: return two(" * ");
            case ExprKind::Div: return two(" / ");
            case ExprKind::Rem: return two(" % ");
            case ExprKind::BitAnd: return two(" & ");
            case ExprKind::Lt: return two(" < ");
            case ExprKind::Le: return two(" <= ");
            case ExprKind::Gt: return two(" > ");
            case ExprKind::Ge: return two(" >= ");
            case ExprKind::Eq: return two(" == ");
            case ExprKind::Ne: return two(" != ");
            case ExprKind::LogAnd: return two(" && ");
            case ExprKind::LogOr: return two(" || ");
            case ExprKind::PreInc: return (e->ival < 0 ? "--" : "++") + text(e->a, depth + 1);
            case ExprKind::PostInc: return text(e->a, depth + 1) + (e->ival < 0 ? "--" : "++");
            case ExprKind::Call: return e->fn && !e->fn->dispatcher ? of_name(e->fn->name) + "(...)" : "(...)";
            case ExprKind::Comma: return text(e->b, depth + 1);
            default: return "...";
        }
    }
    static const Expr* index_of(const Expr* deref) {
        const Expr* a = deref->a;
        return a->kind == ExprKind::Add && a->ty->is_ptr() ? a : nullptr;
    }
    // ---- Places

    // main's argv, which the C standard says holds argc strings.
    bool main_args(const Var* v) const { return f->params.size() > 1 && f->params[1] == v && f->name == interner().intern("main"); }
    u32 root(const Var* v) {
        auto [it, fresh] = roots.try_emplace(v, u32(places.size()));
        if (fresh) {
            const StrictDecl* d = p.strict_ann(v);
            Cell x;
            x.var = v, x.type = d ? &d->type : nullptr, x.ty = v->ty->kind == TypeKind::Ref ? v->ty->base : v->ty;
            x.followed = !v->global && !v->tls && !(v->cv & Var::obj_vol) && !v->ty->vol && !v->ty->atomic && (!escapes.contains(v) || (v->is_temp && is_wide(v->ty)));
            if (!x.type && main_args(v)) x.type = strings();
            places.push_back(std::move(x));
        }
        return it->second;
    }
    // The type of main's argv: a counted array of strings.
    const StrictType* argv_type = nullptr;
    const StrictType* strings() {
        if (argv_type) return argv_type;
        auto* n = arena().make<StrictNote>();
        n->kind = Ann::NullTerminated;
        auto* t = arena().make<StrictType>();
        t->levels.resize(2);
        t->levels[1].add(n);
        return argv_type = t;
    }
    u32 child(u32 up, Cell::Kind kind, u64 off, const StructDef* sd, const Type* ty) {
        if (!up) return 0;
        for (u32 k : places[up].kids)
            // Members of a union have one offset, and only one of them may be a pointer.
            if (places[k].kind == kind && places[k].off == off && (places[k].followed || places[k].ty == ty)) return k;
        const Cell& u = places[up];
        Cell x;
        x.up = up, x.kind = kind, x.off = off, x.sd = sd, x.ty = ty, x.through = u.through || kind == Cell::Deref;
        // What is known of a value goes as far as Safe C's: a local, its fields, and what a local pointer points to.
        x.followed = u.followed && !(kind == Cell::Deref && u.kind != Cell::Root) && !ty->vol && !ty->atomic;
        if (kind == Cell::Deref) {
            x.type = u.type, x.level = u.level + 1;
            x.followed = x.followed && !(((u.ty->pcv | ty->cv) & Type::cv_volatile));
        } else {
            for (const Field& fd : sd->fields)
                if (field_key(fd) == off && fd.name) {
                    if (const StrictDecl* d = p.strict_ann(sd, fd)) x.type = &d->type;
                    if (fd.in_union || fd.is_volatile) x.followed = false;
                    break;
                }
            if (sd->is_union) x.followed = false;
        }
        const u32 id = u32(places.size());
        places.push_back(std::move(x));
        places[up].kids.push_back(id);
        return id;
    }
    u32 pointee(u32 ptr) {
        const Type* t = places[ptr].ty;
        return ptr && t->is_ptr() ? child(ptr, Cell::Deref, 0, nullptr, t->base) : 0;
    }
    bool followed(u32 at) const { return at && places[at].followed; }
    bool under(u32 q, u32 top) const {
        for (; q; q = places[q].up)
            if (q == top) return true;
        return false;
    }
    const Var* var_of(u32 q) const {
        for (; q && places[q].kind != Cell::Root; q = places[q].up) {}
        return q ? places[q].var : nullptr;
    }
    u32 field_named(u32 parent, u32 sym) {
        const Type* t = parent ? places[parent].ty : nullptr;
        if (!t || !t->sd) return 0;
        for (const Field& fd : t->sd->fields)
            if (fd.name == sym) return child(parent, Cell::Field, field_key(fd), t->sd, fd.ty);
        return 0;
    }

    // 128-bit integers are structs here, worked on by calls that take their address.
    // Each is known by one number, its value read as signed.
    static bool is_wide(const Type* t) {
        return t->sd && Libc::Runtime::wide_type(interner().name(t->sd->name));
    }

    // The number a place holds.
    u32 num(u32 at) { return id(Known::Num, at, 0, places[at].ty); }
    static u8 bits_of(const Cell& x) {
        for (const Field& fd : x.sd->fields)
            if (field_key(fd) == x.off) return fd.bit_width;
        return 0;
    }

    // A variable for a value of step i, of which nothing is known yet. The steps keep their names in every round of a loop.
    enum Which : u32 { Itself, Off2, Cnt2, SideA, SideB, Byte, Old, Copy };
    u32 name(Known::Kind kind, u32 i, u32 which, const Type* ty = nullptr) {
        const u32 v = id(kind, i, which, ty);
        erase_if(st->zeros, [&](const Zero& z) { return z.pos == v || z.cond == v; });
        return kill(v), v;
    }
    // A copy of l that what runs next can't change.
    Lin held(const Lin& l, u32 i, u32 which) {
        if (!l.ok || std::ranges::all_of(l.t, l.t + l.n, [&](const LinTerm& t) { return known[t.v].kind == Known::Tmp || known[t.v].kind == Known::Hold; })) return l;
        // '4*n + 8' is kept as four times a copy of n, plus 8: facts are about whole variables.
        i64 k = 0;
        for (u32 j = 0; j < l.n; ++j)
            for (i64 a = l.t[j].k < 0 ? -l.t[j].k : l.t[j].k; a;) swap(k, a), a = a % k;
        if (contains_term(l, id(Known::Hold, i, which))) return unknown();
        // A step that runs again needs its variable for the new value: what still shares the old one is not known any more.
        if (const u32 old = made(Known::Hold, i, which)) unshare(old);
        const u32 v = name(Known::Hold, i, which, l.n == 1 && l.t[0].k == 1 && !l.c ? known[l.t[0].v].ty : nullptr);
        learn_equal(lin_var(v), divided(plus(l, -l.c), k));
        return plus(lin_var(v, k), l.c);
    }
    void hold(Val& v, u32 i) {
        v.n = held(v.n, i, Itself);
        if (v.p.known) v.p.off = held(v.p.off, i, Off2), v.p.cnt = held(v.p.cnt, i, Cnt2);
    }
    void unshare(u32 v) {
        const auto lose = [&](Lin& l) {
            if (contains_term(l, v)) l = unknown();
        };
        for (auto& [i, x] : st->vals.all) lose(x.n), lose(x.p.off), lose(x.p.cnt);
        for (auto& [i, x] : st->tests.all) lose(x.a), lose(x.b), lose(x.off);
    }
    // Something is about to be written: the values that wait for their use keep what they are.
    void hold_all() {
        // Those that wait with the same value share the first one's copy: a copy for each would be a fact about every two of them.
        Vec<Pair<Lin, Lin>> copies;
        const auto one = [&](Lin& l, u32 i, u32 which) {
            if (constant(l) || !l.ok) return;
            if (auto c = std::ranges::find(copies, l, &Pair<Lin, Lin>::first); c != copies.end()) return void(l = c->second);
            const Lin was = l;
            if (l = held(l, i, which); !(l == was)) copies.push_back({was, l});
        };
        for (auto& [i, v] : st->vals.all) {
            one(v.n, i, Itself);
            if (v.p.known) one(v.p.off, i, Off2), one(v.p.cnt, i, Cnt2);
        }
        for (auto& [i, t] : st->tests.all) {
            one(t.a, i, SideA), one(t.b, i, SideB);
            if (t.base) one(t.off, i, Byte);
        }
    }

    PtrInfo& info(u32 at) {
        auto i = find(st->ptrs, at, &PtrInfo::at);
        if (i == st->ptrs.end()) i = st->ptrs.insert(std::ranges::upper_bound(st->ptrs, at, {}, &PtrInfo::at), PtrInfo{at});
        return *i;
    }
    // The characters behind 'at' may be others now.
    void forget_length(u32 at) {
        if (u32 v = made(Known::Len, at, 0)) kill(v);
        for (auto& [i, t] : st->tests.all) {
            if (t.text_a == at) t.text_a = 0;
            if (t.text_b == at) t.text_b = 0;
        }
    }
    void forget_terminator(u32 at) {
        erase_if(st->zeros, [&](const Zero& z) { return z.base == at; });
        for (auto& [i, t] : st->tests.all)
            if (t.base == at) t.base = 0;
    }
    // The pointer at 'at' is another one now: what was reached through it, or named after it, is gone.
    void forget_pointer(u32 at) {
        forget_inside(at, true);
        for (PtrInfo& x : st->ptrs) {
            if (x.obj && under(x.obj, at)) x.obj = 0;
            if (x.base == at) x.base = 0;
        }
        erase_if(st->ptrs, [&](const PtrInfo& x) { return x.at == at; });
        if (u32 v = made(Known::Off, at, 0)) kill(v);
        if (u32 v = made(Known::Cnt, at, 0)) kill(v);
        forget_length(at), forget_terminator(at);
        // A value read before keeps its bounds, but no place is called by it any more.
        for (auto& [i, v] : st->vals.all) {
            if (v.p.obj && under(v.p.obj, at)) v.p.obj = 0;
            if (v.p.base == at) v.p.base = 0;
            if (v.at.at && v.at.at != at && under(v.at.at, at)) v.at.at = 0;
        }
    }
    void forget_inside(u32 top, bool below_only = false) {
        if (!below_only) {
            if (u32 v = made(Known::Num, top, 0)) kill(v);
            if (places[top].ty && places[top].ty->is_ptr()) forget_pointer(top);
        }
        const Vec<u32> kids = places[top].kids;
        for (u32 k : kids) forget_inside(k);
    }
    // ---- What declarations say

    static bool to_const(const Type* ptr) { return ptr->const_pointee || ((ptr->pcv | ptr->base->cv) & Type::cv_const); }
    static bool holds_text(const Type* ptr) { return ptr->base->kind == TypeKind::Char && !ptr->base->alt && to_const(ptr); }
    static i64 unit_of(const Type* ptr) { return ptr->base->kind == TypeKind::Void || ptr->base->kind == TypeKind::Func ? 1 : max<i64>(ptr->base->size, 1); }
    static bool opaque(const Type* t) { return t->kind == TypeKind::Struct && t->sd && !t->sd->complete; }

    static Said read(const StrictLevel& l, const Type* ptr) {
        Said s;
        for (const StrictNote* n : l.notes) switch (n->kind) {
            case Ann::CountedBy:
            case Ann::CountedByOrNull:
            case Ann::SizedBy:
            case Ann::SizedByOrNull:
                s.kind = Ptr::Wide, s.note = n, s.count = n->exprs.empty() ? nullptr : n->exprs[0], s.unknown = !s.count;
                s.or_null |= n->kind == Ann::CountedByOrNull || n->kind == Ann::SizedByOrNull;
                s.unit = n->kind == Ann::CountedBy || n->kind == Ann::CountedByOrNull ? unit_of(ptr) : 1;
                break;
            case Ann::Nullable: s.or_null = true; break;
            case Ann::EndedBy: s.kind = Ptr::Wide, s.note = n, s.unknown = true; break;
            case Ann::NullTerminated: s.kind = Ptr::Terminated; break;
            case Ann::TerminatedBy: s.kind = Ptr::Terminated, s.note = n; break;
            case Ann::Single: s.kind = Ptr::Single, s.single_written = true; break;
            case Ann::Indexable:
            case Ann::BidiIndexable: s.kind = Ptr::Wide; break;
            case Ann::UnsafeIndexable: s.kind = Ptr::Unsafe; break;
            default: break;
        }
        return s;
    }
    static const StrictNote* count_note(const StrictType* t) {
        if (!t || t->levels.empty()) return nullptr;
        for (const StrictNote* n : t->levels[0].notes)
            if (n->kind == Ann::CountedBy || n->kind == Ann::CountedByOrNull || n->kind == Ann::SizedBy || n->kind == Ann::SizedByOrNull || n->kind == Ann::EndedBy)
                return n;
        return nullptr;
    }
    static Said said(const StrictType* t, int level, const Type* ptr) {
        static const StrictLevel none;
        if (!ptr->is_ptr() || ptr->base->kind == TypeKind::Func) return {};
        const StrictLevel& l = t && level >= 0 && usize(level) < t->levels.size() ? t->levels[usize(level)] : none;
        Said s = read(l, ptr);
        s.type = t, s.level = level;
        s.by_default = s.kind == Ptr::None;
        if (s.by_default) s.kind = holds_text(ptr) && !l.renamed_char ? Ptr::Terminated : Ptr::Single;
        return s;
    }
    // A local variable keeps the bounds of what it is given.
    Said said_local(const StrictType* t, const Type* ptr, const Var* v) const {
        Said s = said(t, 0, ptr);
        if (!s.by_default) return s;
        const auto it = var_kinds.find(v);
        s.kind = opaque(ptr->base) ? Ptr::Single : it == var_kinds.end() ? Ptr::Wide : Ptr::Kind(it->second);
        return s;
    }
    bool is_param(const Var* v) const { return contains(f->params, v); }
    // What a variable's declaration says of the pointer it is. This is where every length comes from: 'BoundsPairs' asks
    // here too, so whatever a pointer is as long as can't change without it.
    Said said_var(const Var* v, const StrictType* t) const {
        const Type* ptr = v->ty->kind == TypeKind::Ref ? v->ty->base : v->ty;
        if (!is_param(v)) return v->global ? said(t, 0, ptr) : said_local(t, ptr, v);
        Said s = said(t, 0, ptr);
        const auto counted = [&](const Expr* n) { s.kind = Ptr::Wide, s.count = n, s.unit = unit_of(ptr), s.note = nullptr, s.by_default = false; };
        if (auto it = p.strict_.array_params.find(v); it != p.strict_.array_params.end() && (!t || s.kind == Ptr::Single)) counted(it->second);
        else if (ptr->is_ptr() && main_args(v)) counted(p.var_ref(f->params[0], f->loc));
        return s;
    }
    Said said_place(u32 at) const {
        const Cell& x = places[at];
        return x.kind == Cell::Root ? said_var(x.var, x.type) : said(x.type, x.level, x.ty);
    }

    // ---- The value of a length written in an annotation

    struct Scope {
        u32 parent = 0;                  // the struct whose fields it names
        const Vec<Lin>* args = nullptr;  // the arguments of the call it is about
        const StructDef* sd = nullptr;   // a braced list being read
        const Vec<Val>* entries = nullptr;
        bool plain = false;              // a '_Pre', read over whole numbers that never wrap
    };
    Lin length(const Expr* e, const Scope& in) {
        switch (e->kind) {
            case ExprKind::Int: {
                Lin l = lin(e->ival);
                l.written = true;
                return l;
            }
            case ExprKind::Cast: return length(e->a, in);
            // Worked out as the program would: a sum that may wrap has no known value.
            case ExprKind::Add:
            case ExprKind::Sub:
            case ExprKind::Mul: {
                const Lin a = length(e->a, in), b = length(e->b, in);
                if (in.plain) return e->kind == ExprKind::Add ? plus(a, b) : e->kind == ExprKind::Sub ? minus(a, b) : unknown();
                const Lin r = e->kind == ExprKind::Add ? add(a, b) : e->kind == ExprKind::Sub ? sub(a, b)
                    : constant(b) ? scaled(a, b.c) : constant(a) ? scaled(b, a.c) : unknown();
                return constant(r) || fits(r, e->ty) ? r : unknown();
            }
            case ExprKind::Var: {
                if (auto [sd, sym] = p.strict_field_of(e->var); sd) {
                    if (in.entries) {
                        for (usize i = 0; i < in.sd->fields.size(); ++i)
                            if (in.sd->fields[i].name == sym) return i < in.entries->size() ? (*in.entries)[i].n : lin(0);
                        return unknown();
                    }
                    const u32 at = field_named(in.parent, sym);
                    return followed(at) ? lin_var(ranged(num(at))) : unknown();
                }
                if (const int i = p.strict_param_index(e->var); i >= 0 && in.args) return usize(i) < in.args->size() ? (*in.args)[usize(i)] : unknown();
                const Var* v = e->var;
                if (const int i = p.strict_param_index(v); i >= 0 && !contains(f->params, v) && usize(i) + f->hidden < f->params.size())
                    v = f->params[usize(i) + f->hidden];
                if (v->is_const && v->const_init) return lin(v->const_value);
                const u32 at = root(v);
                return followed(at) && v->ty->is_integer() ? lin_var(ranged(num(at))) : unknown();
            }
            case ExprKind::Deref: {
                const Expr* x = bare(e->a);
                if (x->kind != ExprKind::Var || in.args) return unknown();
                const Var* v = x->var;
                if (const int i = p.strict_param_index(v); i >= 0 && !contains(f->params, v) && usize(i) + f->hidden < f->params.size())
                    v = f->params[usize(i) + f->hidden];
                const u32 at = pointee(root(v));
                return followed(at) && places[at].ty->is_integer() ? lin_var(ranged(num(at))) : unknown();
            }
            default: return unknown();
        }
    }
    Ptr one_object(const Type* ptr) {
        Ptr v;
        v.kind = Ptr::Single, v.known = true, v.off = lin(0), v.cnt = lin(sized(ptr) ? ptr->base->size : 0);
        return v;
    }
    static bool sized(const Type* ptr) { return ptr->base->kind != TypeKind::Void && ptr->base->kind != TypeKind::Func && ptr->base->size; }

    // The value of a pointer declared as s, read from a place or returned by a call.
    Ptr declared(const Said& s, const Type* t, const Scope& in, u32 at) {
        Ptr v;
        switch (s.kind) {
            case Ptr::Single: v = one_object(t); break;
            case Ptr::Wide:
                v.kind = Ptr::Wide;
                if (s.count) {
                    const Lin n = length(s.count, in);
                    v.counted = true;
                    v.off = lin(0), v.cnt = times(n, s.unit), v.known = v.cnt.ok;
                    // A pointer that is never null has a length that is never negative.
                    if (v.known && !s.or_null) learn(times(n, -1));
                }
                break;
            default: v.kind = s.kind, v.off = lin(0); break;
        }
        v.base = at;
        return v;
    }

};

}
