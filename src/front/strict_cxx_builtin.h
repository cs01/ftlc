// MIT License, see LICENSE
// --strict on C++ input: the part of CxxFlow that reads what the front end made
// of the built-in std::string and std::vector (included inside the struct by
// strict_cxx_flow.cpp).
//
// Their operations are not calls by the time a body is followed: v[0] is a read
// of v's data word and an addition, s += x a call of __ftl_str_append_raw. The
// rules here go by what those do to the object: a read of its data word is a
// borrow of its elements, a write to any of its words ends those borrows, and
// each runtime function says what it does with its arguments
// (cxx_runtime_effects). A word or a function none of this explains is refused.

    static constexpr i64 data_word = 0, size_word = 8, inline_length = 23;

    // For a read or write of a word of a string or vector: the string or vector.
    static const Expr* cxx_owner_word(const Expr* e) {
        return e->kind == ExprKind::Member && e->a && CxxTypes::bare(e->a->ty)->is_owning() ? e->a : nullptr;
    }
    // Addresses go through integers of their size in the code made for a string.
    static bool cxx_address_word(const Type* t) { return t->is_integer() && t->size == 8; }
    // A string keeps short text in itself: its data is (inline ? &s : s.data). The string, for that expression.
    static const Expr* cxx_string_data(const Expr* e) {
        if (e->kind != ExprKind::Cond || e->a->kind != ExprKind::Lt) return nullptr;
        const Expr *tag = strip(e->a->a), *heap = strip(e->b);
        const Expr *s = cxx_owner_word(tag), *o = cxx_owner_word(heap);
        return s && o && tag->ival == inline_length && heap->ival == data_word ? s : nullptr;
    }
    static const Expr* freed_by(const Expr* e) {
        e = strip(e);
        if (e->kind != ExprKind::Call || !e->fn || e->args().empty()) return nullptr;
        const StringView n = interner().name(e->fn->name);
        return n == "__ftl_str_free" || n == "__ftl_vec_free" ? strip(e->args()[0]) : nullptr;
    }
    // For the code that destroys a string or vector: its address.
    static const Expr* cxx_destroyed(const Expr* e) {
        if (e->kind == ExprKind::Comma) return e->b ? freed_by(e->b) : nullptr;
        return e->kind == ExprKind::Cond && (e->a->kind == ExprKind::Lt || e->a->kind == ExprKind::Ne) ? freed_by(e->b) : nullptr;
    }

    // Borrows of what o holds.
    CxxLoans elements(const Expr* o, SrcLoc at) {
        CxxLoans l = borrow(o, at);
        for (CxxHeld& h : l) read(h.loan.place, at), h.loan.place = h.loan.place.step(CxxPlace::elem);
        return l;
    }
    CxxValue owner_word(const Expr* e, const Expr* o) {
        CxxValue r;
        CxxLoans l = elements(o, e->loc);
        if (e->ival == data_word) r.loans = std::move(l);
        return r;
    }
    // The borrows a container of views holds, wherever it is.
    CxxLoans content(const CxxLoans& of) {
        CxxLoans out;
        for (const CxxHeld& h : of)
            if (auto it = st.held.find(h.loan.place.root); it != st.held.end())
                for (const CxxHeld& x : it->second)
                    if (x.loan.place.root != h.loan.place.root || !copy_of_ref(h.loan.place.root) || copy_param(h.loan.place.root)) cxx_add(out, {x});
        return out;
    }
    void set_place(const CxxPlace& x) {
        std::erase_if(st.moved, [&](auto& m) { return m.first.within(x); });
        if (x.path.empty()) st.held.erase(x.root);
    }
    // One word written, by code the front end made: a move out of it word by word, clear() or pop_back().
    CxxValue owner_store(const Expr* e, const Expr* o) {
        const Expr *to = strip(e->a), *from = strip(e->b);
        const Expr* source = cxx_owner_word(from);
        const bool zero = from->kind == ExprKind::Int && !from->ival, pinned = o->kind == ExprKind::Deref && strip(o->a)->kind == ExprKind::Var && strip(o->a)->var->is_temp;
        CxxLoans in;
        if (source && from->ival == data_word) in = content(borrow(source, e->loc));
        else if (!source) value(e->b);
        const Var* via = nullptr;
        CxxLoans through;
        for (const CxxPlace& x : places(o, &through, &via)) {
            change(x, e->loc, true, via);
            if (zero && to->ival == data_word && pinned && is_local(x.root) && !x.root->is_temp && !x.from_caller() && !std::ranges::any_of(x.path, CxxPlace::any_elem))
                st.moved.try_emplace(x, e->loc);
            if (zero && to->ival == size_word && !pinned) set_place(x);
            if (!in.empty()) cxx_add(st.held[x.root], in);
        }
        for (const CxxHeld& h : through) frozen(h.loan, e->loc);
        return {};
    }
    void destroy_owner(const Expr* e, const Expr* address) {
        // The address is kept in a temporary first when the elements are destroyed too.
        for (const Expr* x = e; x; x = x->kind == ExprKind::Comma || x->kind == ExprKind::Cast ? x->a : nullptr)
            if (x->kind == ExprKind::Assign && x->a->kind == ExprKind::Var && address->kind == ExprKind::Var && x->a->var == address->var) assign(x);
        const CxxState keep = st;
        const CxxLoans l = value_quiet(address).loans;
        for (const CxxHeld& h : l)
            end([&](const CxxLoan& x) { return x.place.held_by(h.loan.place); }, h.loan.place.path.empty() && !h.loan.place.root->is_temp ? CxxEnd::Scope : CxxEnd::Changed, e->loc);
    }

    // ---- Iterators, which nothing checks at run time: one is read only where it was compared with its end

    UnorderedSet<const Var*> iterators;  // variables of pointer type that hold an iterator of std::array or std::span
    UnorderedSet<const Var*> loop_temps; // what a range-for keeps its iterators in

    void front_end_loop(const Expr* e) {
        if (!e) return;
        if (e->kind == ExprKind::Var && e->var->is_temp) loop_temps.insert(var_of(e));
        front_end_loop(e->a), front_end_loop(e->b);
        for (const Expr* x : e->args()) front_end_loop(x);
    }
    bool range_init = false;
    // A class of the unit whose begin() and end() are not const: they change nothing when all they do is return an iterator.
    bool only_makes_iterators(const Expr* e) {
        if (!e) return false;
        bool any = false, all = true;
        cxx_each(e, [&](const Expr* x) {
            if (x->kind != ExprKind::Call || !x->fn) return;
            const CxxCallee& c = ty.callee(x->fn, x);
            if (c.member != "begin" && c.member != "end") return;
            const Stmt* b = x->fn->body;
            while (b && b->kind == StmtKind::Block && b->list().size() == 1) b = b->list()[0];
            any = true, all &= b && b->kind == StmtKind::Return && !c.std;
        });
        return any && all;
    }
    template <typename F> static void cxx_each(const Expr* e, const F& f) {
        if (!e) return;
        f(e);
        cxx_each(e->a, f), cxx_each(e->b, f), cxx_each(e->third(), f);
        for (const Expr* x : e->args()) cxx_each(x, f);
        cxx_each(e->body_stmt(), f);
    }
    template <typename F> static void cxx_each(const Stmt* s, const F& f) {
        if (!s) return;
        cxx_each(s->expr, f), cxx_each(s->init, f), cxx_each(s->body, f), cxx_each(s->else_stmt(), f), cxx_each(s->step_expr(), f);
        for (const Stmt* x : s->list()) cxx_each(x, f);
    }

    const Stmt* whole = nullptr; // the function's body
    UnorderedMap<const Var*, bool> sole;
    // A std::shared_ptr made here that nothing in the function copies, moves or hands on has no other owners.
    bool sole_owner(const Expr* object) {
        const Expr* o = strip(object);
        if (o->kind != ExprKind::AddrOf || o->a->kind != ExprKind::Var || !is_local(o->a->var) || o->a->var->is_temp) return false;
        const Var* v = o->a->var;
        auto [it, made] = sole.try_emplace(v, false);
        if (!made) return it->second;
        usize uses = 0, reads = 0;
        cxx_each(whole, [&](const Expr* x) {
            uses += x->kind == ExprKind::Var && x->var == v;
            if (x->kind != ExprKind::Call || !x->fn || !x->fn->cls) return;
            const CxxCallee& c = ty.callee(x->fn, x);
            const usize self = usize(max(c.sret, 0));
            if (!c.std || !c.method || x->args().size() <= self || !(c.dtor || cxx_one_of(c.member, {"operator*", "operator->", "operator[]", "get", "operator bool", "use_count"}))) return;
            const Expr* a = strip(x->args()[self]);
            reads += a->kind == ExprKind::AddrOf && a->a->kind == ExprKind::Var && a->a->var == v;
        });
        bool here = false;
        std::function<void(const Stmt*)> decl = [&](const Stmt* s) {
            if (!s || here) return;
            if (s->kind == StmtKind::Decl && s->var == v)
                cxx_each(s->expr, [&](const Expr* x) { here |= x->kind == ExprKind::Call && x->fn && ty.callee(x->fn, x).std && ty.callee(x->fn, x).member == "make_shared"; });
            decl(s->init), decl(s->body), decl(s->else_stmt());
            for (const Stmt* x : s->list()) decl(x);
        };
        decl(whole);
        return sole[v] = here && uses == reads;
    }

    // A pointer that a function of the library hands out for a position.
    bool library_pointer(const Expr* e) {
        for (e = strip(e); e->kind == ExprKind::Assign || e->kind == ExprKind::Comma;) e = strip(e->b);
        if (e->kind == ExprKind::Var) return iterators.contains(e->var);
        if (e->kind != ExprKind::Call || !e->fn || e->fn->ty->base->kind != TypeKind::Ptr) return false;
        const CxxCallee& c = ty.callee(e->fn, e);
        return c.std && c.system && ty.built_in_call(e->fn) && !cxx_one_of(c.member, {"get", "release", "c_str", "operator->", "what", "address"});
    }
    bool library_iterator(const Type* t) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(t));
        return k && k->std && k->view && ty.built_in(CxxTypes::pointee(t)->sd) && (k->name.contains("iter") || k->name.contains("Iter"));
    }
    // The variable an iterator is in, for the expression of its position.
    const Var* iterator_in(const Expr* e, bool* any) {
        e = strip(e);
        while (e->kind == ExprKind::Comma) e = strip(e->b);
        if (e->kind == ExprKind::Member && !e->ival && library_iterator(e->a->ty)) e = strip(e->a), *any = true;
        else if (e->kind == ExprKind::AddrOf && library_iterator(e->a->ty)) e = strip(e->a), *any = true;
        if (e->kind == ExprKind::Deref && *any) e = strip(e->a);
        if (e->kind == ExprKind::Var && (*any || iterators.contains(e->var))) return *any = true, var_of(e);
        if (!*any && library_pointer(e)) *any = true;
        return nullptr;
    }
    void iterator_read(const Expr* position, SrcLoc at, bool index = false) {
        const Expr* e = strip(position);
        // *v.data(), which is v[0] without its check.
        if (!index && position->kind == ExprKind::Cast)
            if (const Expr* o = cxx_owner_word(e); (o && e->ival == data_word) || cxx_string_data(e)) return report(at, "nothing checks that there is an element here: use front() or an index");
        bool any = false, moved = index;
        if (e->kind == ExprKind::Add) moved = !(e->b->kind == ExprKind::Int && !e->b->ival), e = strip(e->a);
        const Var* v = iterator_in(e, &any);
        if (!any || (v && loop_temps.contains(v))) return;
        const Type* t = CxxTypes::pointee(v ? v->ty : e->ty);
        if (const CxxClass* k = ty.cls(t); k && k->view && !k->name.contains("contig_iter") && !k->name.ends_with("reverse_iterator"))
            return report(at, "nothing checks an iterator of this container against its end: use a range-for loop, or look the key up with contains() and at()");
        if (!v || moved || !st.in_range.contains(v)) report(at, "nothing checks that this iterator is not at the end: compare it with end() just before, or use a range-for loop or an index");
    }
    CxxValue iterator_step(const Expr* e) {
        CxxValue r = value(e->a);
        bool any = false;
        const Var* v = iterator_in(e->a, &any);
        if (v) st.in_range.erase(v);
        if (!any && e->a->ty->is_ptr() && !(strip(e->a)->kind == ExprKind::Var && strip(e->a)->var->is_temp))
            report(e->loc, "the result of pointer arithmetic can point outside the object: use std::span, or an index into a container");
        return r;
    }
    // After 'it != v.end()', it can be read.
    void compared_with_end(const Expr* x, CxxState& f) {
        const Expr* made = x;
        while (x->kind == ExprKind::Comma) x = strip(x->b);
        const Expr *l = x->a, *r = x->b;
        bool same = x->kind == ExprKind::Eq;
        if (x->kind == ExprKind::Call && x->fn && x->args().size() >= 2) {
            const CxxCallee& c = ty.callee(x->fn, x);
            if (!c.std || (c.member != "operator!=" && c.member != "operator==")) return;
            l = x->args()[0], r = x->args()[1], same = c.member == "operator==";
        } else if (x->kind != ExprKind::Eq && x->kind != ExprKind::Ne) return;
        std::function<const Expr*(const Expr*)> end_call = [&](const Expr* e) -> const Expr* {
            if (!e) return nullptr;
            if (e->kind == ExprKind::Call && e->fn && cxx_one_of(ty.callee(e->fn, e).member, {"end", "cend", "rend", "crend"}) && ty.callee(e->fn, e).std) return e;
            if (const Expr* c = end_call(e->a)) return c;
            return end_call(e->b);
        };
        for (int k = 0; k < 2; ++k, std::swap(l, r)) {
            bool any = false;
            const Var* v = iterator_in(l, &any);
            if (!v || v->is_temp) continue;
            const Expr* e = end_call(r);
            // The call is evaluated into a temporary before the comparison.
            if (!e && made->kind == ExprKind::Comma) e = end_call(made->a);
            auto held = st.held.find(v);
            if (!e || held == st.held.end()) continue;
            const CxxLoans of = value_quiet(e->args()[usize(max(ty.callee(e->fn, e).sret, 0))]).loans;
            if (of.size() != 1 || !std::ranges::all_of(held->second, [&](const CxxHeld& h) { return h.loan.place.within(of[0].loan.place) || of[0].loan.place.within(h.loan.place); })) continue;
            (same ? f : st).in_range[v] = true;
            return;
        }
    }

    // A std::string put where the element type is a view: the element is made from it, and borrows it.
    void view_of_owner(const Expr*, const Func* f, const CxxCallee& c, usize i, const CxxLoans& direct, CxxLoans& inner) {
        const Type* pt = f->ty->params[i];
        const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
        if (!k || !k->owner || k->borrows || pt->kind != TypeKind::Ref) return;
        const auto& bindings = (c.on ? c.on : CxxTypes::bare(f->cls)->sd)->bindings;
        if (std::ranges::none_of(bindings, [&](auto& b) { const CxxClass* q = b.second.ty ? ty.cls(b.second.ty) : nullptr; return q && q->view; })) return;
        for (CxxHeld h : direct) h.loan.place = h.loan.place.step(CxxPlace::elem), cxx_add(inner, {h});
    }

    // ---- Calls of the runtime

    // Text whose length is known: a literal, or what a string or view holds.
    static bool sized_text(const Expr* e, const Expr* count) {
        e = strip(e);
        if (e->kind == ExprKind::AddrOf && e->a->kind == ExprKind::Str) e = e->a;
        if (e->kind == ExprKind::Str) return !count || (strip(count)->kind == ExprKind::Int && strip(count)->ival < max(e->ty->count, i64(1)));
        if (e->kind == ExprKind::Add) return false;
        if (cxx_string_data(e)) return true;
        return e->kind != ExprKind::Var || e->var->is_temp;
    }
    void no_rule(SrcLoc at, const String& what) { report(at, "--strict has no rule for " + what + " yet: use another way to write this"); }
    // The library's classes whose fields are part of what they promise; the others' are read by their own functions only.
    void library_field(const Expr* e) {
        const CxxClass* k = ty.cls(e->a->ty);
        if (!k || !k->std || k->view || k->closure || !ty.built_in(CxxTypes::bare(e->a->ty)->sd) || CxxTypes::bare(e->a->ty)->is_owning()) return;
        if (cxx_one_of(k->name, {"std::pair", "std::tuple", "std::array", "std::complex", "std::exception_ptr"}) || k->name.starts_with("std::__ftl_co_") || k->name.ends_with("_result") || k->name.ends_with("div_t")) return;
        no_rule(e->loc, "this use of '" + k->name + "'");
    }

    CxxValue runtime_call(const Expr* e, StringView name) {
        CxxValue r;
        const Vec<Expr*>& args = e->args();
        const StringView rule = cxx_runtime_effects(name.substr(0, name.find('<')));
        if (rule.empty()) {
            bool plain = !CxxTypes::bare(e->ty)->is_struct() && !ty.borrows(e->ty);
            for (const Expr* x : args) {
                use(value(x).loans);
                plain &= strip(x)->kind == ExprKind::Str || (CxxTypes::bare(x->ty)->is_arith() && !cxx_address_word(strip(x)->ty)) || strip(x)->kind == ExprKind::Int || (!ty.borrows(x->ty) && !ty.borrows(strip(x)->ty) && !CxxTypes::bare(x->ty)->is_struct());
            }
            if (!plain) no_rule(e->loc, "the library operation '" + String(name) + "'");
            return r;
        }
        Vec<CxxLoans> a(args.size());
        CxxLoans read_from;
        auto does = [&](usize i) { return i < rule.size() && rule[i] != '>' ? rule[i] : rule.contains('*') ? 'r' : '.'; };
        for (usize i = 0; i < args.size(); ++i) {
            const char d = does(i);
            a[i] = d == 'n' || d == 'f' ? value_quiet(args[i]).loans : value(args[i]).loans;
            if (d == 'n' || d == 'f') continue;
            use(a[i]);
            if (d == '.' || strip(args[i])->ty->is_arith()) continue;
            if (d == 't' && !sized_text(args[i], i + 1 < args.size() ? args[i + 1] : nullptr))
                report(e->loc, "nothing checks where the text at this raw pointer ends: use a std::string_view");
            for (const CxxHeld& h : a[i]) read(h.loan.place, args[i]->loc, true);
            if (d == 'r' || d == 't') cxx_add(read_from, content(a[i]));
            for (usize k = 0; k < i; ++k)
                if (does(k) == 'o' || does(k) == 'n')
                    for (const CxxHeld& x : a[k])
                        for (const CxxHeld& y : a[i])
                            if (overlaps(x.loan.place, y.loan.place) && !x.loan.place.root->is_temp)
                                report(e->loc, "what is read here is part of what this changes, or may be: copy it to a variable first");
        }
        // An argument read here can borrow from the string or vector that is about to change; it was read first.
        const bool emptied = args.size() > 1 && does(0) == 'o' && strip(args[1])->kind == ExprKind::Int && !strip(args[1])->ival && rule.contains('0');
        for (usize i = 0; i < args.size(); ++i) {
            const char d = does(i);
            if (d != 'n' && d != 'o' && d != 'p' && d != 'f') continue;
            for (const CxxHeld& h : a[i]) {
                const CxxPlace& x = h.loan.place;
                change(x, e->loc);
                frozen(h.loan, args[i]->loc);
                if (d == 'n' || emptied) set_place(x);
                if (!read_from.empty()) keep(x.root, read_from, e->loc);
            }
        }
        if (rule.contains('>'))
            for (usize i = 0; i < args.size(); ++i)
                if (does(i) != '.')
                    for (CxxHeld h : a[i]) {
                        if (does(i) == 'o' || does(i) == 'R') h.loan.place = h.loan.place.step(CxxPlace::elem);
                        cxx_add(r.loans, {h});
                    }
        return r;
    }
