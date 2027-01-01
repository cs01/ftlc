// MIT License, see LICENSE
// --strict: every access is proven in bounds at compile time, and a pointer never loses or outgrows its length.
//
// What each step of the flow graph (plugin/analysis.h) makes true, forgets or needs. What follows from what is known is
// strict_prove.h's; what is refused, and how it is said, strict_bounds_rules.h's; all order and all loops, the driver's.

#include "front/strict_bounds_pairs.h"

namespace Ftl {

struct Parser::StrictBounds : Parser::BoundsPairs {
    using State = BoundsState;
    using Element = Plugin::Element;
    using EK = Element::Kind;
    using Edge = Plugin::Edge;
    static constexpr u32 no_step = Plugin::no_step;
    static constexpr bool in_order = true; // a place nothing has named yet has nothing to forget

    const Plugin::FunctionIn& in;
    const FlowBuilder& graph;
    bool unsafe_fn = false;
    // The initializer of a global, where there is no function.
    struct Static {
        const Type* type;
        const Expr* init;
        const StrictType* ann;
        SrcLoc loc;
    };
    const Static* global = nullptr;
    u32 now = 0; // the step being run

    // ---- What the graph says before anything runs

    // An expression that is worked out on the spot ends with a step, and is called by its number plus one.
    struct Context {
        u32 spot = 0;
        bool keep = false, pure = false;
    };
    Vec<u32> user;        // the step each value goes to; an arm of '?:' goes to where the arms meet
    Vec<Context> context; // by step
    Vec<u8> wrapper;      // a step between an index and the bytes it is scaled to
    UnorderedMap<u32, Pair<u32, u32>> arms; // of a '?:', by its Merge
    // A condition, and each operand of a '&&' or '||' in it.
    struct Part {
        const Expr* whole;
        const Expr* up = nullptr; // the part it is an operand of
        bool second = false;
        u32 merge = no_step; // the '?:', '&&' or '||' the whole decides, if that is a value
        u32 step = no_step;  // what tests it, if it is no '&&' or '||' itself
    };
    UnorderedMap<const Expr*, Part> parts;
    UnorderedSet<u32> conditions; // the steps blocks branch on
    UnorderedMap<const Var*, u32> scope_of;

    const Expr* expr(u32 i) const { return i == no_step ? nullptr : in.elements[i].node.expr(); }
    bool is(u32 i, EK k) const { return i != no_step && in.elements[i].kind == k; }
    bool is(u32 i, EK k, ExprKind x) const { return is(i, k) && expr(i)->kind == x; }
    u32 operand(u32 i, usize k) const { return in.operands_of(in.elements[i])[k]; }
    static bool scope(const Element& s) { return s.kind == EK::ScopeStart || s.kind == EK::ScopeEnd || s.kind == EK::TempEnd; }
    static bool logical(const Expr* e) { return e->kind == ExprKind::LogAnd || e->kind == ExprKind::LogOr; }

    void condition(const Expr* e, const Part& part) {
        parts.insert_or_assign(e, part);
        bool flip = false;
        if (const Expr* x = graph.truth(e, flip); logical(x))
            condition(x->a, {part.whole, e, false, part.merge}), condition(x->b, {part.whole, e, true, part.merge});
    }
    // A wrapped offset names the same address, so an index is taken for the number it is: this finds it under its scale.
    u32 unscaled(u32 i, i64 unit) {
        auto casts = [&] {
            while (is(i, EK::Value, ExprKind::Cast) && bare64(expr(i)) != expr(i)) wrapper[i] = 1, i = operand(i, 0);
        };
        casts();
        if (is(i, EK::Value, ExprKind::Mul) && scale_of(expr(i), unit) > 1) wrapper[i] = 1, i = operand(i, 0), casts();
        return i;
    }
    static const Expr* bare64(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->ty->size == 8 && e->a->ty->is_integer() && e->a->ty->size == 8) e = e->a;
        return e;
    }
    // unit: the only factor that counts, or 0 for any.
    static i64 scale_of(const Expr* by, i64 unit) {
        by = bare64(by);
        return by->kind == ExprKind::Mul && by->b->kind == ExprKind::Int && (!unit || by->b->ival == unit) ? by->b->ival : 1;
    }
    static bool moves(const Expr* e) { return e->ty->is_ptr() && (e->kind == ExprKind::Add || e->kind == ExprKind::Sub); }
    static bool pointer_first(const Expr* e) { return e->a->ty->is_ptr() || e->a->ty->kind == TypeKind::Array; }

    bool ends_spot(u32 i) const { return is(i, EK::Place, ExprKind::Deref) || (is(i, EK::Call) && !wide_call(expr(i))); }
    // What step i does on the spot with its operands: a call, or an access through a pointer.
    Context own_spot(u32 i) {
        const Expr* e = expr(i);
        return {i + 1, false, e->kind == ExprKind::Deref ? !impure(e->a) : none_of(e->args(), [&](const Expr* a) { return impure(a); })};
    }
    Context context_of(u32 i) {
        const u32 u = user[i];
        const Expr* e = expr(i);
        if (u == no_step) {
            if (conditions.contains(i)) {
                const auto part = parts.find(e);
                const bool inside = part != parts.end() && part->second.merge != no_step;
                Context c = inside ? context[part->second.merge] : Context{};
                return c.keep = true, c;
            }
            const u32 at = in.elements[i].stmt;
            const StmtKind k = at == no_step ? StmtKind::Return : in.stmts[at]->kind;
            return k == StmtKind::Return || k == StmtKind::Decl ? Context{} : Context{i + 1, false, e && !impure(e)};
        }
        const Expr* to = expr(u);
        if (ends_spot(u)) return own_spot(u);
        if (!is(u, EK::Store) || operand(u, 1) != i) return context[u];
        const bool named = to->a->kind == ExprKind::Var || (to->a->kind == ExprKind::Member && !to->a->bit_width);
        return named ? Context{context[u].spot, true, context[u].pure} : Context{u + 1, false, !impure(to->b)};
    }
    void look_ahead() {
        const u32 n = u32(in.elements.size());
        user.assign(n, no_step), context.resize(n), wrapper.resize(n);
        for (u32 i = 0; i < n; ++i) {
            const Element& s = in.elements[i];
            if (scope(s)) continue;
            const Span<const u32> on = in.operands_of(s);
            if (s.kind == EK::Choose) {
                if (on[1] == no_step) continue;
                auto& two = arms.try_emplace(on[1], no_step, no_step).first->second;
                (s.arm ? two.second : two.first) = i;
                if (on[0] != no_step) user[on[0]] = on[1];
                continue;
            }
            for (u32 o : on)
                if (o != no_step) user[o] = i;
            const Expr* e = s.node.expr();
            if (s.kind == EK::Value && moves(e)) unscaled(on[pointer_first(e)], unit_of(e->ty));
            if (s.kind == EK::Call && e->fn && interner().name(e->fn->name) == Libc::Runtime::alloc) unscaled(on[0], 0);
            if (s.kind == EK::Merge && logical(e)) condition(e, {e, nullptr, false, i});
            if (s.kind == EK::Merge && e->kind == ExprKind::Cond) condition(e->a, {e->a, nullptr, false, i});
        }
        for (const Stmt* s : in.stmts)
            if (s->expr && (s->kind == StmtKind::If || s->kind == StmtKind::While || s->kind == StmtKind::DoWhile || s->kind == StmtKind::For)) condition(s->expr, {s->expr});
        for (const Plugin::Block& b : in.blocks) {
            if (b.condition == no_step) continue;
            conditions.insert(b.condition);
            if (const auto part = parts.find(expr(b.condition)); part != parts.end()) part->second.step = b.condition;
        }
        for (u32 i = n; i-- > 0;)
            if (!scope(in.elements[i])) context[i] = context_of(i);
        for (u32 i = 0; i < in.scopes.size(); ++i)
            for (const Var* v : in.locals.subspan(in.scopes[i].first, in.scopes[i].count)) scope_of[v] = i;
        for (u32 i = 0; i < n; ++i) written_or_shared(i);
    }

    // Which variables the body writes, and which of them something other than their name can reach.
    void written_or_shared(u32 i) {
        const Element& s = in.elements[i];
        const Expr* e = s.node.expr();
        if ((s.kind == EK::Store || s.kind == EK::Update) && e->a->kind == ExprKind::Var) {
            const Var* v = e->a->var;
            written.insert(v);
            const Expr* from = e->kind == ExprKind::Assign ? bare(e->b) : nullptr;
            const bool none_yet = from && from->kind == ExprKind::Int && !from->ival;
            const bool news = from && from->kind == ExprKind::Call && from->fn && Libc::new_memory(interner().name(from->fn->name));
            (none_yet || news ? newly : stale).insert(v);
            // 'q += 1' is q = q + 1: q still points into what it started with.
            if (s.kind == EK::Store && !starts(i) && !names_place(e) && !(from->a && bare(from->a)->kind == ExprKind::Var && bare(from->a)->var == v)) assigned.insert(v);
        }
        if (s.kind != EK::Value && s.kind != EK::Load) return;
        const u32 u = user[i], up = u != no_step && is(u, EK::Value) && moves(expr(u)) && expr(u)->a == e ? user[u] : u;
        const bool accessed = is(up, EK::Place, ExprKind::Deref);
        if (e->kind == ExprKind::AddrOf && !accessed && !(is(u, EK::Store) && names_place(expr(u)))) shared(e->a);
        // '&v.a[i]' arrives as v.a + i, but it is the address of a part of v.
        if (auto it = p.strict_.address_of.find(e); it != p.strict_.address_of.end() && e->kind != ExprKind::AddrOf && !(moves(e) && is(u, EK::Place, ExprKind::Deref))) shared(it->second);
    }
    // The parser's own name for a place it reads and writes again: 's.n += 1'.
    static bool names_place(const Expr* e) { return e->kind == ExprKind::Assign && e->a->kind == ExprKind::Var && e->a->var->is_temp && e->b->kind == ExprKind::AddrOf; }
    // The address of the place r is taken.
    void shared(const Expr* r) {
        auto& in = r->ty->kind == TypeKind::Array ? decays : escapes;
        while (r->kind == ExprKind::Member || (r->kind == ExprKind::Deref && index_of(r) && index_of(r)->a->kind == ExprKind::AddrOf)) r = r->kind == ExprKind::Member ? r->a : index_of(r)->a->a;
        if (r->kind == ExprKind::Deref && r->a->kind == ExprKind::Var && r->a->var->ty->kind == TypeKind::Ref) r = r->a;
        if (r->kind == ExprKind::Var) in.insert(r->var);
    }
    // The store that is the initializer of a declaration.
    bool starts(u32 i) const {
        const u32 at = in.elements[i].stmt;
        return at != no_step && in.stmts[at]->kind == StmtKind::Decl && in.stmts[at]->expr == expr(i);
    }

