// MIT License, see LICENSE
// --strict: what the bounds rules refuse, given what is known where a step runs.

#pragma once
#include "front/strict_bounds.h"

namespace Ftl {

struct Parser::BoundsRules : Parser::BoundsBase {
    UnorderedMap<const Expr*, bool> impure_memo;

    // ---- What running an expression reads and writes

    bool impure(const Expr* e) {
        if (!e) return false;
        switch (e->kind) {
            case ExprKind::Int:
            case ExprKind::Float:
            case ExprKind::Str:
            case ExprKind::Var:
            case ExprKind::FuncRef: return false;
            case ExprKind::Assign:
            case ExprKind::PreInc:
            case ExprKind::PostInc:
            case ExprKind::Call:
            case ExprKind::StmtExpr:
            case ExprKind::Syscall:
            case ExprKind::Ovf: return true;
            default: break;
        }
        auto it = impure_memo.find(e);
        if (it != impure_memo.end()) return it->second;
        const bool r = impure(e->a) || impure(e->b) || impure(e->third()) || any_of(e->args(), [&](const Expr* x) { return impure(x); });
        return impure_memo[e] = r;
    }
    void effects(const Expr* e, Effects& x) const {
        if (!e) return;
        auto wrote_to = [&](const Expr* lv) {
            if (lv->kind == ExprKind::Var) x.writes.push_back(lv->var), x.mem_write |= lv->var->global;
            else if (lv->kind == ExprKind::Member) x.field_writes.push_back({lv->a->ty->sd, field_key(lv)}), effects(lv->a, x);
            else x.mem_write = true;
        };
        switch (e->kind) {
            case ExprKind::Var: return void(e->var->global ? (void)(x.mem_read = true) : x.reads.push_back(e->var));
            case ExprKind::Member: x.field_reads.push_back({e->a->ty->sd, field_key(e)}); break;
            case ExprKind::AddrOf: {
                // Taking an address reads what leads to the place, not the place.
                const Expr* at = e->a;
                while (at->kind == ExprKind::Member) at = at->a;
                return at->kind == ExprKind::Var ? void() : effects(at->kind == ExprKind::Deref ? at->a : at, x);
            }
            case ExprKind::Deref: x.mem_read |= e->a->ty->kind != TypeKind::Ref; break;
            case ExprKind::Assign: wrote_to(e->a), effects(e->b, x); if (e->a->kind != ExprKind::Var) effects(e->a, x); return;
            case ExprKind::PreInc:
            case ExprKind::PostInc: wrote_to(e->a); break;
            case ExprKind::Call:
                if (!e->fn || !no_effects(interner().name(e->fn->name))) x.mem_write = true;
                break;
            case ExprKind::Syscall:
            case ExprKind::Ovf: x.mem_write = true; break;
            case ExprKind::StmtExpr: effects(e->body_stmt(), x); break;
            default: break;
        }
        effects(e->a, x), effects(e->b, x), effects(e->third(), x);
        for (const Expr* a : e->args()) effects(a, x);
    }
    void effects(const Stmt* s, Effects& x) const {
        if (!s) return;
        effects(s->expr, x), effects(s->init, x), effects(s->body, x), effects(s->else_stmt(), x), effects(s->step_expr(), x);
        for (const Stmt* k : s->list()) effects(k, x);
    }
    // C fixes no order for the operands of most operators, so when one may change
    // what the other reads neither value is known.
    bool collide(const Expr* a, const Expr* b) {
        const bool ia = impure(a), ib = impure(b);
        if (!ia && !ib) return false;
        Effects x, y;
        effects(a, x), effects(b, y);
        auto disturbs = [&](const Effects& w, const Effects& r) {
            for (const Var* v : r.reads)
                if (contains(w.writes, v) || (w.mem_write && reached(v))) return true;
            for (const auto& q : r.field_reads)
                if (w.mem_write || contains(w.field_writes, q)) return true;
            return r.mem_read && w.mem_write;
        };
        return disturbs(x, y) || disturbs(y, x);
    }

    // The order FTLC runs them in is not one to rest a proof on.
    void unordered(const Expr* a, const Expr* b, SrcLoc loc) {
        if (!proven || (!impure(a) && !impure(b))) return;
        Effects x, y;
        effects(a, x), effects(b, y);
        for (const bool first : {true, false})
            for (const Var* v : (first ? x : y).writes)
                if (!v->is_temp && contains((first ? y : x).reads, v))
                    return unproven(loc, SafeC::OrderOfEvaluation,
                                    "'{}' is changed by one operand and read by the other, in no fixed order; change it in a statement of its own", of_name(v->name));
    }

    // ---- Accesses and conversions

