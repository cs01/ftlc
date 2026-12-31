// MIT License, see LICENSE
// --strict: an owned pointer is freed once and not used after, and no pointer
// outlives what it points to.

#include "front/strict_own_flow.h"

namespace Ftl {

// ---- Joining paths

// The operand of a Choose becomes the value of its Phi on this path.
void OwnFlow::choose(u32 i) {
    const u32 arg = u32(ins(i).k), v = ins(i).in[0];
    const OwnVal* x = val(v);
    if (!x) return;
    // '_Unchecked' on one path, so on all of them (an owner can't become one).
    if ((x->k == OwnVal::Raw || vals[arg].k == OwnVal::Raw) && x->k != OwnVal::Owner && x->k != OwnVal::Function && x->k != OwnVal::Local) {
        vals[arg] = mk(OwnVal::Raw);
        s->n.erase(arg);
        return;
    }
    OwnVal nv = mk(OwnVal::Pointer, arg);
    OwnNode nn;
    const OwnNode* from = nullptr;
    switch (x->k) {
        case OwnVal::OwnerOf:
            nn = borrow(v, true);
            from = node(v);
            joined.insert(arg);
            break;
        case OwnVal::Pointer:
        case OwnVal::Address:
            nv.k = x->k;
            from = node(x->of);
            nn = borrow(x->of, capable(from));
            if (from) nn.home = from->home;
            break;
        case OwnVal::Null:
        case OwnVal::Static:
            if (x->thread_local_)
                return fail(SafeC::OutlivesReferent,
                            "the address of a '_Thread_local' variable is not kept: it ends with its thread; use the variable by name");
            nn = plain(OwnNode::Static);
            break;
        case OwnVal::Owner:
            return fail(SafeC::NoOwnershipRule, "an owner is picked with '?:', which --strict has no rule for; assign it in an 'if' and an 'else'");
        default:
            if (!failed) split_at = ins(arg).block;
            return fail(SafeC::NoOwnershipRule, "this value is picked with '?:', which --strict has no rule for; pick it in an 'if' and an 'else'");
    }
    if (from && from->k == OwnNode::Static) nn = plain(OwnNode::Static);
    if (from && from->k == OwnNode::Dead) nn = *from;
    if (vals[arg].k == OwnVal::Address) nv.k = OwnVal::Address;
    vals[arg] = nv;
    for (auto& [k, n] : s->n)
        if (n->parent == arg) put(k, dead("the loop went round"));
    put(arg, nn);
}

bool OwnFlow::join(OwnState& old, OwnState&& o, const Plugin::Edge& by, bool settled) {
    if (told || o.ended) return false;
    if (old.ended) return old = std::move(o), true;
    cur = 0, failed = false, s = &o;
    edge_at = b.edge_locs[usize(&by - b.edges.data())];
    // A jump nobody wrote, like the end of an arm: where its block got to.
    if (const Plugin::Block& at = b.blocks[by.from]; !edge_at.line)
        for (u32 i = at.first + at.count; !edge_at.line && i-- > at.first;)
            if (ins(i).op != OwnOp::Slot) edge_at = ins(i).loc;
    // Not joined: after it a lock would be both held and not.
    if (const Var* l = differ(old.held, o.held)) {
        fail(SafeC::LockNotHeld, held_on_some(l));
        end_path(o, settled);
        return false;
    }
    if (locks_only) return false;
    bool changed = false;
    meet(old, o, by.to, changed);
    return changed;
}
void OwnFlow::meet(OwnState& old, const OwnState& o, u32 to, bool& changed) {
    const OwnState was = old;
    const bool same_nodes = was.n.shares(o.n);
    auto other = o.n.begin();
    for (const auto& [k, xp] : was.n) {
        if (same_nodes) break;
        while (other != o.n.end() && other->first < k) ++other;
        const OwnNode& x = *xp;
        const OwnNode* y = other != o.n.end() && other->first == k ? other->second.get() : nullptr;
        if (y == &x) continue;
        OwnNode j;
        if (!y) {
            // An owner that holds memory on the other path is remembered, so a loop that
            // declares it again reports what the last round kept.
            if (holds(x)) {
                j = dead("it is not set on every path");
                j.leaky = true;
                if (!j.same_as(x)) put(old, k, j), changed = true;
                continue;
            }
            old.n.erase(k);
            changed = true;
            continue;
        }
        if (x.k == OwnNode::Dead || y->k == OwnNode::Dead) {
            // Of two reasons, the one of the arm written last, and before a loop the one from before it.
            const OwnNode& d = x.k == OwnNode::Dead && (y->k != OwnNode::Dead || b.blocks[to].loop_head) ? x : *y;
            j.why = d.why, j.joined_at = d.joined_at;
            j.leaky = (x.k == OwnNode::Dead && x.leaky) || (y->k == OwnNode::Dead && y->leaky) || (x.k == OwnNode::Own && !x.null)
                || (y->k == OwnNode::Own && !y->null);
            if (x.k == y->k && x.awaits && x.awaits == y->awaits) {
                j.awaits = x.awaits;
                j.before = !x.leaky ? y->before : !y->leaky ? x.before : join_makers(x.before, y->before);
            }
        } else if (x.k == OwnNode::Own && y->k == OwnNode::Own) {
            j = x;
            j.null = x.null && y->null;
            if (x.grew != y->grew) j.grew = 0;
            if (x.null && !y->null) j.made = y->made;
            else if (!(y->null && !x.null)) j.made = join_makers(x.made, y->made);
        } else if (x.same_as(*y)) {
            j = x;
            j.only_null = x.only_null && y->only_null;
            j.capable = x.capable && y->capable;
            j.block = x.block && y->block;
            if (!(x.home == y->home)) j.home = {};
        } else if ((x.k == OwnNode::Static && y->k == OwnNode::Borrow) || (y->k == OwnNode::Static && x.k == OwnNode::Borrow)) {
            // The borrow, still of the same field, but no longer the very pointer its parent is.
            const OwnNode& bo = x.k == OwnNode::Static ? *y : x;
            const OwnState& bs = x.k == OwnNode::Static ? o : was;
            const bool only_null = x.k == OwnNode::Static ? x.only_null : y->only_null;
            if (only_null && bo.home && in_block(bs, k)) {
                const Vec<OwnV> a = ancestors(bs, k);
                j = borrow(o, a.empty() ? bo.parent : a.back(), bo.capable);
                if (j.k != OwnNode::Dead) j.block = true, j.home = bo.home;
            } else {
                j = bo;
                j.same = false, j.home = {};
            }
        } else if (x.k == OwnNode::Borrow && y->k == OwnNode::Borrow) {
            const Vec<OwnV> ax = ancestors(was, k), ay = ancestors(o, k);
            OwnV shared = 0;
            for (OwnV a : ax)
                if (contains(ay, a)) {
                    shared = a;
                    break;
                }
            if (shared) {
                j = borrow(o, shared, x.capable && y->capable);
                if (j.k != OwnNode::Dead) j.block = in_block(was, k) && in_block(o, k), j.home = x.home == y->home ? x.home : OwnHome{};
            } else {
                j.why = "it points to different things on different paths; use it inside each branch, before they join";
                j.joined_at = to;
            }
        } else {
            j.why = "it was moved on one path";
        }
        if (j.k != OwnNode::Dead && (x.untested || y->untested)) {
            j.untested = true;
            j.untested_by = x.untested ? x.untested_by : y->untested_by;
        }
        const OwnNode& now = *node(old, k);
        if (!j.same_as(now) || j.capable != now.capable || j.untested != now.untested || j.block != now.block || !(j.home == now.home)
            || j.only_null != now.only_null)
            put(old, k, std::move(j)), changed = true;
        else if (j.why != now.why) // only the wording of a message
            put(old, k, std::move(j));
    }
    auto known = was.n.begin();
    for (const auto& [k, n] : o.n) {
        if (same_nodes) break;
        while (known != was.n.end() && known->first < k) ++known;
        if ((known == was.n.end() || known->first != k) && holds(*n)) {
            OwnNode j = dead("it is not set on every path");
            j.leaky = true;
            put(old, k, j);
            changed = true;
        }
    }
    // A parent only one side knows: the nearest ancestor both know, or none.
    for (const auto& [k, np] : old.n) {
        if (!np->parent) continue;
        const OwnNode* q = node(old, np->parent);
        if (q && q->k != OwnNode::Dead) continue;
        if (!q) {
            const OwnNode *wn = node(was, k), *on = node(o, k);
            const OwnState* from = wn && wn->parent == np->parent ? &was : on && on->parent == np->parent ? &o : nullptr;
            OwnV up = 0;
            if (from)
                for (OwnV a : ancestors(*from, k))
                    if (a != k && node(old, a)) {
                        up = a;
                        break;
                    }
            changed = true;
            if (!up) {
                put(old, k, dead("its source is gone"));
                continue;
            }
            edit(old, k, [&](OwnNode& n) { n.hang(up); });
        }
        q = node(old, node(old, k)->parent);
        if (q && q->k == OwnNode::Dead) put(old, k, dead(q->why)), changed = true;
    }
    for (const auto& [a, g] : o.arrays)
        if (auto it = old.arrays.find(a); it == old.arrays.end() || it->second < g) old.arrays[a] = g, changed = true;
    // Fields: only what every path says is empty. (A variable of one path keeps what that path knows.)
    if (was.f.shares(o.f)) return;
    for (const auto& [k, x] : o.f) {
        auto it = was.f.find(k);
        OwnFields now = it == was.f.end() ? x : OwnFields::join(it->second, x);
        if (it == was.f.end() || !(now == it->second)) old.f[k] = std::move(now), changed = true;
    }
}

// ---- Variables

void OwnFlow::slot(u32 v) {
    const OwnSlot& d = b.slots.at(v);
    const OwnT ty = d.ty;
    reparent(v);
    if (r.pool_struct(ty.t))
        return fail(SafeC::PoolContents,
                    "a struct with '_In_pool' fields lives only in a pool's memory; allocate it with the pool's allocator and keep the pointer");
    // It is declared again, so what it was the last time round ended.
    if (const Var_* x = var(v)) {
        if (x->owned && lost(v, "when its block ends")) return;
        if (lost_elements(v, "when its block ends")) return;
        if (!x->pointer && s->f.find(v) != s->f.end() && lost_field(v, "when its block ends")) return;
    }
    s->arrays.erase(v);
    // A struct variable starts empty: its pointers are set before they are read.
    if (const StructDef* sd = OwnRules::rec(ty.t); sd && !leaves(sd).empty()) {
        s->f[v] = {};
        s->f[v].all_empty = true;
    } else {
        s->f.erase(v);
    }
    for (auto& [k, n] : s->n)
        if (n->parent == v) put(k, dead("its variable's scope ended"));
    Var_ x;
    x.v = d.temp ? nullptr : d.var, x.ty = ty, x.scope = d.scope, x.name = d.name, x.param = d.param >= 0;
    x.pointer = OwnRules::ptr(ty);
    if (x.pointer) {
        if (d.result) {
            x.owned = OwnRules::owned(ty), x.unchecked = OwnRules::kind(ty) == OwnKind::Unchecked;
        } else if (x.v) {
            x.owned = d.owned, x.inferred = d.inferred;
            if (!x.param) x.capable = !OwnRules::to_const(ty);
        } else if (d.name.empty() || !d.scope) {
            return fail(SafeC::NoOwnershipRule, "a temporary holds a pointer, which --strict has no rule for; give it a name");
        }
        s->n.erase(v);
    } else {
        put(v, plain(OwnNode::Own));
        x.view = r.view(ty.t);
        x.temporary = x.view && !x.v && !d.result;
        if (!x.view && ty.t->kind == TypeKind::Array && r.view(OwnRules::elem(ty).t)) return fail(SafeC::ViewUse,
                                                                                                  "a '_View' struct is not kept in an array");
    }
    if (x.view)
        for (i32 i : OwnRules::view_pointers(x.view)) {
            const OwnV k = view_fields.try_emplace(part_key(v, i), next_id).first->second;
            if (k == next_id) ++next_id;
            reparent(k);
            s->n.erase(k);
            Var_ q;
            const OwnT ft = r.field(x.view, usize(i));
            q.name = x.name + "." + OwnRules::field_name(x.view, i);
            q.scope = x.scope, q.pointer = true, q.temporary = x.temporary, q.ty = ft;
            q.capable = !OwnRules::to_const(ft);
            vars[k] = q;
        }
    vars[v] = x;
    vals[v] = mk(OwnVal::Local, v);
}

// ---- Conversions

void OwnFlow::cast(u32 res) {
    const OwnIns& i = ins(res);
    if (i.eq) {
        const OwnV src = i.in[0];
        const OwnVal* x = val(src);
        OwnV at;
        if ((!x || x->k != OwnVal::Raw) && !just_stored_to(src, res)) base(src, "test", at);
        return;
    }
    // What a cast in an '__unsafe' block gives: a borrow of the same object. The block
    // vouches for the type, not for how long the object lives.
    auto vouched = [&](OwnV of) {
        const OwnVal* o = val(of);
        if (!o || o->k == OwnVal::Owner || o->k == OwnVal::View || o->k == OwnVal::ViewAt) return false;
        if (o->k == OwnVal::Local) {
            if (var(o->of)->pointer) return false;
            const OwnV to = o->of;
            set_node(res, borrow(to, true));
            vals[res] = mk(OwnVal::Address, res);
        } else if (o->k == OwnVal::OwnerOf) {
            set_node(res, borrow(of, true));
            vals[res] = mk(OwnVal::Pointer, res);
        } else {
            vals[res] = *o;
        }
        return true;
    };
    if (i.number) {
        if (!in_unsafe_block()) return fail(SafeC::NoOwnershipRule,
                                            "a number is turned into a pointer, which --strict has no ownership rule for; do it inside '__unsafe'");
        if (i.in.size() > 1 || (i.in.size() == 1 && !vouched(i.in[0])))
            return fail(SafeC::NoOwnershipRule,
                        "nothing here says which pointer this number came from; convert it in a small function annotated '__unsafe'");
        if (i.in.empty()) set_node(res, plain(OwnNode::Static)), vals[res] = mk(OwnVal::Pointer, res);
        return;
    }
    const OwnV src = i.in[0];
    const OwnVal* xp = val(src);
    const Type *ft = i.cast_from->base, *tt = i.ty.t->base;
    const auto wide_int = [](const Type* t) {
        const StringView n = t->sd ? interner().name(t->sd->name) : StringView();
        return n == "__ftl_u128" || n == "__ftl_i128";
    };
    const bool same = OwnRules::same(ft, tt) || (wide_int(ft) && wide_int(tt)) || (ft->is_struct() && tt->is_struct() && p.strict_same_struct(ft, tt));
    if (!same && (ft->kind == TypeKind::Func || tt->kind == TypeKind::Func) && !(xp && xp->k == OwnVal::Null))
        return fail(SafeC::NoOwnershipRule, "a function pointer is converted, which --strict has no ownership rule for");
    if (!xp) return fail(SafeC::NoOwnershipRule, "--strict has no rule for where this pointer comes from");
    const OwnVal v = *xp;
    if (v.k == OwnVal::Null || v.k == OwnVal::Function || (v.k == OwnVal::Raw && same)) return void(vals[res] = v);
    const OwnT from = pointee(src).t && OwnRules::same(pointee(src).t, ft) ? OwnT{ft, pointee(src).s, pointee(src).l} : OwnT{ft, nullptr, 0};
    const OwnT to = OwnRules::to(i.ty);
    auto rename = [&](OwnVal n) {
        if (auto it = s->n.find(src); it != s->n.end()) {
            auto keep = it->second;
            s->n.erase(src);
            s->n[res] = keep;
        }
        vals[res] = n;
    };
    const bool from_void = ft->kind == TypeKind::Void, to_void = tt->kind == TypeKind::Void;
    if (v.k == OwnVal::Owner && from_void) {
        if (r.pool_struct(tt)) return fail(SafeC::PoolContents,
                                           "a struct with '_In_pool' fields lives only in a pool's memory; allocate it with the pool's allocator");
        if (r.has_owners(to) && !v.zeroed)
            return fail(SafeC::NotZeroed, "this memory will hold pointers, so it must start as null; use 'calloc'");
        if (v.typed && !to_void) return fail(SafeC::PointerCast, "one allocation is given two types");
        OwnVal n = mk(OwnVal::Owner);
        n.typed = true, n.zeroed = v.zeroed;
        vals[src].typed = true;
        return rename(n);
    }
    // A pool's fresh block, given its one type as malloc's is.
    if (v.k == OwnVal::Pointer && v.fresh && from_void && !to_void) {
        if (v.typed) return fail(SafeC::PointerCast, "one block of a pool is given two types");
        if (r.has_owners(to) && !v.zeroed)
            return fail(SafeC::NotZeroed, "this memory will hold pointers, so it must start as null; allocate it with a '_Zeroed' allocator");
        if (OwnRules::rec(tt)) {
            if (r.can_free(to))
                return fail(SafeC::PoolContents,
                            "a block of a pool holds no owner, since destroying the pool frees nothing its fields own; allocate this struct "
                            "with 'malloc' and keep it in an '_Owned' pointer");
            if (!r.pool_struct(tt) && r.has_owners(to))
                return fail(SafeC::PoolContents,
                            "a pool block may hold only numbers and '_In_pool' pointers, and this struct holds other pointers; annotate its "
                            "pointer fields '_In_pool', or allocate it with 'malloc'");
        } else if (r.has_owners(to)) {
            return fail(SafeC::PoolContents, "a block of a pool holds no pointer of this kind");
        }
        vals[src].typed = true;
        OwnVal n = v;
        n.typed = true;
        return void(vals[res] = n);
    }
    const bool owners_in_from = r.has_owners(from);
    auto only_freed = [&] {
        for (u32 u : users[res]) {
            const OwnIns& c = ins(u);
            if (c.op != OwnOp::Call) return false;
            if (!c.fn) {
                if (owners_in_from) return false;
                const OwnT fp = ins(c.in[0]).ty;
                for (usize k = 1; k < c.in.size(); ++k)
                    if (c.in[k] == res && (!OwnRules::fn_ptr(fp) || !OwnRules::owned(OwnRules::param(fp, k - 1)))) return false;
                continue;
            }
            const StringView n = OwnRules::plain(OwnRules::name(c.fn));
            if ((r.contracted(c.fn) || r.ours(c.fn)) && !owners_in_from) {
                for (usize k = 0; k < c.in.size(); ++k)
                    if (c.in[k] == res && (k >= r.params(c.fn) || !OwnRules::owned(r.param(c.fn, k)))) return false;
                continue;
            }
            if (n != "free" && !(n == "realloc" && !owners_in_from)) return false;
        }
        return true;
    };
    const OwnNode* n = node(src);
    if ((!n || !n->made) && v.of) n = node(v.of);
    const bool malloced = n && n->k == OwnNode::Own && n->made && contains(n->made->closers, String("free"));
    const StructDef* fsd = OwnRules::rec(ft);
    if (to_void && !malloced && fsd && !r.mine(fsd) && only_freed()) {
        String freer = "free";
        for (u32 u : users[res])
            if (ins(u).fn) freer = String(OwnRules::name(ins(u).fn));
        if (n && n->k == OwnNode::Own && n->made && !n->made->closers.empty() && !n->made->name.empty())
            return fail(SafeC::WrongDeallocator,
                        "this was made by '" + n->made->name + "', so '" + n->made->closers[0] + "' must free it, not '" + freer + "'");
        return fail(SafeC::WrongDeallocator, "the library made this struct, so only the library's own function frees it, not '" + freer + "'");
    }
    auto carry = [&](bool typed) {
        if (v.k == OwnVal::Owner) return typed ? rename(v) : rename(mk(OwnVal::Owner));
        if (v.k == OwnVal::OwnerOf) {
            set_node(res, borrow(src, true));
            vals[res] = mk(OwnVal::OwnerOf, v.of);
            return;
        }
        vals[res] = v;
    };
    if (to_void && only_freed()) return carry(false);
    if (same) return carry(true);
    auto lend = [&](OwnVal::Kind of_owner) {
        if (v.k == OwnVal::Local) {
            if (var(v.of)->pointer) return fail(SafeC::NoOwnershipRule,
                                                "the address of a pointer variable is converted, which --strict has no rule for");
            set_node(res, borrow(v.of, true));
            vals[res] = mk(OwnVal::Address, res);
        } else if (v.k == OwnVal::OwnerOf) {
            set_node(res, borrow(src, true));
            vals[res] = mk(of_owner, res);
        } else {
            vals[res] = v;
        }
    };
    // A struct lent as a callback's 'void *user': the callback reads it as that struct.
    if (to_void && v.k != OwnVal::Owner && callback_user_only(res)) return lend(OwnVal::Pointer);
    // And the callback turning it back.
    if (from_void && is(src, OwnOp::Load))
        if (const OwnSlot* q = param_slot(ins(src).in[0]); q && r.callback_users.contains(q->var)) return void(vals[res] = v);
    // Nothing turns bytes back into a struct, except one that any bytes are a value of.
    const bool view = (OwnRules::byte(ft) && fits_bytes(tt)) || (fits_bytes(ft) && OwnRules::byte(tt));
    const bool bytes = !fsd || (to_void && (r.mine(fsd) || p.is_rt_scalar(const_cast<Type*>(ft)))); // a complex number is a struct to the front end
    if (!owners_in_from && !r.has_owners(to) && (view || (bytes && !OwnRules::rec(tt))) && v.k != OwnVal::Owner) return lend(OwnVal::Pointer);
    if (in_unsafe_block() && vouched(src)) return;
    fail(SafeC::NotTheOwner, "this pointer is converted to a different type, which --strict has no ownership rule for; convert it inside '__unsafe'");
}

// ---- Reading

void OwnFlow::load(u32 res) {
    const OwnIns& i = ins(res);
    const OwnV at = i.in[0];
    const OwnT t = i.ty;
    const bool ptr = OwnRules::ptr(t);
    const OwnVal* v = val(at);
    if (!v) return fail(SafeC::NoOwnershipRule, "this reads through a pointer that --strict has no ownership rule for");
    if (v->k == OwnVal::Local) {
        const OwnV a = v->of;
        const Var_& x = *var(a);
        if (x.view) return void(vals[res] = mk(OwnVal::View));
        if (!x.pointer) {
            if (r.has_owners(t) && !ptr) fail(SafeC::CopiesOwner, "this copies a struct that owns memory; pass a pointer to it");
            return;
        }
        if (x.param && r.changes_view(x.ty)) return void(vals[res] = mk(OwnVal::ViewAt, b.args[usize(b.slots.at(a).param)]));
        reparent(res);
        const OwnNode* n = node(a);
        if (!n) return fail(SafeC::ReadBeforeSet, name_of(a) + " may be unset here; give it a value on every path first");
        if (marked_unchecked(a)) return void(vals[res] = mk(OwnVal::Raw));
        if (n->k == OwnNode::Static) {
            OwnNode q = plain(OwnNode::Static);
            q.only_null = n->only_null;
            put(res, q);
            vals[res] = mk(OwnVal::Pointer, res);
            return;
        }
        if (x.owned) {
            untested(a, res, name_of(a));
            if (failed) return;
        }
        if (x.owned && n->k == OwnNode::Own && i.take) {
            const OwnNode was = *n;
            kill_descendants(a, "'_Take'" + here());
            reparent(res);
            OwnNode moved = plain(OwnNode::Own), left = plain(OwnNode::Own);
            moved.null = was.null, moved.made = was.made;
            left.null = true, left.untested = was.untested, left.untested_by = was.untested_by;
            put(res, moved), put(a, left);
            OwnVal o = mk(OwnVal::Owner);
            o.typed = o.took = true;
            vals[res] = o;
            return;
        }
        OwnNode now = n->k == OwnNode::Dead ? *n : borrow(a, x.owned || n->capable);
        now.same = now.k == OwnNode::Borrow;
        if (!x.owned && n->k == OwnNode::Borrow && now.k == OwnNode::Borrow) now.home = n->home;
        put(res, now);
        vals[res] = x.owned ? mk(OwnVal::OwnerOf, a) : mk(OwnVal::Pointer, res);
        return;
    }
    const bool table = v->k == OwnVal::Static && v->table;
    OwnV bs;
    if (!base(at, "read", bs)) return;
    if (!ptr) {
        if (r.has_owners(t)) fail(SafeC::CopiesOwner, "this copies a struct that owns memory; pass a pointer to it");
        return;
    }
    if (!OwnRules::fn_ptr(t) && marked_unchecked(at)) return void(vals[res] = mk(OwnVal::Raw));
    const OwnSlot* args = static_table(at);
    if ((OwnRules::fn_ptr(t) && typed_place(at)) || in_static_field(at) || table || (args && OwnRules::to_static(args->ty)))
        return set_node(res, plain(OwnNode::Static)), void(vals[res] = mk(OwnVal::Pointer, res));
    if (static_base(bs)) {
        const Var* g = is(at, OwnOp::Global) ? ins(at).var : nullptr;
        const StringView n = g ? OwnRules::name(g) : StringView();
        if (n == "stdin" || n == "stdout" || n == "stderr" || (is_main() && OwnRules::byte(t.t->base) && t.t->base->kind != TypeKind::Void))
            return set_node(res, plain(OwnNode::Static)), void(vals[res] = mk(OwnVal::Pointer, res));
        const OwnV gr = addr_root(at);
        if (is(gr, OwnOp::Global) && ins(gr).var && unsafe_var(ins(gr).var) && !OwnRules::fn_ptr(t) && in_unsafe())
            return void(vals[res] = mk(OwnVal::Raw));
        return fail(SafeC::NoOwnershipRule, "this reads a pointer kept in static data, and nothing says what it points to or when that ends");
    }
    if (is(at, OwnOp::Field) && ins(at).sd && !r.mine(ins(at).sd) && !r.described.contains(ins(at).sd))
        return fail(SafeC::NoOwnershipRule, "nothing says what a pointer in this library's struct points to; a types file can describe its fields");
    if (owner_out_value(at)) {
        untested(ins(at).in[0], res, "'*" + var(ins(at).in[0])->name + "'");
        if (failed) return;
    }
    const OwnV fd = field_in(at);
    const OwnKind fk = fd ? OwnRules::kind(ins(fd).ty) : OwnKind::None;
    if (i.take) {
        if (fk == OwnKind::InPool)
            return fail(SafeC::NotTheOwner,
                        "'_Take' moves an owner out of an '_Owned' field; an '_In_pool' field holds a borrow, which ends with its pool: set it to null");
        mutate(bs, "'_Take'" + here());
        if (failed) return;
        taken_from(bs, at);
        dependents_nulled(take_store(res), at, "'_Take' emptied");
        if (failed) return;
        OwnNode n = plain(OwnNode::Own);
        n.made = declared_maker(declared_type(at));
        set_node(res, n);
        OwnVal o = mk(OwnVal::Owner);
        o.typed = o.took = true;
        vals[res] = o;
        return;
    }
    const bool cap = capable(node(bs));
    OwnHome h;
    if (fk == OwnKind::InPool) h = home_of(at);
    // An '_In_pool_of(p)' field points into what 's->p' owns, not into this field.
    OwnV from = bs;
    if (fk == OwnKind::InPoolOf) {
        h = field_home(at, r.pool_of(ins(fd).sd, usize(ins(fd).field)));
        if (const OwnNode* an = node(bs); an && an->k == OwnNode::Borrow && an->parent) from = an->parent;
    }
    OwnNode n = borrow(from, cap);
    if (n.k == OwnNode::Borrow) n.home = h;
    set_node(res, n);
    vals[res] = mk(OwnVal::Pointer, res);
}

// The pointer variable a now points into what q names.
void OwnFlow::assign_borrow(OwnV a, OwnV q, bool cap) {
    const Var_ x = *var(a);
    reparent(a);
    s->n.erase(a);
    // Hang off a named variable, not off a temporary that will be reused.
    i32 field = -1;
    const StructDef* record = nullptr;
    bool blk = false;
    while (q) {
        const OwnNode* n = node(q);
        const bool temp = !var(q) && n && n->k == OwnNode::Borrow && n->parent;
        if (q != a && !temp) break;
        if (temp && q != a) blk |= n->block;
        if (q == a || !n || !n->same) {
            field = temp && q != a ? n->field : -1;
            record = field >= 0 ? n->record : nullptr;
        }
        q = n ? n->parent : 0;
    }
    if (!q) return fail(SafeC::OutlivesReferent, "this would make " + name_of(a) + " borrow from itself");
    const OwnV root = root_of(*s, q);
    if (const Var_* rv = var(root); rv && !rv->pointer && !x.temporary) {
        if (x.name.empty() || x.name[0] == '.')
            return fail(SafeC::OutlivesReferent, "this returns a pointer to " + name_of(root) + ", which ends with the function");
        if (!rv->scope || !x.scope) return fail(SafeC::OutlivesReferent,
                                                name_of(a) + " points to a temporary, which may end before it does; give the value a name");
        u32 up = x.scope;
        while (up && up != rv->scope) up = b.scope_up[up];
        if (!up) return fail(SafeC::OutlivesReferent,
                             name_of(a) + " outlives " + name_of(root) + ", which it would point to; declare " + name_of(root) + " in the same block or an outer one");
    }
    OwnNode n = borrow(q, cap);
    if (n.k == OwnNode::Borrow) n.field = field, n.record = record, n.block = blk;
    put(a, n);
}

// ---- Writing

void OwnFlow::store(u32 op) {
    const OwnIns& i = ins(op);
    const OwnV v = i.in[0], d = i.in[1];
    const OwnT t = pointee(d);
    const bool ptr = OwnRules::ptr(t);
    const OwnVal* dv = val(d);
    if (!dv) return fail(SafeC::NoOwnershipRule, "this writes through a pointer that --strict has no ownership rule for");
    if (owner_out_value(v)) {
        const String n = var(ins(v).in[0])->name;
        return fail(SafeC::OwnerOutArgument, "'" + n + "' is an owner out parameter, which is not copied; use '*" + n + "', or pass '" + n + "' on");
    }
    if (dv->k == OwnVal::Local) {
        const OwnV a = dv->of;
        const Var_ x = *var(a);
        const bool entry = is(v, OwnOp::Arg);
        if (x.param && !is_main() && OwnRules::to_static(x.ty) && !entry) return fail(SafeC::ViewUse,
                                                                                      name_of(a) + " keeps the array it was given; use an index");
        if (x.view) return assign_view(a, v);
        if (fixed_part(d)) return fail(SafeC::ViewUse,
                                       "a '_View' with several pointers keeps them while it is behind a pointer; only its numbers change");
        if (!x.pointer) {
            if (r.has_owners(t) && !ptr) {
                if (!is(v, OwnOp::Const) || !constant_ok(ins(v), t.t)) return fail(SafeC::CopiesOwner,
                                                                                   "this copies a struct that owns memory; fill it field by field");
                const StringView when = "when it is given another value";
                if (lost_elements(a, when) || lost_field(a, when)) return;
                s->arrays.erase(a);
                kill_descendants(a, "it was overwritten" + here());
                set_fields(a, {}, true);
            }
            return;
        }
        if (entry) {
            if (x.param && r.changes_view(x.ty)) return put(a, plain(OwnNode::Static));
            const OwnNode* n = node(v);
            if (!n) return fail(SafeC::NoOwnershipRule, "--strict has no ownership rule for parameter " + name_of(a));
            s->f[a] = {};
            if (x.owned) {
                s->n.erase(v);
                OwnNode o = plain(OwnNode::Own);
                o.made = declared_maker(x.ty);
                put(a, o);
            } else if (marked_unchecked(a) || n->k == OwnNode::Static) {
                put(a, plain(OwnNode::Static));
            } else {
                OwnNode o = borrow(v, n->capable);
                o.home = {v, {}, nullptr, -1};
                // '_In_pool_of(p)': a block of the pool of parameter p, or of the pool p is in.
                if (const i32 k = r.pool_root(f, b.slots.at(a).param); k >= 0) o.home = {b.args[usize(k)], {}, nullptr, -1}, o.block = true;
                put(a, o);
            }
            return;
        }
        if (x.param && r.named_pool(f, u32(b.slots.at(a).param)))
            return fail(SafeC::PoolLifetime,
                        name_of(a) + " can't be reassigned: it is the pool of an '_In_pool_of' parameter or result, which would then name the wrong pool");
        if (owner_out_var(a))
            return fail(SafeC::OwnerOutArgument,
                        name_of(a) + " is an owner out parameter, which keeps the address it was given; assign to '*" + x.name + "' instead");
        if (OwnRules::fn_ptr(x.ty)) {
            if (!val(v) || val(v)->k != OwnVal::Null) function_argument(v, x.ty);
            return reparent(a), put(a, plain(OwnNode::Static));
        }
        if (marked_unchecked(a)) return to_unchecked(v), reparent(a), put(a, plain(OwnNode::Static));
        if (x.param && r.changes_view(x.ty)) return fail(SafeC::ViewUse, "a parameter that may change a '_View' is not assigned");
        if (!val(v)) return fail(SafeC::NoOwnershipRule, "--strict has no rule for where this pointer comes from");
        const OwnVal sv = *val(v);
        OwnHome h = home_of(v);
        forget_homes(a);
        if (h.root == a) h = {};
        s->f[a] = {};
        if (x.owned) {
            if (sv.k == OwnVal::Owner && sv.zeroed) set_fields(a, {}, true);
            if (lost(a, "when it is given another value")) return;
            const bool null = sv.k == OwnVal::Null;
            const OwnNode* vn = node(v);
            const OwnMaker* made = vn && vn->k == OwnNode::Own ? vn->made : nullptr;
            const OwnV grew = vn && vn->k == OwnNode::Own ? vn->grew : 0;
            take_owner(v, "moved");
            if (failed) return;
            kill_descendants(a, "its owner was given another value" + here());
            const OwnNode* old = node(a);
            OwnNode n = plain(OwnNode::Own);
            n.null = null, n.made = made, n.grew = grew;
            if (null && old && old->untested) n.untested = true, n.untested_by = old->untested_by;
            return put(a, n);
        }
        if (sv.k == OwnVal::Static && sv.thread_local_)
            return fail(SafeC::OutlivesReferent,
                        "the address of a '_Thread_local' variable is not kept: it ends with its thread; use the variable by name");
        if (sv.k == OwnVal::Null || sv.k == OwnVal::Static) {
            reparent(a);
            OwnNode n = plain(OwnNode::Static);
            n.only_null = sv.k == OwnVal::Null;
            return put(a, n);
        }
        if (sv.k == OwnVal::Function) return fail(SafeC::NoOwnershipRule,
                                                  "a function pointer is kept in a variable of another type, which --strict has no rule for");
        if (sv.k == OwnVal::Owner) return fail(SafeC::MayLeak, "this result is an owner, and " + name_of(a) + " is not; declare it '_Owned'");
        OwnV bs;
        if (!base(v, "copy", bs)) return;
        if (static_base(bs)) return reparent(a), put(a, plain(OwnNode::Static));
        const bool cap = capable(node(bs)) && x.capable;
        assign_borrow(a, sv.k == OwnVal::OwnerOf ? sv.of : bs, cap);
        if (const OwnNode* n = node(a); n && n->k == OwnNode::Borrow && !failed) edit(a, [&](OwnNode& y) { y.home = h; });
        return;
    }
    OwnV bs;
    if (!ptr) {
        if (!base(d, "write", bs)) return;
        // Static data reached through a pointer is read only; a global is written by its name.
        if (static_base(bs) && !named_global(d))
            return fail(SafeC::SharedMutable,
                        "this writes static data through a pointer, which any thread may hold; write the global by its name, or copy it first");
        // An element of a braced list that is all constants holds no owner.
        if (r.has_owners(t) && !(is(v, OwnOp::Const) && constant_ok(ins(v), t.t) && into_local(d)))
            fail(SafeC::CopiesOwner, "this copies a struct that owns memory; move its fields one by one");
        return;
    }
    if (OwnRules::fn_ptr(t) || marked_unchecked(d)) {
        if (!base(d, "write", bs)) return;
        if (!OwnRules::fn_ptr(t)) return to_unchecked(v);
        if (val(v) && val(v)->k == OwnVal::Null) return;
        if (!typed_place(d)) return fail(SafeC::NoOwnershipRule, "a function pointer is stored where its type is not known");
        return function_argument(v, t);
    }
    if (in_static_field(d)) {
        if (!base(d, "write", bs)) return;
        if (!is_static(v)) fail(SafeC::StaticOnly, "a '_Static' field holds only literals and the addresses of globals");
        return;
    }
    const OwnV fd = field_in(d);
    const OwnKind fk = fd ? OwnRules::kind(ins(fd).ty) : OwnKind::None;
    const String fname = fd ? "'" + OwnRules::field_name(ins(fd).sd, ins(fd).field) + "'" : String();
    const String vname = written(v).empty() ? String("this pointer") : "'" + written(v) + "'";
    // An '_In_pool' field keeps a borrow, so what it points to must be in the pool its struct is in.
    if (fk == OwnKind::InPool) {
        if (!base(d, "write", bs) || is_null(v)) return;
        OwnV vb;
        if (!base(v, "stored", vb)) return;
        const OwnHome hv = vb ? home_of(v) : OwnHome{}, hd = bs ? home_of(d) : OwnHome{};
        if (!hv) return fail(SafeC::PoolLifetime,
                             vname + " is not in a pool, so nothing keeps it as long as " + fname + " is; store a block of the struct's pool, or null");
        if (!hd) return fail(SafeC::PoolLifetime,
                             "the struct holding " + fname + " is not known to be in a pool; write it through a block of a pool or a parameter");
        if (!(hv == hd))
            return fail(SafeC::PoolLifetime, vname + " is in " + home_name(hv) + ", but the struct holding " + fname + " is in " + home_name(hd)
                        + ", so one may be freed before the other; allocate it from the struct's pool");
        return;
    }
    if (fk == OwnKind::InPoolOf) {
        if (!base(d, "write", bs) || (val(v) && val(v)->k == OwnVal::Null)) return;
        OwnV vb;
        if (!base(v, "stored", vb)) return;
        const OwnHome hd = field_home(d, r.pool_of(ins(fd).sd, usize(ins(fd).field))), hv = vb ? home_of(v) : OwnHome{};
        if (!hd) return fail(SafeC::PoolLifetime,
                             fname + " is written through a variable that points to its struct, as its pool is read for the allocation");
        if (!(hv == hd))
            return fail(SafeC::PoolLifetime,
                        vname + " is stored in " + fname + ", which points into " + home_name(hd) + ", but it is not known to be a block of that pool");
        return;
    }
    const OwnVal* xv = val(v);
    const bool null = xv && xv->k == OwnVal::Null;
    if (i.take) {
        const OwnV l = take_load(op);
        if (const OwnVal* lv = val(l); lv && lv->k == OwnVal::Owner) {
            if (const Place pl = place(d)) s->f[pl.root].set(pl.path, true);
            return;
        }
    }
    // An owning field that may hold something is not given another value.
    if (const Place pl = place(d)) {
        auto it = s->f.find(pl.root);
        if ((fk == OwnKind::Owned || (owner_out_value(d) && pl.path.empty())) && (it == s->f.end() || !it->second.empty(pl.path)))
            return fail(SafeC::MayLeak,
                        path_name(pl.root, pl.path) + " may still own memory when it is given another value; free it first (free(_Take(...))), "
                        "or move it out with '_Take'");
        s->f[pl.root].set(pl.path, null);
    }
    if (forgets_maker(v, declared_type(d), "the place it is stored in")) return;
    const OwnNode* given = owner_node(v);
    const bool full = !null && (!given || holds(*given));
    take_owner(v, "stored");
    if (failed) return;
    if (owner_out_value(d)) edit(ins(d).in[0], [](OwnNode& n) { n.untested = false; });
    if (!base(d, "write", bs)) return;
    if (!bs) return fail(SafeC::NoOwnershipRule, "an owner is stored in static data, which --strict has no rule for");
    mutate(bs, "a store" + here());
    if (const OwnV a = full ? owner_array(*s, bs, d) : 0) {
        const auto it = s->arrays.find(a);
        s->arrays[a] = it == s->arrays.end() || it->second == OwnGiven::Taken ? OwnGiven::Once : OwnGiven::Often;
    }
}

// ---- Calls

void OwnFlow::call(u32 res) {
    const OwnIns& i = ins(res);
    const Func* callee = i.fn;
    const bool through = !callee;
    const Vec<u32> args(i.in.begin() + (through ? 1 : 0), i.in.end());
    const String name = through ? String("the function pointer") : String(OwnRules::plain(OwnRules::name(callee)));
    const bool contracted = callee && r.contracted(callee);
    const bool ours = through || r.ours(callee) || contracted;
    const OwnLib lib0 = ours ? OwnLib::None : i.fn && i.fn->runtime && name.starts_with("__ftl_") ? OwnLib::Reads : OwnRules::library(name);
    const bool reads_only = callee && !r.mine(callee)
        && (Libc::has(name, Libc::ReadsOnly) || r.any_decl(callee, [](const OwnFnDecl& d) { return d.pure; }));
    // A call may reuse the buffer an earlier one returned.
    used.clear();
    // One 'printf' is several calls here: the last ends what an earlier call returned, and was given what they all were.
    const bool printf_part = callee && Libc::Runtime::printf_part(OwnRules::name(callee));
    if (!printf_part) printing.clear();
    printing.insert(printing.end(), args.begin(), args.end());
    if (!reads_only && (!printf_part || i.k)) {
        for (OwnV t : temporaries)
            if (t != res && node(t)) used.push_back(t);
        for (OwnV t : used)
            if (none_of(printing, [&](OwnV a) { return a == t || (val(a) && val(a)->of && ancestor(*s, t, val(a)->of)); })) {
                kill_descendants(t, "a later call, which may reuse the library's buffer");
                kill(t, "a later call, which may reuse the library's buffer");
            }
    }
    OwnT fp;
    if (through) {
        fp = ins(i.in[0]).ty;
        if (!is(i.in[0], OwnOp::Load) || !typed_place(ins(i.in[0]).in[0]) || !r.marks(fp))
            return fail(SafeC::NoOwnershipRule,
                        "this calls through a function pointer whose type --strict has no ownership rule for; call the function by name");
    }
    if (callee && r.unsafe(callee) && r.needs_unsafe(callee) && !in_unsafe())
        return fail(SafeC::NoOwnershipRule,
                    "no ownership rule covers '" + name + "', whose parameters or result are pointers to pointers or a function that takes one; "
                    "call it from a function annotated '__unsafe'");
    if (callee) {
        lock_call(callee, args);
        if (failed) return;
    }
    const usize np = through ? fp.t->base->params.size() : r.params(callee);
    auto param = [&](usize k) { return through ? OwnRules::param(fp, k) : r.param(callee, k); };
    const OwnT rt = through ? OwnRules::ret(fp) : callee->hidden ? OwnT{callee->ty->params[0]->base, p.strict_return(callee), 0} : r.ret(callee);
    u32 free_arg = 0;
    Vec<String> closers;
    String free_family = name;
    OwnLib k0 = lib0;
    if (callee) {
        u32 at = 0;
        String fam = name;
        const OwnLib c = r.contract(callee, at, closers, fam);
        if (!ours && k0 == OwnLib::None) k0 = c, free_arg = at, free_family = fam;
    }
    if (const StringView c = OwnRules::closer(name); closers.empty() && !c.empty()) closers.push_back(String(c));
    const i32 out_arg = k0 == OwnLib::EndOut ? 1 : k0 == OwnLib::OwnerOut ? 0 : -1;
    const bool res_ptr = OwnRules::ptr(rt);
    // A call that may change a struct's fields: what was known of them is not.
    if (ours) {
        Vec<Place> emptied;
        for (usize k = 0; k < args.size(); ++k) {
            const OwnV a = args[k];
            if (!is_ptr(a)) continue;
            const OwnT pt = k < np ? param(k) : OwnT{};
            if (OwnRules::ptr(pt) && (OwnRules::to_const(pt) || OwnRules::owned(pt))) continue;
            const OwnVal* v = val(a);
            if (v && (v->k == OwnVal::Owner || v->k == OwnVal::Null || v->k == OwnVal::Static)) continue;
            // (What a parameter 'int *' is given owns nothing, so the call takes nothing out of the array it is in.)
            if (v && v->of && node(v->of) && (r.has_owners(pointee(bare(a))) || (OwnRules::ptr(pt) && r.change_frees(OwnRules::to(pt))))) taken_from(v->of, a);
            const Place pl = place_of(a);
            if (pl && pt && OwnRules::kind(pt) == OwnKind::Empties) {
                emptied.push_back(pl);
                continue;
            }
            if (pl) {
                set_fields(pl.root, pl.path, false);
                continue;
            }
            if (!v || !v->of || !node(v->of)) continue;
            const OwnV root = root_of(*s, v->of);
            for (const auto& [x, fs] : s->f)
                if (node(x) && root_of(*s, x) == root) s->f[x] = {};
        }
        for (const Place& e : emptied) set_fields(e.root, e.path, true);
    } else {
        for (OwnV a : args)
            if (!is_ptr(a) && r.view(ins(a).ty.t)) return fail(SafeC::ViewUse, "a '_View' struct is passed only to functions of this program");
    }
    for (usize k = 0; k < args.size(); ++k) {
        const OwnV a = args[k];
        if (!is_ptr(a)) continue;
        const OwnVal* v = val(a);
        if (!v) return fail(SafeC::NoOwnershipRule, "--strict has no ownership rule for argument " + std::to_string(k + 1) + " of '" + name + "'");
        if (i32(k) == out_arg && (v->k == OwnVal::Local || v->k == OwnVal::Null)) continue;
        const OwnT pt = k < np ? param(k) : OwnT{};
        if (ours && pt && OwnRules::owner_out(pt)) {
            owner_out_argument(a, pt, name);
            if (failed) return;
            continue;
        }
        if (owner_out_value(a)) {
            const String n = var(ins(a).in[0])->name;
            return fail(SafeC::OwnerOutArgument,
                        "'" + n + "' is an owner out parameter, which is passed on only as another one; pass '*" + n + "' to lend what it holds");
        }
        if (ours && pt && OwnRules::kind(pt) == OwnKind::Static) {
            if (!is_static(a)) return fail(SafeC::StaticOnly, "this parameter is '_Static': pass a literal or the address of a global");
            continue;
        }
        if (ours && pt && OwnRules::kind(pt) == OwnKind::Unchecked) {
            to_unchecked(a);
            if (failed) return;
            continue;
        }
        if (ours && pt && OwnRules::to_static(pt) && (!is(a, OwnOp::Load) || !static_table(a) || (is_main() && !is_static(a))))
            return fail(SafeC::NoOwnershipRule, "this takes main's arguments, or a parameter of the same type");
        if (ours && pt && OwnRules::to_unchecked(pt)) {
            const OwnSlot* q = is(a, OwnOp::Load) ? param_slot(ins(a).in[0]) : nullptr;
            const bool handed_on = q && OwnRules::to_unchecked(q->ty);
            if (v->k != OwnVal::Null && !handed_on && !(v->k == OwnVal::Local && var(v->of)->pointer && marked_unchecked(v->of)))
                return fail(SafeC::UncheckedPointer, "this takes the address of an '_Unchecked' variable");
            if (v->k == OwnVal::Local) continue;
        }
        if (v->k == OwnVal::Local && var(v->of)->pointer)
            return fail(SafeC::NoOwnershipRule,
                        "the address of a pointer variable is passed, which --strict has no rule for; pass the struct that holds the pointer, "
                        "or return the pointer");
        if (v->k == OwnVal::Function || (!ins(a).addr && OwnRules::fn_ptr(ins(a).ty))) {
            const bool formal = pt && OwnRules::fn_ptr(pt);
            if (v->k == OwnVal::Null && formal) continue;
            if (!formal || !(ours || k0 == OwnLib::Callback || k0 == OwnLib::InsideSecond))
                return fail(SafeC::NoOwnershipRule, "a function is passed to '" + name + "', which --strict has no ownership rule for");
            function_argument(a, pt);
            if (!failed && !ours && name == "signal") signal_handler(a);
            if (failed) return;
        }
    }
    auto new_owner = [&](bool zeroed, bool typed) {
        OwnNode o = plain(OwnNode::Own);
        if (!closers.empty()) {
            const String fam = family_of(closers);
            o.made = &makers.try_emplace(name, OwnMaker{name, closers, fam}).first->second;
        } else {
            o.made = declared_maker(rt);
        }
        set_node(res, o);
        OwnVal v = mk(OwnVal::Owner);
        v.zeroed = zeroed, v.typed = typed;
        vals[res] = v;
    };
    auto pointer_result = [&](OwnNode n) {
        set_node(res, std::move(n));
        vals[res] = mk(OwnVal::Pointer, res);
    };
    if (!ours) {
        OwnLib k = k0;
        // The extra arguments arrive as one pointer to all of them; strict_library_call has looked at what 'fcntl' is given.
        const bool numbers = name == "fcntl" || (!callee->ty->variadic && none_of(args, [&](OwnV a) { return is_ptr(a); }));
        if (k == OwnLib::None && !res_ptr && numbers) {
            bool plain_params = true;
            for (usize q = 0; q < min(np, callee->ty->params.size()); ++q) plain_params &= !param(q).t->is_ptr();
            if (plain_params) k = OwnLib::Reads;
        }
        if (k == OwnLib::None)
            return fail(SafeC::UncheckedCall,
                        "nothing says what '" + name + "' does with its pointers; call it from a small function annotated '__unsafe' whose parameters say what it frees");
        if (k == OwnLib::Static) {
            vals[res] = mk(OwnVal::Static);
            vals[res].thread_local_ = OwnRules::errno_fn(name);
            return;
        }
        if (k == OwnLib::Frees) {
            if (free_arg >= args.size()) return fail(SafeC::NoOwnershipRule, "'" + name + "' frees an argument it is not given");
            if (made_for_another(args[free_arg], free_family, name)) return;
            if (name == "free") {
                // A struct is freed after what its fields own.
                const OwnV a0 = bare(args[0]);
                const StructDef* sd = is_ptr(a0) ? OwnRules::rec(pointee(a0).t) : nullptr;
                const OwnNode* an = owner_node(args[0]);
                if (sd && an && an->k == OwnNode::Own && !an->null && !leaves(sd).empty()) {
                    const Place pl = place_of(a0);
                    if (!pl || !pl.path.empty())
                        return fail(SafeC::MayLeak,
                                    "this frees a struct whose fields may still own memory; free what they own first, in a function of its own");
                    if (const auto full = full_field(pl.root, {}))
                        return fail(SafeC::MayLeak,
                                    name_of(pl.root) + " is freed while " + path_name(pl.root, *full) + " may still own memory; free that first (free(_Take(...)))");
                }
            }
            return take_owner(args[free_arg], name == "free" ? "freed" : "closed");
        }
        if (k == OwnLib::Reallocs) {
            if (made_for_another(args[0], "free", name)) return;
            const OwnVal* x = val(args[0]);
            const OwnV old = x && x->k == OwnVal::OwnerOf ? x->of : args[0];
            const OwnNode* on = node(old);
            const bool owner = on && on->k == OwnNode::Own, held = owner && !on->null;
            const OwnMaker* before = on ? on->made : nullptr;
            take_owner(args[0], "passed to 'realloc' (which may free it)");
            if (failed) return;
            // The last time round a loop: that call's result is not this one's.
            for (auto& [v, n] : s->n)
                if (n->grew == res || n->awaits == res) edit(v, [&](OwnNode& y) { y.grew = y.grew == res ? 0 : y.grew, y.awaits = y.awaits == res ? 0 : y.awaits; });
            new_owner(false, false);
            if (owner && name == "realloc") {
                edit(res, [&](OwnNode& y) { y.grew = res; });
                edit(old, [&](OwnNode& y) { y.leaky = held, y.awaits = res, y.before = before; });
            }
            return;
        }
        const bool memory = name == "memcpy" || name == "memmove" || name == "memset" || name == "mempcpy";
        for (usize q = 0; q < args.size(); ++q) {
            const OwnV a = args[q];
            if (!is_ptr(a) || i32(q) == out_arg || OwnRules::fn_ptr(ins(a).ty)) continue;
            OwnV bs;
            if (!base(a, "passed to '" + name + "'", bs)) return;
            const OwnT to = pointee(a);
            if (r.has_owners(to) && !(OwnRules::rec(to.t) && !r.mine(OwnRules::rec(to.t)))) return fail(SafeC::CopiesOwner,
                                                                                                        "'" + name + "' works on bytes, and these hold pointers");
            if (val(a)->k == OwnVal::Owner) return fail(SafeC::MayLeak, "this owner would be lost; keep it in an '_Owned' variable");
        }
        if (memory && !args.empty()) {
            if (const OwnVal* v = val(args[0])) vals[res] = *v;
            return;
        }
        switch (k) {
            // malloc's memory counts as zeroed: --strict makes it so.
            case OwnLib::Owner: return new_owner(name == "malloc", name != "malloc");
            case OwnLib::ZeroedOwner: return new_owner(true, false);
            case OwnLib::UntilNextCall: {
                OwnNode n = borrow(0, false);
                // readdir's entry is also inside its DIR.
                if (OwnV bs; name == "readdir" && !args.empty() && base(args[0], "passed", bs) && bs) n = borrow(bs, false);
                if (!contains(temporaries, res)) temporaries.push_back(res);
                return pointer_result(n);
            }
            case OwnLib::EndOut:
            case OwnLib::OwnerOut: {
                if (res_ptr) return fail(SafeC::NoOwnershipRule, "--strict has no rule for the result of '" + name + "'");
                if (usize(out_arg) >= args.size() || val(args[usize(out_arg)])->k == OwnVal::Null) return;
                const OwnV a = val(args[usize(out_arg)])->of;
                const Var_* x = var(a);
                if (!x || !x->pointer) return fail(SafeC::NoOwnershipRule, "this argument of '" + name + "' is the address of a pointer variable");
                if (k == OwnLib::OwnerOut) {
                    if (!x->owned) return fail(SafeC::NotTheOwner, "'" + name + "' makes a new owner; declare " + name_of(a) + " '_Owned'");
                    const OwnNode* n = node(a);
                    if (!n || n->k != OwnNode::Own) return fail(SafeC::ReadBeforeSet,
                                                                "a failed '" + name + "' may leave " + name_of(a) + " as it was; set it to NULL first");
                    return kill_descendants(a, "'" + name + "' gave its owner another value" + here());
                }
                if (x->owned) return fail(SafeC::NotTheOwner,
                                          "'" + name + "' makes " + name_of(a) + " point into its first argument, so it is not an owner");
                OwnV bs;
                if (!base(args[0], "passed", bs)) return;
                if (static_base(bs)) return reparent(a), put(a, plain(OwnNode::Static));
                const OwnVal* from = val(args[0]);
                return assign_borrow(a, from->k == OwnVal::OwnerOf ? from->of : bs, false);
            }
            case OwnLib::InsideFirst:
            case OwnLib::InsideSecond: {
                const usize q = k == OwnLib::InsideSecond;
                OwnV bs;
                if (q >= args.size() || !base(args[q], "passed", bs)) return;
                if (!bs && thread_local_value(args[q])) return pointer_result(borrow(0, false));
                if (!bs) return void(vals[res] = mk(OwnVal::Static));
                return pointer_result(borrow(bs, false));
            }
            default:
                if (res_ptr && !(k == OwnLib::Callback && users[res].empty())) fail(SafeC::NoOwnershipRule,
                                                                                    "--strict has no rule for the pointer '" + name + "' returns");
                return;
        }
    }
    for (usize k = np; k < args.size(); ++k) {
        if (through || !r.trusted(callee)) return fail(SafeC::NoOwnershipRule, "a function with '...' has no ownership rule unless it is '__unsafe'");
        const OwnV a = args[k];
        if (!is_ptr(a)) {
            if (r.has_owners(ins(a).ty)) return fail(SafeC::NoOwnershipRule, "a struct that holds pointers is not passed to '...'");
            continue;
        }
        OwnV bs;
        if (!base(a, "passed to '" + name + "'", bs)) return;
        if (r.has_owners(pointee(a)) || val(a)->k == OwnVal::Owner) return fail(SafeC::CopiesOwner, "what owns memory is not passed to '...'");
    }
    struct Use {
        OwnV base;
        bool changes;
        usize index;
        bool owner_out = false;
    };
    Vec<Use> uses;
    Vec<OwnV> changed;
    const Optional<OwnCallback> cb = callee ? r.callback(callee) : Optional<OwnCallback>{};
    for (usize k = 0; k < args.size() && k < np; ++k) {
        const OwnT pt = param(k);
        const OwnV a = args[k];
        OwnV bs;
        // 'callback(cb, user)': the call may run cb with '*user', which may change it.
        if (cb && k == cb->user && is_ptr(a)) {
            const OwnV orig = bare(a);
            if (!base(a, "passed to '" + name + "'", bs)) return;
            if (cb->later && (!static_base(bs) || thread_local_value(orig)))
                return fail(SafeC::OutlivesReferent,
                            "'" + name + "' may call its callback after it returns, when what its 'void *' points to may be gone; pass a global, or "
                            "declare the callback parameter '_Noescape' if it is only called before returning");
            if (static_base(bs)) continue;
            const OwnT to = pointee(orig);
            uses.push_back({bs, to.t->kind == TypeKind::Void || r.has_owners(to), k});
            continue;
        }
        if (const OwnVal* x = is_ptr(a) ? val(a) : nullptr; x && x->k == OwnVal::Local && OwnRules::to_unchecked(pt)) continue;
        const StructDef* by_value = r.view(pt.t);
        if (by_value || r.const_view(pt) || r.changes_view(pt)) {
            const bool changes = r.changes_view(pt);
            OwnV slot = 0;
            if (by_value) {
                slot = view_slot(a);
                if (!slot) return fail(SafeC::ViewUse, "copy this '_View' into a variable first");
            } else {
                const OwnVal* x = val(a);
                if (x && (x->k == OwnVal::ViewAt || (x->k == OwnVal::Local && var(x->of)->view))) slot = x->of;
                if (!slot && changes) return fail(SafeC::ViewUse, "a '_View' that is changed is a variable or a parameter");
            }
            if (slot) {
                Vec<OwnV> parts;
                if (!view_parts(slot, "passed to '" + name + "'", parts)) return;
                if (changes && parts.size() == 1) changed.push_back(parts[0]);
                const StructDef* sd = view_in(slot);
                const Vec<i32> fields = OwnRules::view_pointers(sd);
                for (usize q = 0; q < parts.size(); ++q) {
                    if (node(parts[q])->k == OwnNode::Static) continue;
                    const OwnT ft = r.field(sd, usize(fields[q]));
                    uses.push_back({parts[q], (by_value || changes) && !OwnRules::to_const(ft) && r.has_owners(OwnRules::to(ft)), k});
                }
                continue;
            }
        }
        if (!OwnRules::ptr(pt) || OwnRules::fn_ptr(pt) || OwnRules::owned(pt) || OwnRules::kind(pt) == OwnKind::Unchecked) continue;
        if (!base(a, "passed to '" + name + "'", bs)) return;
        const OwnT to = OwnRules::to(pt);
        bool owners = r.has_owners(pointee(a)) || r.change_frees(to);
        const bool cst = OwnRules::to_const(pt);
        if (static_base(bs)) {
            const StructDef* sd = OwnRules::rec(pointee(a).t);
            if (sd && !r.can_free(pointee(a))) owners = false;
            if (!cst && owners && val(a)->k == OwnVal::Static) return fail(SafeC::SharedMutable,
                                                                           "static data is passed to '" + name + "', which may change it");
            continue;
        }
        // A block of a pool holds no owner and no borrow but '_In_pool' ones.
        if (r.pool_struct(to.t) && !r.can_free(to)) owners = false;
        uses.push_back({bs, !cst && owners, k, OwnRules::owner_out(pt)});
    }
    // '_In_pool_of(p)' parameters: each argument is a block of the pool passed as p.
    for (usize k = 0; k < args.size() && k < np; ++k) {
        if (through) {
            if (OwnRules::kind(param(k)) == OwnKind::InPoolOf)
                return fail(SafeC::PoolLifetime, "a function with an '_In_pool_of' parameter is called by name, not through a function pointer");
            continue;
        }
        const i32 q = r.pool_param(callee, i32(k));
        if (q < 0 || usize(q) >= args.size() || is_null(args[k])) continue;
        const bool block_param = r.pool_block_param(callee, q);
        const OwnHome h = home_of(args[k]), ph = block_param ? home_of(args[usize(q)]) : handle_home(args[usize(q)]);
        const OwnVal* x = val(args[k]);
        const bool in_pool = h && (block_param ? block_pointer(args[k]) : x && x->k == OwnVal::Pointer && in_block(x->of));
        if (in_pool && h == ph) continue;
        const String what = "argument " + std::to_string(k + 1) + " of '" + name + "' must be a block of the pool of argument " + std::to_string(q + 1);
        if (!in_pool) return fail(SafeC::PoolLifetime,
                                  what + ", and this pointer is not known to be in a pool; pass a pointer from that pool's allocator");
        if (!ph) return fail(SafeC::PoolLifetime, what + ", and argument " + std::to_string(q + 1) + " is not known to be in a pool");
        return fail(SafeC::NoOwnershipRule, what + ", and this pointer is in " + home_name(h) + ", not " + home_name(ph));
    }
    // A borrow of a pool never ends a block: only its owner destroys or resets it.
    auto pool_alias = [&](const Use& u, const Use& w) {
        return callee && !u.owner_out && !w.owner_out && !w.changes && OwnRules::kind(param(u.index)) == OwnKind::None
            && r.pool_param(callee, i32(w.index)) == i32(u.index);
    };
    for (const Use& u : uses)
        for (const Use& w : uses) {
            if (&u == &w || !u.changes || root_of(*s, u.base) != root_of(*s, w.base) || disjoint(u.base, w.base) || pool_alias(u, w)) continue;
            if (u.owner_out || w.owner_out)
                return fail(SafeC::SharedOwnerArguments,
                            "'" + name + "' may free or replace what its owner out argument owns, so no other argument may reach it; pass that after the call");
            return fail(SafeC::SharedOwnerArguments,
                        "two arguments of '" + name + "' reach the same owner and it may change one; make that parameter 'const', or pass a copy");
        }
    // A result that is a borrow comes from the first borrowed parameter.
    i32 first = -1;
    for (usize k = 0; k < np && first < 0; ++k) {
        const OwnT pt = param(k);
        const OwnKind kd = OwnRules::kind(pt);
        if (r.view(pt.t) || (OwnRules::ptr(pt) && !OwnRules::fn_ptr(pt) && kd != OwnKind::Owned && kd != OwnKind::Unchecked && kd != OwnKind::Static)) first = i32(k);
    }
    const Use* from = nullptr;
    for (const Use& u : uses)
        if (i32(u.index) == first) from = &u;
    const bool alloc = callee && r.pool_allocator(callee);
    const i32 res_pool = callee ? r.pool_param(callee, -1) : -1;
    if (res_pool >= 0) {
        from = nullptr;
        for (const Use& u : uses)
            if (i32(u.index) == res_pool) from = &u;
        if (!from) return fail(SafeC::PoolLifetime,
                               "the result of '" + name + "' is in the pool passed as argument " + std::to_string(res_pool + 1) + ", but this call passes none there");
    }
    auto keeps_blocks = [&](const Use& u) {
        return (alloc && &u == from) || (callee && OwnRules::kind(param(u.index)) == OwnKind::None && r.named_pool(callee, u32(u.index)));
    };
    const bool from_cap = from && capable(node(from->base));
    for (usize k = 0; k < args.size() && k < np; ++k) {
        const OwnT pt = param(k);
        if (!OwnRules::ptr(pt) || !OwnRules::owned(pt)) continue;
        if (contracted && r.dealloc_arg.contains(name) && made_for_another(args[k], name, name)) return;
        if (!contracted && forgets_maker(args[k], pt, "the parameter of '" + name + "'")) return;
        take_owner(args[k], "passed to '" + name + "'");
        if (failed) return;
    }
    for (const Use& u : uses)
        if (!live(u.base, "passed to '" + name + "'")) return;
    for (const Use& u : uses)
        if (u.changes) {
            mutate(u.base, "the call to '" + name + "'" + here(), keeps_blocks(u));
            if (failed) return;
        }
    // After the call x of 'f(&x)' holds null or an owner, which one the caller does not know.
    for (const Use& u : uses) {
        if (!u.owner_out) continue;
        const OwnT to = OwnRules::to(param(u.index));
        const bool maybe = OwnRules::nullable(to), empties = OwnRules::kind(param(u.index)) == OwnKind::Empties;
        const bool passed_on = owner_out_value(args[u.index]);
        const OwnV slot = passed_on ? ins(args[u.index]).in[0] : u.base;
        kill_descendants(slot, "'" + name + "' may have freed or replaced it" + here());
        if (!node(slot)) continue;
        OwnNode n = *node(slot);
        n.grew = n.awaits = 0;
        const String by = OwnRules::freed_by(to);
        if (!contracted) {
            const OwnT decl = declared_type(passed_on ? args[u.index] : slot);
            if (decl && OwnRules::owned_by(decl) != OwnRules::owned_by(to))
                return fail(SafeC::WrongDeallocator,
                            "'" + name + "' takes an owner freed by '" + by + "', and this one is declared as freed by '" + OwnRules::freed_by(decl) + "'");
            if (n.k == OwnNode::Own && n.made && !n.null && n.made->family != by && !library_record(to))
                return fail(SafeC::WrongDeallocator, "'" + name + "' takes an owner freed by '" + by + "', and this one is not");
        }
        if (n.k == OwnNode::Own && empties) {
            if (contracted && n.made && !n.made->closers.empty() && !n.null && !contains(n.made->closers, name))
                return fail(SafeC::WrongDeallocator,
                            "this was made by '" + n.made->name + "', so '" + n.made->closers[0] + "' must free it, not '" + name + "'");
            n.null = true, n.made = nullptr, n.untested = true, n.untested_by = "'" + name + "'" + here();
            put(slot, n);
            continue;
        }
        if (n.k == OwnNode::Own) n.null = false, n.made = declared_maker(to);
        if (maybe) n.untested = true, n.untested_by = "'" + name + "'" + here();
        put(slot, n);
    }
    // A pool handed to a '_Resets_pool' parameter loses every block.
    for (usize k = 0; k < args.size() && k < np; ++k) {
        const OwnT pt = param(k);
        const OwnV a = args[k];
        if (OwnRules::owner_out(pt) && is(a, OwnOp::Field)) {
            dependents_nulled(res, a, "the call to '" + name + "' may have emptied");
            if (failed) return;
        }
        if (!OwnRules::ptr(pt) || OwnRules::kind(pt) != OwnKind::ResetsPool) continue;
        const String why = "'" + name + "' reset its pool" + here();
        const OwnVal* x = val(a);
        const OwnV at = is(a, OwnOp::Load) && is(ins(a).in[0], OwnOp::Field) ? ins(a).in[0] : 0;
        if (x && x->k == OwnVal::OwnerOf) {
            kill_descendants(x->of, why);
        } else if (at && OwnRules::owned(ins(at).ty)) {
            OwnV bs;
            if (!base(at, "reset", bs)) return;
            if (bs) mutate(bs, why);
            if (!failed) dependents_nulled(res, at, "'" + name + "' reset");
        } else {
            return fail(SafeC::PoolEnded,
                        "'" + name + "' resets the pool it is given, ending every block of it; pass the pool's owner (an '_Owned' variable or an owning field), "
                        "not a borrow of it");
        }
        if (failed) return;
    }
    // 'x = f(x)': what borrowed from x itself now hangs off x's parent.
    for (OwnV k : changed) {
        if (!live(k, "changed by '" + name + "'")) return;
        set_node(k, *node(k));
    }
    if (rt.t->kind == TypeKind::Void) return;
    const bool res_view = r.view(rt.t);
    if (!res_ptr && !res_view) {
        if (r.has_owners(rt)) fail(SafeC::CopiesOwner, "a struct that owns memory is returned by value; return a pointer to it");
        return;
    }
    if (OwnRules::fn_ptr(rt)) return pointer_result(plain(OwnNode::Static));
    if (OwnRules::owned(rt)) return new_owner(rt.t->base->kind != TypeKind::Void, rt.t->base->kind != TypeKind::Void);
    if (OwnRules::kind(rt) == OwnKind::Unchecked) return void(vals[res] = mk(OwnVal::Raw));
    if (OwnRules::kind(rt) == OwnKind::Static) return pointer_result(plain(OwnNode::Static));
    if (callee && r.until_next_call(callee)) {
        if (from && !live(from->base, "the result")) return;
        if (!contains(temporaries, res)) temporaries.push_back(res);
        return pointer_result(borrow(from ? from->base : 0, false));
    }
    if (!from) {
        if (first < 0)
            return fail(SafeC::ReturnedBorrow,
                        "'" + name + "' returns a pointer, and nothing says into what; if the caller frees it, annotate the result '_Owned'; if it is a "
                        "literal or a global, '_Static'");
        const bool tl = usize(first) < args.size() && thread_local_value(args[usize(first)]);
        set_node(res, tl ? borrow(0, false) : plain(OwnNode::Static));
        vals[res] = mk(res_view ? OwnVal::View : OwnVal::Pointer, res);
        return;
    }
    if (!live(from->base, "the result")) return;
    OwnNode n = borrow(from->base, from_cap);
    OwnVal v = mk(res_view ? OwnVal::View : OwnVal::Pointer, res);
    if (n.k == OwnNode::Borrow && !res_view && (alloc || res_pool >= 0)) {
        n.block = true;
        const i32 h = res_pool >= 0 ? res_pool : first;
        n.home = usize(h) < args.size() ? handle_home(args[usize(h)]) : OwnHome{};
    }
    if (alloc && !res_view) v.fresh = true, v.zeroed = r.fn_flag(callee, Ann::Zeroed);
    set_node(res, n);
    vals[res] = v;
}

// A signal arrives in the middle of anything, 'malloc' included.
void OwnFlow::signal_handler(OwnV v) {
    const Func* g = named_function(v);
    if (!g || !r.has_body(g)) return fail(SafeC::SignalHandler, "a signal handler is named here, and defined in this file");
    if (r.trusted(g)) return;
    auto it = r.calls_other.find(g);
    if (it != r.calls_other.end() && it->second)
        fail(SafeC::SignalHandler,
             "a signal may arrive in the middle of 'malloc' or 'printf', so a handler calls nothing but 'write' and '_exit'; set a "
             "'volatile sig_atomic_t' and act on it later");
}

// ---- Returning

void OwnFlow::locks_at_end() {
    const Var* l = locks_off ? nullptr : differ(s->held, exit_held);
    if (!l) return;
    const String lock(OwnRules::name(l)), fname = "'" + String(OwnRules::name(f)) + "'";
    if (contains(s->held, l))
        return fail_at_end(SafeC::LockNotHeld,
                           "'" + lock + "' is still held when " + fname + " returns; call 'mutex_unlock(&" + lock + ")' first on every path, or annotate "
                    + fname + " '_Acquires(&" + lock + ")'");
    fail_at_end(SafeC::LockNotHeld, "'" + lock + "' is not held when " + fname + " returns, and its annotations say it is");
}

void OwnFlow::ret(u32 op) {
    const String fname = "'" + String(OwnRules::name(f)) + "'";
    locks_at_end();
    if (failed) return;
    const OwnV v = ins(op).in.empty() ? 0 : ins(op).in[0];
    for (OwnV a : b.args) {
        if (!r.changes_view(ins(a).ty)) continue;
        Vec<OwnV> parts;
        const String n = param_name(u32(ins(a).k));
        if (!view_parts(a, "left in '" + n + "'", parts)) return;
        for (OwnV k : parts)
            if (node(k)->k != OwnNode::Static && root_of(*s, k) != a) return fail(SafeC::ReturnedBorrow,
                                                                                  "'" + n + "' is left with a pointer that is not inside the one it came with");
    }
    const OwnV first = first_borrow >= 0 ? b.args[usize(first_borrow)] : 0;
    const OwnT rt = b.ret;
    if (v && r.view(rt.t)) {
        OwnV k = view_slot(v);
        if (k) {
            Vec<OwnV> parts;
            if (!view_parts(k, "returned", parts)) return;
            k = parts.empty() ? 0 : parts[0];
        } else {
            k = node(v) ? v : 0;
            if (!k) return fail(SafeC::ViewUse, "copy this '_View' into a variable first");
        }
        const OwnNode* n = k ? live(k, "returned") : nullptr;
        if (failed) return;
        if (n && n->k != OwnNode::Static && (!first || root_of(*s, k) != first))
            return fail(SafeC::ReturnedBorrow, "the pointer of a returned '_View' comes from inside the first parameter that is not '_Owned'");
    }
    if (v && OwnRules::ptr(rt)) {
        const OwnVal* x = val(v);
        const OwnKind kd = OwnRules::kind(rt);
        if (!x) return fail(SafeC::NoOwnershipRule, "--strict has no rule for where the returned pointer comes from");
        if (kd == OwnKind::Owned) {
            u32 at = 0;
            String fam;
            Vec<String> says;
            r.contract(f, at, says, fam);
            if (forgets_maker(v, rt, "this function's result", says.empty() ? String() : family_of(says))) return;
            take_owner(v, "returned");
        } else if (kd == OwnKind::Unchecked) {
            to_unchecked(v);
        } else if (kd == OwnKind::Static) {
            if (!is_static(v)) return fail(SafeC::StaticOnly, "a '_Static' result is a literal or the address of a global");
        } else if (const i32 k = r.pool_param(f, -1); k >= 0) {
            auto only_null = [&] {
                if (!is(v, OwnOp::Load)) return false;
                for (u32 u : users[ins(v).in[0]]) {
                    if (ins(u).op != OwnOp::Store || ins(u).in[1] != ins(v).in[0]) continue;
                    const OwnVal* sv = val(ins(u).in[0]);
                    if (!sv || (sv->k != OwnVal::Null && sv->k != OwnVal::Pointer)) return false;
                    if (const OwnNode* n = sv->k == OwnVal::Pointer ? node(sv->of) : nullptr; n && n->k == OwnNode::Static) return false;
                }
                return true;
            };
            bool ok = x->k == OwnVal::Null;
            if (!ok && x->k == OwnVal::Pointer) {
                const OwnNode* n = node(x->of);
                const i32 root = r.pool_root(f, -1);
                ok = n && n->k == OwnNode::Static ? only_null()
                                                  : root >= 0 && in_block(x->of) && home_of(v) == OwnHome{b.args[usize(root)], {}, nullptr, -1};
                if (!ok && n && root >= 0 && r.pool_block_param(f, root)) ok = in_pool_field_of_param(x->of, root);
            }
            if (!ok)
                return fail(SafeC::PoolLifetime,
                            "this function's result is '_In_pool_of(" + param_name(u32(k)) + ")', so it returns null or a block of that pool, and this "
                            "value is not known to be one");
        } else if (x->k != OwnVal::Null && x->k != OwnVal::Static) {
            if (const OwnHome h = home_of(v); h && h.path.empty() && h.field < 0 && in_block(x->of) && is(h.root, OwnOp::Arg) && r.named_pool(f, u32(ins(h.root).k))) {
                const String n = param_name(u32(ins(h.root).k));
                return fail(SafeC::PoolLifetime,
                            "this returns a block of the pool '" + n + "', which dies with it; declare the result '_In_pool_of(" + n + ")' so callers know");
            }
            OwnV bs;
            if (!base(v, "returned", bs)) return;
            if (!static_base(bs) && (!first || root_of(*s, bs) != first))
                return fail(SafeC::ReturnedBorrow,
                            "a borrow may only be returned from inside the first parameter that is not '_Owned'; put the parameter it borrows from first, "
                            "or return an index into it; if the caller frees it, annotate the result '_Owned'; if it is a literal or a global, '_Static'");
        }
        if (failed) return;
    }
    for (const auto& [a, g] : s->arrays)
        if (lost_elements(a, "before the function returns")) return;
    // Struct variables end here: their owning fields hold nothing. An '_Empties' parameter is left that way too.
    for (const auto& [k, x] : vars) {
        if (x.pointer ? !x.param || OwnRules::kind(x.ty) != OwnKind::Empties : x.param || !OwnRules::rec(x.ty.t)) continue;
        if (node(k) && lost_field(k, "when the function returns")) return;
    }
    leaks();
}

// ---- One step

bool OwnFlow::constant_ok(const OwnIns& c, const Type* t) const {
    if (!c.known || c.all_null || r.view(t)) return c.known;
    while (t->kind == TypeKind::Array) t = t->base;
    return OwnRules::rec(t) && r.shareable({t, nullptr, 0});
}
bool OwnFlow::into_local(OwnV v) const { return is(addr_root(v), OwnOp::Slot); }

void OwnFlow::rule(u32 at) {
    const OwnIns& i = ins(at);
    // A struct with an '_Atomic' or a lock is not copied, assigned or cleared whole
    // outside this function's own variables.
    auto sync = [&](const Type* t) { return t && r.holds_sync(t); };
    auto bad = [&](OwnV v) {
        if (!is_ptr(v) || into_local(v)) return false;
        return sync(pointee(bare(v)).t) || sync(pointee(v).t);
    };
    bool whole = false;
    if (i.op == OwnOp::Load) whole = sync(i.ty.t) && bad(i.in[0]);
    else if (i.op == OwnOp::Store) whole = !OwnRules::ptr(pointee(i.in[1])) && sync(pointee(i.in[1]).t) && bad(i.in[1]);
    else if (i.op == OwnOp::Copy) whole = any_of(i.in, bad);
    else if (i.op == OwnOp::Call && i.fn && !r.ours(i.fn) && OwnRules::name(i.fn) != "free") whole = any_of(i.in, bad);
    if (whole)
        return fail(SafeC::AtomicBypassed,
                    "this copies, assigns or clears whole a struct that holds an '_Atomic' or a lock, which touches them without the atomic operations "
                    "or the lock; use its fields one by one");
    guarded_uses(i);
    if (failed) return;
    switch (i.op) {
        case OwnOp::Slot: return slot(at);
        case OwnOp::End:
            // Checked on each path: past the end of a loop's body, a path that emptied it would hide one that did not.
            if (!lost_elements(i.in[0], "when its block ends")) s->arrays.erase(i.in[0]);
            return;
        case OwnOp::Cast: return cast(at);
        case OwnOp::Load: return load(at);
        case OwnOp::Store: return store(at);
        case OwnOp::Call: return call(at);
        case OwnOp::Ret: return ret(at);
        case OwnOp::Null: return void(vals[at] = mk(OwnVal::Null));
        case OwnOp::Const:
            if (i.addr) return void(vals[at] = mk(OwnVal::Static));
            if (i.ty.t && !OwnRules::ptr(i.ty) && r.has_owners(i.ty) && !constant_ok(i, i.ty.t))
                fail(SafeC::NoOwnershipRule,
                     "this initializer puts a pointer in a field that is not '_Static', '_Unchecked' or a function pointer; set the field afterwards");
            return;
        case OwnOp::Fn: return void(vals[at] = mk(OwnVal::Function));
        case OwnOp::Global: {
            OwnVal v = mk(OwnVal::Static);
            const Var* g = i.var;
            const OwnRules::Object* o = object(g);
            guarded_global(g);
            if (failed) return;
            const bool mine = o && r.mine(o->loc);
            const bool cst = g->is_const || g->const_image || (g->ty->cv & Type::cv_const);
            v.table = mine && r.table(i.ty, cst);
            v.thread_local_ = g->tls;
            vals[at] = v;
            const StructDef* sd = OwnRules::rec(g->ty);
            const bool opaque_const = sd && !sd->complete && cst;
            const bool unsafe_var_ = unsafe_var(g);
            if (mine && !v.table && !r.shareable(i.ty) && !opaque_const && (r.has_owners(i.ty) || (sd && !sd->complete)) && !(unsafe_var_ && in_unsafe()))
                fail(SafeC::NoOwnershipRule, unsafe_var_ ? "this global is '__unsafe' and holds pointers; use it only inside '__unsafe'"
                                 : "this global holds pointers, and nothing says what they point to or when that ends; keep it in main and pass it, or annotate it");
            return;
        }
        case OwnOp::Field:
        case OwnOp::Elem: {
            if (i.op == OwnOp::Field) {
                guarded_member(i);
                if (failed) return;
            }
            const OwnV src = i.in[0];
            const OwnVal* v = val(src);
            if (!v) return fail(SafeC::NoOwnershipRule, "--strict has no rule for where this pointer comes from");
            if (v->k == OwnVal::ViewAt) {
                const OwnV of = v->of;
                if (i.op != OwnOp::Field) return fail(SafeC::ViewUse, "a '_View' parameter points to one '_View'");
                if (const OwnV k = view_field(of, i.field)) return void(vals[at] = mk(OwnVal::Local, k));
                set_node(at, borrow(0, true));
                return void(vals[at] = mk(OwnVal::Address, at));
            }
            if (v->k == OwnVal::Local) {
                const OwnV of = v->of;
                if (var(of)->pointer) return fail(SafeC::NoOwnershipRule,
                                                  "the address of a pointer variable is used as an array, which --strict has no rule for");
                if (var(of)->view && i.op == OwnOp::Field)
                    if (const OwnV k = view_field(of, i.field)) return void(vals[at] = mk(OwnVal::Local, k));
                set_node(at, borrow(of, true));
                if (!var(of)->view) mark_field(at);
                return void(vals[at] = mk(OwnVal::Address, at));
            }
            if (v->k == OwnVal::Static) {
                const OwnVal copy = *v;
                return void(vals[at] = copy);
            }
            OwnV bs;
            if (!base(src, "use", bs)) return;
            if (static_base(bs)) return void(vals[at] = mk(OwnVal::Static));
            const bool cap = capable(node(bs));
            const OwnHome h = home_of(src);
            const StructDef* in_ = i.op == OwnOp::Field ? r.view_rec(i.sd) : nullptr;
            const bool in_view = i.op == OwnOp::Field && of_const_view(bs) && !(in_ && contains(OwnRules::view_pointers(in_), i.field));
            OwnNode n = borrow(in_view ? 0 : bs, cap);
            if (n.k == OwnNode::Borrow) n.home = h;
            set_node(at, n);
            mark_field(at);
            return void(vals[at] = mk(OwnVal::Address, at));
        }
        case OwnOp::Choose: return choose(at);
        case OwnOp::Cmp:
            for (OwnV x : i.in)
                if (OwnV bs; !failed && !(val(x) && val(x)->k == OwnVal::Raw) && !just_stored_to(x, at)) base(x, "compared", bs);
            return;
        case OwnOp::Diff:
            if (OwnV bs; base(i.in[0], "subtracted", bs)) base(i.in[1], "subtracted", bs);
            return;
        case OwnOp::Copy: {
            auto view_of = [&](OwnV v) -> OwnV {
                const OwnVal* x = val(v);
                return x && x->k == OwnVal::Local && var(x->of)->view ? x->of : 0;
            };
            const OwnV d = view_of(i.in[0]), q = view_of(i.in[1]);
            if (d && q) {
                for (i32 k : OwnRules::view_pointers(var(d)->view)) {
                    const OwnV a = view_field(d, k), from = view_field(q, k);
                    if (!from || !node(from)) return fail(SafeC::ReadBeforeSet,
                                                          "'" + var(q)->name + "." + OwnRules::field_name(var(q)->view, k) + "' may be unset here");
                    assign_part(a, from);
                    if (failed) return;
                }
                return;
            }
            for (OwnV a : i.in) {
                OwnV bs;
                const OwnT t = pointee(a);
                if (r.has_owners(t) && !r.shareable({OwnRules::elem(t).t, nullptr, 0})) return fail(SafeC::CopiesOwner,
                                                                                                    "this copies a struct that holds owners; move its fields one by one");
                if (!base(a, "copied", bs)) return;
            }
            return;
        }
        case OwnOp::Atomic: {
            OwnV bs;
            if (i.assembly)
                for (OwnV a : i.in)
                    if (const OwnT t = a ? pointee(a) : OwnT{}; t && (OwnRules::ptr(t) || r.has_owners(t)))
                        return fail(SafeC::NoOwnershipRule,
                                    "inline assembly is given memory which holds pointers, and could change them without the checks after it knowing: "
                                    "give it numbers, or put it in a function annotated '__unsafe'");
            if (OwnRules::ptr(i.ty) || (!i.in.empty() && OwnRules::ptr(pointee(i.in[0]))))
                return fail(SafeC::NoOwnershipRule, "--strict has no ownership rule for an atomic pointer; keep an index, or an '_Atomic' number");
            if (!i.in.empty()) base(i.in[0], "written", bs);
            return;
        }
        default: return;
    }
}

// A guarded global is used where its address is used: by a call, once every argument is evaluated.
void OwnFlow::guarded_uses(const OwnIns& i) {
    if (i.op == OwnOp::Choose) return;
    for (usize k = 0; k < i.in.size(); ++k) {
        OwnV o = i.in[k];
        if (i.op == OwnOp::Call && is(o, OwnOp::Load) && OwnRules::rec(ins(o).ty.t)) o = ins(o).in[0];
        for (int n = 0; o && n < 64 && !ins(o).in.empty() && is_ptr(o) && (is(o, OwnOp::Field) || is(o, OwnOp::Elem) || is_cast(o)); ++n) o = ins(o).in[0];
        if (!is(o, OwnOp::Global) || !ins(o).var) continue;
        if (const StrictDecl* d = p.strict_ann(ins(o).var)) guarded(d->own, String(OwnRules::name(ins(o).var)));
        if (failed) return;
        const usize arg = i.op == OwnOp::Call && !i.fn ? k - 1 : k;
        if (!locks_off && o == i.in[k] && r.capability(ins(o).var->ty) && !lock_argument(i, arg))
            return fail(SafeC::LockUnknown,
                        "'" + String(OwnRules::name(ins(o).var)) + "' is a lock: its address goes only to a function that takes or gives back a lock");
    }
}

// Only which locks are held, for a body the ownership rules are not run on.
void OwnFlow::locks() {
    OwnState st;
    s = &st, locks_only = true;
    if (!locks_at_start() || locks_off) return;
    solve(std::move(st));
}
void OwnFlow::lock_step(u32 at) {
    const OwnIns& i = ins(at);
    guarded_uses(i);
    if (i.op == OwnOp::Global) guarded_global(i.var);
    else if (i.op == OwnOp::Field) guarded_member(i);
    else if (i.op == OwnOp::Call && i.fn) lock_call(i.fn, i.in);
    else if (i.op == OwnOp::Ret) locks_at_end();
}

// What a branch on a pointer's test proves on the side where it is null, or not.
void OwnFlow::test_edge(OwnState& e, const NullTest& t, bool null) {
    const bool variable = var(t.at);
    if (!null) {
        const OwnV of = variable ? (owner_out_var(t.at) ? 0 : t.at) : owner_out_value(t.at) ? ins(t.at).in[0] : 0;
        if (of) edit(e, of, [](OwnNode& n) { n.untested = false; });
    }
    // A 'realloc' result: null, the old block is still there; not null, it is gone.
    const OwnNode* n = variable ? node(e, t.at) : nullptr;
    if (n && n->k == OwnNode::Own && n->grew) {
        const OwnV c = n->grew;
        for (auto& [k, x] : e.n) {
            if (x->grew != c && x->awaits != c) continue;
            OwnNode y = *x;
            if (y.grew == c) y.grew = 0;
            if (y.awaits == c && y.k == OwnNode::Dead) {
                if (!null) {
                    y.awaits = 0, y.leaky = false;
                } else if (var(k)) {
                    const OwnMaker* before = y.before;
                    const bool was_null = !y.leaky;
                    y = plain(OwnNode::Own);
                    y.null = was_null, y.made = before;
                }
            }
            put(e, k, y);
        }
    }
    if (!null) return;
    if (variable) {
        if (const OwnNode* x = node(e, t.at); x && x->k == OwnNode::Own) edit(e, t.at, [](OwnNode& y) { y.null = true; });
    } else if (const Place pl = place(t.at)) {
        e.f[pl.root].set(pl.path, true);
    }
    // 'a[0] = malloc(n); if (!a[0]) return;': the one owner the array was given is null here.
    if (const OwnVal* x = !variable && OwnRules::owned(ins(t.at).ty) ? val(t.at) : nullptr; x && node(e, x->of)) {
        const auto it = e.arrays.find(owner_array(e, x->of, t.at));
        if (it != e.arrays.end() && it->second == OwnGiven::Once) e.arrays.erase(it->first);
    }
}

// ---- Running over the graph

// An error, or no way on. The last sweep's first error is the one to report: before
// it, a state is not yet what every path into the block agrees on.
void OwnFlow::end_path(OwnState& st, bool settled) {
    st.ended = true;
    if (failed && settled && !rehearsing) told = true;
    if (!told) failed = false, split_at = 0;
}
void OwnFlow::step(u32 at, OwnState& st, bool settled) {
    if (told || st.ended) return;
    s = &st, cur = at, failed = false;
    if (locks_only) lock_step(at);
    else rule(at);
    const OwnIns& i = ins(at);
    if (failed || (i.op == OwnOp::Call && i.fn && !r.ours(i.fn) && OwnRules::library(OwnRules::plain(OwnRules::name(i.fn))) == OwnLib::Stops))
        return end_path(st, settled);
    for (OwnV t : used) {
        const String why = "the call that used it, which may have reused the library's buffer";
        kill_descendants(t, why);
        kill(t, why);
    }
    used.clear();
}
bool OwnFlow::branch(const Plugin::Block& at, const Plugin::Edge& to, OwnState& st) {
    if (told || st.ended) return false;
    if (to.kind != Plugin::Edge::Kind::True && to.kind != Plugin::Edge::Kind::False) return true;
    const u32 test = at.first + at.count - 1;
    const bool yes = to.kind == Plugin::Edge::Kind::True;
    if (ins(test).k && (ins(test).k > 0) != yes) return false;
    if (locks_only || ins(test).settles) return true;
    s = &st;
    if (const NullTest t = null_test(ins(test).in[0], test)) test_edge(st, t, yes == t.null_when);
    // An owner known null here points to nothing, so none of its fields owns anything.
    const OwnFields nothing{true, {}};
    for (const auto& [v, fs] : st.f)
        if (const OwnNode* n = node(st, v); n && n->k == OwnNode::Own && n->null && !(fs == nothing)) st.f[v] = nothing;
    return true;
}
void OwnFlow::solve(OwnState entry) {
    // The parameters' steps run once, before the graph.
    for (u32 i = 1; i < b.entry && !told; ++i) step(i, entry, true);
    // The rule for a result in a pool asks what every 'return' gives back, so it has to have seen them all.
    if (!told && !locks_only && r.pool_param(f, -1) >= 0) {
        rehearsing = true;
        Plugin::solve(b.graph(), entry, *this);
        rehearsing = false;
    }
    if (told || Plugin::solve(b.graph(), std::move(entry), *this) || told) return;
    cur = 0, edge_at = b.loc, failed = false;
    fail(SafeC::NoOwnershipRule, "this function is too tangled to check; split it up");
}

// The locks the function starts and ends with, from its annotations.
bool OwnFlow::locks_at_start() {
    OwnState& st = *s;
    const String fname = "'" + String(OwnRules::name(f)) + "'";
    locks_off = r.any_decl(f, [](const OwnFnDecl& d) { return d.no_locks; });
    if (!locks_off) {
        LockAttrs a;
        if (!lock_attrs(f, nullptr, a)) return false;
        if ((is_main() || r.any_decl(f, [](const OwnFnDecl& d) { return d.startup; })) && (!a.needs.empty() || !a.takes.empty() || !a.gives.empty()))
            return fail(SafeC::LockNotHeld,
                        fname + " is called by no function of the program, so no lock is held when it starts; remove its lock annotations"), false;
        for (const Var* l : a.needs) add_lock(st.held, l);
        for (const Var* l : a.gives) add_lock(st.held, l);
        for (const Var* l : a.needs)
            if (!contains(a.gives, l)) add_lock(exit_held, l), add_lock(kept_held, l);
        for (const Var* l : a.takes) add_lock(exit_held, l);
    }
    return true;
}

void OwnFlow::run() {
    OwnState st;
    s = &st;
    if (!locks_at_start()) return;
    auto any_mutable = [&](const StructDef* sd) {
        for (i32 i : OwnRules::view_pointers(sd))
            if (!OwnRules::to_const(r.field(sd, usize(i)))) return true;
        return false;
    };
    for (usize i = 0; i < b.args.size(); ++i) {
        const OwnV a = b.args[i];
        const OwnT t = ins(a).ty;
        const StructDef* view = r.view(t.t);
        if (!OwnRules::ptr(t) && !view) continue;
        if (r.changes_view(t)) {
            const StructDef* sd = r.view(t.t->base);
            put(a, borrow(0, any_mutable(sd)));
            vals[a] = mk(OwnVal::ViewAt, a);
            for (i32 k : OwnRules::view_pointers(sd)) {
                const OwnV id = next_id++;
                view_fields[part_key(a, k)] = id;
                Var_ x;
                x.name = OwnRules::field_name(sd, k), x.pointer = true, x.ty = r.field(sd, usize(k));
                x.capable = !OwnRules::to_const(x.ty);
                vars[id] = x;
                put(id, borrow(a, x.capable));
            }
            continue;
        }
        if (view) {
            if (first_borrow < 0) first_borrow = i32(i);
            put(a, borrow(0, any_mutable(view)));
            vals[a] = mk(OwnVal::View, a);
            continue;
        }
        const OwnKind k = OwnRules::kind(t);
        if (OwnRules::fn_ptr(t) || k == OwnKind::Unchecked || k == OwnKind::Static) {
            put(a, plain(OwnNode::Static));
        } else if (k == OwnKind::Owned) {
            OwnNode n = plain(OwnNode::Own);
            n.made = declared_maker(t);
            put(a, n);
        } else {
            if (first_borrow < 0) first_borrow = i32(i);
            put(a, is_main() ? plain(OwnNode::Static) : borrow(0, !OwnRules::to_const(t)));
        }
        vals[a] = mk(OwnVal::Pointer, a);
    }
    for (const auto& [v, x] : b.slots) named_views |= r.view(x.ty.t) != nullptr;
    for (OwnV a : b.args) named_views |= r.changes_view(ins(a).ty);
    solve(std::move(st));
}

// Gives every edge into the block 'join' but the first a copy of all that can run after
// it, so what follows is checked once per path. The function does the same as before.
static bool own_split(OwnBody& b, u32 join, usize limit) {
    Vec<u32> after{join};
    for (usize i = 0; i < after.size(); ++i)
        for (const Plugin::Edge& e : b.graph().next(b.blocks[after[i]])) {
            if (e.to == join) return false;
            if (!contains(after, e.to)) after.push_back(e.to);
        }
    // Copies go behind every block that reaches them, in the order of what they copy, so the order stays the solver's.
    std::ranges::sort(after);
    Vec<u32> arrive;
    for (const Plugin::Block& x : b.blocks)
        for (u32 k = x.next; k < x.next + x.nexts; ++k)
            if (b.edges[k].to == join) arrive.push_back(k);
    if (arrive.size() < 2 || b.blocks.size() + (arrive.size() - 1) * after.size() > limit) return false;
    // One path is left into a block, so a Phi in it is what that path chose.
    auto one_path = [&](u32 at, const Plugin::Edge& by) {
        const Plugin::Block from = b.blocks[by.from];
        for (u32 c = from.first; c < from.first + from.count; ++c) {
            OwnIns& i = b.ins[c];
            if (i.op != OwnOp::Choose) continue;
            const u32 value = i.in[0], phi = u32(i.k) - b.blocks[join].first + b.blocks[at].first;
            i.op = OwnOp::None, i.in.clear();
            for (OwnIns& x : b.ins)
                for (u32& v : x.in)
                    if (v == phi) v = value;
        }
    };
    for (usize e = 1; e < arrive.size(); ++e) {
        UnorderedMap<u32, u32> block, value;
        const u32 steps = u32(b.ins.size());
        for (u32 x : after) {
            const u32 id = block[x] = u32(b.blocks.size());
            Plugin::Block to = b.blocks[x];
            for (u32 v = to.first; v < to.first + to.count; ++v) {
                OwnIns i = b.ins[v];
                i.block = id;
                const u32 copy = value[v] = u32(b.ins.size());
                b.ins.push_back(std::move(i));
                if (auto it = b.slots.find(v); it != b.slots.end()) {
                    OwnSlot d = it->second;
                    b.slots.emplace(copy, std::move(d));
                }
            }
            to.first = value.empty() ? to.first : u32(b.ins.size()) - to.count;
            b.blocks.push_back(to);
        }
        auto renamed = [&](u32 v) {
            auto it = value.find(v);
            return it == value.end() ? v : it->second;
        };
        for (u32 id = steps; id < b.ins.size(); ++id) {
            for (u32& v : b.ins[id].in) v = renamed(v);
            if (b.ins[id].op == OwnOp::Choose) b.ins[id].k = renamed(u32(b.ins[id].k));
        }
        for (u32 x : after) {
            Plugin::Block& to = b.blocks[block[x]];
            const u32 first = exchange(to.next, u32(b.edges.size()));
            for (u32 k = first; k < first + to.nexts; ++k) {
                Plugin::Edge copy = b.edges[k];
                copy.from = block[x], copy.to = block[copy.to];
                b.edges.push_back(copy);
                b.edge_locs.push_back(SrcLoc(b.edge_locs[k]));
            }
        }
        b.edges[arrive[e]].to = block[join];
        one_path(block[join], b.edges[arrive[e]]);
    }
    one_path(join, b.edges[arrive[0]]);
    return true;
}

// If the only thing wrong is that a pointer means different things on different paths,
// the paths are checked apart. An error that this does not clear is reported as first worded.
static void own_check_body(Parser& p, OwnRules& r, OwnBody& b, SrcLoc& at, String& message) {
    const usize limit = b.blocks.size() * 4 + 64;
    for (int splits = 0;; ++splits) {
        OwnFlow flow(p, r, b);
        flow.run();
        if (!flow.failed) return void(message.clear());
        if (message.empty()) at = flow.fail_at, message = flow.message;
        if (splits == 8 || !flow.split_at || flow.named_views || !own_split(b, flow.split_at, limit)) return;
    }
}

// Errors since then are ones Safe C finds in its ownership check, which they must not stop.
void Parser::strict_told_early(int errors_before) { strict_own().later_errors += diag_errors() - errors_before; }

OwnRules& Parser::strict_own() {
    if (!strict_own_) strict_own_ = new OwnRules(*this);
    return *strict_own_;
}

// Does the body call anything but what a signal handler may?
static bool own_calls_other(const Expr* e);
static bool own_calls_other(const Stmt* s) {
    return s && (own_calls_other(s->expr) || own_calls_other(s->init) || own_calls_other(s->body) || own_calls_other(s->step_expr()) || own_calls_other(s->else_stmt())
                 || any_of(s->list(), [](const Stmt* x) { return own_calls_other(x); }));
}
static bool own_calls_other(const Expr* e) {
    if (!e) return false;
    if (e->kind == ExprKind::Call) {
        const StringView n = e->fn && !e->fn->dispatcher ? OwnRules::name(e->fn) : StringView();
        if (n != "write" && n != "_exit") return true;
    }
    return own_calls_other(e->a) || own_calls_other(e->b) || own_calls_other(e->third()) || own_calls_other(e->body_stmt())
        || any_of(e->args(), [](const Expr* x) { return own_calls_other(x); });
}

void Parser::strict_own_function(Func* f, Stmt* body) {
    if (!strict_rules || cxx() || f->body_errors || !f->loc.line || diag_line_in_system_header(f->loc.line)) return;
    OwnRules& r = strict_own();
    r.calls_other[f] = own_calls_other(body);
    auto b = std::make_unique<OwnBody>();
    b->f = f, b->loc = f->loc;
    FlowGraph g;
    FlowBuilder flow{*this, f, g};
    flow.whole_tests = true;
    flow.function(body);
    Plugin::Annotations notes(*this);
    const Plugin::FunctionIn in = g.view(f, body, &notes);
    OwnLower(*this, r, *b, in).run(toks_[pos_ - 1].loc());
    r.bodies.push_back(std::move(b));
}

void Parser::strict_own_global(const Var* v, SrcLoc loc) {
    if (!strict_rules || soft_depth || in_runtime() || !v->global) return;
    const StrictDecl* d = strict_ann(v);
    strict_own().globals.push_back({v, loc, false, false, d && d->own.has(Ann::Unsafe), d});
}

// An object with a constant initializer, or a static local (v is null for a compound literal).
void Parser::strict_own_literal(const Var* v, bool is_const, const Expr* init, SrcLoc loc) {
    OwnRules& r = strict_own();
    if (!strict_rules || !r.mine(loc)) return;
    const StrictDecl* d = v ? strict_ann(v) : strict_.last_var ? strict_ann(strict_.last_var) : nullptr;
    if (!d) d = strict_.pending;
    const bool unsafe = (d && d->own.has(Ann::Unsafe)) || strict_.unsafe_depth || (fn_ && strict_unsafe(fn_));
    if (v && fn_) {
        r.globals.push_back({v, loc, true, init != nullptr, unsafe, d});
        if (!cxx()) r.check_shared(r.globals.back());
    }
    if (unsafe) return;
    if (init) r.check_initializer(init, loc);
    if (!v && !is_const)
        r.later.push_back({loc, SafeC::SharedMutable,
                           "this compound literal is a global with no name, which two threads could change at the same time: make "
                           "its type 'const', or name it as a global that is '_Thread_local', '_Atomic' or '_Guarded_by(lock)'"});
}

void Parser::strict_own_end() {
    if (!strict_rules || cxx()) return;
    OwnRules& r = strict_own();
    if (!strict_ownership || diag_errors() > r.later_errors) {
        // An error elsewhere stops the ownership rules, but not those about locks.
        for (const auto& b : r.bodies)
            if (OwnFlow flow(*this, r, *b); !r.trusted(b->f)) {
                flow.locks();
                if (flow.failed) error(flow.fail_at, "{}", flow.message);
            }
        return;
    }
    r.collect();
    for (u32 i = 0; i < r.globals.size(); ++i) r.global_at[r.globals[i].v] = i;
    for (usize i = 0; i < r.decls.size(); ++i) {
        const OwnFnDecl& d = r.decls[i];
        if (d.system) continue;
        const Vec<u32>& all = r.of[d.f];
        const OwnFnDecl* before = nullptr;
        for (u32 k : all)
            if (k < i) before = &r.decls[k];
        r.check_function(d, before);
    }
    r.check_globals();
    r.check_fields();
    // An error of the rules above does not stop these: each function is checked on its own.
    for (const auto& b : r.bodies) {
        if (r.trusted(b->f)) continue;
        SrcLoc at{};
        String message;
        own_check_body(*this, r, *b, at, message);
        if (!message.empty()) error(at, "{}", message);
    }
}

}