    // What the body does with each of its string parameters: whether anything may keep one once the call is over, and the
    // functions it is passed on to.
    void note_string_uses() {
        UnorderedSet<const Var*> printed; // temporaries printf reads a string from
        for (const Element& s : in.elements)
            if (s.kind == EK::Call && Libc::Runtime::puts(s.node.name()))
                for (const Expr* a : s.node.expr()->args())
                    if (a->kind == ExprKind::Var && a->var->is_temp) printed.insert(a->var);
        Vec<StrictTables::StringUse> uses(f->params.size() - f->hidden);
        for (usize k = f->hidden; k < f->params.size(); ++k) uses[k - f->hidden].kept = !f->params[k]->ty->is_ptr() || f->params[k]->ty->base->size != 1;
        for (u32 i = 0; i < in.elements.size(); ++i) {
            if (!is(i, EK::Place, ExprKind::Var)) continue;
            const auto at = std::ranges::find(f->params, expr(i)->var);
            const usize k = usize(at - f->params.begin());
            if (at == f->params.end() || k < f->hidden || uses[k - f->hidden].kept) continue;
            uses[k - f->hidden].kept = !is(user[i], EK::Load) || !lets_go(user[i], printed, uses[k - f->hidden]);
        }
        p.strict_.string_uses[f] = std::move(uses);
    }
    bool lets_go(u32 i, const UnorderedSet<const Var*>& printed, StrictTables::StringUse& use) const {
        bool text = true;
        u32 u = user[i];
        for (; is(u, EK::Value, ExprKind::Cast); i = u, u = user[u]) text &= expr(u)->ty->is_ptr() && expr(u)->a->ty->is_ptr() && expr(u)->ty->base->size == 1;
        if (conditions.contains(i)) return true;
        const Expr* e = expr(u);
        if (is(u, EK::Value) && ((e->kind >= ExprKind::Eq && e->kind <= ExprKind::Ge) || e->kind == ExprKind::LogNot)) return true;
        if (!text) return false;
        if (is(u, EK::Store)) return operand(u, 1) == i && e->a->kind == ExprKind::Var && printed.contains(e->a->var);
        if (is(u, EK::Call)) {
            const Span<const u32> on = in.operands_of(in.elements[u]);
            const u32 k = u32(std::ranges::find(on, i) - on.begin());
            if (!e->fn || e->fn->dispatcher) return false;
            if (k >= e->fn->ty->params.size()) return Libc::has(interner().name(e->fn->name), Libc::Prints);
            return use.passed.push_back({e->fn, k - e->fn->hidden}), true;
        }
        // '*s' and 's[i]', read and not written or named by its address.
        if (is(u, EK::Value) && moves(e) && operand(u, 0) == i && is(user[u], EK::Place, ExprKind::Deref) && expr(user[u])->loc.line == e->loc.line && expr(user[u])->loc.col == e->loc.col) u = user[u];
        if (!is(u, EK::Place, ExprKind::Deref)) return false;
        while (is(u, EK::Place)) u = user[u];
        return is(u, EK::Load);
    }

    // ---- States

    void join_pointers(BoundsState& a, const BoundsState& b) const {
        Vec<PtrInfo> r;
        auto nothing = [&](const PtrInfo& x) {
            if (x.unit != PtrInfo::Elements) r.push_back({x.at}), r.back().unit = PtrInfo::Neither;
        };
        for (const PtrInfo& x : b.ptrs)
            if (find(a.ptrs, x.at, &PtrInfo::at) == a.ptrs.end()) nothing(x);
        for (PtrInfo x : a.ptrs) {
            const auto y = find(b.ptrs, x.at, &PtrInfo::at);
            if (y == b.ptrs.end()) {
                nothing(x);
                continue;
            }
            if (x.unit != y->unit) x.unit = PtrInfo::Neither;
            if (x.obj != y->obj) x.obj = 0;
            if (x.base != y->base) x.base = 0;
            if (x.local != y->local) x.local = 0;
            if (x.mem != y->mem || x.from != y->from) x.mem = Mem::Any, x.from = 0;
            r.push_back(x);
        }
        std::ranges::sort(r, {}, &PtrInfo::at);
        a.ptrs = std::move(r);
    }
    // A value that waits while two paths meet. The arms of a '?:' wait for the step where they meet, from the only path each has.
    void join_values(BoundsState& a, BoundsState& b) {
        for (BoundsState* s : {&a, &b}) at_state(*s), hold_all();
        for (const bool to_a : {true, false})
            for (auto& [i, v] : (to_a ? b : a).vals.all)
                if (is(i, EK::Choose) && !(to_a ? a : b).vals.get(i)) (to_a ? a : b).vals.set(i, v);
        if (!a.live || !b.live) return;
        for (usize k = a.vals.all.size(); k-- > 0;) {
            auto& [i, v] = a.vals.all[k];
            const Val* w = b.vals.get(i);
            if (!w || v == *w) continue;
            if (!(v.n == w->n)) v.n = unknown();
            if (!(v.p == w->p)) v.p.known = false, v.p.obj = v.p.base = v.p.local = v.p.from = 0, v.p.mem = Mem::Any;
            if (!(v.at == w->at)) v.at = {};
        }
        erase_if(a.tests.all, [&](const auto& t) {
            const Test* other = b.tests.get(t.first);
            return !other || !(t.second == *other);
        });
    }

    bool join(BoundsState& a, BoundsState&& b, const Edge& e, bool) {
        const bool head = in.blocks[e.to].loop_head, back = e.from >= e.to;
        BoundsState was;
        if (head) was = a;
        if (!a.vals.all.empty() || !b.vals.all.empty()) join_values(a, b);
        if (!a.live) {
            if (b.live) a = std::move(b);
        } else if (b.live) {
            static_cast<Facts&>(a) = back ? widened(a, b) : joined(a, b);
            erase_if(a.zeros, [&](const Zero& z) { return !contains(b.zeros, z); });
            join_pointers(a, b);
        }
        a.stmt = no_step;
        return head && (was.live || a.live) && !(same_state(was, a) && was.zeros == a.zeros && was.ptrs == a.ptrs && was.vals == a.vals && was.tests == a.tests);
    }
    State unreached() const {
        State s;
        return s.live = false, s;
    }
    // The state keeps something for later that is said with v.
    bool waits(u32 v) const {
        // What the arms of a '?:' said of the whole.
        return any_of(st->vals.all, [&](const auto& x) { return is(x.first, EK::Choose) && known[v].a == operand(x.first, 1); })
            || any_of(st->zeros, [&](const Zero& z) { return z.pos == v || z.cond == v; })
            || any_of(st->frozen, [&](const Frozen& x) { return contains_term(x.cnt, v); })
            || any_of(st->postponed, [&](const Postponed& x) { return contains_term(x.p.off, v) || contains_term(x.p.cnt, v); })
            || any_of(st->vals.all, [&](const auto& x) { return contains_term(x.second.n, v) || contains_term(x.second.p.off, v) || contains_term(x.second.p.cnt, v); })
            || any_of(st->tests.all, [&](const auto& x) { return contains_term(x.second.a, v) || contains_term(x.second.b, v) || contains_term(x.second.off, v); });
    }
    // The values of expressions that are over: nothing asks for them again.
    void sweep_over() {
        sweep([&](u32 v) { return (known[v].kind == Known::Tmp || known[v].kind == Known::Hold || known[v].kind == Known::Spare) && !waits(v); });
    }

    // ---- Values

    Val take(u32 i, Test* t = nullptr) {
        if (i == no_step) return {};
        if (Test x = st->tests.take(i); t) *t = std::move(x);
        return st->vals.take(i);
    }
    // The step's own number, of which only the type is known.
    Fresh result(const Type* t, u32 which = Itself) { return {t, name(Known::Tmp, now, which, wide_int(t) ? nullptr : t)}; }
    Lin any(const Type* t) { return any_value(result(t)); }
    Val any_number(const Expr* e) {
        Val v;
        if (e->ty && e->ty->is_integer()) v.n = any(e->ty);
        return v;
    }
    // The value of an operand is asked for once, and what it says of the result is said by now.
    void used_up(const Lin& l, const Lin& result) {
        if (l.ok && l.n == 1 && known[l.t[0].v].kind == Known::Tmp && !(result.n && depends(result.t[0].v, l.t[0].v))) drop_all(l.t[0].v);
    }

    Val load(const Expr* e, const Lv& l) {
        Val v;
        const Type* t = e->ty;
        if (t->is_struct()) return v.at.at = l.at, v;
        if (t->is_integer()) {
            v.n = followed(l.at) && !wide_int(t) && !(e->kind == ExprKind::Deref && e->spelled) ? lin_var(ranged(num(l.at))) : any(t);
            // A narrow bit-field is read as an int, though its limits are its type's.
            if (e->bit_width && e->bit_width < 32 && t->size == 4 && !fits(v.n, Types::int_type)) v.n = any(t);
            return v;
        }
        if (!t->is_ptr()) return v;
        const Var* var = l.at && places[l.at].kind == Cell::Root && !places[l.at].var->global ? places[l.at].var : nullptr;
        const Said s = l.at ? said_place(l.at) : said(l.type, l.level, t);
        v.p = declared(s, t, Scope{l.at ? places[l.at].up : 0}, l.at);
        if (auto x = find(st->frozen, l.at, &Frozen::at); l.at && x != st->frozen.end()) v.p.cnt = x->cnt, v.p.known = x->cnt.ok;
        v.p.type = l.type, v.p.level = l.level;
        v.p.obj = followed(l.at) || (l.at && places[l.at].kind == Cell::Field) ? pointee(l.at) : 0;
        const auto i = find(st->ptrs, l.at, &PtrInfo::at);
        const bool has = l.at && i != st->ptrs.end();
        if (s.kind == Ptr::Wide && !s.count && !s.unknown && var) {
            const PtrInfo::Unit unit = has ? i->unit : PtrInfo::Elements;
            const i64 u = unit == PtrInfo::Bytes ? 1 : unit_of(t);
            auto here = [&](Known::Kind kind) {
                const u32 x = id(kind, l.at);
                return lo(x) != -none && lo(x) == hi(x) ? times(lin(lo(x)), u) : lin_var(x, u);
            };
            v.p.off = here(Known::Off), v.p.cnt = here(Known::Cnt), v.p.known = unit != PtrInfo::Neither;
        }
        if (has) {
            if (i->obj) v.p.obj = i->obj;
            v.p.base = i->base ? i->base : l.at, v.p.local = i->local, v.p.mem = i->mem, v.p.from = i->from;
            if (i->mem == Mem::Alloc && !(var && !s.count && newly.contains(var) && !stale.contains(var))) v.p.mem = Mem::Any;
        }
        return v;
    }

    // A local pointer names the object it points to wherever it stands in the buffer,
    // so '*p' means the same until p moves. obj is reset when it does.
    static bool moved_to_object(const Ptr& v) { return v.obj && v.off.ok && v.off.n == 1 && !v.off.c && v.kind == Ptr::Wide; }

    Val place(const Expr* e, Span<const u32> on) {
        Val v;
        v.placed = true;
        Lv& l = v.at;
        switch (e->kind) {
            case ExprKind::Var:
                l.at = root(e->var), l.local = e->var->global ? 0 : l.at, l.type = places[l.at].type;
                return v;
            case ExprKind::FuncRef: return function_value(e, e->fn, v), v;
            case ExprKind::Member: {
                const StructDef* sd = e->a->ty->sd;
                l = take(on[0]).at;
                l.type = nullptr, l.level = 0, l.in_string = false;
                l.sd = sd && !sd->is_union ? sd : nullptr, l.field = field_key(e);
                l.at = l.at && sd ? child(l.at, Cell::Field, field_key(e), sd, e->ty) : 0;
                if (l.at) l.type = places[l.at].type;
                else if (sd)
                    if (const auto x = std::ranges::find_if(sd->fields, [&](const Field& x) { return field_key(x) == l.field && x.name; }); x != sd->fields.end())
                        if (const StrictDecl* d = p.strict_ann(sd, *x)) l.type = &d->type;
                return v;
            }
            case ExprKind::Deref: {
                const Val at = take(on[0]);
                if (at.placed) return l = at.at, v; // a reference
                if (is_wide(e->ty) && e->a->kind == ExprKind::Cast) return l.at = object(at), v;
                const Ptr& q = at.p;
                access(e, q);
                if (q.kind == Ptr::Wide ? is_const(q.off, 0) || moved_to_object(q) : true) l.at = q.obj;
                l.local = q.local, l.from_mem = q.mem, l.from = q.from;
                l.sd = q.sd, l.field = q.field;
                l.type = q.type, l.level = q.level + 1, l.in_string = q.kind == Ptr::Terminated;
                if (e->ty->size == 1 && q.kind == Ptr::Wide && q.known && q.base && !impure(e->a)) {
                    Test t;
                    t.base = q.base, t.off = q.off;
                    st->tests.set(now, std::move(t));
                }
                return v;
            }
            default: return v;
        }
    }
    // A constant array of this file whose last element is zero is as good as a literal: nothing can write over that zero.
    static bool constant_string(const Var* v) {
        const Vec<u8>& bytes = v->data();
        return v->global && v->is_const && !(v->cv & Var::obj_vol) && !v->ty->vol && !v->ty->base->vol && v->has_init && !v->undefined && v->ty->kind == TypeKind::Array && v->ty->base->size == 1
               && !bytes.empty() && bytes.size() == usize(v->ty->size) && !bytes.back() && v->relocs().empty();
    }