    // An array whose length is known only once it runs has no size to compare with.
    static bool run_time_size(const Type* t) { return t->kind == TypeKind::Array && (t->vla() || run_time_size(t->base)); }
    void access(const Expr* e, const Ptr& v) {
        const Type* t = e->ty;
        if (v.no_length) {
            flat(e->loc, SafeC::LengthUnknown,
                 "'{}' has no length, so no access to its elements can be proven; declare one with '__counted_by(n)'", text(e));
            return;
        }
        if (v.kind == Ptr::Unsafe) {
            const int before = diag_errors();
            unproven(e->loc, SafeC::UncheckedPointer, "'{}' goes through a pointer nothing bounds ('__unsafe_indexable' or '_Unchecked'); "
                                "do it in '__unsafe' code, or give the pointer a length", text(e));
            return p.strict_told_early(before);
        }
        if (v.kind != Ptr::Wide || !proven || t->kind == TypeKind::Func) return;
        if (!v.known || run_time_size(t)) return unproven(e->loc, SafeC::NotProven,
                                      "cannot prove that '{}' is in bounds: the length of what it points into is not known here", text(e));
        const bool low = proves(times(v.off, -1)), high = below(plus(v.off, i64(t->size)), v.cnt);
        if (!low && !high)
            unproven(e->loc, SafeC::NotProven, "cannot prove that '{}' is in bounds; test the index against 0 and the length first", text(e));
        else if (!low)
            unproven(e->loc, SafeC::NotProven, "cannot prove that '{}' is not before the start; test that the index is not negative first", text(e));
        else if (!high)
            unproven(e->loc, SafeC::NotProven, "cannot prove that '{}' is before the end; test the index against the length first", text(e));
    }

    // ptr, whose value is v, moves by d bytes: 'index' where that is written as one.
    void may_move(const Ptr& v, const Expr* ptr, const Lin& d, i64 u, SrcLoc loc, bool index) {
        switch (v.kind) {
            case Ptr::Single:
                // Not a 'va_list', which 'va_arg' moves.
                if (!p.strict_.va_moves.contains(ptr) || !quiet)
                    flat(loc, SafeC::LengthUnknown, "'{}' points to one element, so it can't be {}; declare its length with '__counted_by(n)'",
                         text(ptr), index ? "indexed past 0" : "moved");
                return;
            case Ptr::Terminated:
                if (index)
                    flat(loc, SafeC::LengthUnknown, "'{}' is a string, whose length is not known, so it can only be read one step at a time; "
                              "take its bounds with '__null_terminated_to_indexable'", text(ptr));
                else if (!is_const(d, u))
                    flat(loc, SafeC::Terminator, "'{}' is a string, so it can only move forward by one; take its bounds with "
                              "'__null_terminated_to_indexable'", text(ptr));
                else if (const Expr* s = bare(ptr); proven && !(s->kind == ExprKind::Var && contains(st->nonzero, made(Known::Len, root(s->var), 0))))
                    unproven(loc, SafeC::NotProven,
                             "cannot prove that this does not step past the terminator of '{}'; test '*{}' first", text(ptr), text(ptr));
                return;
            case Ptr::Wide:
                if (constant(d) && d.c < 0 && says(v, Ann::Indexable))
                    flat(loc, SafeC::OutOfBounds,
                         "'{}' is '__indexable', which keeps no lower bound, so it can't move back; declare it '__bidi_indexable'", text(ptr));
                if (const Expr* x = bare(ptr); x->kind == ExprKind::Var && one_element.contains(x->var))
                    made_up(loc, SafeC::OutOfBounds, "'{}' was given a pointer to one element, so it can't be moved or indexed past 0; "
                              "declare the length where that pointer comes from", text(ptr));
                if (index && constant(d) && st->live && ptr->kind == ExprKind::AddrOf && ptr->a->ty->kind == TypeKind::Array && ptr->a->ty->count > 0
                    && (d.c < 0 || d.c / u >= ptr->a->ty->count))
                    made_up(loc, SafeC::OutOfBounds, "'{}' has {} elements, so there is none at {}", text(ptr), ptr->a->ty->count, floor_div(d.c, u));
                return;
            default: return;
        }
    }

    // e is '_Take(lv)', which leaves null in lv, and 0 in its count.
    void may_take(const Expr* e, const Expr* lv, const Said& s) {
        if (!s.count) return;
        const Expr* n = bare(s.count);
        if (lv->kind == ExprKind::Member && n->kind != ExprKind::Int && !(n->kind == ExprKind::Var && p.strict_field_of(n->var).first))
            flat(e->loc, SafeC::CountChanged, "'_Take' of '{}' would lose its bounds: its length is not one field or a constant; "
                         "read the length into a local first", text(lv));
        if (const StrictNote* by = p.strict_forge(e); by && by->by_address)
            flat(e->loc, SafeC::CountChanged,
                 "'_Take' of '{}' would lose its bounds: its length is read through the field's name; take the field itself", text(lv));
    }

