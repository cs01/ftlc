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
//@names-reported (compared, so the library image need not carry what they name)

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
        return cxx_runtime_effects(interner().name(e->fn->name)) == "f" ? strip(e->args()[0]) : nullptr;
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
        cxx_once(l);
        return l;
    }
    CxxValue owner_word(const Expr* e, const Expr* o) {
        CxxValue r;
        CxxLoans l = elements(o, e->loc);
        // A container of views is not read while one of them is dead, whatever is asked of it.
        use(content(l));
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
        if (source && from->ival == data_word) {
            const CxxLoans whole = borrow(source, e->loc);
            for (const CxxHeld& h : whole) read(h.loan.place, e->loc);
            in = content(whole);
        }
        else if (!source) value(e->b);
        const Var* via = nullptr;
        CxxLoans through;
        // pop_back()
        if (to->ival == size_word && from->kind == ExprKind::Sub) needs_element(borrow(o, e->loc), e->loc);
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
        for (const CxxHeld& h : l) {
            if (const Expr* o = strip(address); o->ty->is_ptr()) runs_destructor(o->ty->base, h.loan.place.root, e->loc);
            end([&](const CxxLoan& x) { return x.place.held_by(h.loan.place); }, h.loan.place.path.empty() && !h.loan.place.root->is_temp ? CxxEnd::Scope : CxxEnd::Changed, e->loc);
        }
    }

    // ---- Iterators, which nothing checks at run time: one is read only where it was compared with its end

    UnorderedSet<const Var*> iterators;  // variables of pointer type that hold an iterator of std::array or std::span
    UnorderedSet<const Var*> loop_temps; // what a range-for keeps its iterators in

    void front_end_loop(const Expr* e) {
        if (!e) return;
        if (e->kind == ExprKind::Var && e->var->is_temp) loop_temps.insert(var_of(e));
        // The temporaries in the range live as long as the loop, as C++23 says and this compiler does for every version.
        if (e->kind == ExprKind::Var && e->var->is_temp && kept.insert(var_of(e)).second && ty.owns(e->var->ty) && !scopes.empty()) scopes.back().push_back(var_of(e));
        front_end_loop(e->a), front_end_loop(e->b);
        for (const Expr* x : e->args()) front_end_loop(x);
    }
    const Stmt* whole = nullptr; // the function's body
    UnorderedMap<const Var*, bool> sole;
    // A std::shared_ptr made here that nothing in the function copies, moves or hands on has no other owners.
    bool sole_owner(const Expr* object) {
        const Expr* o = strip(object);
        // shared_from_this() makes another at any time.
        if (const Type* t = CxxTypes::pointee(object->ty); t->is_struct() && t->sd)
            if (const Type* of = CxxTypes::bare(CxxTypes::element_of(t)); of->is_struct() && of->sd && cxx_has(of->sd, [&](const StructDef* in) { return ty.is(in, CxxIs::Weak); })) return false;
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
            if (!c.std || !c.method || x->args().size() <= self || !(c.dtor || c.op == CxxOp::Bool || (!c.does(CxxAct::Resets) && (c.effect == CxxEffect::Reads || c.effect == CxxEffect::Allowed)))) return;
            const Expr* a = strip(x->args()[self]);
            reads += a->kind == ExprKind::AddrOf && a->a->kind == ExprKind::Var && a->a->var == v;
        });
        bool here = false;
        cxx_each_stmt(whole, [&](const Stmt* s) {
            if (s->kind == StmtKind::Decl && s->var == v)
                cxx_each(s->expr, [&](const Expr* x) { here |= x->kind == ExprKind::Call && x->fn && ty.callee(x->fn, x).does(CxxAct::Makes) && ty.is(CxxTypes::result(x->fn, ty.callee(x->fn, x)), CxxIs::Shared); });
        });
        return sole[v] = here && uses == reads;
    }

    // A pointer that a function of the library hands out for a position.
    bool library_pointer(const Expr* e) {
        for (e = strip(e); e->kind == ExprKind::Assign || e->kind == ExprKind::Comma;) e = strip(e->b);
        if (e->kind == ExprKind::Var) return iterators.contains(e->var);
        if (e->kind != ExprKind::Call || !e->fn || e->fn->ty->base->kind != TypeKind::Ptr) return false;
        const CxxCallee& c = ty.callee(e->fn, e);
        return c.std && c.system && ty.built_in_call(e->fn) && c.op != CxxOp::Arrow && !c.does(CxxAct::PointsAt, CxxAct::Terminated, CxxAct::Lasting);
    }
    bool library_iterator(const Type* t) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(t));
        return k && k->view && k->is(CxxIs::Iterator) && ty.built_in(CxxTypes::pointee(t)->sd);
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
    // An operator is given the iterator itself, which may be a reference to one, as a structured binding is.
    void iterator_read(const Expr* position, SrcLoc at, bool index = false, bool itself = false) {
        const Expr* e = strip(position);
        // *v.data(), which is v[0] without its check.
        if (!index && position->kind == ExprKind::Cast)
            if (const Expr* o = cxx_owner_word(e); (o && e->ival == data_word) || cxx_string_data(e)) return report(at, 126, "nothing checks that there is an element here: use front() or an index");
        bool any = false, moved = index;
        if (e->kind == ExprKind::Add) moved = !(e->b->kind == ExprKind::Int && !e->b->ival), e = strip(e->a);
        const Var* v = iterator_in(e, &any);
        if (!any && itself && e->kind == ExprKind::Var && library_iterator(e->var->ty)) any = true, v = var_of(e);
        if (!any || (v && loop_temps.contains(v))) return;
        if ((!v || v->is_temp) && !moved)
            if (const Spot at_start = spot(v ? position : e); at_start.kind == 'b' && holds_element(at_start.of)) return;
        const Type* t = CxxTypes::pointee(v ? v->ty : e->ty);
        if (ty.unchecked_iterator(t)) return report(at, CxxTypes::no_bounds);
        if (!v || moved || !st.in_range.contains(v)) report(at, 145, "nothing checks that this iterator is not at the end: compare it with end() just before, or use a range-for loop or an index");
    }
    // Set while evaluating what a reference is made from: *it is then just the pointer inside the iterator, read by nobody yet.
    bool referring = false;
    static bool refers(const Type* t) { return t && t->kind == TypeKind::Ref && !t->copy_in; }
    void reference_made(const Expr* e) {
        if ((e->kind == ExprKind::Member && !e->ival && library_iterator(e->a->ty)) || ((e->kind == ExprKind::Var || e->kind == ExprKind::Call) && !refers(e->kind == ExprKind::Var ? e->var->ty : e->fn ? e->fn->ty->base : nullptr) && library_pointer(e)))
            iterator_read(e, e->loc);
    }
    CxxValue iterator_step(const Expr* e) {
        CxxValue r = value(e->a);
        bool any = false;
        const Var* v = iterator_in(e->a, &any);
        if (v) stepped(v, e->ival > 0);
        // ++*p writes as *p = 1 does.
        const Var* via = nullptr;
        const CxxLoans through = e->a->ty->is_ptr() ? CxxLoans() : quietly([&] { CxxLoans l; places(e->a, &l, &via); return l; });
        written_there(through, e->a->ty, via, e->loc);
        if (const Expr* x = strip(e->a); x->kind == ExprKind::Var) st.sizes.drop({var_of(x), {}});
        if (!any && e->a->ty->is_ptr() && !(strip(e->a)->kind == ExprKind::Var && strip(e->a)->var->is_temp))
            report(e->loc, 55, "the result of pointer arithmetic can point outside the object: use std::span, or an index into a container");
        return r;
    }
    // One step from an element is at most the end. Any other may be further out.
    void stepped(const Var* v, bool one) {
        if (!one || !st.in_range.contains(v)) st.strayed[v] = true;
        st.in_range.erase(v);
    }
    // An iterator variable got this value.
    void placed(const Var* v, const Expr* e) {
        if (!iterators.contains(v) && !library_iterator(v->ty)) return;
        while (v->alias && v->alias->is_temp) v = v->alias;
        // A call leaves its result in the temporary that the second part names.
        for (e = strip(e); e->kind == ExprKind::Comma;) e = strip(e->b)->kind == ExprKind::Var && strip(e->b)->var->is_temp && strip(e->a)->kind == ExprKind::Call ? strip(e->a) : strip(e->b);
        bool any = false;
        if (const Var* from = iterator_in(e, &any); from && from != v) {
            if (from->is_temp && made_by.contains(from) && strip(made_by[from]) != e) return placed(v, made_by[from]);
            if (st.strayed.contains(from)) st.strayed[v] = true;
            if (auto it = st.walks.find(from); it != st.walks.end()) st.walks[v] = it->second;
            return;
        }
        if (const Var* on = spot(e).on) return void(st.walks[v] = on);
        if (const CxxCallee* c = e->kind == ExprKind::Call && e->fn ? &ty.callee(e->fn, e) : nullptr; c && c->std) {
            // What a search or a change of the container gives back is a place in the same one.
            const usize self = usize(max(c->sret, 0));
            if (c->does(CxxAct::Finds) && e->args().size() > self) return placed(v, e->args()[self]);
            if (const Var* on = c->method && !library_iterator(e->fn->cls) ? named(e->args()[self]) : nullptr) return void(st.walks[v] = on);
        }
        const bool walked = e->kind == ExprKind::Call && e->fn && (ty.callee(e->fn, e).does(CxxAct::Walks) || ty.callee(e->fn, e).op == CxxOp::Plus);
        if ((walked || e->kind == ExprKind::Add || e->kind == ExprKind::Sub) && spot(e).kind == '?') st.strayed[v] = true;
    }
    // After 'it != v.end()', it can be read.
    void compared_with_end(const Expr* x, CxxState& f) {
        const Expr* made = x;
        while (x->kind == ExprKind::Comma) x = strip(x->b);
        const Expr *l = x->a, *r = x->b;
        bool same = x->kind == ExprKind::Eq;
        if (x->kind == ExprKind::Call && x->fn && x->args().size() >= 2) {
            const CxxCallee& c = ty.callee(x->fn, x);
            if (!c.std || (c.op != CxxOp::Unequal && c.op != CxxOp::Equal)) return;
            l = x->args()[0], r = x->args()[1], same = c.op == CxxOp::Equal;
        } else if (x->kind != ExprKind::Eq && x->kind != ExprKind::Ne) return;
        std::function<const Expr*(const Expr*)> end_call = [&](const Expr* e) -> const Expr* {
            if (!e) return nullptr;
            if (e->kind == ExprKind::Call && e->fn && ty.callee(e->fn, e).does(CxxAct::Last)) return e;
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
            if (!e) continue;
            const CxxLoans of = value_quiet(e->args()[usize(max(ty.callee(e->fn, e).sret, 0))]).loans;
            const Var* end_of = spot(e).on;
            auto held = st.held.find(v);
            const auto on = st.walks.find(v);
            if (st.strayed.contains(v) || (!of.empty() && !one_object(of[0].loan.place) && (on == st.walks.end() || on->second != end_of))) continue;
            if (of.size() != 1 || held == st.held.end() || held->second.empty() || !std::ranges::all_of(held->second, [&](const CxxHeld& h) { return h.loan.place.within(of[0].loan.place) || of[0].loan.place.within(h.loan.place); })) continue;
            (same ? f : st).in_range[v] = true;
            return;
        }
    }

    // ---- Whether a container holds an element, for the members that need one and do not check

    // The string or vector whose size e reads, or for a call the object asked.
    const Expr* size_of(const Expr* e, bool* empty = nullptr) {
        e = strip(e);
        if (e->kind == ExprKind::Cond && e->a->kind == ExprKind::Lt && strip(e->b)->ival == size_word && strip(e->a->a)->ival == inline_length)
            return cxx_owner_word(strip(e->a->a)) ? cxx_owner_word(strip(e->b)) : nullptr;
        if (e->kind == ExprKind::Member && e->ival == size_word) return cxx_owner_word(e);
        if (e->kind != ExprKind::Call || !e->fn) return nullptr;
        const CxxCallee& c = ty.callee(e->fn, e);
        const bool asks = c.does(CxxAct::Empty);
        if (!c.method || !c.does(CxxAct::Size, CxxAct::Empty) || e->args().empty() || (asks && !empty)) return nullptr;
        if (empty) *empty = asks;
        return e->args()[0];
    }
    CxxLoans sized_object(const Expr* o) { return CxxTypes::bare(o->ty)->is_struct() ? borrow_quiet(o) : value_quiet(o).loans; }
    CxxLoans borrow_quiet(const Expr* o) { return quietly([&] { return borrow(o, o->loc); }); }
    static void one(const CxxLoans& l, CxxState& in) {
        if (l.size() == 1) in.some[l[0].loan.place] = true;
    }
    void counted(const Expr* x, CxxState& f) {
        bool empty = false;
        if (const Expr* o = size_of(x, &empty)) return one(sized_object(o), empty ? f : st);
        const Expr *l = x->a, *r = x->b;
        ExprKind k = x->kind;
        if (k != ExprKind::Eq && k != ExprKind::Ne && k != ExprKind::Lt && k != ExprKind::Le && k != ExprKind::Gt && k != ExprKind::Ge) return;
        const Expr* o = size_of(l);
        if (!o) {
            o = size_of(r), std::swap(l, r);
            k = k == ExprKind::Lt ? ExprKind::Gt : k == ExprKind::Gt ? ExprKind::Lt : k == ExprKind::Le ? ExprKind::Ge : k == ExprKind::Ge ? ExprKind::Le : k;
        }
        if (!o) return;
        // What the size is compared with, when it cannot be negative.
        const Expr* c = strip(r);
        const bool known = c->kind == ExprKind::Int && c->ival >= 0, positive = known && c->ival > 0;
        const bool natural = known || (r->ty->is_unsigned() && r->ty->size == 8 && strip(r)->ty->is_unsigned());
        const bool zero = known && !positive;
        if ((natural && k == ExprKind::Gt) || (positive && (k == ExprKind::Eq || k == ExprKind::Ge)) || (zero && k == ExprKind::Ne)) return one(sized_object(o), st);
        if ((natural && k == ExprKind::Le) || (positive && k == ExprKind::Lt) || (zero && k == ExprKind::Eq)) return one(sized_object(o), f);
    }
    bool holds_element(const CxxLoans& l) {
        return !l.empty() && std::ranges::all_of(l, [&](const CxxHeld& h) { return st.some.contains(h.loan.place); });
    }
    void needs_element(const CxxLoans& l, SrcLoc at) {
        CxxPlace of;
        if (!holds_element(l) || (proving && !(container_at(l, &of) && st.sizes.asked.contains(of)))) report(at, 4, "nothing checks that there is an element here: test empty() just before");
    }
    // After push_back() there is one.
    void library_added(const Expr* e) {
        if (!e->fn) return;
        const CxxCallee& c = ty.callee(e->fn, e);
        const Vec<Expr*>& args = e->args();
        const usize self = usize(max(c.sret, 0));
        // A checked read of an element stops the program when there is none.
        if (c.does(CxxAct::Checks) && args.size() == 2) {
            if (const Expr* o = size_of(args[1])) one(sized_object(o), st);
            return;
        }
        if (args.size() <= self || !ty.built_in_call(e->fn)) return;
        // So does front().
        const bool read = c.method && c.does(CxxAct::Ends);
        usize count = self;
        while (count < args.size() && count < e->fn->ty->params.size() && !e->fn->ty->params[count]->is_integer()) ++count;
        if (!read && !c.does(CxxAct::Adds) && !(c.does(CxxAct::AddsCount) && count < args.size() && strip(args[count])->kind == ExprKind::Int && strip(args[count])->ival > 0)) return;
        one(value_quiet(args[self]).loans, st);
    }

    // ---- Iterators given to the library, which does not check them either

    struct Spot {
        char kind = '?'; // b: begin() of a container, e: its end(), v: a variable at an element, c: std::ranges::next with end() as its bound
        CxxLoans of;
        const Var* on = nullptr; // the container, when a variable or a reference names it
    };
    static const Var* named(const Expr* e) {
        for (e = strip(e); e->kind == ExprKind::AddrOf || e->kind == ExprKind::Deref;) e = strip(e->a);
        return e->kind == ExprKind::Var && !e->var->is_temp ? e->var : nullptr;
    }
    UnorderedMap<const Var*, const Expr*> made_by; // what gave each temporary its value
    Spot spot(const Expr* e) {
        e = strip(e);
        // What the first part leaves in a temporary is asked for in the second.
        if (e->kind == ExprKind::Comma) return quietly([&] { return value(e->a), spot(e->b); });
        if (e->kind == ExprKind::AddrOf || e->kind == ExprKind::Deref || (e->kind == ExprKind::Member && !e->ival)) return spot(e->a);
        if (e->kind == ExprKind::Var) {
            if (e->var->is_temp) {
                const auto it = made_by.find(e->var);
                return it != made_by.end() ? spot(it->second) : Spot{};
            }
            const Var* v = var_of(e);
            if (auto it = st.held.find(v); st.in_range.contains(v) && it != st.held.end()) {
                CxxLoans in = it->second; // the container is one step out from the element
                for (CxxHeld& h : in)
                    if (!h.loan.place.path.empty() && CxxPlace::any_elem(h.loan.place.path.back())) h.loan.place.path.pop_back();
                return {'v', in};
            }
            return {};
        }
        if (e->kind != ExprKind::Call || !e->fn) return {};
        const CxxCallee& c = ty.callee(e->fn, e);
        const usize self = usize(max(c.sret, 0)), n = e->args().size();
        if (!c.std || n <= self) return {};
        if (c.does(CxxAct::Walks) && n == self + 3)
            if (const Spot from = spot(e->args()[self]); one_range(from, spot(e->args()[self + 2]))) return {'c', from.of, from.on};
        if ((c.ctor && n > self + 1) || c.does(CxxAct::Wraps, CxxAct::Same)) return spot(e->args()[self + c.ctor]);
        // begin() + i, where i has been compared with the size.
        if (c.op == CxxOp::Plus && n == self + 2) {
            const Spot from = spot(e->args()[self]);
            CxxPlace of;
            return from.kind == 'b' && container_at(from.of, &of) && inside(term(e->args()[self + 1]), of, false) ? Spot{'v', from.of} : Spot{};
        }
        const char k = c.does(CxxAct::First) ? 'b' : c.does(CxxAct::Last) ? 'e' : '?';
        if (k == '?') return {};
        return {k, value_quiet(e->args()[self]).loans, named(e->args()[self])};
    }
    bool one_container(const Spot& a, const Spot& b) { return a.of.size() == 1 && b.of.size() == 1 && a.of[0].loan.place == b.of[0].loan.place && ((a.on && a.on == b.on) || one_object(a.of[0].loan.place)); }
    // Whether a place is one object. g[0] and g[1] are both 'an element of g', and only a smart pointer has a single one.
    bool one_object(const CxxPlace& x) {
        const Type* t = CxxTypes::pointee(x.root->ty);
        for (u32 s : x.path) {
            if (s == CxxPlace::target) continue;
            const CxxClass* k = ty.cls(t);
            const CxxFieldAt m = k && !CxxPlace::any_elem(s) ? ty.field_at(CxxTypes::bare(t)->sd, s) : CxxFieldAt{};
            if (!m && !(CxxPlace::any_elem(s) && smart(k))) return false;
            t = m ? CxxTypes::pointee(m->ty) : CxxTypes::element_of(CxxTypes::bare(t));
        }
        return true;
    }
    // From a place in a container to its end.
    bool one_range(const Spot& a, const Spot& b) { return (a.kind == 'b' || a.kind == 'v') && b.kind == 'e' && one_container(a, b); }
    static constexpr CxxSays long_enough = {140, "nothing checks that the container this iterator starts in is long enough: use std::back_inserter, or a loop"};
    // Iterators given to a function that may loop from one to the next: an end belongs to the container of the one before it.
    void iterator_pairs(const CxxSite& site) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        for (usize i = first, last = n; i < n; ++i) {
            if (const Type* t = CxxTypes::pointee(f->ty->params[i]); !library_iterator(t) && !(c.std && iterator(t))) continue;
            const Spot y = spot(e->args()[i]);
            if (last < n && y.kind == 'e' && !one_container(spot(e->args()[last]), y))
                return report(e->args()[last]->loc, 3, "a loop from one of these iterators to the other could run off the end, and nothing shows they are of one container: pass the whole container");
            if (c.std && !c.method && !c.ctor && c.op == CxxOp::None && !c.does(CxxAct::Walks, CxxAct::SwapsAt, CxxAct::Wraps, CxxAct::AppendsTo, CxxAct::Moves) && y.kind == 'b' && !(i + 1 < n && spot(e->args()[i + 1]).kind == 'e')) return report(e->args()[i]->loc, long_enough);
            last = i;
        }
    }
    void library_iterators(const CxxSite& site) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        if (!ty.built_in_call(f)) return iterator_pairs(site);
        // They may be compared and assigned.
        if (!c.ctor && !c.dtor && c.op != CxxOp::Equal && c.op != CxxOp::Unequal && !c.op_assign)
            for (usize i = self; i < n; ++i)
                if (bool any = false; ty.unchecked_iterator(f->ty->params[i]) && !loop_temps.contains(iterator_in(e->args()[i], &any))) return report(e->args()[i]->loc, CxxTypes::no_bounds);
        if (c.op != CxxOp::None) return;
        if (c.does(CxxAct::Walks) && n == first + 3 && spot(e->args()[first + 2]).kind == 'e') return iterator_pairs(site);
        // These read no element. A range moved to somewhere else is not std::move of one object.
        if (c.does(CxxAct::Walks, CxxAct::Wraps, CxxAct::AppendsTo, CxxAct::Moves, CxxAct::Address, CxxAct::Swaps) && n - first < (c.does(CxxAct::Moves) ? 2u : 3u)) return;
        if (c.method && library_iterator(f->cls)) return; // an iterator made from another
        const auto iter = [&](usize i) {
            if (const CxxClass* k = ty.cls(CxxTypes::pointee(f->ty->params[i]))) return library_iterator(f->ty->params[i]) && !k->is(CxxIs::Inserter, CxxIs::StreamIterator, CxxIs::Listing);
            return f->ty->params[i]->is_ptr() && library_pointer(e->args()[i]);
        };
        const CxxClass* made = c.ctor ? ty.cls(f->cls) : nullptr;
        for (usize i = first; i < n; ++i) {
            // A container or span made from a pointer, for as many elements as it is told.
            if (made && made->is(CxxIs::PointerMade) && f->ty->params[i]->kind == TypeKind::Ptr && f->ty->params[i]->base->kind != TypeKind::Func && !iter(i) && ((i + 1 < n && f->ty->params[i + 1]->is_integer() && !f->ty->params[i + 1]->is_enum) || !ends_in_zero(e->args()[i]))
                && !(i + 1 < n && main_arguments(e->args()[i], e->args()[i + 1])))
                return report(e->args()[i]->loc, 30, "nothing checks how many elements there are at this raw pointer: use the container or array itself");
            if (!iter(i)) continue;
            const SrcLoc at = e->args()[i]->loc;
            if (ty.unchecked_iterator(f->ty->params[i])) return report(at, CxxTypes::no_bounds);
            const Spot x = spot(e->args()[i]);
            const bool text = c.method && !c.ctor && ty.is(f->cls, CxxIs::Text), position = c.method && !c.ctor && !c.does(CxxAct::TakesRange) && i == first;
            if (i + 1 < n && iter(i + 1) && !c.does(CxxAct::SwapsAt) && !(position && !c.does(CxxAct::Cuts))) {
                usize last = i + 1;
                Spot y = spot(e->args()[last]);
                if (last + 1 < n && iter(last + 1) && c.does(CxxAct::Middle)) {
                    if (y.kind == '?' || !one_container(x, y)) return report(e->args()[last]->loc, 133, "nothing checks that this position is inside the container: compare it with end() first, or use a loop");
                    y = spot(e->args()[++last]);
                }
                if (text || !one_range(x, y))
                    return report(at, 132, "nothing checks that these two iterators are the start and end of one container: pass the whole container");
                i = last;
                continue;
            }
            if (position) {
                const Spot here{'b', value_quiet(e->args()[self]).loans, named(e->args()[self])};
                const bool adds = c.does(CxxAct::Inserts);
                const bool ok = !text && one_container(x, here) && (adds ? x.kind == 'b' || x.kind == 'e' || x.kind == 'c' : x.kind == 'v' || (x.kind == 'b' && holds_element(here.of)));
                if (!ok) return report(at, 133, adds ? "nothing checks that this position is inside the container: insert at begin() or end()" : "nothing checks that there is an element at this position: compare the iterator with end() first, or use std::erase");
                continue;
            }
            // An algorithm that writes over the range it reads, one element at a time.
            if (x.kind == 'b' && i >= first + 2 && c.does(CxxAct::StoresResult) && iter(i - 2) && one_container(x, spot(e->args()[i - 2])) && spot(e->args()[i - 2]).kind == 'b') continue;
            if (x.kind == 'b' && i >= first + 2) return report(at, long_enough);
            if (x.kind != 'v' && !(c.does(CxxAct::SwapsAt) && x.kind == 'b' && holds_element(x.of))) report(at, 133, "nothing checks that this position is inside the container: compare it with end() first, or use a loop");
        }
    }
    // Members that take an element away without looking whether there is one, and views made longer than what they view.
    void unchecked(const CxxSite& x) {
        auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = x;
        if (c.does(CxxAct::OfSome) && c.ranges && n > first && !ty.is(CxxTypes::pointee(f->ty->params[first]), CxxIs::InitList) && (n == first + 1 || CxxTypes::pointee(f->ty->params[first]) != CxxTypes::pointee(f->ty->params[first + 1])))
            needs_element(value_quiet(e->args()[first]).loans, e->loc);
        if (!c.std || !c.method || !ty.built_in_call(e->fn)) return;
        if (c.op == CxxOp::Index && ty.is(f->cls, CxxIs::Smart)) return report(e->loc, 147, "a smart pointer to an array does not know its length, so nothing checks this index: use std::vector");
        if (ty.is(f->cls, CxxIs::Array) && c.does(CxxAct::Ends) && std::ranges::any_of(CxxTypes::bare(f->cls)->sd->fields, [](const Field& x) { return x.ty->kind == TypeKind::Array && !x.ty->count; }))
            return report(e->loc, 36, "this array has no elements");
        if (ty.is(f->cls, CxxIs::Span)) {
            // A span's length as part of its type is taken on trust when the span is made from one that has its own.
            auto extent = [](const Type* t) {
                t = CxxTypes::pointee(t);
                if (t->sd)
                    for (const Field& x : t->sd->fields)
                        if (interner().name(x.name) == "__n") return !x.ty->is_struct();
                return true;
            };
            const bool trims = !c.ctor && n == first && c.does(CxxAct::Part);
            const Type* pt = c.ctor && n > first ? CxxTypes::pointee(f->ty->params[first]) : nullptr;
            const bool sized = pt && (pt->kind == TypeKind::Array || ty.is(pt, CxxIs::Array) || (ty.is(pt, CxxIs::Span) && !extent(pt)));
            if (trims || (c.ctor && n > first && !extent(f->cls) && !sized)) report(e->loc, 28, "nothing checks that the span is this long: use a span of any length, and its members that take a count");
            return;
        }
        if (c.does(CxxAct::TakesOne)) needs_element(value_quiet(e->args()[self]).loans, e->loc);
    }
    // A call that may move an iterator, or shorten a view, it is given.
    void moved_on(const CxxSite& site) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        for (usize i = self; i < n; ++i) {
            const Expr* o = object(e->args()[i]);
            if (o->kind != ExprKind::Var || (c.method && i == self ? f->const_method || c.op != CxxOp::Step && !c.op_assign && !c.does(CxxAct::Shortens, CxxAct::Swaps) : !ty.param_writes(f, i))) continue;
            if (c.op == CxxOp::Step && i == self) stepped(var_of(o), c.member == "operator++");
            st.in_range.erase(var_of(o));
            const CxxClass* k = ty.cls(CxxTypes::pointee(o->var->ty));
            if (k && k->view) std::erase_if(st.some, [&](auto& x) { return x.first.root == var_of(o); });
        }
    }
    // Writing through a std::back_inserter changes the container.
    void inserting(const CxxSite& site) {
        const auto& [e, f, c, obj, self, first, n, replaces, a, direct, inner] = site;
        if (!c.std || c.ctor || c.dtor) return;
        for (usize i = self; i < n; ++i)
            if (const CxxClass* k = ty.cls(CxxTypes::pointee(f->ty->params[i])); k && k->is(CxxIs::Inserter, CxxIs::StreamIterator)) {
                CxxLoans into = inner[i];
                for (const CxxHeld& h : content(direct[i])) cxx_add(into, {h});
                for (const CxxHeld& h : into) {
                    CxxPlace x = h.loan.place;
                    while (!x.path.empty() && CxxPlace::any_elem(x.path.back())) x.path.pop_back();
                    const Expr* o = object(e->args()[i]);
                    for (usize k = c.method ? n : self; k < n; ++k)
                        if (k != i && (std::ranges::any_of(inner[k], [&](const CxxHeld& y) { return y.loan.place.held_by(x); }) || std::ranges::any_of(direct[k], [&](const CxxHeld& y) { return !y.loan.place.root->is_temp && overlaps(y.loan.place, x); })))
                            report(e->loc, 1, "this adds to the container it is reading, which can move what it reads: collect the new elements in another one first");
                    change(x, e->loc, true, o->kind == ExprKind::Var ? var_of(o) : nullptr);
                    // What the algorithm read may be, or may hold, what the new elements borrow.
                    if (!ty.borrows(CxxTypes::element_of(CxxTypes::pointee(x.root->ty)))) continue;
                    for (usize k = self; k < n; ++k)
                        if (k != i) keep(x.root, content(inner[k]), e->loc), keep(x.root, inner[k], e->loc);
                }
            }
    }
    // The reference a catch clause declares.
    static bool from_exception(const Expr* e) {
        bool found = false;
        cxx_each(e, [&](const Expr* x) { found |= x->kind == ExprKind::Var && interner().name(x->var->name) == "__ftl_exc_obj"; });
        return found;
    }

    // A std::string put where the element type is a view: the element is made from it, and borrows it.
    void view_of_owner(CxxSite& x, usize i) {
        const Type* pt = x.f->ty->params[i];
        const CxxClass* k = ty.cls(CxxTypes::pointee(pt));
        if (!k || !k->owner || k->borrows || pt->kind != TypeKind::Ref) return;
        if (CxxTypes::any_bound(x.c.on ? x.c.on : CxxTypes::bare(x.f->cls)->sd, [&](const Type* t) { return ty.borrows(t); })) cxx_add(x.inner[i], stepped(x.direct[i]));
    }

    // ---- Calls of the runtime

    // Text whose length is known: a literal, or what a string or view holds.
    bool sized_text(const Expr* e, const Expr* count) {
        e = strip(e);
        if (!count && ends_in_zero(e)) return true;
        if (e->kind == ExprKind::AddrOf && e->a->kind == ExprKind::Str) e = e->a;
        else if (e->kind == ExprKind::AddrOf) return false;
        if (e->kind == ExprKind::Call) return count && !ends_in_zero(e); // what ends in a zero says nothing of how long it is
        if (e->kind == ExprKind::Str) return !count || (strip(count)->kind == ExprKind::Int && strip(count)->ival < max(e->ty->count, i64(1)));
        if (e->kind == ExprKind::Add) return false;
        if (cxx_string_data(e)) return true;
        if (e->kind == ExprKind::Cond) return sized_text(e->b, count) && sized_text(e->third(), count);
        return e->kind != ExprKind::Var || e->var->is_temp;
    }
    void no_rule(SrcLoc at, const String& what) { report(at, 28, "--strict has no rule for " + what + " yet: use another way to write this"); }
    void library_field(const Expr* e) {
        const CxxClass* k = ty.cls(e->a->ty);
        if (!k || !k->std || k->view || k->closure || !ty.built_in(CxxTypes::bare(e->a->ty)->sd) || CxxTypes::bare(e->a->ty)->is_owning()) return;
        if (std::ranges::any_of(CxxTypes::bare(e->a->ty)->sd->bases, [&](const BaseSpec& b) { return b.ty == CxxTypes::bare(e->ty); })) return; // the object, as its base class
        if (!k->is(CxxIs::OpenFields)) no_rule(e->loc, "this use of '" + k->name + "'");
    }

    // s.append(s), or of a view of s: the callee has one object under two names.
    void shares(const Expr* e) {
        auto it = cxx_unit.named.find(CxxUnit::key(e->loc));
        if (it == cxx_unit.named.end() || !cxx_unit.sites.contains(CxxUnit::key(e->loc)) || reported_off) return;
        const CxxUnit::Named& c = it->second;
        const bool text = CxxTypes::pointee(c.obj->ty)->is_string();
        auto reach = [&](const Expr* x) { return CxxTypes::bare(x->ty)->is_struct() || CxxTypes::bare(x->ty)->is_owning() ? borrow_quiet(x) : value_quiet(x).loans; };
        if (c.name == "=") {
            // The parts are written one at a time, and none of them is read. evaluate() does this for the call of an operator.
            const bool called = e->kind == ExprKind::Deref && strip(e->a)->kind == ExprKind::Call;
            if (const Expr* o = strip(c.obj); !called && e->is_lvalue() && (o->kind == ExprKind::Var || (o->kind == ExprKind::Deref && strip(o->a)->kind == ExprKind::Var && copy_param(strip(o->a)->var))))
                for (const CxxHeld& h : borrow_quiet(o)) std::erase_if(st.moved, [&](auto& m) { return m.first.within(h.loan.place); });
            if (!c.moved) return;
        }
        const CxxLoans self = reach(c.obj);
        for (usize i = 0; i < c.args.size(); ++i) {
            const Expr* x = c.args[i];
            const Type* t = CxxTypes::pointee(x->ty);
            const bool copied = !text && !x->xvalue && !(c.moved >> min(i, usize(63)) & 1);
            // An element of an element is named after what it takes to get there.
            const Expr* named = x;
            while (copied && named->kind == ExprKind::Comma) named = named->b;
            if (t->is_arith() || (copied && !named->is_lvalue())) continue;
            CxxLoans with = named->is_lvalue() || x->xvalue ? reach(x) : CxxLoans();
            if (const CxxClass* k = ty.cls(t); k && k->view) cxx_add(with, value_quiet(x).loans), cxx_add(with, content(CxxLoans(with)));
            for (const CxxHeld& a : self)
                for (const CxxHeld& b : with)
                    if (!a.loan.place.root->is_temp && !takes_part(ty.cls(CxxTypes::pointee(c.obj->ty)), x->xvalue, a.loan.place, b.loan.place) && (copied ? read_late(b.loan.place, a.loan.place) : overlaps(a.loan.place, b.loan.place))) return report(x->loc, 1, "this argument is part of what the call changes, or may be: copy it to a variable first");
        }
    }

    CxxValue runtime_call(const Expr* e, StringView name) {
        CxxValue r;
        // Nothing after a throw runs, and a handler starts from what holds here.
        const CxxCallee& c = ty.callee(e->fn, e);
        if (c.does(CxxAct::Leaves) || (e->fn && e->fn->attrs & FnAttr::NoReturn)) {
            thrown(), st.dead = true;
            return r;
        }
        const Vec<Expr*>& args = e->args();
        // '__ftl_arr<T>::member' is under both names, any other template under its own.
        const usize args_at = name.find('<'), member_at = name.rfind(">::");
        StringView rule = member_at == name.npos ? StringView() : cxx_runtime_effects(String(name.substr(0, args_at)) + String(name.substr(member_at + 1)));
        if (rule.empty()) rule = cxx_runtime_effects(name.substr(0, args_at));
        // Nothing says what the function behind a pointer keeps or gives back, so only numbers go through one.
        if (c.does(CxxAct::ThroughPointer)) {
            const auto carries = [&](const Type* t) { return t->kind == TypeKind::Ref && !t->copy_in ? !CxxTypes::pointee(t)->is_scalar() : ty.borrows(t); };
            if (e->fn->ty->base->kind == TypeKind::Ref || ty.borrows(e->fn->ty->base) || std::ranges::any_of(e->fn->ty->params, carries))
                report(e->loc, 152, "nothing says what the function behind this pointer keeps of a borrow, or gives back: pass values and numbers, or call the function by name");
        }
        const auto unseen = [&](usize i, const CxxLoans& from) {
            const Type* pt = c.does(CxxAct::ThroughPointer) && i < e->fn->ty->params.size() ? e->fn->ty->params[i] : nullptr;
            if (pt && smart(ty.cls(CxxTypes::pointee(pt))) && fill_from(args[i], pt, from) >= Maybe) report(args[i]->loc, unseen_empty);
        };
        if (rule.empty()) {
            bool plain = !CxxTypes::bare(e->ty)->is_struct() && !ty.borrows(e->ty);
            Waits all(*this);
            for (usize i = 0; i < args.size(); ++i) {
                const Expr* x = args[i];
                const CxxLoans l = value(x).loans;
                use(l), all.add(l), unseen(i, l);
                plain &= strip(x)->kind == ExprKind::Str || (CxxTypes::bare(x->ty)->is_arith() && !cxx_address_word(strip(x)->ty)) || strip(x)->kind == ExprKind::Int || (!ty.borrows(x->ty) && !ty.borrows(strip(x)->ty) && !CxxTypes::bare(x->ty)->is_struct());
            }
            all.done(), thrown();
            if (!plain) no_rule(e->loc, "the library operation '" + String(name) + "'");
            return r;
        }
        if (c.does(CxxAct::ShrinksTo) && args.size() > 1 && strip(args[1])->kind == ExprKind::Sub && size_of(strip(args[1])->a)) needs_element(value_quiet(args[0]).loans, e->loc);
        if (c.does(CxxAct::AssignsRange) && args.size() >= 3) {
            converted_elements(CxxTypes::pointee(e->fn->ty->params[0]), CxxTypes::pointee(e->fn->ty->params.back()), e->loc);
            if (ty.unchecked_iterator(e->fn->ty->params.back())) report(e->loc, 144, "nothing checks that these two iterators belong to one container: add the elements in a loop");
            if (!one_range(spot(args[args.size() - 2]), spot(args.back())))
                report(args[args.size() - 2]->loc, 132, "nothing checks that these two iterators are the start and end of one container: pass the whole container");
        }
        Vec<CxxLoans> a(args.size());
        Vec<const Var*> via(args.size(), nullptr);
        CxxLoans read_from;
        usize called = ~usize(0);
        const usize stated = min(min(rule.find('*'), rule.find('>')), rule.size());
        auto does = [&](usize i) {
            if (i < stated) return rule[i];
            if (!rule.contains('*')) return '.';
            return i < e->fn->ty->params.size() && ty.param_writes(e->fn, i) ? 'o' : 'r';
        };
        Waits earlier(*this);
        const usize last = before_last(args);
        for (usize i = 0; i < args.size(); ++i) {
            const char d = does(i);
            // The function object, by its first field.
            if (const Expr* m = strip(args[i]); d == 'F') {
                if (m->kind == ExprKind::Member) for (const CxxPlace& x : places(m->a)) a[i].push_back({{x, m->loc}});
                called = i;
                continue;
            }
            // *it handed to a string operation, which reads the text there.
            referring = d != 'n' && d != 'f' && name.starts_with("__ftl_str");
            CxxValue v = d == 'n' || d == 'f' ? value_quiet(args[i]) : value(args[i]);
            a[i] = std::move(v.loans), via[i] = v.via;
            unseen(i, a[i]);
            if (i < last) earlier.add(a[i]);
            if (d == 'n' || d == 'f') continue;
            use(a[i]);
            if (d == '.' || (strip(args[i])->ty->is_arith() && a[i].empty())) continue;
            if (d == 't' && !sized_text(args[i], i + 1 < args.size() ? args[i + 1] : nullptr))
                report(e->loc, 30, "nothing checks where the text at this raw pointer ends: use a std::string_view");
            if (d == 'z' && !ends_in_zero(args[i]))
                report(e->loc, 30, "nothing checks where the text at this raw pointer ends: use c_str() of a std::string");
            for (const CxxHeld& h : a[i]) read(h.loan.place, args[i]->loc, true);
            if (d == 'r' || d == 't') cxx_add(read_from, content(a[i]));
            for (const CxxHeld& h : d == 'r' || (called < i && d == 'o') ? a[i] : CxxLoans())
                if (const CxxClass* k = h.loan.place.path.empty() ? ty.cls(h.loan.place.root->ty) : nullptr; smart(k) && fill(h.loan.place, k) >= Maybe) report(e->loc, stored_empty);
            // Code that runs from an object it can change could destroy itself.
            for (const CxxHeld& x : called < i && d == 'o' ? a[called] : CxxLoans())
                for (const CxxHeld& y : a[i])
                    if (x.loan.place.maybe_within(y.loan.place)) report(args[i]->loc, 1, "this holds the function that is called, which could destroy itself through it: call a copy of the function");
            for (usize k = 0; k < i; ++k)
                if (does(k) == 'o' || does(k) == 'n')
                    for (const CxxHeld& x : a[k])
                        for (const CxxHeld& y : a[i])
                            if (overlaps(x.loan.place, y.loan.place) && !x.loan.place.root->is_temp)
                                report(e->loc, 1, "what is read here is part of what this changes, or may be: copy it to a variable first");
        }
        earlier.done(), thrown();
        // An argument read here can borrow from the string or vector that is about to change; it was read first.
        const bool emptied = args.size() > 1 && does(0) == 'o' && strip(args[1])->kind == ExprKind::Int && !strip(args[1])->ival && rule.contains('0');
        for (usize i = 0; i < args.size(); ++i) {
            const char d = does(i);
            if (d != 'n' && d != 'o' && d != 'p' && d != 'f') continue;
            for (const CxxHeld& h : a[i]) {
                const CxxPlace& x = h.loan.place;
                change(x, e->loc, true, via[i]);
                frozen(h.loan, args[i]->loc);
                if (d == 'n' || emptied) set_place(x);
                if (!read_from.empty()) keep(x.root, read_from, e->loc);
            }
            // Nothing says that the function called leaves it with a value.
            if (const CxxClass* k = called < i ? ty.cls(CxxTypes::pointee(e->fn->ty->params[i])) : nullptr; smart(k) || fallible(k)) set_fill(a[i], k, Maybe, args[i]->loc, "a function nothing is known of, given");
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
//@end