    Val address(const Expr* e, Val of) {
        const Expr* x = e->a;
        const Type* t = x->ty;
        if (x->kind == ExprKind::FuncRef) return of.placed = false, of;
        Val v;
        v.p.kind = Ptr::Wide, v.p.known = true, v.p.off = lin(0), v.p.cnt = lin(t->size);
        if (x->kind == ExprKind::Str || p.as_wide_string_var(const_cast<Expr*>(x))) return v.p.literal = true, v;
        const Lv& l = of.at;
        v.p.obj = l.at, v.p.base = l.at, v.p.local = l.local, v.p.mem = l.from_mem, v.p.from = l.from;
        v.p.sd = l.sd, v.p.field = l.field, v.p.type = l.type, v.p.level = l.level - 1; // an array's elements carry the annotations of its own type
        if (t->kind == TypeKind::Func) v.p.kind = Ptr::None;
        if (t->kind != TypeKind::Array) return v;
        v.p.literal = x->kind == ExprKind::Var && constant_string(x->var);
        v.p.obj = 0;
        const StrictNote* n = nullptr;
        if (l.type)
            for (const StrictNote* q : l.type->array.notes) {
                v.p.ended |= q->kind == Ann::NullTerminated;
                if (q->kind == Ann::CountedBy || q->kind == Ann::SizedBy || q->kind == Ann::CountedByOrNull || q->kind == Ann::SizedByOrNull) n = q;
            }
        if (t->count >= 0) return v;
        if (!n || n->exprs.empty()) return v.p.known = false, v.p.no_length = !n, v;
        const Lin c = length(n->exprs[0], Scope{l.at ? places[l.at].up : 0});
        v.p.counted = true;
        v.p.cnt = times(c, n->kind == Ann::CountedBy || n->kind == Ann::CountedByOrNull ? max<i64>(t->base->size, 1) : 1);
        v.p.known = v.p.cnt.ok;
        if (v.p.known) learn(times(c, -1));
        return v;
    }

    // 'p + i' and 'p - i'.
    Val moved(const Expr* e, Span<const u32> on) {
        const bool left = pointer_first(e);
        const Expr *ptr = left ? e->a : e->b, *by = left ? e->b : e->a;
        Val v = take(on[!left]);
        Lin n = take(on[left]).n;
        if (collide(ptr, by)) n = any(by->ty), v.p.known = false;
        const i64 u = unit_of(e->ty), scale = u > 1 ? scale_of(by, u) : 1;
        // Moving back is a distance with a minus: 'move' takes it off.
        Lin d = constant(n) || scale == 1 ? times(n, scale) : scaled(n, scale);
        if (e->kind == ExprKind::Sub) d = times(d, -1);
        const Expr* deref = is(user[now], EK::Place, ExprKind::Deref) ? expr(user[now]) : nullptr;
        move(v.p, ptr, d, u, deref ? deref->loc : e->loc, deref && deref->loc.line == e->loc.line && deref->loc.col == e->loc.col);
        if (!is_const(d, 0)) v.p.obj = 0;
        return v;
    }

    Val compute(const Expr* e, Span<const u32> on) {
        Val v;
        switch (e->kind) {
            case ExprKind::Int:
                if (e->ty->is_ptr()) {
                    if (e->ty->base->kind == TypeKind::Func) function_value(e, p.func_of_id(e->ival), v);
                    else if (!e->ival) v.p.kind = Ptr::Null, v.p.known = true, v.p.off = lin(0), v.p.cnt = lin(0);
                    return v;
                }
                if (e->ival < 0 && e->ty->is_unsigned()) return any_number(e);
                return v.n = lin(e->ival), v.n.written = true, v;
            case ExprKind::AddrOf: return address(e, take(on[0]));
            case ExprKind::Add:
            case ExprKind::Sub:
                if (e->ty->is_ptr()) return moved(e, on);
                [[fallthrough]];
            case ExprKind::Mul:
            case ExprKind::Div:
            case ExprKind::Rem:
            case ExprKind::Shl:
            case ExprKind::Shr:
            case ExprKind::BitAnd:
            case ExprKind::BitOr:
            case ExprKind::BitXor: {
                const Lin a = take(on[0]).n, b = take(on[1]).n;
                unordered(e->a, e->b, e->loc);
                if (!e->ty->is_integer()) return v;
                if (collide(e->a, e->b)) return any_number(e);
                v.n = arithmetic(e->kind, result(e->ty), a, b);
                return used_up(a, v.n), used_up(b, v.n), v;
            }
            case ExprKind::Neg: {
                const Lin a = take(on[0]).n;
                if (e->ty->is_integer()) v.n = constant(a) ? value(result(e->ty), times(a, -1)) : any(e->ty);
                return v;
            }
            case ExprKind::LogNot:
            case ExprKind::Eq:
            case ExprKind::Ne:
            case ExprKind::Lt:
            case ExprKind::Le:
            case ExprKind::Gt:
            case ExprKind::Ge: return compared(e, on);
            case ExprKind::StmtExpr:
                v = take(on[0]);
                if (e->ty->is_integer()) v.n = any(e->ty);
                if (v.p.kind == Ptr::Wide && !v.p.literal) v.p.known = false;
                return v;
            case ExprKind::Cast: {
                Test t;
                v = take(on[0], &t);
                const Lin from = v.n;
                v = cast(e, std::move(v));
                // A condition is tested through what keeps its truth, a character through any cast.
                const bool whole = e->ty->is_integer() && !e->spelled && e->a->ty->is_integer() && (e->ty->kind == TypeKind::Bool || e->ty->size >= e->a->ty->size);
                if (!whole) t.op = Test::True, t.flip = false, t.text_a = t.text_b = 0;
                if (t.op == Test::True) t.a = whole ? from : v.n;
                if (whole || t.base) st->tests.set(now, std::move(t));
                return v;
            }
            default: break;
        }
        for (u32 s : on) take(s);
        if (e->kind == ExprKind::Syscall || e->kind == ExprKind::Ovf) wrote({});
        return any_number(e);
    }

    void move(Ptr& v, const Expr* ptr, const Lin& d, i64 u, SrcLoc loc, bool index) {
        if (is_const(d, 0)) return;
        may_move(v, ptr, d, u, loc, index);
        if (v.kind == Ptr::Single) v = {};
        if (v.kind == Ptr::Terminated) v.base = 0;
        if (v.kind == Ptr::Wide) v.off = d.n && d.t[0].k < 0 ? sub(v.off, times(d, -1)) : add(v.off, d), v.known = v.known && v.off.ok;
    }

    Val cast(const Expr* e, Val v) {
        const StrictNote* forge = p.strict_forge(e);
        const Type *t = e->ty, *from = e->a->ty;
        if (t->is_ptr()) {
            if (forge) return forged(e, *forge, v);
            const Expr* zero = e->a;
            while (zero->kind == ExprKind::Cast && zero->ty->is_integer() && zero->a->ty->is_integer()) zero = zero->a;
            if (!from->is_ptr() && !(zero->kind == ExprKind::Int && !zero->ival)) {
                v = {};
                if (t->base->kind != TypeKind::Func) v.p.kind = Ptr::Unsafe;
                return v;
            }
            if (const StrictDecl* d = p.strict_cast_ann(e)) {
                Said s = said(&d->type, 0, t);
                if (!d->type.levels.empty() && read(d->type.levels[0], t).kind != Ptr::None && v.p.kind != Ptr::Null) {
                    give(v.p, s, t, e->a, e->loc, Cast, {});
                    if (s.kind == Ptr::Terminated) {
                        const Ptr was = v.p;
                        v.p = {}, v.p.kind = Ptr::Terminated, v.p.off = lin(0), v.p.base = was.base, v.p.literal = was.literal;
                    }
                    if (s.kind == Ptr::Unsafe) v.p.kind = Ptr::Unsafe;
                    if (s.kind == Ptr::Single) v.p = one_object(t);
                }
                v.p.type = &d->type, v.p.level = 0;
            }
            // One element of a smaller type is only that much.
            if (v.p.kind == Ptr::Single && v.p.known && !v.p.counted && constant(v.p.cnt) && is_const(v.p.off, 0) && sized(t) && t->base->size < v.p.cnt.c)
                v.p.cnt = lin(t->base->size);
            // Text read as another kind of character is still text; as anything else it is one object.
            if (v.p.kind == Ptr::Terminated && t->base->size != 1 && t->base->kind != TypeKind::Void) v.p = one_object(t);
            return v;
        }
        if (!t->is_integer()) return {};
        const bool written = v.n.written && constant(v.n);
        if (from->is_integer() && t->kind == TypeKind::Bool && written) return v.n = lin(v.n.c != 0), v;
        if (!from->is_integer()) v = {}, v.n = any(t);
        else if (t->kind == TypeKind::Bool || (!fits(v.n, t) && !keeps(v.n, from, t))) v.n = any(t);
        return v.n.written = written && constant(v.n), v;
    }

    Val forged(const Expr* e, const StrictNote& n, Val v) {
        const Type* t = e->ty;
        const bool reads_only = to_const(t);
        Ptr r;
        r.type = v.p.type, r.level = v.p.level;
        switch (n.kind) {
            case Ann::ToIndexable:
            case Ann::UnsafeToIndexable:
                if (n.kind == Ann::UnsafeToIndexable && !reads_only)
                    made_up(e->loc, SafeC::TurnsOffChecks,
                            "this makes up {}, which nothing checks; do it in '__unsafe' code", "a writable view of a string's terminator");
                r.kind = Ptr::Wide, r.off = lin(0);
                if (v.p.kind == Ptr::Terminated && v.p.base && is_const(v.p.off, 0)) {
                    r.known = true, r.cnt = lin_var(ranged(id(Known::Len, v.p.base)));
                    if (n.kind == Ann::UnsafeToIndexable) r.cnt = plus(r.cnt, 1);
                    r.obj = v.p.obj, r.base = v.p.base;
                } else if (v.p.literal) {
                    r = v.p;
                }
                break;
            case Ann::UnsafeFromIndexable:
            case Ann::ForgeTerminated:
                made_up(e->loc, SafeC::TurnsOffChecks, "nothing checks that this {}; do it in '__unsafe' code", "pointer has a terminator");
                r.kind = Ptr::Terminated, r.off = lin(0);
                break;
            case Ann::ForgeSingle:
                made_up(e->loc, SafeC::TurnsOffChecks, "nothing checks that this {}; do it in '__unsafe' code", "points to an object");
                r = one_object(t);
                break;
            case Ann::ForgeBidi: {
                made_up(e->loc, SafeC::TurnsOffChecks, "nothing checks {}; do it in '__unsafe' code", "the length this makes up");
                r.kind = Ptr::Wide, r.off = lin(0);
                if (!n.exprs.empty()) r.cnt = length(n.exprs[0], {}), r.known = r.cnt.ok;
                break;
            }
            default: r = v.p; break;
        }
        v.p = r;
        return v;
    }

    // ---- Conditions