    // A call through a pointer would not prove what the function asks.
    void function_value(const Expr* e, const Func* fn, Val& v) {
        v.p.fn = fn;
        if (const StrictDecl* d = fn ? p.strict_ann(fn) : nullptr) v.p.type = &d->type;
        if (fn && p.strict_flag(fn, Ann::Pre))
            made_up(e->loc, SafeC::NotProven,
                    "'{}' has a '_Pre', which a call through a pointer would not prove; call it by name", of_name(fn->name));
    }
    // A call through a pointer goes by the pointer's type, so a function put there must
    // take pointers of the same kinds.
    void callback(const Ptr& v, const StrictType* to, const Type* t, SrcLoc loc) {
        if (!v.fn || t->base->kind != TypeKind::Func) return;
        const StrictFn *want = to ? to->fn : nullptr, *have = v.type ? v.type->fn : nullptr;
        const auto &as = t->base->params, &bs = v.fn->ty->params;
        for (usize i = 0; i < as.size() && i < bs.size(); ++i) {
            const Type *a = as[i], *b = bs[i];
            for (int k = 0; a->is_ptr() && b->is_ptr() && a->base->kind != TypeKind::Func; ++k, a = a->base, b = b->base) {
                const Said x = said(want && i < want->params.size() ? &want->params[i] : nullptr, k, a);
                const Said y = said(have && i < have->params.size() ? &have->params[i] : nullptr, k, b);
                if (x.kind == y.kind) continue;
                flat(loc, SafeC::FunctionType,
                     "parameter {} of this function has other bounds than the pointer's type says, and a caller goes by the type; "
                     "annotate both the same way", i + 1);
                return;
            }
        }
    }

    // Where a pointer goes, which decides what may be converted on the way.
    enum Use : u8 { Store, Argument, Result, Cast, Initial };