    Val compared(const Expr* e, Span<const u32> on) {
        Test a, b, t;
        const Val x = take(on[0], &a), y = on.size() > 1 ? take(on[1], &b) : Val{};
        const auto constant_side = [](const Expr* k, i64 c) { return k && k->kind == ExprKind::Int && k->ival == c; };
        const bool is_not = e->kind == ExprKind::LogNot || (e->kind == ExprKind::Eq && e->spelled && constant_side(e->b, 0) && e->a->ty->is_integer());
        bool known_test = true;
        if (is_not && !a.by_call) {
            t = std::move(a), t.flip = !t.flip;
            if (t.op == Test::True && !t.a.ok) t.a = x.n;
        } else if (a.by_call && constant_side(e->b, 0)) {
            t.a = a.a, t.b = a.b, t.as_unsigned = a.as_unsigned;
        } else if (e->a->ty->is_integer() && x.n.ok && y.n.ok && !collide(e->a, e->b)) {
            t.a = x.n, t.b = y.n, t.text_a = a.text_a, t.text_b = b.text_a, t.base = a.base, t.off = a.off;
        } else {
            known_test = false;
        }
        if (!is_not || a.by_call) {
            const ExprKind k = e->kind;
            t.op = k == ExprKind::Eq || k == ExprKind::Ne ? Test::Eq : k == ExprKind::Lt || k == ExprKind::Gt ? Test::Lt : Test::Le;
            t.flip = k == ExprKind::Ne;
            if (k == ExprKind::Gt || k == ExprKind::Ge) swap(t.a, t.b);
        }
        if (known_test) st->tests.set(now, std::move(t));
        return truth(e);
    }
    // 0 or 1: which one says nothing of what was compared. A '!' is any int.
    Val truth(const Expr* e) {
        Val v;
        if (e->spelled || !e->ty->is_integer()) return any_number(e);
        v.n = lin_var(result(e->ty).fresh);
        return lower(v.n.t[0].v, 0), upper(v.n.t[0].v, 1), v;
    }
    void assume(const Test& t, bool truth) {
        truth ^= t.flip;
        Lin a = t.a, b = t.b;
        if (!st->live || !a.ok || !b.ok) return;
        switch (t.op) {
            case Test::True:
                if (constant(a) && a.written) return void(st->live = (a.c != 0) == truth);
                truth ? (not_the_end(t.text_a), differ(a, lin(0))) : (learn_equal(a, lin(0)), a_terminator(t));
                return;
            case Test::Eq:
                if (constant(b) && truth == (b.c != 0)) not_the_end(t.text_a);
                if (constant(a) && truth == (a.c != 0)) not_the_end(t.text_b);
                truth ? learn_equal(a, b) : differ(a, b);
                if (truth && is_const(b, 0)) a_terminator(t);
                return;
            case Test::Lt:
            case Test::Le: {
                i64 strict = t.op == Test::Lt;
                if (!truth) swap(a, b), strict = !strict;
                // Below a number that is not negative, an unsigned one is not negative as signed either.
                if (t.as_unsigned && !proves(times(b, -1))) return;
                learn(plus(minus(a, b), strict));
                if (t.as_unsigned) learn(times(a, -1));
            }
        }
    }
    // The character the string at 'at' is at is not its terminator.
    void not_the_end(u32 at) {
        if (!at) return;
        if (const u32 v = id(Known::Len, at); !contains(st->nonzero, v)) st->nonzero.push_back(v), sort(st->nonzero);
    }
    // The byte that was read is 0: a string that starts before it ends there.
    void a_terminator(const Test& t) {
        if (!st->live || !t.base) return;
        const u32 pos = name(Known::Hold, now, Old);
        learn_equal(lin_var(pos), t.off);
        st->zeros.push_back({t.base, pos, 0});
    }
    // The string variable whose next character e reads.
    u32 string_at(const Expr* e) {
        const Expr* q = bare(e->a);
        if (q->kind == ExprKind::Add && bare(q->b)->kind == ExprKind::Int && !bare(q->b)->ival) q = bare(q->a);
        const u32 at = q->kind == ExprKind::Var ? root(q->var) : 0;
        return followed(at) && places[at].ty->is_ptr() && said_place(at).kind == Ptr::Terminated ? at : 0;
    }

    bool branch(const Plugin::Block& b, const Edge& to, BoundsState& state) {
        const Element& s = in.elements[b.condition];
        at_state(state), now = b.condition, spot = 0, keeping = true, any_sum = false;
        Test t;
        const Val v = take(b.condition, &t);
        if (t.op == Test::True && !t.a.ok) t.a = v.n;
        if (to.kind == Edge::Kind::Case) {
            const Stmt* c = to.label.stmt();
            // The constant is converted to the promoted type of what the switch is on.
            Type* on = s.node.expr()->ty;
            const i64 is = wrap_int(c->case_value, on->size < 4 ? Types::int_type : on);
            if (v.n.ok && c->case_hi() == c->case_value && !(is < 0 && on->is_unsigned())) learn_equal(v.n, lin(is));
        }
        if (to.kind == Edge::Kind::True || to.kind == Edge::Kind::False) decided(s.node.expr(), std::move(t), to.kind == Edge::Kind::True);
        // Both ways go on, one of them perhaps dead: a rule about how pointers are converted holds there too.
        return true;
    }
    // e is known to be true or false, and with it perhaps more of the condition it is a part of. Of the largest part
    // that is now decided, everything that follows from it is learned, in order: 'i != 0 && i >= 0' says that i is 1 or
    // more. Of an operand that the part does not depend on, as in '!(a && b)', nothing is: Safe C takes such a part for a value.
    void decided(const Expr* e, Test&& t, bool truth) {
        const auto part = parts.find(e);
        if (part == parts.end() || !part->second.up) return assume(t, truth);
        const Test own = t;
        const bool same = !impure(part->second.whole);
        if (!same || !simple(now)) st->tests.set(now, std::move(t));
        const Expr* c = e;
        bool v = truth, as_edges = true;
        for (const Part* q = &part->second; q->up; q = &parts.find(c)->second) {
            bool flip = false;
            const Expr* x = graph.truth(q->up, flip);
            if (!q->second && v == (x->kind == ExprKind::LogAnd)) break;
            c = q->up, v ^= flip;
            for (const Expr* y = c; y != x; y = y->kind == ExprKind::Call ? y->args()[0] : y->a) {
                as_edges &= y->kind == ExprKind::Cast && !y->spelled;
                if (y->kind == ExprKind::Call) wrote({}); // '__builtin_expect' is a call like any other to Safe C
            }
        }
        const bool all = c == part->second.whole;
        follows(c, v, same);
        if (all && as_edges) assume(own, truth);
        if (all) erase_if(st->tests.all, [&](const auto& x) {
            const auto o = conditions.contains(x.first) ? parts.find(expr(x.first)) : parts.end();
            return o != parts.end() && o->second.whole == c;
        });
    }
    // same: nothing was written since e ran, so what it compared is worked out again from what is known by now:
    // 'n - 1' does not wrap once 'n > 0' was tested too.
    void follows(const Expr* e, bool truth, bool same) {
        bool flip = false;
        const Expr* x = graph.truth(e, flip);
        if (logical(x)) {
            if ((truth ^ flip) == (x->kind == ExprKind::LogAnd)) follows(x->a, truth ^ flip, same), follows(x->b, truth ^ flip, same);
        } else if (const u32 i = parts.find(e)->second.step; i == no_step) {
            return; // a constant, which no block tests
        } else if (same && simple(i)) {
            run_again(i);
            Test t;
            const Val v = take(i, &t);
            if (t.op == Test::True && !t.a.ok) t.a = v.n;
            assume(t, truth);
        } else if (const Test* t = st->tests.get(i)) {
            assume(*t, truth);
        }
    }
    bool simple(u32 i) const {
        const Element& s = in.elements[i];
        return (s.kind == EK::Value || s.kind == EK::Place || s.kind == EK::Load) && std::ranges::all_of(in.operands_of(s), [&](u32 o) { return simple(o); });
    }
    void run_again(u32 i) {
        for (u32 o : in.operands_of(in.elements[i])) run_again(o);
        const bool last = exchange(settled, false);
        const u32 at = now, stmt = st->stmt;
        st->stmt = in.elements[i].stmt;
        step(i, *st, false);
        st->stmt = stmt, now = at, settled = last;
    }

    // One arm of a '?:' is done: what it is goes by the names the whole has.
    void choose(const Element& s, u32 meet) {
        const Expr *e = s.node.expr(), *x = s.arm ? e->c : e->b;
        Val v = take(in.operands_of(s)[0]);
        v.runs = st->live, v.by_name = false;
        if (e->ty->is_integer()) {
            const u32 r = id(Known::Tmp, meet, Itself, wide_int(e->ty) ? nullptr : e->ty);
            kill(r);
            if (!impure(x) && fits(v.n, e->ty)) learn_equal(lin_var(r), v.n);
            ranged(r);
        } else if (e->ty->is_ptr()) {
            const u32 off = id(Known::Hold, meet, Off2), cnt = id(Known::Hold, meet, Cnt2);
            kill(off), kill(cnt);
            // (A counted pointer by its name is no step of its own in Safe C's flow graph, so it says nothing.)
            v.by_name = v.p.counted && bare(x)->kind != ExprKind::Add && bare(x)->kind != ExprKind::Sub;
            if (v.p.known && !impure(x)) learn_equal(lin_var(off), v.p.off), learn_equal(lin_var(cnt), v.p.cnt);
            lower(cnt, 0);
        }
        st->vals.set(now, std::move(v));
    }
    Val merged(const Expr* e) {
        if (e->kind != ExprKind::Cond) return truth(e);
        const auto two = arms.find(now);
        if (two == arms.end()) return any_number(e);
        const Val b = take(two->second.first), c = take(two->second.second);
        Val v;
        if (e->ty->is_integer()) return v.n = lin_var(id(Known::Tmp, now, Itself)), v;
        if (!e->ty->is_ptr()) return v;
        // Both arms have to agree, also one that never runs. Null goes with any pointer, and a literal with a string.
        const auto string = [](const Ptr& x) { return x.kind == Ptr::Terminated; };
        const bool no_b = b.p.kind == Ptr::Null, no_c = c.p.kind == Ptr::Null;
        if (string(b.p) != string(c.p) && !no_b && !no_c) {
            if (b.p.literal || c.p.literal) return v.p = string(b.p) ? b.p : c.p, v;
            flat(e->loc, SafeC::Terminator,
                 "one side of this '?:' is a string and the other is not; convert the string with '__null_terminated_to_indexable'");
        }
        const bool named = b.by_name || c.by_name;
        // One arm is the value, and its bounds are known if the other never runs.
        if (no_b || no_c || !b.runs || !c.runs) {
            const bool second = no_b || (!b.runs && !no_c);
            v.p = second ? c.p : b.p;
            return v.p.known &= v.p.kind != Ptr::Wide || (!named && !(second ? b.runs : c.runs)), v;
        }
        v.p = b.p;
        if (b.p.kind != c.p.kind) v.p.kind = Ptr::Wide;
        v.p.known = b.p.known && c.p.known && !(named && v.p.kind == Ptr::Wide);
        v.p.off = lin_var(id(Known::Hold, now, Off2)), v.p.cnt = lin_var(id(Known::Hold, now, Cnt2));
        if (v.p.kind == Ptr::Terminated || v.p.kind == Ptr::Single) v.p.off = lin(0), v.p.cnt = constant(c.p.cnt) && !(constant(b.p.cnt) && b.p.cnt.c <= c.p.cnt.c) ? c.p.cnt : b.p.cnt;
        v.p.literal = b.p.literal && c.p.literal;
        v.p.obj = b.p.obj == c.p.obj ? b.p.obj : 0, v.p.base = b.p.base == c.p.base ? b.p.base : 0;
        v.p.local = b.p.local == c.p.local ? b.p.local : 0;
        if (b.p.mem != c.p.mem || b.p.from != c.p.from) v.p.mem = Mem::Any, v.p.from = 0;
        return v;
    }

    // ---- Stores

    // A store, or what a call may have written: by default anything, anywhere.
    struct Write {
        u32 at = 0;                    // the place, if it has a name
        const Var* in = nullptr;       // the local it is a part of
        const StructDef* sd = nullptr; // the field it is, wherever the struct is
        u64 field = 0;
        Mem mem = Mem::Any;
        enum { Anything, Number, Pointer, Bytes } what = Anything; // Bytes: a struct, or what a library function writes
        bool no_text = false; // it goes to a struct with a pointer in it, which no array of bytes is ever cast to
    };
    bool alone(const Write& w) const { return w.in && !reached(w.in); } // no pointer reaches what it writes to
    // Whether w may have changed the number or pointer at q. This is as much as Safe C asks: for a number not which field
    // or struct was written, but that a store by name changes no other field of the same object.
    bool changes(const Write& w, u32 q) const {
        const Cell& x = places[q];
        const Var* v = var_of(q);
        const bool number = x.ty->is_integer(), field = x.kind == Cell::Field, own = v && !v->global && !x.through;
        if (quiet && field) return true;
        const bool by_name = w.at && w.what != Write::Pointer && places[w.at].kind == Cell::Field && places[w.at].ty->is_integer();
        const bool stored = number ? w.what != Write::Pointer : w.what == Write::Pointer || w.what == Write::Anything;
        if (own && !number && w.in && v != w.in) return false; // one variable is not another
        if (own && !(number && field && by_name)) return field ? reached(v) || (v == w.in && !w.at && stored) : stored && reached(v);
        if (!number && alone(w)) return false;
        if (number ? !stored && x.kind != Cell::Deref : w.sd && (!stored || (field && !(x.sd == w.sd && x.off == w.field)))) return false;
        if (number && field && w.at && v == var_of(w.at)) return false;
        if (w.mem != Mem::Alloc) return true;
        // New memory is not what a parameter points to.
        const auto i = v ? find(st->ptrs, roots.find(v)->second, &PtrInfo::at) : st->ptrs.end();
        return i == st->ptrs.end() || i->mem != Mem::Param;
    }
    void wrote(const Write& w) {
        for (u32 q = 1; q < places.size(); ++q) {
            const Type* t = places[q].ty;
            if (q == w.at || !t) continue;
            const bool array = t->kind == TypeKind::Array;
            // The characters in it, or behind it.
            if (t->is_ptr() && !alone(w)) forget_length(q);
            if ((array || t->is_ptr()) && w.what != Write::Pointer && !w.no_text && w.mem != Mem::Alloc) {
                const Var* own = array && !places[q].through ? var_of(q) : nullptr;
                if (own && own->global) own = nullptr;
                if (alone(w) ? own == w.in : !own || reached(own)) forget_terminator(q);
            }
            if (t->is_integer() ? made(Known::Num, q, 0) && changes(w, q) : t->is_ptr() && changes(w, q)) forget_inside(q);
        }
    }
    void set_number(u32 at, const Lin& l) {
        const u32 v = num(at);
        const Cell& x = places[at];
        i64 least = -none, most = none;
        range(x.ty, x.kind == Cell::Field && (x.off & 0xff) ? bits_of(x) : u8(0), least, most);
        bool ok = term(l);
        if (ok && least != -none) ok = proves(plus(lin(least), l, -1));
        if (ok && most != none) ok = proves(plus(l, -most));
        set(v, ok ? l : unknown());
        ranged(v);
    }
    void set(u32 v, const Lin& l) {
        if (!l.ok) return kill(v);
        if (!l.n || !depends(l.t[0].v, v)) return kill(v), learn_equal(lin_var(v), l);
        if (l.t[0].v == v && l.t[0].k == 1) return shift(v, l.c);
        const u32 spare = id(Known::Spare, v);
        kill(spare);
        learn_equal(lin_var(spare), l);
        kill(v);
        learn_equal(lin_var(v), lin_var(spare));
        kill(spare);
    }
    void set_pointer(u32 at, Ptr v) {
        const Type* t = places[at].ty;
        const Said s = said_place(at);
        i64 u = unit_of(t);
        const bool wide = s.kind == Ptr::Wide && !s.count && !s.unknown;
        const u32 off = id(Known::Off, at), cnt = id(Known::Cnt, at);
        auto whole_ones = [&](const Lin& l) { return l.n && l.t[0].k != u ? unknown() : divided(l, u); };
        // In elements, or in bytes where that does not come out even.
        if (wide && v.known && !(whole_ones(v.off).ok && whole_ones(v.cnt).ok)) u = 1;
        const PtrInfo::Unit unit = u == unit_of(t) ? PtrInfo::Elements : PtrInfo::Bytes;
        const Lin o = v.known ? whole_ones(v.off) : unknown(), n = v.known ? whole_ones(v.cnt) : unknown();
        // The lengths may be in terms of the pointer's own old place.
        const u32 so = id(Known::Spare, off), sc = id(Known::Spare, cnt);
        const bool keep_cnt = wide && n.ok && n.n == 1 && n.t[0].v == cnt && n.t[0].k == 1 && !n.c;
        const bool shifted = wide && info(at).unit == unit && o.ok && o.n == 1 && o.t[0].v == off && o.t[0].k == 1 && keep_cnt;
        if (shifted) {
            const PtrInfo was = info(at);
            forget_inside(at, true);
            for (PtrInfo& x : st->ptrs)
                if (x.obj && under(x.obj, at)) x.obj = 0;
            PtrInfo& i = info(at);
            i = was, i.obj = 0;
            return shift(off, o.c);
        }
        kill(so), kill(sc);
        if (wide && o.ok) learn_equal(lin_var(so), o);
        if (wide && n.ok) learn_equal(lin_var(sc), n);
        const bool own_obj = v.obj && under(v.obj, at), own_base = v.base == at;
        // *q is *p for as long as both point there.
        u32 same_len = 0;
        if (s.kind == Ptr::Terminated && v.kind == Ptr::Terminated && v.base && v.base != at && is_const(v.off, 0)) same_len = id(Known::Len, v.base);
        forget_pointer(at);
        if (wide && o.ok) learn_equal(lin_var(off), lin_var(so));
        if (wide && n.ok) learn_equal(lin_var(cnt), lin_var(sc));
        kill(so), kill(sc);
        if (same_len) learn_equal(lin_var(ranged(id(Known::Len, at))), lin_var(same_len));
        PtrInfo& i = info(at);
        // '*q' and '*p' are two places, even where q is p. A temporary is only a name the parser gave the first.
        i.obj = own_obj || !(places[at].var && places[at].var->is_temp) ? 0 : v.obj, i.base = own_base ? 0 : v.base, i.local = v.local, i.mem = v.mem, i.from = v.from, i.unit = !wide ? PtrInfo::Elements : o.ok && n.ok ? unit : PtrInfo::Neither;
        if (v.obj && !own_obj && !followed(v.obj)) i.obj = 0;
    }
    void copy_struct(u32 to, u32 from, int depth = 0) {
        const Type* t = places[to].ty;
        if (is_wide(t) && is_wide(places[from].ty)) return set(whole(to), lin_var(whole(from)));
        if (!t->sd || t->sd->is_union || depth > 4) return;
        for (const Field& fd : t->sd->fields) {
            if (!fd.name || fd.in_union) continue;
            const u32 a = child(to, Cell::Field, field_key(fd), t->sd, fd.ty);
            const u32 b = child(from, Cell::Field, field_key(fd), t->sd, fd.ty);
            if (fd.ty->is_struct()) copy_struct(a, b, depth + 1);
        }
    }
    static bool wide_call(const Expr* e) { return e->kind == ExprKind::Call && e->fn && Libc::Runtime::wide(interner().name(e->fn->name)); }
    u32 whole(u32 at) {
        const u32 c = child(at, Cell::Field, ~u64{0}, places[at].ty->sd, Types::long_type);
        return id(Known::Num, c);
    }
    // The object a pointer points to the start of.
    static u32 object(const Val& v) { return v.placed ? v.at.at : v.p.known && is_const(v.p.off, 0) ? v.p.obj : 0; }

    // Safe C drops what it knows of a struct's integers at a store to an element of an array in it.
    static bool in_member_array(const Lv& l) {
        if (!l.sd) return false;
        for (const Field& f : l.sd->fields)
            if (field_key(f) == l.field) return f.ty->kind == TypeKind::Array;
        return false;
    }
    // Type t is stored to l, whose own value 'known' says is set after this.
    void store_through(const Lv& l, const Type* t, u32 known) {
        const Var* v = var_of(l.local);
        if (l.at && l.at == l.local && !reached(v)) return;
        // Only the calls that work on it have the address of such a temporary.
        if (v && v->is_temp && is_wide(v->ty)) return;
        const bool any_field = t->is_struct() || in_member_array(l);
        wrote({known, l.local ? v : nullptr, any_field ? nullptr : l.sd, l.field, l.from_mem,
               t->is_ptr() ? Write::Pointer : t->is_struct() ? Write::Bytes : Write::Number});
    }
    Val assign(const Expr* e, const Lv& l, Val v, bool first) {
        const Expr* lv = e->a;
        if (first && lv->ty->is_ptr()) return start_pointer(e, v, l.at), Val{};
        begin(e, l);
        if (lv->kind != ExprKind::Var && !(lv->kind == ExprKind::Deref && lv->a->kind == ExprKind::Var && lv->a->var->is_temp)) unordered(lv, e->b, e->loc);
        if (lv->kind == ExprKind::Member && lv->bit_width && !fits_bits(v.n, lv)) v.n = unknown();
        store(e, lv, l, v);
        end(e);
        if (lv->ty->is_integer() && followed(l.at)) v.n = lin_var(num(l.at));
        return v;
    }
    bool fits_bits(const Lin& l, const Expr* field) {
        i64 low = -none, high = none;
        range(field->ty, u8(field->bit_width), low, high);
        return l.ok && low != -none && high != none && proves(plus(times(l, -1), low)) && proves(plus(l, -high));
    }
    void store(const Expr* e, const Expr* lv, const Lv& l, Val& v) {
        const Type* t = lv->ty;
        if (proven && l.in_string)
            unproven(e->loc, SafeC::NotProven,
                     "'{}' is part of a string, and this may overwrite its terminator; write through a pointer with a length", text(lv));
        if (t->is_ptr()) {
            const Var* var = lv->kind == ExprKind::Var ? lv->var : nullptr;
            const Said s = l.at ? said_place(l.at) : said(l.type, l.level, t);
            if (var && var->is_temp) {
                var_kinds[var] = v.p.kind == Ptr::Terminated || v.p.kind == Ptr::Unsafe ? v.p.kind : Ptr::Wide;
                callback(v.p, l.type, t, e->loc);
            } else {
                Site site;
                if (s.count) site.bytes = times(length(s.count, Scope{l.at ? places[l.at].up : 0}), s.unit);
                callback(v.p, l.type, t, e->loc);
                if (s.count && grouped(e)) postpone(e, l, s, v);
                else give(v.p, s, t, e->b ? e->b : lv, e->loc, Store, site);
            }
            if (!l.at) return store_through(l, t, 0);
            hold(v, now);
            store_through(l, t, l.at);
            return set_pointer(l.at, v.p);
        }
        if (t->is_struct()) {
            store_through(l, t, l.at);
            if (!l.at) return;
            forget_inside(l.at);
            if (v.at.at && v.at.at != l.at && followed(v.at.at)) copy_struct(l.at, v.at.at);
            return;
        }
        if (!t->is_integer()) return store_through(l, t, 0);
        if (const u32 up = l.at ? places[l.at].up : 0; up && is_wide(places[up].ty)) kill(whole(up));
        if (!followed(l.at) || places[l.at].kind == Cell::Deref) return store_through(l, t, 0);
        const bool plain = places[l.at].kind == Cell::Root && !escapes.contains(places[l.at].var);
        if (!plain) v.n = held(v.n, now, Copy), store_through(l, t, l.at);
        if (!wide_int(t)) set_number(l.at, v.n);
    }

    // '++' and '--'
    Val update(const Expr* e, const Lv& l) {
        begin(e, l);
        const Type* t = e->a->ty;
        const bool post = e->kind == ExprKind::PostInc;
        const bool number = t->is_integer() && !wide_int(t) && followed(l.at) && places[l.at].kind == Cell::Root;
        Val v, out;
        // Counting a variable does not say again what its type can hold.
        if (number) v.n = lin_var(num(l.at));
        else v = load(e->a, l);
        if (t->is_ptr()) {
            out = v;
            move(v.p, e->a, lin(e->ival), unit_of(t), e->loc, false);
            v.p.obj = 0;
            store(e, e->a, l, v);
            end(e);
            if (!post) return load(e->a, l);
            // Safe C does not say where 'p++' was: write '*p' and count it up after.
            if (out.p.kind == Ptr::Wide) out.p.known = false;
            if (out.p.kind == Ptr::Terminated) out.p.base = 0;
            return out.p.obj = 0, out;
        }
        if (!t->is_integer()) return store_through(l, t, 0), end(e), out;
        if (l.in_string)
            made_up(e->loc, SafeC::Terminator,
                    "'{}' is part of a string, and counting it up or down may end the string early or remove its end; assign a character", text(e->a));
        const Lin next = plus(v.n, e->ival);
        const bool exact = fits(next, t);
        v.n = exact ? next : unknown();
        if (exact && number) shift(num(l.at), e->ival);
        else store(e, e->a, l, v);
        end(e);
        // 'c--' that may wrap says nothing of c
        if (!followed(l.at) || (post && !exact)) return any_number(e);
        return out.n = plus(lin_var(num(l.at)), post ? -e->ival : 0), out;
    }