    struct Site {
        Lin bytes = unknown();      // a counted place: the length it needs
        String callee; // for a call
        bool library = false;
    };
    // v goes to a place declared as s.
    static bool says(const Ptr& x, Ann a) { return x.type && x.level >= 0 && usize(x.level) < x.type->levels.size() && x.type->levels[usize(x.level)].has(a); }
    static bool other_end(const Ptr& x) { return says(x, Ann::TerminatedBy); }
    static bool incomplete(const Type* t) { return t->is_ptr() && (t->base->kind == TypeKind::Void || opaque(t->base)); }
    // A pointer to 'void' or to a struct with no body, where no cast says what is there.
    bool points_to_nothing(const Expr* e) const {
        for (;; e = e->a) {
            if (p.strict_forge(e)) return false;
            if (e->kind != ExprKind::Cast || e->spelled || !e->a->ty->is_ptr()) return incomplete(e->ty);
        }
    }
    static bool volatile_in(const Expr* e) {
        if (!e) return false;
        if (e->kind == ExprKind::Var && (e->var->ty->vol || (e->var->ty->cv & Type::cv_volatile) || (e->var->cv & Var::obj_vol))) return true;
        return volatile_in(e->a) || volatile_in(e->b) || volatile_in(e->third());
    }
    void give(const Ptr& x, const Said& s, const Type* t, const Expr* src, SrcLoc loc, Use use, const Site& site) {
        if (use != Argument && nested_mismatch(src, said(s.type, s.level + 1, t->base), t))
            return flat(loc, SafeC::LengthUnknown,
                        "'{}' keeps bounds next to its pointer, and this would point to a pointer without them; declare it '__single'",
                        text(src->a));
        if (x.kind == Ptr::Null || x.kind == Ptr::None || s.kind == Ptr::None) return;
        if (t->base->is_ptr() && t->base->base->size == 1 && (x.obj || x.type) && !site.library) {
            // A store through this pointer would put a string where none is expected, or lose that there is one.
            const Said have = x.obj ? said_place(x.obj) : said(x.type, x.level + 1, t->base), want = said(s.type, s.level + 1, t->base);
            // '__unsafe' code may say that there is one, and a cast there may say anything.
            const bool vouched = quiet && (want.kind == Ptr::Terminated || (src->kind == ExprKind::Cast && src->a->kind == ExprKind::Cast && src->a->spelled));
            if (have.kind != Ptr::None && want.kind != Ptr::None && (have.kind == Ptr::Terminated) != (want.kind == Ptr::Terminated) && !vouched)
                return flat(loc, SafeC::Terminator, "only one of '{}' and what it is given to says that the pointer inside is '__null_terminated'; "
                                 "declare both the same", text(src));
        }
        if (s.kind == Ptr::Wide && !s.count && x.kind == Ptr::Single && !x.counted && points_to_nothing(src))
            return flat(loc, SafeC::LengthUnknown,
                        "'{}' does not say what it points to, so it has no bounds to give this pointer; declare this one '__single'", text(src));
        const bool raw = t->base->kind == TypeKind::Void, text_type = raw || t->base->size == 1;
        switch (s.kind) {
            case Ptr::Single:
                if (x.kind == Ptr::Unsafe && use != Cast)
                    return flat(loc, SafeC::LengthUnknown, "'{}' has no bounds ('__unsafe_indexable'), and this needs a pointer to a whole object; "
                                     "convert it in '__unsafe' code", text(src));
                if (x.kind == Ptr::Terminated && text_type && use != Cast)
                    return flat(loc, SafeC::Terminator,
                                "'{}' is a string, and this pointer would lose that; declare the destination '__null_terminated'", text(src));
                if (x.kind != Ptr::Wide || !proven) return;
                if (!x.known || run_time_size(t->base))
                    return unproven(loc, SafeC::NotProven, "cannot prove that '{}' points to a whole element, as a pointer without a length must: "
                                         "its length is not known here", text(src));
                if (!proves(times(x.off, -1)) || !below(plus(x.off, raw ? 1 : i64(t->base->size)), x.cnt))
                    unproven(loc, SafeC::NotProven, "cannot prove that '{}' points to a whole element, as a pointer without a length must; "
                                  "test the index against the length first", text(src));
                return;
            case Ptr::Terminated: return to_string(x, src, loc, use, site);
            case Ptr::Wide:
                if (x.kind == Ptr::Unsafe)
                    return flat(loc, SafeC::LengthUnknown, "'{}' has no bounds ('__unsafe_indexable') to give this pointer", text(src));
                if (x.kind == Ptr::Terminated && use != Cast)
                    return flat(loc, SafeC::Terminator, "'{}' is a string, and finding its length means reading to the terminator; "
                                     "say so with '__null_terminated_to_indexable'", text(src));
                if (s.count && volatile_in(s.count))
                    return flat(loc, SafeC::CountChanged,
                                "the count of this pointer is 'volatile', so it can change between the bounds check and the use; remove 'volatile'");
                if (s.count) holds(x, site.bytes, src, loc, site);
                return;
            case Ptr::Unsafe:
                if (use != Argument || site.callee.empty()) return;
                if (x.kind == Ptr::Wide && !x.literal)
                    flat(loc, SafeC::LengthUnknown,
                         "'{}' has bounds, and '{}' would use it without them; use a function that takes the length", text(src), site.callee);
                return;
            default: return;
        }
    }
    void holds(const Ptr& x, const Lin& bytes, const Expr* src, SrcLoc loc, const Site& site) {
        if (x.no_length) return;
        const Lin end = plus(x.off, bytes);
        // Too small by what is written right here: a named array, or a pointer to one element.
        const Expr* named = bare(src);
        const bool in_sight = (named->kind == ExprKind::AddrOf && named->a->kind == ExprKind::Var && named->a->ty->kind == TypeKind::Array) || (x.kind == Ptr::Single && !x.counted);
        if (in_sight && x.known && constant(x.cnt) && constant(end) && bytes.written && end.c > x.cnt.c)
            return flat(loc, SafeC::OutOfBounds, "'{}' has {} bytes here, and its count says {}", text(src), x.cnt.c - x.off.c, bytes.c);
        if (!proven) return;
        // What is left after the start is a value of its own: 8 - s is not one the prover works with.
        if (x.known && proves(times(x.off, -1)) && below(x.off, x.cnt) && proves(times(bytes, -1)))
            if (const Lin left = constant(x.cnt) && p.strict_.const_offsets.contains(src) ? unknown() : sub(x.cnt, x.off); left.ok && below(bytes, left)) return;
        if (site.callee.empty())
            unproven(loc, SafeC::NotProven,
                     "cannot prove that '{}' holds as many elements as its count says; assign a count it is known to hold", text(src));
        else
            unproven(loc, SafeC::NotProven,
                     "cannot prove that '{}' holds as much as the size or count passed to '{}' with it; compare them before the call",
                     text(src), site.callee);
    }
    void to_string(const Ptr& x, const Expr* src, SrcLoc loc, Use use, const Site& site) {
        if (x.kind == Ptr::Terminated) return;
        if (x.literal && (is_const(x.off, 0) || use != Argument)) return;
        if (use != Argument || x.kind != Ptr::Wide)
            return made_up(loc, SafeC::Terminator,
                           "nothing shows that '{}' ends with a terminator; pass it to a function that takes a string, or declare it "
                           "'__null_terminated' where it comes from", text(src));
        if (!proven) return;
        const bool inside = x.known && proves(times(x.off, -1));
        for (const Zero& z : Vec<Zero>(st->zeros))
            if (inside && x.base && z.base == x.base
                && (z.pos ? below(x.off, lin_var(z.pos)) : is_const(x.off, 0) && proves(times(lin_var(z.cond), -1))))
                return;
        if (x.literal && inside && below(plus(x.off, 1), x.cnt)) return;
        unproven(loc, SafeC::NotProven, "cannot prove that a terminator lies within '{}'{}", text(src),
                 site.callee.empty() ? String() : " before '" + site.callee + "' reads it as a string");
    }

    static bool holds_pointer(const Type* t) {
        while (t->kind == TypeKind::Array) t = t->base;
        return t->sd && !t->sd->is_union && any_of(t->sd->fields, [](const Field& x) { return x.ty->is_ptr() || holds_pointer(x.ty); });
    }

    // ---- Calls