    // _Take(lv) reads the pointer and leaves null there, with a count of 0.
    Val take_out(const Expr* e, const Expr* lv, const Lv& l) {
        Val v = load(lv, l);
        const Said s = l.at ? said_place(l.at) : said(l.type, l.level, lv->ty);
        may_take(e, lv, s);
        hold(v, now);
        store_through(l, lv->ty, l.at);
        if (l.at) {
            forget_pointer(l.at);
            if (s.count && bare(s.count)->kind == ExprKind::Var)
                if (auto [sd, sym] = p.strict_field_of(bare(s.count)->var); sd)
                    if (const u32 n = field_named(places[l.at].up, sym); followed(n)) set(num(n), lin(0));
        }
        v.p.base = 0, v.p.obj = 0;
        // Safe C's prover does not carry the bounds of a pointer that keeps them next to it through '_Take'.
        if (v.p.kind == Ptr::Wide) v.p.known = false;
        return v;
    }

    // ---- Braced lists

    // The expressions of a list ran before it is written: this hands them out in the same order.
    struct Leaves {
        Vec<Val> all;
        usize i = 0;
        Val next() { return i < all.size() ? std::move(all[i++]) : Val{}; }
        void skip(const Expr* x) {
            if (x->kind != ExprKind::InitList) return void(next());
            for (const Expr* k : x->args()) skip(k);
        }
    };
    void braced(const Expr* e, Span<const u32> on) {
        const Type* t = e->ty;
        const StrictType* ann = nullptr;
        u32 at = 0;
        if (is(on[0], EK::Decl)) {
            const Var* v = in.elements[on[0]].node.var();
            at = root(v), t = v->ty, ann = places[at].type;
        } else if (on[0] != no_step) {
            const Lv l = take(on[0]).at;
            at = l.at, t = expr(on[0])->ty, ann = l.type;
            store_through(l, t, 0);
        } else if (global && e == global->init) {
            t = global->type, ann = global->ann;
        }
        Leaves leaf{st->vals.take(on.subspan(1))};
        for (u32 s : on.subspan(1)) st->tests.take(s);
        if (e->kind == ExprKind::InitList) init_list(e, t, ann, at, leaf);
    }
    void init_list(const Expr* list, const Type* t, const StrictType* ann, u32 at, Leaves& leaf) {
        const auto& xs = list->args();
        if (t->kind == TypeKind::Array) {
            const Type* el = t->base;
            for (const Expr* x : xs) {
                if (left_out(x)) continue;
                if (x->kind == ExprKind::InitList) {
                    init_list(x, el, ann, 0, leaf);
                    continue;
                }
                const Val v = leaf.next();
                if (!el->is_ptr()) continue;
                const Said s = said(ann, 0, el);
                Site site;
                if (s.count) site.bytes = times(length(s.count, {}), s.unit);
                give(v.p, s, el, x, x->loc.line ? x->loc : list->loc, Initial, site);
            }
            return;
        }
        if (!t->is_struct() || !t->sd) return leaf.skip(list);
        const StructDef* sd = t->sd;
        Vec<Val> vals(sd->fields.size());
        Vec<u32> field_at(sd->fields.size());
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const Field& fd = sd->fields[i];
            const Expr* x = i < xs.size() && !left_out(xs[i]) ? xs[i] : nullptr;
            const StrictDecl* d = p.strict_ann(sd, fd);
            field_at[i] = at ? child(at, Cell::Field, field_key(fd), sd, fd.ty) : 0;
            if (!x) {
                if (fd.ty->is_integer()) vals[i].n = lin(0), vals[i].n.written = true;
                if (fd.ty->is_ptr()) vals[i].p.kind = Ptr::Null;
                continue;
            }
            if (x->kind == ExprKind::InitList) {
                init_list(x, fd.ty, d ? &d->type : nullptr, field_at[i], leaf);
                if (fd.ty->kind == TypeKind::Array && fd.ty->count < 0) vals[i].n = lin(i64(x->args().size()));
                continue;
            }
            vals[i] = leaf.next();
        }
        for (usize i = sd->fields.size(); i < xs.size(); ++i) leaf.skip(xs[i]);
        const Scope in{0, nullptr, sd, &vals};
        if (!sd->fields.empty())
            if (const Field& fd = sd->fields.back(); fd.name && fd.ty->kind == TypeKind::Array && fd.ty->count < 0) {
                const usize i = sd->fields.size() - 1;
                const Expr* x = i < xs.size() && !left_out(xs[i]) ? xs[i] : nullptr;
                const i64 have = !x ? 0 : x->kind == ExprKind::InitList ? i64(x->args().size()) : max<i64>(x->ty->count, 0);
                const StrictDecl* d = p.strict_ann(sd, fd);
                const StrictNote* n = nullptr;
                if (d)
                    for (const StrictNote* q : d->type.array.notes)
                        if (q->kind == Ann::CountedBy || q->kind == Ann::SizedBy) n = q;
                const SrcLoc loc = x && x->loc.line ? x->loc : list->loc;
                if (!n && have)
                    flat(loc, SafeC::LengthUnknown,
                         "'{}' is given elements but has no length, so none could be read; declare one with '__counted_by(n)'", of_name(fd.name));
                if (n && !n->exprs.empty())
                    if (const Lin c = length(n->exprs[0], in); constant(c) && c.c != have * (n->kind == Ann::SizedBy ? fd.ty->base->size : 1))
                        flat(loc, SafeC::OutOfBounds, "'{}' is given {} elements here, and its count says {}", of_name(fd.name), have, c.c);
            }
        for (usize i = 0; i < sd->fields.size(); ++i) {
            const Field& fd = sd->fields[i];
            const Expr* x = i < xs.size() && !left_out(xs[i]) ? xs[i] : nullptr;
            if (!fd.ty->is_ptr() || !x) continue;
            const StrictDecl* d = p.strict_ann(sd, fd);
            const Said s = said(d ? &d->type : nullptr, 0, fd.ty);
            callback(vals[i].p, d ? &d->type : nullptr, fd.ty, x->loc.line ? x->loc : list->loc);
            Vec<const Var*> named;
            vars_in(s.count, named);
            for (const Var* v : named)
                for (usize j = 0; j < sd->fields.size() && j < xs.size(); ++j)
                    if (sd->fields[j].name == p.strict_field_of(v).second && !left_out(xs[j]) && impure(xs[j]))
                        flat(xs[j]->loc.line ? xs[j]->loc : list->loc, SafeC::CountChanged,
                             "the count '{}' is worked out by a call or a write here; put it in a local first", of_name(sd->fields[j].name));
            Site site;
            if (s.count) site.bytes = times(length(s.count, in), s.unit);
            give(vals[i].p, s, fd.ty, x, x->loc.line ? x->loc : list->loc, Initial, site);
        }
        if (at)
            for (usize i = 0; i < sd->fields.size(); ++i) {
                const Field& fd = sd->fields[i];
                if (!fd.name || !field_at[i]) continue;
                if (fd.ty->is_ptr()) set_pointer(field_at[i], vals[i].p);
                else if (fd.ty->is_struct() && vals[i].at.at && followed(vals[i].at.at)) copy_struct(field_at[i], vals[i].at.at);
            }
    }

    // ---- A pointer and its count

    // The first of its group: lengths read from here on are the old ones.
    void begin(const Expr* e, const Lv& l) {
        auto it = run_of.find(e);
        if (it == run_of.end()) return;
        const Named n = name_of(e->a);
        for (const Expr* x : runs[it->second.first].parts) {
            if (x == e) break;
            if (auto o = run_of.find(x); o != run_of.end() && o->second.second == it->second.second && same_object(name_of(x->a), n)) return;
        }
        u32 copies = Copy;
        auto freeze = [&](u32 at) {
            if (!at || !places[at].ty->is_ptr()) return;
            if (const Said s = said_place(at); s.count) st->frozen.push_back({at, held(times(length(s.count, Scope{places[at].up}), s.unit), now, ++copies)});
        };
        const Group g = group(n);
        for (u32 sym : g.syms) freeze(field_named(l.at ? places[l.at].up : 0, sym));
        for (const Var* v : g.vars) freeze(root(v));
    }
    void postpone(const Expr* e, const Lv& l, const Said& s, Val& v) {
        const Expr* src = e->b ? e->b : e->a;
        if (v.p.kind == Ptr::Terminated || v.p.kind == Ptr::Unsafe) give(v.p, s, e->a->ty, src, e->loc, Store, {});
        hold(v, now);
        auto [r, last] = run_of.find(e)->second;
        st->postponed.push_back({runs[r].parts[last], s, v.p, l.at ? places[l.at].up : 0, e->loc, src});
    }
    void end(const Expr* e) {
        auto it = run_of.find(e);
        if (it == run_of.end() || runs[it->second.first].parts[it->second.second] != e) return;
        st->frozen.clear();
        for (const Postponed& x : st->postponed)
            if (x.until == e && x.p.kind != Ptr::Null && x.p.kind != Ptr::None) holds(x.p, times(length(x.s.count, Scope{x.parent}), x.s.unit), x.src, x.loc, {});
        erase_if(st->postponed, [&](const Postponed& x) { return x.until == e; });
    }

    // ---- Declarations and returns

    void declare(const Var* v) {
        forget_inside(root(v));
        // A count is assigned with its pointer, so both live in one block.
        const StrictDecl* d = p.strict_ann(v);
        Vec<const Var*> in;
        if (const StrictNote* n = d ? count_note(&d->type) : nullptr)
            for (const Expr* e : n->exprs) vars_in(e, in);
        for (const Var* w : in)
            if (!w->global && !p.strict_field_of(w).first && (!scope_of.contains(w) || !scope_of.contains(v) || scope_of[w] != scope_of[v]))
                flat(d->loc, SafeC::LengthUnknown,
                     "the length of '{}' is '{}', which is not declared in the same block; copy it into a local next to '{}'",
                     of_name(v->name), of_name(w->name), of_name(v->name));
    }
    // A local that says nothing of its own takes the kind of what it starts with.
    void start_pointer(const Expr* e, Val& x, u32 at) {
        const Var* v = e->a->var;
        const StrictDecl* d = p.strict_ann(v);
        const bool says = d && !d->type.levels.empty() && read(d->type.levels[0], v->ty).kind != Ptr::None;
        const SrcLoc loc = e->b->loc.line ? e->b->loc : e->loc;
        if (!says && x.p.kind == Ptr::Terminated && v->ty->base->size == 1) var_kinds[v] = Ptr::Terminated;
        if (!says && x.p.ended)
            flat(loc, SafeC::Terminator, "'{}' is a string, and finding its length means reading to the terminator; "
                 "say so with '__null_terminated_to_indexable'", text(e->b));
        if (!says && x.p.kind == Ptr::Single && !assigned.contains(v) && sized(v->ty) && !x.p.counted) one_element.insert(v);
        const Said s = said_place(at);
        Site site;
        if (s.count) {
            site.bytes = times(length(s.count, {}), s.unit);
            // Count and pointer declared side by side: both are what the source says.
            const Lin& n = site.bytes;
            if (n.ok && n.n == 1 && lo(n.t[0].v) != -none && lo(n.t[0].v) == hi(n.t[0].v)) site.bytes = plus(lin(lo(n.t[0].v) * n.t[0].k), n.c);
            site.bytes.written = constant(site.bytes);
        }
        callback(x.p, places[at].type, v->ty, e->loc);
        give(x.p, s, v->ty, e->b, loc, Initial, site);
        hold(x, now);
        set_pointer(at, x.p);
    }
    void returns(const Plugin::Node& node, u32 value) {
        const Expr* e = global ? global->init : node.stmt() ? node.stmt()->expr : nullptr;
        const Type* t = global ? global->type : f->ty->base;
        Val v = take(value);
        if (!e || e->kind == ExprKind::InitList || !t || !t->is_ptr() || !e->ty->is_ptr()) return;
        const StrictType* ann = global ? global->ann : p.strict_return(f);
        const SrcLoc loc = e->loc.line ? e->loc : global ? global->loc : node.loc();
        const Said s = said(ann, 0, t);
        Site site;
        if (s.count) site.bytes = times(length(s.count, {}), s.unit);
        if (global) site.bytes.written = constant(site.bytes), callback(v.p, ann, t, loc);
        give(v.p, s, t, e, loc, global ? Initial : Result, site);
    }

    // ---- Calls

    Pair<u32, u32> sink; // what snprintf is writing through, and the buffer it ends

    Val called(const Expr* e, Span<const u32> on) {
        const Func* fn = e->fn;
        Test test;
        Call c{e, fn};
        for (u32 s : on) c.vals.push_back(take(s, c.vals.empty() ? &test : nullptr));
        if (!fn) return hold_all(), wrote({}), any_number(e);
        c.name = interner().name(fn->name);
        if (wide_call(e)) return call_wide(c);
        const auto& args = e->args();
        if (Builtin::first(c.name) && !args.empty()) {
            // The call is over before its value decides anything, and it may have written to any object.
            // It writes nothing, so what waits for its use needs no copy.
            wrote({});
            if (test.a.ok) st->tests.set(now, std::move(test));
            return c.vals[0];
        }
        c.pointer = fn->dispatcher;
        c.system = !c.pointer && (fn->runtime || !fn->loc.line || p.strict_declared_outside(fn->loc.line));
        c.lib = c.system ? Libc::find(c.name) : nullptr;
        c.said = c.pointer ? String("this function") : String(c.name);
        // Another argument may run first and change what this one reads.
        for (usize i = 0; i < args.size(); ++i)
            for (usize k = 0; k < args.size(); ++k)
                if (i != k && impure(args[k]) && collide(args[i], args[k])) {
                    if (args[i]->ty->is_integer()) c.vals[i].n = lin_var(name(Known::Hold, on[i], Old, args[i]->ty));
                    c.vals[i].p.known = false;
                    break;
                }
        c.type = p.strict_called(e);
        for (usize k = fn->hidden; k < args.size(); ++k)
            if (!(c.pointer && k == fn->fp_id)) c.numbers.push_back(c.vals[k].n), c.where.push_back(u32(k));
        may_call(c);
        if (c.name == Libc::Runtime::sink_open && c.vals.size() > 2) {
            const Ptr& b = c.vals[1].p;
            holds(b, c.numbers[2], args[1], args[1]->loc, {unknown(), "snprintf"});
            written_by_call(b);
            sink = {c.vals[0].p.local, b.known && b.base && is_const(b.off, 0) && proves(plus(lin(1), c.numbers[2], -1)) ? b.base : 0};
        }
        hold_all();
        called_out(c);
        return result(c);
    }
    Val call_wide(const Call& c) {
        Vec<u32> at;
        for (usize i = 0; i < c.vals.size(); ++i) at.push_back(c.e->args()[i]->ty->is_integer() ? 0 : object(c.vals[i]));
        if (Libc::Runtime::wide_compares(c.name)) {
            auto number = [&](u32 q) { return followed(q) && is_wide(places[q].ty) ? lin_var(whole(q)) : unknown(); };
            Test t;
            t.a = number(at[0]), t.b = number(at[1]), t.by_call = true, t.as_unsigned = Libc::Runtime::wide_unsigned(c.name);
            st->tests.set(now, std::move(t));
            return any_number(c.e);
        }
        hold_all();
        for (u32 q : at)
            if (q && is_wide(places[q].ty)) kill(whole(q));
        if (const Lin n = at.size() > 1 ? c.vals[1].n : unknown(); c.name == Libc::Runtime::wide_from && followed(at[0]) && n.ok && (proves(times(n, -1)) || (at.size() > 2 && is_const(c.vals[2].n, 1))))
            set(whole(at[0]), n);
        return any_number(c.e);
    }
    // What a call may have changed. This is Safe C's rule: the C library functions strict_libc.h names write nothing, or
    // only what their arguments point to; any other call, whatever it promises, and any call in '__unsafe' code writes anything.
    void called_out(const Call& c) {
        // A 'printf' becomes several calls, with its arguments read between them: the one that closes it stands for it.
        const bool nothing = (c.system && Libc::has(c.name, Libc::WritesNothing)) || (c.fn && c.fn->runtime && Libc::Runtime::before_last(c.name));
        for (u32 q = 1; q < places.size(); ++q) {
            if (u32 v = nothing ? 0 : made(Known::Len, q, 0)) kill(v);
            // 'errno' may be what a pointer points to, and every call may write it.
            if (u32 v = places[q].kind == Cell::Deref ? made(Known::Num, q, 0) : 0) kill(v);
        }
        if (quiet || !(nothing || (c.system && Libc::has(c.name, Libc::WritesArguments)))) return wrote({});
        for (usize i = 0; !nothing && i < c.where.size(); ++i) {
            const Type* t = c.arg(i)->ty;
            if (!t->is_ptr() || to_const(t)) continue;
            written_by_call(c.ptr(i), holds_pointer(t->base) || (t->base->sd && Libc::file(interner().name(t->base->sd->name))));
        }
    }
    void written_by_call(const Ptr& v, bool no_text = false) {
        const Var* var = var_of(v.local);
        for (u32 q = 1; q < places.size(); ++q)
            if (v.base == q || (v.local && under(q, v.local))) {
                if (places[q].ty && places[q].ty->is_integer())
                    if (u32 k = made(Known::Num, q, 0)) kill(k);
                erase_if(st->zeros, [&](const Zero& z) { return z.base == q; });
                if (u32 k = made(Known::Len, q, 0)) kill(k);
            }
        if (v.local && var && !var->global) return;
        Write w;
        w.mem = v.mem, w.what = Write::Bytes, w.no_text = no_text;
        wrote(w);
    }
    Val result(const Call& c) {
        Val v;
        const Type* t = c.e->ty;
        const Vec<Lin>& numbers = c.numbers;
        if (t->is_integer()) {
            if (c.system && Libc::has(c.name, Libc::ReturnsLength) && !c.where.empty()) {
                const Ptr& s = c.ptr(0);
                if (s.kind == Ptr::Terminated && s.base && is_const(s.off, 0)) return v.n = lin_var(ranged(id(Known::Len, s.base))), v;
            }
            v = any_number(c.e);
            if (!c.system) return v;
            if (c.name == Libc::Runtime::sink_close && sink.second && sink.first == c.vals[0].p.local) st->zeros.push_back({sink.second, 0, v.n.t[0].v});
            if (Libc::has(c.name, Libc::ReturnsCharacter)) learn(plus(v.n, -255)), learn(plus(lin(-1), v.n, -1));
            if (c.lib && c.lib->most >= 0 && numbers.size() > usize(c.lib->most))
                learn(minus(v.n, numbers[usize(c.lib->most)])), learn(plus(lin(-1), v.n, -1));
            if (Libc::has(c.name, Libc::Terminates) && !c.where.empty() && numbers.size() > 1) {
                const Ptr& s = c.ptr(0);
                if (s.known && s.base && is_const(s.off, 0) && proves(plus(lin(1), numbers[1], -1))) st->zeros.push_back({s.base, 0, v.n.t[0].v});
            }
            return v;
        }
        if (!t->is_ptr() || t->base->kind == TypeKind::Func) return v;
        const StrictType* rt = c.type ? &c.type->ret : nullptr;
        Said s = said(rt, 0, t);
        // The C library's own headers don't say it, the standard does: these return a string or null.
        if (c.system && s.kind == Ptr::Single && t->base->kind == TypeKind::Char && Libc::has(c.name, Libc::ReturnsString)) s.kind = Ptr::Terminated;
        // From inside the string they were given to the same terminator.
        if (c.system && s.kind == Ptr::Single && !c.where.empty() && Libc::has(c.name, Libc::ReturnsInside) && c.ptr(0).kind == Ptr::Terminated) s.kind = Ptr::Terminated;
        v.p = declared(s, t, Scope{0, &numbers}, 0);
        v.p.type = rt, v.p.level = 0;
        if (c.pointer) return v;
        Lin size = unknown();
        const auto sized = [&](int bytes, int times) {
            const auto arg = [&](int k) { return usize(k) < numbers.size() ? numbers[usize(k)] : unknown(); };
            size = times < 0 ? arg(bytes) : times_known(arg(bytes), arg(times));
        };
        if (const auto [a, b] = p.strict_alloc_size(c.fn); a > 0 && s.kind == Ptr::Single) sized(a - 1, b - 1);
        else if (c.lib && c.lib->made.size >= 0) sized(c.lib->made.size, c.lib->made.times);
        // A variable-length array: its size is what the program asked for, or the allocation fails.
        else if (c.system && c.name == Libc::Runtime::alloc) size = times(numbers[0], scale_of(c.e->args()[0], 0)), learn(times(size, -1));
        else return v;
        v.p.kind = Ptr::Wide, v.p.counted = true, v.p.off = lin(0), v.p.cnt = size, v.p.known = size.ok;
        v.p.mem = c.lib && !Libc::new_memory(c.name) ? Mem::Any : Mem::Alloc;
        v.p.from = now + 1;
        return v;
    }

    // ---- Steps

    Val run(const Element& s, Span<const u32> on) {
        const Expr* e = s.node.expr();
        switch (s.kind) {
            case EK::Value: return compute(e, on);
            case EK::Place: return place(e, on);
            case EK::Load: return loaded(e, on[0]);
            case EK::Store: {
                leave_spot(now + 1, !impure(e->b));
                Val v = take(on[1]);
                hold_all();
                return assign(e, take(on[0]).at, std::move(v), starts(now));
            }
            case EK::Update: return hold_all(), update(e, take(on[0]).at);
            case EK::Take: return hold_all(), take_out(e, expr(on[0]), take(on[0]).at);
            case EK::Init: return hold_all(), braced(e, on), take(on[0]), Val{};
            case EK::Call: return called(e, on);
            case EK::Merge: return merged(e);
            case EK::Decl: return declare(s.node.var()), Val{};
            case EK::Return: return returns(s.node, on[0]), Val{};
            default: return {};
        }
    }
    Val loaded(const Expr* e, u32 from) {
        Test t;
        const Lv l = take(from, &t).at;
        Val v;
        if (e->kind == ExprKind::Var && e->var->ty->kind == TypeKind::Ref) return v.at = l, v.placed = true, v;
        if (e->kind == ExprKind::Member && is_wide(e->a->ty) && !e->ival) {
            // The low half, for a value that fits in it.
            const u32 of = l.at ? places[l.at].up : 0;
            const Lin w = followed(of) ? lin_var(whole(of)) : unknown();
            return w.ok && proves(times(w, -1)) && proves(plus(w, -(big - 1))) ? (v.n = w, v) : any_number(e);
        }
        v = load(e, l);
        if (e->kind != ExprKind::Deref || !e->ty->is_integer()) return v;
        t.a = v.n, t.text_a = string_at(e);
        if (t.base || t.text_a) st->tests.set(now, std::move(t));
        return v;
    }
    // Nothing names these variables again, and what followed from them for others is said already. Without this a long
    // function's state grows with every block it has left.
    void scope_over(Span<const Var* const> vars) {
        if (!st->live || !st->vals.all.empty()) return; // the value of a '({ ... })' may still be said with them
        for (const Var* v : vars)
            if (auto at = roots.find(v); at != roots.end()) numbers_over(at->second);
    }
    void numbers_over(u32 at) {
        for (Known::Kind k : {Known::Num, Known::Off, Known::Cnt, Known::Len})
            if (const u32 v = made(k, at, 0); v && !waits(v)) kill(v);
        for (u32 k : Vec<u32>(places[at].kids)) numbers_over(k);
    }
    void step(u32 i, BoundsState& state, bool last) {
        const Element& s = in.elements[i];
        if (s.kind == EK::ScopeEnd) at_state(state), scope_over(in.locals_of(s));
        if (scope(s)) return;
        at_state(state), settled = last, now = i;
        if (s.stmt != st->stmt) st->stmt = s.stmt, sweep_over();
        quiet = unsafe_fn || (s.stmt != no_step && p.strict_in_unsafe(in.stmts[s.stmt]));
        const Span<const u32> on = in.operands_of(s);
        if (s.kind == EK::Choose) {
            if (on[1] != no_step && s.node.expr()->kind == ExprKind::Cond) choose(s, on[1]);
            return;
        }
        Val v;
        if (wrapper[i]) {
            v = take(on[0]);
            for (u32 o : on.subspan(1)) take(o);
        } else {
            const Context at = ends_spot(i) ? own_spot(i) : context[i];
            spot = at.spot, keeping = at.keep, any_sum = at.spot && at.pure;
            v = run(s, on);
            const Expr* e = s.node.expr();
            if (e && (s.kind != EK::Place || e->kind == ExprKind::FuncRef || e->kind == ExprKind::Str)) {
                if (p.strict_.lowered_calls.contains(e)) wrote({});
                if (p.strict_.star_texts.contains(e) && v.p.kind == Ptr::Wide && !v.p.literal) flat(e->loc, SafeC::Terminator, "{}", String(strict_star_text));
            }
            leave_spot(i + 1, at.pure);
        }
        if (s.used) st->vals.set(i, std::move(v));
    }

    // ---- The body as a whole

    void enter(BoundsState& entry) {
        at_state(entry);
        for (const Var* v : f->params) {
            const u32 at = root(v);
            if (v->ty->is_integer() && !wide_int(v->ty) && followed(at)) ranged(num(at));
            if (!v->ty->is_ptr()) continue;
            const Said s = said_place(at);
            if (s.kind == Ptr::Wide && s.count && bare(s.count)->kind == ExprKind::Var) declared(s, v->ty, {}, at);
            info(at).mem = Mem::Param;
        }
        if (const StrictDecl* d = p.strict_ann(f))
            for (const StrictNote* n : d->own.notes)
                if (n->kind == Ann::Pre && !n->exprs.empty())
                    atoms(n->exprs[0], {}, [&](const Lin& l, const Expr*) { learn(l); });
    }
    void function(const Stmt* body) {
        look_ahead();
        note_string_uses();
        find_runs(body);
        BoundsState entry;
        enter(entry);
        settled = true;
        parameters();
        for (const Later& x : deferred) flat(x.loc, x.code, "{}", x.msg);
        if (!Plugin::solve(in, std::move(entry), *this))
            strict_error(f->loc, SafeC::NoOwnershipRule, "this function is too complicated to prove its bounds; split it up");
    }
};

void Parser::strict_array_param(const Var* v, const Type* t, SrcLoc loc) {
    if (t->vla()) strict_.array_params[v] = t->vla();
    else if (t->count >= 0) strict_.array_params[v] = int_lit(t->count, Types::ulong_type, loc);
}

// Whether a line comes from a header, not from the file being compiled.
bool Parser::strict_declared_outside(u32 line) const {
    if (diag_line_in_system_header(line)) return true;
    const char *file = nullptr, *own = nullptr;
    u32 at = 0;
    if (!diag_line_file(line, &file, &at) || !file) return false;
    return !(diag_line_file(strict_.last_line, &own, &at) && own && StringView(own) == file);
}

void Parser::strict_bounds_function(Func* f, Stmt* body, const FlowBuilder& graph) {
    if (diag_line_in_system_header(f->loc.line)) return;
    const Plugin::FunctionIn in = graph.g.view(f, body, nullptr);
    StrictBounds b{{{{{}, *this, f}}}, in, graph};
    b.unsafe_fn = strict_unsafe(f);
    b.proven = !strict_flag(f, Ann::BoundsUnproven) && !strict_flag(f, Ann::NoBoundsChecks)
        && (!strict_bounds_runtime || strict_flag(f, Ann::BoundsProven)) && !f->body_errors; // what a refused line set is not known
    b.function(body);
}