    struct Call {
        const Expr* e;
        const Func* fn;
        StringView name{};
        String said{}; // how a message names it
        const StrictFn* type = nullptr;
        bool pointer = false, system = false;
        const Libc::Fn* lib = nullptr;
        Vec<Val> vals{};
        // The arguments as the annotations number them: their values, and which of the call's they are.
        Vec<Lin> numbers{};
        Vec<u32> where{};
        const Expr* arg(usize i) const { return e->args()[where[i]]; }
        const Ptr& ptr(usize i) const { return vals[where[i]].p; }
        SrcLoc loc(usize i) const { return arg(i)->loc.line ? arg(i)->loc : e->loc; }
        const StrictType* param(usize i) const { return type && i < type->params.size() ? &type->params[i] : nullptr; }
    };
    static Lin times_known(const Lin& a, const Lin& b) { return constant(b) ? times(a, b.c) : constant(a) ? times(b, a.c) : unknown(); }

    // A parameter whose type says what a call reaches through it.
    static bool says_itself(const Type* t) {
        const StructDef* sd = t->base->kind == TypeKind::Struct ? t->base->sd : nullptr;
        return holds_text(t) || opaque(t->base) || (sd && Libc::file(interner().name(sd->name)));
    }
    // What the call needs of its arguments.
    void may_call(const Call& c) {
        const Scope in{0, &c.numbers};
        for (usize i = 0; i < c.where.size(); ++i) {
            const Type* t = c.where[i] < c.fn->ty->params.size() ? c.fn->ty->params[c.where[i]] : nullptr;
            if (!t || !t->is_ptr()) continue;
            if (t->base->kind == TypeKind::Func) callback(c.ptr(i), c.param(i), t, c.loc(i));
            else argument(c, i, t, in);
        }
        if (c.lib && (c.lib->facts & Libc::KeptApart)) kept_apart(c);
        if (Libc::has(c.name, Libc::TakesCharacter) && !c.numbers.empty() && proven
            && !(proves(plus(lin(-1), c.numbers[0], -1)) && proves(plus(c.numbers[0], -255))))
            unproven(c.loc(0), SafeC::NotProven,
                     "cannot prove that the argument of '{}' is EOF or the value of an unsigned char (-1 to 255); "
                     "pass '(unsigned char)' of it", c.said);
        if (!c.pointer) precondition(c.e, c.fn, in);
        if (!Libc::has(c.name, Libc::Scans) && c.name != Libc::Runtime::scan) return;
        for (const Expr* a : c.e->args())
            if (const Expr* s = bare(a); s->kind == ExprKind::AddrOf && s->a->kind == ExprKind::Str) {
                if (reads_without_end(p.lx_.strings[usize(s->a->ival)]))
                    flat(c.e->loc, SafeC::FormatString,
                         "{} with no width can write past the end of the buffer; write the width, as in {} for 16 bytes", "'%s' or '%['", "'%15s'");
                break;
            }
    }
    // Two places in one buffer, whose distance is known. Of two buffers nothing here says that they are the same.
    void kept_apart(const Call& c) {
        const Ptr &a = c.ptr(0), &b = c.ptr(1);
        if (!proven || !a.base || a.base != b.base) return;
        const Lin n = reach(c, *Libc::memory(c.lib, 0), c.fn->ty->params[c.where[0]]);
        if (a.known && b.known && (below(plus(a.off, n), b.off) || below(plus(b.off, n), a.off))) return;
        unproven(c.loc(0), SafeC::NotProven, "cannot prove that '{}' and '{}', which are in one buffer, don't overlap for as long as this copies; "
                 "use 'memmove'", text(c.arg(0)), text(c.arg(1)));
    }
    // How many bytes the call reaches through an argument, if its row says that in numbers.
    static Lin reach(const Call& c, const Libc::Memory& m, const Type* t) {
        const auto arg = [&](i8 k) { return usize(k) < c.numbers.size() ? c.numbers[usize(k)] : unknown(); };
        Lin n = m.kind == Libc::Memory::Fixed ? lin(m.fixed) : arg(m.size);
        n.written |= m.kind == Libc::Memory::Fixed;
        return m.kind == Libc::Memory::Elements ? times(n, unit_of(t)) : m.times >= 0 ? times_known(n, arg(m.times)) : n;
    }
    void argument(const Call& c, usize i, const Type* t, const Scope& in) {
        const Expr* a = c.arg(i);
        const Ptr& x = c.ptr(i);
        const SrcLoc loc = c.loc(i);
        const StrictType* pt = c.param(i);
        Said s = param_said(c, pt, i, t);
        Site site;
        site.callee = c.said, site.library = c.system;
        if (s.count) site.bytes = times(length(s.count, in), s.unit);
        if (c.lib && !(pt && !pt->levels.empty() && read(pt->levels[0], t).kind != Ptr::None)) {
            const Libc::Memory* m = Libc::memory(c.lib, i);
            if (!m && !says_itself(t) && c.lib->ban == Libc::Ban::None) // one with a ban is refused for its reason
                return made_up(loc, SafeC::UncheckedCall,
                            "nothing says how much memory '{}' reaches through argument {}: call it from a small '__unsafe' function that checks it",
                            c.said, i + 1);
            if (m && m->kind == Libc::Memory::Text) s.kind = Ptr::Terminated;
            else if (m && m->kind != Libc::Memory::One) s.kind = Ptr::Wide, s.count = a, site.bytes = reach(c, *m, t);
        }
        const bool string = x.kind == Ptr::Terminated;
        if (s.kind == Ptr::Unsafe && (Libc::has(c.name, Libc::AnySize) || (string && Libc::has(c.name, Libc::TakesStrings)))) return;
        if (s.kind == Ptr::Unsafe && string && !x.literal)
            return flat(loc, SafeC::Terminator,
                        "'{}' is a string, and '{}' would read it with no limit; use a function that takes a string", text(a), c.said);
        if (c.system && Libc::has(c.name, Libc::AnySize)) return;
        if (nested_mismatch(bare(a), said(pt, 1, t->base), t))
            return flat(loc, SafeC::LengthUnknown, "'{}' keeps bounds next to its pointer, and '{}' would store a pointer without them; "
                        "declare it with the annotation the parameter has", text(bare(a)->a), c.said);
        if (c.system && Libc::has(c.name, Libc::WantsEnd) && x.kind == Ptr::Wide && !x.literal)
            return made_up(loc, SafeC::UncheckedCall,
                        "'{}' reads until a terminator, and '{}' is a buffer that need not have one: use 'memcmp' to compare the start of a buffer", c.said, text(a));
        if (c.system && Libc::has(c.name, Libc::StopsAtEnd) && !other_end(x) && (string || x.ended)) return;
        if (s.kind == Ptr::Terminated && x.kind == Ptr::Wide && !x.literal) as_string(c, u32(i), x);
        give(x, s, t, a, loc, Argument, site);
    }
    Said param_said(const Call& c, const StrictType* pt, usize i, const Type* t) const {
        Said s = said(pt, 0, t);
        if (!pt && c.system && t->base->kind == TypeKind::Char && Libc::has(c.name, Libc::AnySize)) s.kind = Ptr::None;
        const StrictFn* fn = c.type;
        const Var* v = fn && i < fn->vars.size() ? fn->vars[i] : !c.pointer && i + c.fn->hidden < c.fn->params.size() ? c.fn->params[i + c.fn->hidden] : nullptr;
        if (v && s.kind == Ptr::Single && !s.single_written)
            if (auto it = p.strict_.array_params.find(v); it != p.strict_.array_params.end())
                s.kind = Ptr::Wide, s.count = it->second, s.unit = unit_of(t);
        return s;
    }
    // ---- A buffer passed as a string: its terminator is looked for before the call,
    // so nothing may keep the pointer, or change the buffer, after that.