void Parser::strict_bounds_static(const Type* t, const Expr* init, const StrictType* ann, SrcLoc loc) {
    if (!init) return;
    Func no_function{};
    FlowGraph g;
    FlowBuilder graph{*this, nullptr, g};
    graph.as_written = true;
    graph.initializer(init);
    const Plugin::FunctionIn in = g.view(nullptr, init, nullptr);
    const StrictBounds::Static global{t, init, ann, loc};
    StrictBounds b{{{{{}, *this, &no_function}}}, in, graph};
    b.global = &global, b.proven = !strict_bounds_runtime;
    b.look_ahead();
    Plugin::solve(in, BoundsState(), b);
}

namespace {

// 'x - y <= c' of two parameters, by number; none where there is only one.
struct PreAtom {
    i32 x = -1, y = -1;
    i64 c = 0;
    auto operator<=>(const PreAtom&) const = default;
};

}

// Uses go by the declaration above them, so each declaration of a function or global says the same of every pointer's bounds.
void Parser::strict_redeclared(const void* p, const Type* t, const StrictDecl& now, const StrictDecl* before, SrcLoc loc) {
    const auto plain = strict_.plain.find(p);
    if (soft_depth || in_runtime() || (!before && plain == strict_.plain.end())) return;
    // What the C library's headers leave out, a program may add.
    if (diag_line_in_system_header((before ? before->loc : plain->second).line) || diag_line_in_system_header(loc.line)) return;
    // Counts are the same if they are written alike; parameters go by their place.
    auto alike = [&](auto& self, const Expr* a, const Expr* b) -> bool {
        if (!a || !b) return a == b;
        a = bare(a), b = bare(b);
        if (a->kind != b->kind) return false;
        if (a->kind == ExprKind::Int) return a->ival == b->ival;
        if (a->kind == ExprKind::Var) return a->var == b->var || (strict_param_index(a->var) >= 0 && strict_param_index(a->var) == strict_param_index(b->var));
        return self(self, a->a, b->a) && self(self, a->b, b->b) && !a->third() && !b->third() && a->args().empty() && b->args().empty();
    };
    const StrictNote* odd = nullptr;
    const StrictFn* fn = now.type.fn;
    auto same = [&](auto& self, const Type* t, const StrictType* a, const StrictType* b) -> bool {
        for (int k = 0; t->is_ptr(); ++k, t = t->base) {
            const Said x = BoundsBase::said(a, k, t), y = BoundsBase::said(b, k, t);
            if (x.kind != y.kind || !x.note != !y.note) return odd = x.note ? x.note : y.note, false;
            if (x.note && (x.note->kind != y.note->kind || x.note->exprs.size() != y.note->exprs.size())) return odd = x.note, false;
            for (usize i = 0; x.note && i < x.note->exprs.size(); ++i)
                if (!alike(alike, x.note->exprs[i], y.note->exprs[i])) return odd = x.note, false;
        }
        if (t->kind != TypeKind::Func) return true;
        const StrictFn *f = a ? a->fn : nullptr, *g = b ? b->fn : nullptr;
        if (!self(self, t->base, f ? &f->ret : nullptr, g ? &g->ret : nullptr)) return false;
        for (usize i = 0; i < t->params.size(); ++i)
            if (!self(self, t->params[i], f && i < f->params.size() ? &f->params[i] : nullptr, g && i < g->params.size() ? &g->params[i] : nullptr)) {
                if (f && f == fn && i < fn->vars.size() && fn->vars[i]->loc.line) loc = fn->vars[i]->loc;
                return false;
            }
        return true;
    };
    if (!same(same, t, &now.type, before ? &before->type : nullptr))
        strict_error(loc, SafeC::LengthUnknown,
                     "this differs from the declaration above in {}, and what is between them went by that one: write the same annotations on both",
                     odd ? "'" + String(ann_info(odd->kind).text) + "'" : String("which pointers are strings"));
}

void Parser::strict_bounds_declared(const Func* f, const StrictDecl& d, const StrictDecl* before) {
    if (soft_depth > 0 || in_runtime()) return;
    const StrictNote* pre = d.own.get(Ann::Pre);
    if (!f) {
        if (pre) strict_error(pre->loc, SafeC::TrustedPromise, "'_Pre' only applies to functions: it is what their callers prove");
        return;
    }
    const String name(interner().name(f->name));
    Vec<Ann> kinds;
    for (Ann a : {Ann::BoundsProven, Ann::BoundsUnproven, Ann::NoBoundsChecks})
        if (d.own.has(a) || (before && before->own.has(a))) kinds.push_back(a);
    if (kinds.size() > 1 && (!before || any_of(kinds, [&](Ann a) { return !before->own.has(a); })))
        strict_error(d.loc, SafeC::TrustedPromise,
                     "'{}' has two bounds annotations, '{}' and '{}', which say different things; keep one", name, ann_info(kinds[0]).text,
                     ann_info(kinds[1]).text);
    if (!pre) return;
    if (name == "main") return strict_error(pre->loc, SafeC::NotProven, "'main' has no caller to prove its '_Pre'; test the condition in its body");

    auto atoms = [&](const StrictDecl& of, const StrictNote& n, bool report) {
        Vec<PreAtom> out;
        const char* why = nullptr;
        // Adds k * e to 'sum': the parameters by number, and a constant at 0.
        Vec<i64> sum(1 + (of.type.fn ? of.type.fn->vars.size() : 0));
        auto add = [&](auto& self, const Expr* e, i64 k) -> void {
            e = bare(e);
            switch (e->kind) {
                case ExprKind::Int: sum[0] += k * e->ival; return;
                case ExprKind::Add: return self(self, e->a, k), self(self, e->b, k);
                case ExprKind::Sub: return self(self, e->a, k), self(self, e->b, -k);
                case ExprKind::Neg: return self(self, e->a, -k);
                case ExprKind::Var:
                    if (of.type.fn && e->var->ty->is_integer())
                        for (usize i = 0; i < of.type.fn->vars.size(); ++i)
                            if (of.type.fn->vars[i] == e->var) return void(sum[i + 1] += k);
                    why = "it may name only parameters that are integers";
                    return;
                default: why = "only sums and differences of parameters and constants can be compared"; return;
            }
        };
        auto side = [&](const Expr* a, const Expr* b, i64 strict) { // a - b + strict <= 0
            sum.assign(sum.size(), 0);
            add(add, a, 1), add(add, b, -1);
            PreAtom at;
            for (usize i = 1; i < sum.size() && !why; ++i) {
                i32& to = sum[i] > 0 ? at.x : at.y;
                if (sum[i] && (to >= 0 || sum[i] > 1 || sum[i] < -1)) why = "each comparison may relate at most two parameters, as in 'a - b < 4'";
                if (sum[i]) to = i32(i);
            }
            if (at.x < 0 && at.y < 0 && !why) why = "each comparison must name a parameter";
            at.c = -sum[0] - strict;
            out.push_back(at);
        };
        auto walk = [&](auto& self, const Expr* e) -> void {
            e = bare(e);
            switch (e->kind) {
                case ExprKind::LogAnd: return self(self, e->a), self(self, e->b);
                case ExprKind::Lt: return side(e->a, e->b, 1);
                case ExprKind::Le: return side(e->a, e->b, 0);
                case ExprKind::Gt: return side(e->b, e->a, 1);
                case ExprKind::Ge: return side(e->b, e->a, 0);
                case ExprKind::Eq: return side(e->a, e->b, 0), side(e->b, e->a, 0);
                default: why = "it must be comparisons joined by '&&'"; return;
            }
        };
        if (n.exprs.empty()) why = "it must be a comparison";
        else walk(walk, n.exprs[0]);
        if (why && report) strict_error(n.loc, SafeC::NotProven, "'{}' cannot be in a '_Pre': {}", n.text, why);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return why ? Vec<PreAtom>() : out;
    };
    const Vec<PreAtom> now = atoms(d, *pre, true);
    if (now.empty() || (!before && !strict_.plain.contains(f))) return;
    const StrictNote* first = before ? before->own.get(Ann::Pre) : nullptr;
    if (!first || atoms(*before, *first, false) != now)
        strict_error(pre->loc, SafeC::NotProven,
                     "this '_Pre' differs from the first declaration of '{}', which callers above it went by; write the same one there", name);
}

}