    // i counts from the first parameter in the source.
    bool only_for_call(const Func* fn, u32 i, Vec<Pair<const Func*, u32>>& seen) const {
        if (const StrictType* t = p.strict_param(fn, i); t && any_of(t->levels, [](const StrictLevel& l) { return l.has(Ann::Noescape); })) return true;
        const StringView n = interner().name(fn->name);
        if (Libc::has(n, Libc::KeepsString)) return false;
        if (Libc::has(n, Libc::ReadsString) || fn->runtime || p.strict_declared_outside(fn->loc.line)) return true;
        auto it = p.strict_.string_uses.find(fn);
        if (it == p.strict_.string_uses.end() || i >= it->second.size() || it->second[i].kept) return false;
        // Functions that only pass it around in a circle never store it.
        if (contains(seen, Pair<const Func*, u32>{fn, i})) return true;
        seen.push_back({fn, i});
        return none_of(it->second[i].passed, [&](const auto& x) { return !only_for_call(x.first, x.second, seen); });
    }
    // The variable a pointer expression starts from.
    static const Var* starts_from(const Expr* e, bool through = false) {
        for (;;) {
            e = bare(e);
            if (e->kind == ExprKind::Var) return e->var;
            if ((e->kind == ExprKind::Add || e->kind == ExprKind::Sub) && e->ty->is_ptr()) e = e->a->ty->is_ptr() ? e->a : e->b;
            else if (e->kind == ExprKind::AddrOf || (through && (e->kind == ExprKind::Member || e->kind == ExprKind::Deref))) e = e->a;
            else return nullptr;
        }
    }
    static bool holds_writable(const Type* t, int depth = 0) {
        while (t->kind == TypeKind::Array) t = t->base;
        return t->sd && depth < 8 && any_of(t->sd->fields, [&](const Field& x) {
            const Type* q = x.ty;
            while (q->kind == TypeKind::Array) q = q->base;
            return q->is_ptr() ? !to_const(q) && q->base->kind != TypeKind::Func : holds_writable(q, depth + 1);
        });
    }
    bool calls_ours(const Expr* e) const {
        if (!e) return false;
        if (e->kind == ExprKind::Call && (!e->fn || e->fn->dispatcher || !(e->fn->runtime || p.strict_declared_outside(e->fn->loc.line)))) return true;
        return calls_ours(e->a) || calls_ours(e->b) || calls_ours(e->third()) || any_of(e->args(), [&](const Expr* x) { return calls_ours(x); });
    }
    bool owned(const StrictType* t) const { return t && !t->levels.empty() && t->levels[0].has(Ann::Owned); }
    bool owner(const Var* v) const {
        const StrictDecl* d = v->global ? nullptr : p.strict_ann(v);
        return d && owned(&d->type);
    }
    // Argument i is a buffer the callee reads as a string, so its terminator has to stay where it was found until the
    // call is over: nothing keeps the pointer, returns it, or can write to the buffer meanwhile.
    void as_string(const Call& c, u32 i, const Ptr& x) {
        const Expr* src = c.arg(i);
        // What finds or returns a place in an array that is declared to keep its terminator returns a string.
        const Expr* whole = bare(src);
        const StrictDecl* kept = whole->kind == ExprKind::Var && whole->ty->kind == TypeKind::Array ? p.strict_ann(whole->var) : nullptr;
        const bool string = kept && kept->type.array.has(Ann::NullTerminated);
        Vec<Pair<const Func*, u32>> seen;
        if (!c.pointer && !only_for_call(c.fn, i, seen)) {
            const Var* param = c.where[i] < c.fn->params.size() ? c.fn->params[c.where[i]] : c.type && i < c.type->vars.size() ? c.type->vars[i] : nullptr;
            const String name = param && param->name ? of_name(param->name) : "parameter " + std::to_string(i + 1);
            made_up(c.loc(i), SafeC::Terminator, "'{}' may keep the pointer to '{}', and a later write to the buffer could erase its terminator; "
                   "annotate '{}' '_Noescape', or pass a string", name, text(src), name);
        }
        // Whether a result or an argument of this type has nothing to do with the buffer.
        const auto outside = [](const StrictType* t) { return t && !t->levels.empty() && (t->levels[0].has(Ann::Owned) || t->levels[0].has(Ann::Static) || t->levels[0].has(Ann::Unchecked)); };
        const Type* result = c.e->ty;
        const StrictType* ret = c.type ? &c.type->ret : nullptr;
        if (c.system) {
            const bool stores_end = c.lib && c.lib->own == OwnLib::EndOut && !string && c.where.size() > 1 && !Parser::null_ptr_const(c.arg(1));
            if (stores_end)
                made_up(c.loc(i), SafeC::Terminator, "'{}' would set a pointer into '{}', which can still be changed, so it is not a string; pass NULL for the end, or a string", c.said, text(src));
            if (!string && result->is_ptr() && result->base->kind == TypeKind::Char && !Libc::has(c.name, Libc::OtherResult))
                made_up(c.loc(i), SafeC::Terminator, "what '{}' returns points into '{}', which can still be changed, so it is not a string; search a string instead", c.said, text(src));
        } else if (!outside(ret) && (result->is_struct() || (result->is_ptr() && said(ret, 0, result).kind == Ptr::Terminated))) {
            bool first = true;
            for (u32 k = 0; k < i; ++k) first &= !(c.arg(k)->ty->is_struct() || (c.arg(k)->ty->is_ptr() && !outside(c.param(k))));
            if (first) made_up(c.loc(i), SafeC::Terminator, "the result may be a string inside '{}', which can still be changed; pass a string, or copy it first", text(src));
        }
        const Var *buf = starts_from(src), *in = var_of(x.local);
        const auto array = [](const Var* v) { return v->ty->kind == TypeKind::Array; };
        const bool local = buf && !buf->global && !is_param(buf) && array(buf);
        // No global leads to it, so only the arguments do.
        const bool ours = local || (in && !in->global) || x.mem == Mem::Alloc || (buf && owner(buf));
        for (u32 k = 0; k < c.where.size(); ++k)
            if (k != i) beside(c, k, src, buf, local, ours);
        if (!c.system && !ours)
            made_up(c.loc(i), SafeC::Terminator, "'{}' could change '{}' after its terminator was found, as it is not a local array; pass a string", c.said, text(src));
    }
    // Argument k of a call that reads the buffer src as a string.
    void beside(const Call& c, u32 k, const Expr* src, const Var* buf, bool local, bool ours) {
        const Expr* o = c.arg(k);
        const SrcLoc at = c.loc(k);
        const Type *t = o->ty, *inner = t->is_ptr() ? t->base : t, *param = c.where[k] < c.fn->ty->params.size() ? c.fn->ty->params[c.where[k]] : t;
        Effects x;
        effects(o, x);
        if (x.mem_write || !x.field_writes.empty() || any_of(x.writes, [](const Var* v) { return !v->is_temp; }) || (!ours && calls_ours(o)))
            made_up(at, SafeC::Terminator, "'{}' could change '{}' after its terminator was found; do it before the call", text(o), text(src));
        if (!opaque_struct(inner) && holds_writable(inner)) {
            const StrictLevel* view = inner->sd ? p.strict_ann(inner->sd) : nullptr;
            const Var* root = starts_from(o, true);
            if ((view && view->has(Ann::View)) || (root && root == starts_from(src, true)))
                return made_up(at, SafeC::Terminator,
                               "'{}' holds a pointer that could change '{}' after its terminator was found; pass a string, or drop the writable pointer", text(o), text(src));
        }
        const Type* to = param->is_ptr() ? param : t;
        if (!to->is_ptr() || to_const(to) || !(to->base->kind == TypeKind::Char || (c.system && to->base->kind == TypeKind::Void))) return;
        const Var* other = starts_from(o);
        const auto array = [](const Var* v) { return v->ty->kind == TypeKind::Array; };
        const bool apart = other && buf && other != buf
            && ((array(other) && array(buf)) || (local && is_param(other)) || (array(other) && !other->global && is_param(buf)) || owner(buf) || owner(other));
        if (!apart)
            made_up(at, SafeC::Terminator, "'{}' could change '{}' after its terminator was found; pass a string, or a local array no other argument reaches", text(o), text(src));
    }
    bool opaque_struct(const Type* t) const { return !t->sd || !t->sd->def_pos || p.strict_declared_outside(p.toks_[t->sd->def_pos].line); }
    // '&local' where the callee stores a pointer: a local pointer keeps its bounds beside it.
    // inner: what the destination says of the pointer it points to.
    bool nested_mismatch(const Expr* a, const Said& inner, const Type* t) const {
        if (a->kind != ExprKind::AddrOf || a->a->kind != ExprKind::Var || !a->a->ty->is_ptr() || !t->base->is_ptr()) return false;
        const Var* var = a->a->var;
        if (var->global || is_param(var) || a->a->ty->base->kind == TypeKind::Func || opaque(a->a->ty->base)) return false;
        const StrictDecl* d = p.strict_ann(var);
        if (d && !d->type.levels.empty() && read(d->type.levels[0], a->a->ty).kind != Ptr::None) return false;
        if (auto it = var_kinds.find(var); it != var_kinds.end() && it->second == Ptr::Terminated) return false;
        return inner.kind == Ptr::Terminated || inner.kind == Ptr::Unsafe || inner.kind == Ptr::Single;
    }
    // ---- _Pre

    // Calls fn(l) for each 'l <= 0' the condition is made of.
    template <class F>
    void atoms(const Expr* e, const Scope& in, F&& fn) {
        e = bare(e);
        if (e->kind == ExprKind::LogAnd) return atoms(e->a, in, fn), atoms(e->b, in, fn);
        Scope whole = in;
        whole.plain = true;
        const Lin a = e->a ? length(e->a, whole) : unknown(), b = e->b ? length(e->b, whole) : unknown();
        switch (e->kind) {
            case ExprKind::Lt: return fn(plus(minus(a, b), 1), e);
            case ExprKind::Le: return fn(minus(a, b), e);
            case ExprKind::Gt: return fn(plus(minus(b, a), 1), e);
            case ExprKind::Ge: return fn(minus(b, a), e);
            case ExprKind::Eq: return fn(minus(a, b), e), fn(minus(b, a), e);
            default: return;
        }
    }
    void precondition(const Expr* e, const Func* fn, const Scope& in) {
        const StrictDecl* d = p.strict_ann(fn);
        if (!d || !d->own.has(Ann::Pre)) return;
        for (const StrictNote* n : d->own.notes) {
            if (n->kind != Ann::Pre || n->exprs.empty()) continue;
            bool failed = false;
            atoms(n->exprs[0], in, [&](const Lin& l, const Expr* what) {
                if (failed || proves(l)) return;
                failed = true;
                unproven(e->loc, SafeC::NotProven,
                         "cannot prove '{}', which '{}' requires of every caller; test it before the call", text(what), of_name(fn->name));
            });
        }
    }
    // Shapes of parameters no length can be read from.
    void parameters() {
        for (const Var* v : f->params) {
            const SrcLoc loc = v->loc.line ? v->loc : f->loc;
            for (const Type* t = v->ty; t->is_ptr() || t->kind == TypeKind::Array; t = t->base)
                if (t != v->ty && t->kind == TypeKind::Array && t->vla()) {
                    flat(loc, SafeC::LengthUnknown,
                         "the row length of '{}' is another parameter, which nothing checks; pass one row at a time, or a flat array with "
                         "'__counted_by(rows * cols)'", of_name(v->name));
                    break;
                }
            const StrictDecl* d = p.strict_ann(v);
            // What '__unsafe' does with the buffer is its own to check, and a call is judged by the count at that time.
            if (const StrictNote* n = d && !p.strict_unsafe(f) ? count_note(&d->type) : nullptr)
                if (any_of(n->exprs, [](const Expr* x) { return bare(x)->kind == ExprKind::Deref; }))
                    flat(loc, SafeC::CountChanged,
                         "the count of '{}' is behind a pointer, where it can be changed through another name; pass it by value and "
                         "return the new one", of_name(v->name));
        }
    }
    static bool reads_without_end(StringView s) {
        for (usize i = 0; i + 1 < s.size(); ++i) {
            if (s[i] != '%') continue;
            if (s[++i] == '%' || s[i] == '*' || (s[i] >= '0' && s[i] <= '9')) continue;
            while (i < s.size() && contains(StringView("hlLjztqm"), s[i])) ++i;
            if (i < s.size() && (s[i] == 's' || s[i] == '[' || s[i] == 'S')) return true;
        }
        return false;
    }
};

}
