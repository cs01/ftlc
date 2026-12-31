// MIT License, see LICENSE
// --strict on C++ input: rules on single expressions, calls, classes and
// globals, which need types but not the order things run in.

#include "front/parser_impl.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

// ---- Called while parsing, for what the tree does not keep apart

// '&' written on an object; the operand ends at pos_, the '&' is token amp.
void Parser::strict_cxx_address(const Expr* e, usize amp) {
    if (!strict_refuses(toks_[amp].loc()) || unevaluated() || in_pattern_) return;
    const Type* of = CxxTypes::bare(e->ty);
    if (of->kind == TypeKind::Ref) of = CxxTypes::bare(of->base);
    if (of->kind == TypeKind::Func || !of || e->kind == ExprKind::FuncRef) return;
    CxxTypes types{*this, {}, {}};
    if (types.is(of, CxxIs::Arena)) return;
    usize b = amp, n = pos_;
    while (b > user_start_ && toks_[b - 1].kind == Tok::LParen && toks_[n].kind == Tok::RParen
           && (b < 2 || !cxx_ends_operand(toks_[b - 2])))
        --b, ++n;
    auto equality = [](Tok k) { return k == Tok::EqEq || k == Tok::Ne; };
    // Compared for identity, the address is used up and nothing is left to outlive the object.
    if (equality(toks_[n].kind) || equality(toks_[b - 1].kind)) {
        switch (toks_[n].kind) {
            case Tok::EqEq: case Tok::Ne: case Tok::Semi: case Tok::RParen: case Tok::Comma: case Tok::AmpAmp: case Tok::PipePipe:
            case Tok::Question: case Tok::Colon: case Tok::RBrace: case Tok::RBrack: return;
            default: break;
        }
    }
    cxx_error(toks_[amp].loc(), 56, "taking the address of an object makes a pointer that nothing follows: use a reference, or std::optional and std::span "
                            "where a pointer says 'maybe' or 'many'");
}

static bool cxx_derives(const StructDef* d, const StructDef* from) {
    return std::ranges::any_of(d->bases, [&](const BaseSpec& b) { return b.ty && b.ty->sd && (b.ty->sd == from || cxx_derives(b.ty->sd, from)); });
}

// A cast as written: (T)e comes as '(', T(e) as a name, static_cast<T>(e) as '<'.
void Parser::strict_cxx_cast(Tok how, const Type* to, const Expr* e, SrcLoc loc) {
    if (!strict_refuses(loc) || in_pattern_) return;
    const Type *t = CxxTypes::bare(to), *from = CxxTypes::bare(e->ty);
    if (from->kind == TypeKind::Ref) from = CxxTypes::bare(from->base);
    const bool pointer = t->kind == TypeKind::Ptr || t->kind == TypeKind::Ref || t->mem_of;
    if (how != Tok::Lt) {
        // Coroutine bodies are rewritten with casts of the front end's own.
        if (how == Tok::LParen && toks_[cxx_token(toks_, user_start_, loc)].kind != Tok::LParen) return;
        const Expr* z = e;
        while (z->kind == ExprKind::Cast && z->a) z = z->a;
        if (pointer && !from->nullp && !(z->kind == ExprKind::Int && !z->ival)) cxx_error(loc, 54, "a cast in this form can make a pointer or reference to any type out of anything: use static_cast");
        else if (t->is_arith() && t->kind != TypeKind::Bool && (from->kind == TypeKind::Ptr || from->mem_of)) cxx_error(loc, 220, "a pointer turned into a number is not followed any more: keep the object, or an index");
        return;
    }
    if (!pointer || t->nullp || from->nullp) return;
    if (t->kind == TypeKind::Ptr && from->kind == TypeKind::Ptr && CxxTypes::bare(from->base)->kind == TypeKind::Void && CxxTypes::bare(t->base)->kind != TypeKind::Void)
        return cxx_error(loc, 53, "nothing says that a void pointer points to this type: keep the type, as with a template or std::variant");
    const Type *a = CxxTypes::pointee(from), *b = CxxTypes::pointee(t);
    if (t->mem_of || (a->is_struct() && b->is_struct() && a->sd != b->sd && cxx_derives(b->sd, a->sd)))
        cxx_error(loc, 52, "nothing checks that the object is of the derived class: use dynamic_cast and check it, a virtual method, or std::variant");
}

// A member of a built-in std::string or std::vector, before it becomes what the runtime does for it.
void Parser::strict_cxx_owner_call(const Expr* obj, StringView name, const Vec<Expr*>& args, SrcLoc loc) {
    if (!strict_refuses(loc) || in_pattern_ || unevaluated()) return;
    if (name == "=") {
        cxx_unit.named.try_emplace(CxxUnit::key(obj->loc), CxxUnit::Named{name, obj, {args.begin(), args.end()}, u64{args[0]->xvalue}});
        return;
    }
    const bool text = CxxTypes::pointee(obj->ty)->is_string();
    const CxxActs does = cxx_lib_acts(text ? "basic_string" : "vector", name);
    if (cxx_lib_writable_form(name)) cxx_unit.writable.insert(CxxUnit::key(obj->loc));
    if (text && cxx_operator(name) == CxxOp::Index && !CxxTypes::is_const(CxxTypes::pointee(obj->ty)) && !obj_const(obj)) return cxx_error(loc, 88, "writing at s.size() would replace the string's terminator: write through at() or an iterator, or build a new string");
    if (does.any(CxxAct::Data)) return cxx_error(loc, text ? 30 : 126, text ? "nothing bounds a pointer from data(): use c_str() for C, or a std::string_view" : "nothing bounds a pointer from data(): use the container, a std::span of it, or an index");
    if (!text && CxxTypes::bare(CxxTypes::pointee(obj->ty)->base)->kind == TypeKind::Bool && does.any(CxxAct::Ends, CxxAct::At))
        return cxx_error(loc, 26, "an element of std::vector<bool> is a reference to a bit, which nothing follows: use std::vector<char>");
    if (!text && does.any(CxxAct::Builds) && does.any(CxxAct::Adds) && !CxxTypes::pointee(obj->ty)->base->is_string())
        for (const Expr* a : args)
            if (const Type* t = CxxTypes::pointee(a->ty); (t->kind == TypeKind::Array || a->ty->kind == TypeKind::Ptr) && !a->ty->nullp)
                return cxx_error(a->loc, 32, "a pointer is handed to a constructor nothing here sees, which may keep it: build the value first");
    if (!text && does.any(CxxAct::Inserts) && args.size() == 3 && CxxTypes::pointee(args[1]->ty)->is_integer())
        return cxx_error(loc, 134, "a large count overflows the size of the container: insert the elements one at a time, or resize() first");
    // What an argument shares with the object is seen when the body is followed.
    if (!args.empty() && (text ? does.any(CxxAct::TakesRange, CxxAct::Cuts, CxxAct::Inserts) && !does.any(CxxAct::Removes) : does.any(CxxAct::Adds, CxxAct::Inserts))) {
        u64 moved = 0;
        for (usize i = 0; i < min(args.size(), usize(64)); ++i) moved |= u64{args[i]->xvalue} << i;
        for (SrcLoc at : {loc, obj->loc}) cxx_unit.named.try_emplace(CxxUnit::key(at), CxxUnit::Named{name, obj, {args.begin(), args.end()}, moved});
    }
}

// 'View v{x}': only a constructor says what a view class borrows. Tables at namespace scope are checked as tables.
void Parser::strict_cxx_aggregate(const Expr* obj, SrcLoc loc) {
    if (!fn_ || !fn_depth_ || !obj->ty->is_struct() || !obj->ty->sd || !obj->ty->sd->user_class || in_pattern_ || unevaluated()) return;
    if (!loc.line) loc = obj->loc;
    if (!strict_refuses(loc)) return;
    const StructDef* sd = obj->ty->sd;
    const auto judge = [&] {
        CxxTypes types{*this, {}, {}};
        const CxxClass* k = types.cls(obj->ty);
        return !k->std && !k->closure && (k->unsafe || (k->borrows && !k->owner));
    };
    bool bad = false;
    if (auto it = cxx_unit.needs_ctor.find(sd); it != cxx_unit.needs_ctor.end()) bad = it->second;
    else if (bad = judge(); sd->complete) cxx_unit.needs_ctor[sd] = bad;
    if (bad)
        cxx_error(loc, 66, "this builds a class that holds a borrow, or an __unsafe one, without a constructor, which is what says what it borrows: give the class a constructor");
}

// A global that a declaration already named gets its value.
void Parser::strict_cxx_defined(const Var* v) {
    if (v->undefined) cxx_unit.declared_alone.insert(v);
}

// The class's own code, and a lambda in it.
bool Parser::strict_cxx_own_code(const StructDef* sd) const {
    for (const StructDef* at = fn_->cls ? fn_->cls->sd : nullptr; at; at = at->is_closure && at->outer ? at->outer->sd : nullptr)
        if (at == sd) return true;
    return false;
}

// A friend of an owner class may use it as its private base, and change what the class keeps there.
void Parser::strict_cxx_to_base(const StructDef* from, const StructDef* to, SrcLoc loc) {
    if (!fn_ || in_pattern_ || unevaluated() || from == to || !strict_refuses(loc)) return;
    const auto by = std::ranges::find_if(from->bases, [&](const BaseSpec& b) { return b.ty && b.ty->sd && (b.ty->sd == to || derives_from(b.ty->sd, to)); });
    if (by == from->bases.end() || !CxxTypes::own_base(from, *by) || strict_cxx_own_code(from)) return;
    if (CxxTypes types{*this, {}, {}}; !types.cls(from).owner) return;
    // Others get there only through a member that the class gives out with 'using'.
    AccessClasses friends;
    access_classes(fn_, friends);
    if (std::ranges::contains(friends, from)) cxx_error(loc, 87, "this uses an owner class as its private base, whose fields could then change without the class knowing: add a method to the class");
}

// 'a.v' where v is a borrow: callers know what a view class's methods return, not what its fields hold.
void Parser::strict_cxx_member(const Expr* obj, const Field* f, SrcLoc loc) {
    if (!fn_ || in_pattern_ || unevaluated() || (obj->kind == ExprKind::Deref && obj->a->kind == ExprKind::Var && interner().name(obj->a->var->name) == "this") || !strict_refuses(loc)) return;
    std::function<const StructDef*(const StructDef*)> holder = [&](const StructDef* sd) -> const StructDef* {
        if (!sd->fields.empty() && f >= sd->fields.data() && f < sd->fields.data() + sd->fields.size()) return sd;
        for (const BaseSpec& b : sd->bases)
            if (const StructDef* in = b.ty && b.ty->sd ? holder(b.ty->sd) : nullptr) return in;
        return nullptr;
    };
    const StructDef* in = obj->ty->sd ? holder(obj->ty->sd) : nullptr;
    if (in) strict_cxx_to_base(obj->ty->sd, in, loc);
    if (!in || !in->user_class) return;
    const auto judge = [&] {
        CxxTypes types{*this, {}, {}};
        const CxxClass& k = types.cls(in);
        return !(k.std || k.closure || k.unsafe || !types.borrows(f->ty) || k.owner || (k.facts && k.facts->field_lifetime.contains(f->name)));
    };
    bool closed = false;
    auto& known = cxx_unit.closed_fields[in];
    // Members with no name of their own share one.
    if (auto it = known.find(f->name); f->name && it != known.end()) closed = it->second;
    else if (closed = judge(); in->complete && f->name) known[f->name] = closed;
    if (!closed) return;
    if (!strict_cxx_own_code(in)) cxx_error(loc, 95, "this reads what a view class borrows from outside the class, where nothing ties it to what it came from: add a method that returns it, or annotate the field [[clang::lifetime(name)]]");
}

// 'std::function<std::string_view()>', where the type is written: nothing says which argument or capture the result came from.
void Parser::strict_cxx_function_type(const Type* sig, SrcLoc loc) {
    if (in_pattern_ || !sig || sig->kind != TypeKind::Func || !strict_refuses(loc)) return;
    if (CxxTypes{*this, {}, {}}.borrows(sig->base)) cxx_error(loc, 28, "nothing follows what the result of a std::function points to: return a value");
}

// std::swap and std::invoke, which become what they do before any call is seen.
void Parser::strict_cxx_hooked(bool swap, const Vec<Expr*>& args, SrcLoc loc) {
    if (!strict_refuses(loc) || in_pattern_ || unevaluated()) return;
    if (!swap) return cxx_error(loc, 28, "'std::invoke' is not on the list of library functions known to be safe: call the function itself");
    CxxTypes types{*this, {}, {}};
    if (types.lock(args[0]->ty)) cxx_error(loc, CxxTypes::lock_taken.code, CxxTypes::lock_taken.text);
    if (types.repointed(args[0]->ty)) cxx_error(loc, CxxTypes::repoints.code, CxxTypes::repoints.text);
}

void Parser::strict_cxx_list(const Type* element, const Expr* list, SrcLoc loc) {
    if (list->args().empty() || !strict_refuses(loc) || in_pattern_ || unevaluated()) return;
    CxxTypes types{*this, {}, {}};
    if (types.borrows(element)) cxx_error(loc, 67, "nothing follows what the views in a braced list point to: add them one at a time");
}

void Parser::strict_cxx_format(const Vec<Expr*>& args, usize fmt, SrcLoc loc) {
    if (!strict_refuses(loc) || in_pattern_) return;
    for (usize i = fmt + 1; i < args.size(); ++i)
        if (const Type* t = CxxTypes::bare(args[i]->ty); t->kind == TypeKind::Ptr && CxxTypes::bare(t->base)->kind != TypeKind::Char)
            return cxx_error(args[i]->loc, 30, "printf is given a raw pointer, and nothing checks what it reads there: print a value");
    Override forced(diag_forced, Warn::Format);
    check_format(args, fmt, fmt + 1, false);
}

// std::move(x) and std::forward<T>(x), of which the tree keeps nothing when x is a pointer.
void Parser::strict_cxx_taken(const Expr* x, SrcLoc loc) {
    if (!strict_refuses(loc) || in_pattern_ || unevaluated()) return;
    strict_cxx_moved(x);
    const Type* t = CxxTypes::bare(x->ty);
    if (t->kind == TypeKind::Ref) t = CxxTypes::bare(t->base);
    if (t->kind == TypeKind::Ptr && !t->nullp && t->base->kind != TypeKind::Func) return cxx_error(loc, 30, "nothing in the library checks a raw pointer: a pointer has nothing to move, so copy it, or keep a reference or std::span");
    CxxTypes types{*this, {}, {}};
    if (types.unchecked_iterator(t)) cxx_error(loc, 144, CxxTypes::no_bounds.text);
    if (types.lock(t)) cxx_error(loc, CxxTypes::lock_taken.code, CxxTypes::lock_taken.text);
}

// 'C() try { ... } catch (...) { ... }', and the same on a destructor.
void Parser::strict_cxx_function_try(SrcLoc loc) {
    if (fn_ && fn_->cls && (fn_->is_ctor || fn_->method == S_dtor) && strict_refuses(loc)) cxx_error(loc, 174, "the handler runs when the object's members are already destroyed: put the try block inside the body");
}

void Parser::strict_cxx_moved(const Expr* v) {
    // The use of a reference is what it points to; what a lambda captured is a member, or what one points to.
    if (v->kind == ExprKind::Deref && v->a->kind == ExprKind::Var && v->a->var->ty->kind == TypeKind::Ref) v = v->a;
    if (v->kind == ExprKind::Var || !lambdas_.empty()) cxx_unit.taken.insert(CxxUnit::key(v->loc));
}

void Parser::strict_cxx_index(const Expr* e, const Expr* i, SrcLoc loc) {
    if (!strict_refuses(loc) || unevaluated()) return;
    if (CxxTypes::bare(i->ty)->kind == TypeKind::Ptr) std::swap(e, i); // 1[p]
    const Type* t = CxxTypes::pointee(e->ty)->kind == TypeKind::Array && e->ty->kind == TypeKind::Ref ? CxxTypes::pointee(e->ty) : CxxTypes::bare(e->ty);
    const Expr* v = e;
    while (v->kind == ExprKind::Cast || v->kind == ExprKind::AddrOf || (v->kind == ExprKind::Comma && v->b)) v = v->kind == ExprKind::Comma ? v->b : v->a;
    if (t->kind != TypeKind::Array && t->kind != TypeKind::Ptr) return;
    const bool main_args = t->kind == TypeKind::Ptr && v->kind == ExprKind::Var && fn_ && CxxTypes::is_main(fn_) && v->var->ty->kind == TypeKind::Ptr
        && v->var->ty->base->kind == TypeKind::Ptr;
    if (main_args) return;
    const Type* a = v->ty;
    if (v->kind == ExprKind::Var && v->var->global && a->kind == TypeKind::Array && a->count > 0 && a->base->kind != TypeKind::Array
        && (v->var->is_const || CxxTypes::is_const(a) || CxxTypes::is_const(a->base) || (v->var->cv & (Var::obj_const | Var::pointee_const)))) {
        if (i->kind == ExprKind::Int && (i->ival < 0 || i->ival >= a->count))
            cxx_error(loc, 36, "this reads past the table, which has " + std::to_string(a->count) + " elements: use an index from 0 to " + std::to_string(a->count - 1));
        return;
    }
    cxx_error(loc, 36, "nothing checks that this index is inside the array: use std::array, std::vector or std::span");
}

void Parser::strict_cxx_binary(ExprKind op, const Expr* l, const Expr* r, SrcLoc loc) {
    if (!cxx_unit.signs.contains(CxxUnit::key(loc)) || !strict_refuses(loc) || unevaluated()) return;
    const Type *a = CxxTypes::bare(l->ty), *b = CxxTypes::bare(r->ty);
    const auto points = [](const Type* t) { return t->kind == TypeKind::Ptr || t->kind == TypeKind::Array; };
    if ((op == ExprKind::Add || op == ExprKind::Sub) && (points(a) || points(b)) && !a->mem_of && !b->mem_of && !a->is_struct() && !b->is_struct())
        cxx_error(loc, 55, "the result of pointer arithmetic can point outside the object: use std::span, or an index into a container");
}

// ---- A finished function

struct CxxRules {
    Parser& p;
    const Func* fn;
    CxxTypes& ty;
    UnorderedSet<u32> reported;

    // The class or base class that declares the field at an offset.
    static const StructDef* declares(const StructDef* sd, u32 at) {
        for (const BaseSpec& b : sd->bases)
            if (b.ty && b.ty->sd && at >= b.offset && at < b.offset + b.ty->size && !b.ty->sd->fields.empty()) return declares(b.ty->sd, at - b.offset);
        return sd;
    }
    // Whether the function is one of the class's own, or stands between its braces: a friend, or a lambda in a method.
    bool written_in(const StructDef* sd) const {
        if (!fn || (fn->cls && fn->cls->sd == sd)) return true;
        usize i = sd->def_pos;
        while (p.toks_[i].kind != Tok::LBrace && p.toks_[i].kind != Tok::Eof) ++i;
        const u64 at = CxxUnit::key(fn->loc);
        return at > CxxUnit::key(p.toks_[i].loc()) && at < CxxUnit::key(p.toks_[p.closer(i)].loc());
    }

    SrcLoc now{};
    void report(SrcLoc at, const CxxSays& s) { report(at, s.code, s.text); }
    void report(SrcLoc at, int code, const String& text) {
        if (!cxx_unit.sites.contains(CxxUnit::key(at))) at = now; // code the front end made has no place of its own
        if (!cxx_unit.sites.contains(CxxUnit::key(at)) || cxx_unit.in_unsafe(at) || diag_line_in_system_header(at.line) || !reported.insert(at.line).second) return;
        cxx_error(at, code, text);
    }
    static const Expr* strip(const Expr* e) {
        while ((e->kind == ExprKind::Cast && e->a) || (e->kind == ExprKind::Comma && e->b)) e = e->kind == ExprKind::Cast ? e->a : e->b;
        return e;
    }
    // A value of this type may be any bit pattern.
    // 'classes' also takes a class of the program in which every byte belongs to such a field.
    bool any_bits(const Type* t, bool classes = false) {
        t = CxxTypes::bare(t->kind == TypeKind::Ref ? t->base : t);
        while (t->kind == TypeKind::Array) t = CxxTypes::bare(t->base);
        if (const CxxClass* k = ty.cls(t)) {
            if (classes && !k->std) {
                i64 used = 0;
                for (const Field& x : t->sd->fields)
                    if (used += x.ty->size; !any_bits(x.ty, true)) return false;
                return used == t->size && t->sd->bases.empty();
            }
            if (!k->is(CxxIs::Array)) return false;
            for (auto& [n, a] : t->sd->bindings)
                if (a.ty) return any_bits(a.ty, classes);
            return !t->sd->fields.empty() && any_bits(t->sd->fields[0].ty);
        }
        if (t->is_enum) return Types::display(t).ends_with("std::byte") || Types::display(t).ends_with("byte");
        return t->is_arith() && t->kind != TypeKind::Bool && !Types::display(t).contains("long double");
    }
    const StructDef* closure(const Expr* e, const Type* t) {
        t = CxxTypes::pointee(t);
        if (!t->is_struct() || !t->sd || !t->sd->is_closure) t = CxxTypes::pointee(e->ty);
        return t->is_struct() && t->sd && t->sd->is_closure ? t->sd : nullptr;
    }
    // Whether calling it can change its own state.
    static bool mutates(const Func* op) { return op->cls && op->cls->sd->is_closure ? op->mutable_lambda : !op->const_method && !op->is_static; }
    // The same when whoever calls it has it as const, as a std::function does.
    bool mutates_shared(const Func* op, const Type* target) { return mutates(op) || ty.open_through_const(target); }
    bool iterator(const Type* t) { return ty.is(CxxTypes::pointee(t), CxxIs::Iterator); }
    static bool unique(const CxxClass* k) { return k && k->is(CxxIs::Smart) && !k->is(CxxIs::Shared); }
    static const Func* call_operator(const StructDef* sd) { return CxxTypes::call_operator(sd); }

    // A class whose author says it can be used from checked code.
    bool vouched(const Type* t) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(t));
        return k && (k->owner || k->view || k->unsafe || (k->facts && k->facts->trusted));
    }
    bool vouched(const Func* f, const CxxCallee& c) {
        if (f->implicit || f->defaulted || f->runtime || c.dtor || cxx_lib_acts(c.member).any(CxxAct::Coroutine) || cxx_reserved(c.member)) return true;
        if (c.facts && (c.facts->unsafe || c.facts->trusted || c.facts->effect != CxxEffect::Unknown)) return true;
        if (cxx_vouched_namespace(c.cls)) return true;
        if (f->cls) {
            for (const Type* t = f->cls; t && t->is_struct() && t->sd; t = t->sd->outer)
                if (vouched(t)) return true;
            return false;
        }
        if (c.cls.empty() && (f->extern_c || f->c_linkage || (c.member.starts_with("operator") && ty.built_in(f)))) return true;
        // A library's function on its own trusted class is trusted as the class is, unless a raw pointer goes in or out.
        bool takes = false;
        for (usize i = f->hidden; i < f->ty->params.size(); ++i) {
            const Type* t = f->ty->params[i];
            if (t->kind == TypeKind::Ref) t = CxxTypes::pointee(t);
            if (t->kind == TypeKind::Ptr) return false;
            takes |= vouched(t) && !ty.cls(t)->std;
        }
        return takes && CxxTypes::bare(f->ty->base)->kind != TypeKind::Ptr;
    }

    const Expr* alone = nullptr; // the expression that is a statement by itself
    void call(const Expr* e) {
        const Func* f = e->fn;
        const CxxCallee& c = ty.callee(f, e);
        // Helpers of the built-in library: the flow walk has a rule for each, or refuses it.
        if (!f->cls && !c.std && interner().name(f->name).starts_with("__ftl_")) return;
        if (const Field* x = made_inside(e, f, c); x && (c.member == "__ctor_array_fwd" || ty.built_in_call(f)))
            return report(e->loc, 216, "this makes an object whose pointer '" + String(interner().name(x->name)) + "' is empty, and code that uses it does not check: give '" + String(interner().name(x->name)) + "' a value where it is declared, or declare it _Nullable");
        if (c.member == "__ctor_array_fwd") return;
        if (c.member == "await_resume" && f->cls && written_here(f->cls)) return report(e->loc, 71, "an awaiter of your own can resume the coroutine twice or never: await a task");
        // What a view waits for is what it was made from. Anything else may hand out what is in another frame.
        if (c.member == "await_resume" && f->cls && ty.borrows(CxxTypes::result(f, c)) && !ty.cls(f->cls)->view) return report(e->loc, 222, "this could point into another coroutine's frame, or into what is awaited: produce a value");
        if (c.member == "yield_value" && !f->ty->params.empty() && ty.borrows(CxxTypes::pointee(f->ty->params.back()))) return report(e->args().back()->loc, 222, "this could point into the coroutine's own frame: yield a value");
        const usize n = min(e->args().size(), f->ty->params.size()), self = usize(max(c.sret, 0)), first = self + c.method;
        if (c.facts && c.facts->buffer) report(e->loc, 30, "'" + c.member + "' is annotated [[clang::unsafe_buffer_usage]]: call a function whose bounds are checked");
        if (CxxTypes::is_main(f)) report(e->loc, 153, "calling 'main' again would break what is assumed of its arguments: call another function");
        // Built-in == uses the addresses up; a class's own is a function that could keep one.
        for (usize i = f->hidden; !c.std && (c.op == CxxOp::Equal || c.op == CxxOp::Unequal) && i < n; ++i)
            if (const Expr* a = strip(e->args()[i]); f->ty->params[i]->kind == TypeKind::Ptr && ((a->kind == ExprKind::AddrOf && a->a->kind != ExprKind::FuncRef) || (a->kind == ExprKind::Var && a->var->ty->kind == TypeKind::Ref)))
                report(e->loc, 56, "taking the address of an object makes a pointer that nothing follows, and this comparison is a function that could keep it: compare references");
        const CxxClass* obj = !c.method ? nullptr : c.on ? &ty.cls(c.on) : ty.cls(CxxTypes::bare(f->cls));

        // The front end makes calls of memset and memcpy itself, to clear and copy objects.
        const auto written = [&, n = interner().intern(c.member)] { return std::ranges::any_of(cxx_unit.names, [&](auto& x) { return x.second == n && x.first >> 32 == e->loc.line; }); };
        if (const CxxOnlyWith* only = !c.system && !c.std ? nullptr : cxx_only_with(c.member)) {
            Vec<CxxArgument> given;
            const auto argument = [&](const Expr* x) {
                x = strip(x);
                given.push_back({x->kind == ExprKind::Int, CxxTypes::bare(x->ty)->is_arith(), x->ival, x->kind == ExprKind::Var ? interner().name(x->var->name) : StringView()});
            };
            for (usize i = first; i < n; ++i) argument(e->args()[i]);
            // Those after '...' are stored one by one, in an argument of their own.
            if (f->ty->variadic && e->args().size() > n)
                CxxFlow::cxx_each(e->args().back(), [&](const Expr* x) { if (x->kind == ExprKind::Assign && x->a->kind == ExprKind::Deref) argument(x->b); });
            if (!only->allows(given) || (only->alone && alone != e)) return report(e->loc, only->says);
        }
        const bool described = c.facts && (c.facts->trusted || c.effect != CxxEffect::Unknown), built_in = ty.built_in_call(f);
        if (!f->cls && c.cls.empty() && c.system && !described && (built_in ? written() : f->extern_c || f->c_linkage) && !cxx_reserved(c.member) && !cxx_lib_function_listed(c.member) && !c.does(CxxAct::Raw) && !c.unsafe && c.op == CxxOp::None)
            return report(e->loc, 28, "'" + c.member + "' is not on the list of library functions known to be safe: write a loop, or use a listed one");
        // begin() of a loop over the object is not written, and its bounds are the loop's.
        if (const Type* r = CxxTypes::bare(f->ty->base); c.system && !c.std && !built_in && !f->runtime && (c.cls.empty() ? c.unsafe : !c.unsafe) && c.op != CxxOp::Arrow && r->kind == TypeKind::Ptr && r->base->kind != TypeKind::Func && p.toks_[cxx_token(p.toks_, p.user_start_, e->loc)].kind != Tok::KwFor)
            return report(e->loc, obj && obj->owner ? 123 : 125, "nothing says how much there is behind the raw pointer that '" + c.member + "' gives back: use a function that returns a reference, a std::span or a std::string_view");
        if (!f->cls && c.system && !c.std && c.unsafe && !(c.facts && c.facts->says_borrows()) && (f->ty->base->kind == TypeKind::Ref || (ty.cls(f->ty->base) && ty.cls(f->ty->base)->view)))
            return report(e->loc, 114, "nothing says what the result refers to, which may be an object that every caller and thread shares: call a function that returns a value");
        if (!f->cls && c.cls.empty() && c.system) {
            if (c.does(CxxAct::Closes)) return report(e->loc, 63, "a raw descriptor could be closed twice, or used after it is closed: keep it in safe::fd, whose destructor closes it");
            if (built_in && written())
                for (usize i = 0; i < n; ++i) {
                    const Type* pt = f->ty->params[i];
                    if (pt->kind != TypeKind::Ptr || pt->base->kind != TypeKind::Char) continue;
                    const Expr* a = strip(e->args()[i]);
                    if (a->kind == ExprKind::AddrOf) a = strip(a->a);
                    if (!ty.ends_in_zero(a) || a->kind == ExprKind::Int) return report(e->args()[i]->loc, 30, "nothing checks where the text at this raw pointer ends: use c_str() of a std::string");
                }
            if (c.does(CxxAct::Raw))
                for (usize i = 0; i < n; ++i)
                    if (f->ty->params[i]->kind == TypeKind::Ptr && strip(e->args()[i])->kind != ExprKind::Int)
                        return report(e->loc, 29, "'" + c.member + "' reads or writes through a raw pointer with nothing checking its bounds: use the safe:: function of that name from <safe/fd.hpp>");
        }
        if (c.does(CxxAct::SetsLoad) && !f->const_method) return report(e->loc, 28, "a factor that is infinite or no number leaves the table without buckets: call reserve");
        if (c.does(CxxAct::AsBytes))
            for (usize i = first; i < n; ++i)
                if (const Type* el = CxxTypes::element_of(CxxTypes::pointee(f->ty->params[i])); !el || !CxxTypes::is_const(el) || !any_bits(el, true))
                    return report(e->loc, 122, "bytes written here, or between the fields, could be no value of the elements: view a std::span<const T> of integers, floating-point numbers or std::byte");
        if (c.does(CxxAct::BitCast)) {
            bool ok = any_bits(c.sret ? CxxTypes::pointee(f->ty->params[0]) : f->ty->base);
            for (usize i = first; i < n; ++i) ok &= any_bits(f->ty->params[i]);
            if (!ok) report(e->loc, 84, "std::bit_cast can make a value its type does not have here: cast only between integers, std::byte, float, double and arrays of them");
            return;
        }
        const auto whole = [](const Type* t) { return CxxTypes::element_of(CxxTypes::pointee(t))->is_integer(); };
        if (c.does(CxxAct::Truncates) && !(whole(CxxTypes::result(f, c)) && whole(f->ty->params.back())))
            return report(e->loc, 28, "a floating-point count may not fit a whole number, which is undefined: convert the count yourself, once it is known to be in range");
        // Called on no object, it changes something for the whole program.
        if (c.std && c.effect == CxxEffect::Banned) return report(e->loc, f->is_static ? 46 : 28, "'" + c.cls + "::" + c.member + "' cannot be used safely: use another member");
        if (c.std && c.does(CxxAct::Binds))
            return report(e->loc, 28, "nothing follows what std::" + c.member + " copies into its result: use a lambda");
        if (c.does(CxxAct::Swaps, CxxAct::Exchanges))
            for (usize i = f->hidden; i < min(usize(f->hidden) + (c.does(CxxAct::Exchanges) ? 1 : 2), f->ty->params.size()); ++i)
                if ((!c.method || (obj && obj->is(CxxIs::Pair))) && f->ty->params[i]->kind == TypeKind::Ref && ty.repointed(f->ty->params[i]->base)) return report(e->loc, CxxTypes::repoints);
        if (c.std && !c.method && !f->cls && c.cls == "std" && c.op == CxxOp::None && !cxx_reserved(c.member) && !cxx_lib_function_listed(c.member))
            return report(e->loc, 28, "'std::" + c.member + "' is not on the list of library functions known to be safe: write a loop, or use a listed one");
        if (c.std && obj && !c.ctor && !c.dtor && c.op == CxxOp::None) {
            const String last = obj->name.substr(obj->name.rfind(':') + 1);
            if (CxxTypes::unknown_member(c, obj))
                return report(e->loc, 28, "nothing is known of what '" + c.cls + "::" + c.member + "' keeps or changes: use another member");
            if (!obj->lib && !cxx_lib_type_listed(last) && !obj->view)
                return report(e->loc, 28, "'" + obj->name + "' is not on the list of library classes known to be safe: use another class");
        }
        if (c.std && obj && c.ctor && ty.built_in_call(f) && !obj->lib && !obj->view && !obj->closure && !cxx_lib_type_listed(obj->name.substr(obj->name.rfind(':') + 1)))
            return report(e->loc, 28, "'" + obj->name + "' is not on the list of library classes known to be safe: use another class");
        if (c.std && ty.built_in_call(f) && !c.ctor && !c.dtor && !f->implicit && !f->defaulted && c.effect == CxxEffect::Unknown && !cxx_lib_function_listed(c.member) && !cxx_builtin_known(c.cls, c.member))
            return report(e->loc, 28, "--strict has no rule for '" + c.cls + "::" + c.member + "' yet: use another way to write this");
        if (c.std && c.system && ty.built_in_call(f) && raw_text(e, f, c, obj, first, n)) return;
        if (c.facts && c.facts->pre) return report(e->loc, 231, "'" + c.member + "' has a '_Pre', which nothing proves for C++: call it from a checked __unsafe wrapper");
        // The object may be of a trusted class that names this base's method in a using-declaration.
        if (!c.std && c.system && !vouched(f, c) && !(c.method && n > self && vouched(strip(e->args()[self])->ty)))
            return report(e->loc, 28, "nothing is known of what '" + c.member + "' keeps or changes: describe it with __unsafe or API notes, or do not call it");
        // What the body does with it is not seen.
        if (!c.std && c.system && c.method && !c.ctor && !c.dtor && !c.op_assign && !f->const_method && !f->is_static && obj && obj->facts)
            for (usize i = first; i < f->ty->params.size(); ++i) {
                const Type* t = f->ty->params[i];
                const bool lent = t->kind == TypeKind::Ptr || ty.borrows(CxxTypes::pointee(t));
                if (obj->view && (lent || t->kind == TypeKind::Ref)) return report(e->loc, 115, "this could point the view at the argument, which may end first: make a new view");
                if (obj->owner && lent && !(c.facts && c.facts->borrows_from(i - first + 1))) return report(e->loc, 117, "the object could keep what this argument points to: pass a value, or annotate the parameter [[clang::lifetimebound]]");
            }
        if (c.std && obj && ty.freeing_views(f->cls))
            for (usize i = first; i < n; ++i)
                if (!(i == first && iterator(f->ty->params[i])) && ty.freeing_view(f->ty->params[i]) && ty.freeing_view(e->args()[i]->ty) && (c.ctor || c.does(CxxAct::Resizes, CxxAct::Fills) || (c.does(CxxAct::Inserts) && !c.does(CxxAct::Builds) && n > first + 2)))
                    return report(e->loc, 12, "each element gets a copy of one view, and changing memory through one can free what the others point to: add the views one at a time");
        if (!c.std && !c.system && c.sret && ty.freeing_views(f->ty->params[0])) cxx_unit.unseen.push_back({e->loc, f});
        if (unique(obj) && (c.ctor || c.op_assign) && n > first)
            if (const Type* from = CxxTypes::pointee(f->ty->params[first]); unique(ty.cls(from)) && from->sd != CxxTypes::bare(f->cls)->sd)
                if (const Type* base = CxxTypes::bare(CxxTypes::element_of(f, c)); base->is_struct() && !virtual_destructor(base->sd)) return report(e->loc, 141, "deleting through this base class would skip the rest of the object: make the base's destructor virtual");
        if (obj && obj->is(CxxIs::Listing) && c.op != CxxOp::None && !c.op_assign)
            if (const Expr* o = strip(e->args()[self]); o->kind == ExprKind::AddrOf && o->a->kind == ExprKind::Var && !o->a->var->is_temp && !interner().name(o->a->var->name).starts_with("__"))
                return report(e->loc, 108, "copies of a directory iterator share one position, so a step moves them all: use a range-for loop over it");
        if (obj && obj->is(CxxIs::Shared, CxxIs::Weak) && (c.ctor || c.op_assign))
            for (usize i = first; i < n; ++i) forgets_owners(e->args()[i], CxxTypes::bare(f->cls), CxxTypes::pointee(f->ty->params[i]));
        const Type* made = CxxTypes::constructed(f, c);
        if (made && ty.is(made, CxxIs::Thread))
            for (usize i = first; i < n; ++i)
                if (const Type* pt = CxxTypes::pointee(f->ty->params[i]); (ty.borrows(pt) && !literal(e->args()[i])) || !ty.sendable(pt) || (pt->kind == TypeKind::Ptr && !literal(e->args()[i])))
                    return report(e->args()[i]->loc, 33, "the thread may outlive what this points to, or share it without a lock: give the thread its own value, or a std::shared_ptr<const T>");
        if (c.op == CxxOp::In && n > first && !CxxTypes::pointee(f->ty->params[n - 1])->is_arith())
            for (const Expr* o = e->args()[self]; o; o = o->kind == ExprKind::Call && !o->args().empty() ? o->args()[0] : o->a)
                if (o->kind == ExprKind::Var && o->var->global && ty.built_in_var(o->var)) return report(e->loc, 45, "every thread shares the settings that say how much this reads: use std::getline");
        // Waiting is what a held lock is handed on for.
        if (c.std && !c.ctor && !c.does(CxxAct::UsesOnce))
            for (usize i = first; i < n; ++i)
                if (ty.lock(f->ty->params[i])) return report(e->args()[i]->loc, CxxTypes::lock_taken);
        if (c.std && ((made && ty.erases(made)) || (obj && ty.erases(f->cls))))
            for (usize i = first; i < n; ++i)
                if (const Type* pt = f->ty->params[i]; ty.borrows(pt->kind == TypeKind::Ref ? pt->base : pt) && !literal(e->args()[i]))
                    return report(e->args()[i]->loc, 109, "nothing would know that the std::any holds something that points elsewhere: put a value in it");
        callables(e, f, c, obj, self, first, n);
        views_handed_on(e, f, c, first, n);
        if (c.std) iterators(e, f, c, first, n);
        if (obj ? obj->is(CxxIs::CoroutineHandle) : cxx_lib_traits(c.cls).any(CxxIs::CoroutineHandle)) return report(e->loc, 28, "nothing follows what a coroutine handle refers to: await the task, or use a generator");
        if (c.std && ((!c.method && !f->cls && !cxx_reserved(c.member)) || (c.op == CxxOp::Call && c.ranges))) {
            for (usize i = first; i < n; ++i) {
                const Type* pt = CxxTypes::pointee(f->ty->params[i]);
                if (c.does(CxxAct::Throws) && ty.borrows(pt))
                    return report(e->loc, 143, "the exception can outlive what this points to: put a value in it");
                const Type* own = f->ty->params[i]->kind == TypeKind::Ref ? CxxTypes::bare(CxxTypes::pointee(f->ty->params[i])) : CxxTypes::bare(f->ty->params[i]);
                if ((own->kind == TypeKind::Array || (own->kind == TypeKind::Ptr && !own->nullp && own->base->kind != TypeKind::Func)) && !literal(e->args()[i]) && !own_position(e->args()[i])
                    && !(CxxTypes::bare(own->base)->kind == TypeKind::Char && !(i + 1 < n && f->ty->params[i + 1]->is_integer()) && ty.ends_in_zero(strip(e->args()[i])))
                    && !(own->kind == TypeKind::Array && c.does(CxxAct::Moves)) && !c.does(CxxAct::Size) && !(c.does(CxxAct::Makes) && ty.is(CxxTypes::result(f, c), CxxIs::Smart)))
                    return report(e->args()[i]->loc, 30, "nothing checks the bounds of a raw pointer or C array in the library: use std::array or std::span");
            }
        }
        if ((c.ranges || (c.std && (!f->cls || (c.ctor && obj && obj->view)))) && !c.does(CxxAct::Selects, CxxAct::Moves, CxxAct::Swaps, CxxAct::Exchanges))
            for (usize i = first; i < n; ++i)
                if (const Type* pt = CxxTypes::pointee(f->ty->params[i]); pt->is_struct() && pt->sd && pt->sd->def_pos >= p.user_start_ && !ty.in_library(pt->sd) && !pt->sd->is_closure)
                    cxx_unit.ranges.push_back({e->loc, pt->sd});
        if (made && !c.ctor)
            if (const CxxClass* k = ty.cls(made))
                if (k->facts && k->facts->noted && k->borrows && n > first) return report(e->loc, 109, "the object may keep a pointer to an argument, and nothing follows it inside a library object: build it in a variable of its own");
        if (const Type* r = c.sret > 0 ? CxxTypes::pointee(f->ty->params[0]) : f->ty->base; c.op == CxxOp::Call && c.ranges && r->kind == TypeKind::Ptr && c.does(CxxAct::Finds))
            report(e->loc, 148, "this result is a raw pointer, and nothing checks it against the end: use a container whose iterators check their bounds, or an index");
        if (obj && obj->is(CxxIs::Function) && c.ctor)
            CxxTypes::each_bound(f->cls->sd, [&](const Type* result) {
                if (ty.borrows(result)) report(e->loc, 28, "nothing follows what the result of a std::function points to: return a value");
            });
    }

    // A view or pointer captured by reference: what the lambda's body points it at is not seen where it is called.
    void captured_views() {
        if (!fn->cls || !fn->cls->sd || !fn->cls->sd->is_closure) return;
        // The front end makes a coroutine's body a closure over the copies its frame keeps, returned by a second one.
        auto frame = [](const Func* g) { return std::ranges::any_of(g->params, [](const Var* v) { return v && v->name && interner().name(v->name) == "__ftl_pr"; }); };
        const Type* made = fn->ty->base;
        if (frame(fn) || (made && made->is_struct() && made->sd && made->sd->is_closure && std::ranges::any_of(made->sd->methods, frame))) return;
        for (const Field& x : fn->cls->sd->fields)
            if (x.ty->kind == TypeKind::Array) return report(fn->loc, 220, "a lambda that copies a built-in array is not checked: use std::array");
        for (const Field& x : fn->cls->sd->fields)
            if ((x.ty->kind == TypeKind::Ref || x.ty->kind == TypeKind::Ptr) && !x.ty->copy_in && interner().name(x.name) != "this" && ty.borrows(x.ty->base) && !(ty.cls(x.ty->base) && ty.cls(x.ty->base)->closure))
                return report(fn->loc, 75, "a lambda that captures a view, reference or iterator by reference could make it point at something shorter-lived: capture it by value");
    }
    // begin() and end() of a built-in array or span, which the flow walk checks as a pair.
    bool own_position(const Expr* e) {
        e = strip(e);
        if (e->kind != ExprKind::Call || !e->fn || !ty.built_in_call(e->fn)) return false;
        const CxxCallee& c = ty.callee(e->fn, e);
        return c.method && c.does(CxxAct::First, CxxAct::Last);
    }
    // The smart pointer that an object of this class has empty when no constructor written for it runs.
    Vec<const StructDef*> filling;
    const Field* left_empty(const Type* t) {
        t = CxxTypes::pointee(t);
        const CxxClass* k = ty.cls(t);
        if (!k || k->std || k->closure || std::ranges::contains(filling, t->sd) || std::ranges::any_of(t->sd->methods, [](const Func* m) { return m->is_ctor && !m->implicit && !m->defaulted; })) return nullptr;
        filling.push_back(t->sd);
        struct Done { Vec<const StructDef*>& in; ~Done() { in.pop_back(); } } done{filling};
        for (const Field& x : t->sd->fields) {
            if (k->facts && k->facts->nullable_fields.contains(x.name)) continue;
            const CxxClass* q = ty.cls(x.ty);
            const bool smart = q && q->is(CxxIs::Smart);
            usize at = x.init_pos;
            if (at && (p.toks_[at].kind == Tok::Assign || p.toks_[at].kind == Tok::LBrace)) ++at;
            const bool given = x.init ? !strip(x.init)->ty->nullp : at && p.toks_[at].kind != Tok::KwNullptr && p.toks_[at].kind != Tok::RBrace;
            if (smart && !given) return &x;
            if (!smart && !given)
                if (const Field* in = left_empty(x.ty)) return in;
        }
        return nullptr;
    }
    // Library calls that make an element without being given one: the constructor runs in the library's code, which is not checked.
    const Field* made_inside(const Expr* e, const Func* f, const CxxCallee& c) {
        const usize self = usize(max(c.sret, 0));
        const Type* made = nullptr;
        if (c.member == "__ctor_array_fwd" && !f->ty->params.empty()) return left_empty(f->ty->params[0]);
        if (!c.std) return nullptr;
        if (c.does(CxxAct::Makes)) made = CxxTypes::element_of(CxxTypes::result(f, c));
        else if (c.method && ((c.does(CxxAct::Resizes) && f->ty->params.size() == self + 2 && f->ty->params.back()->is_integer()) || c.does(CxxAct::Builds) || (c.op == CxxOp::Index && ty.is(c.on ? c.on : f->cls->sd, CxxIs::Map)))) {
            // The value type comes last, after a map's key.
            const StructDef* sd = c.on ? c.on : CxxTypes::bare(f->cls)->sd;
            const Field* x = nullptr;
            for (const Type* t : f->ty->params)
                if (left_empty(t) && t != f->ty->params[self]) return nullptr;
            CxxTypes::each_bound(sd, [&](const Type* t) { x = x ? x : left_empty(t); });
            return x;
        }
        if (!made) return nullptr;
        for (usize i = self; i < f->ty->params.size(); ++i)
            if (CxxTypes::bare(CxxTypes::pointee(f->ty->params[i])) == CxxTypes::bare(made)) return nullptr;
        return left_empty(made);
    }
    // Where the front end puts a thrown object, or a std::function's callable that is too large for its storage.
    void on_heap(const Expr* e) {
        if (e->kind != ExprKind::Cast || e->ty->kind != TypeKind::Ptr) return;
        const Expr* a = strip(e->a);
        if (a->kind == ExprKind::Add) a = strip(a->a);
        if (a->kind != ExprKind::Call || !a->fn || !a->fn->name || !cxx_reserved(interner().name(a->fn->name))) return;
        if (interner().name(a->fn->name) != "__ftl_alloc_exc") {
            if (CxxTypes::bare(e->ty->base)->is_struct()) kept_target(e->ty->base, e->loc);
        } else if (ty.borrows(e->ty->base)) report(e->loc, 83, "what is thrown borrows something, which may be destroyed before the exception is caught: throw the value itself");
    }
    // The built-in std::function has no constructor call to look at: the callable is written straight into its storage.
    void stored_callable(const Expr* e) {
        const Expr* to = strip(e->a);
        if (to->kind != ExprKind::Deref || to->a->kind != ExprKind::Cast || !CxxTypes::bare(to->ty)->is_struct() || CxxTypes::pointee(strip(to->a)->ty) == CxxTypes::bare(to->ty)) return;
        kept_target(to->ty, e->loc);
    }

    void kept_target(const Type* t, SrcLoc at) {
        const CxxClass* k = ty.cls(t);
        const Func* op = call_operator(CxxTypes::bare(t)->sd);
        if (!k || !op || k->is(CxxIs::Function)) return;
        if (k->borrows) report(at, 109, "a std::function that holds a reference, view or iterator can outlive what it points to: capture by value");
        else if (mutates_shared(op, t)) report(at, 188, "code that shares a std::function as const could change this target's state: make the call operator const, or keep the state outside");
    }
    // A string literal, or no pointer at all.
    static bool literal(const Expr* a) {
        a = strip(a);
        if (a->kind == ExprKind::AddrOf) a = strip(a->a);
        return a->kind == ExprKind::Str || (a->kind == ExprKind::Int && !a->ival);
    }
    static i64 known_length(const Expr* a) {
        if (a->kind == ExprKind::Deref) a = strip(a->a);
        const Type* t = CxxTypes::bare(a->ty);
        if (t->kind == TypeKind::Ref || (t->kind == TypeKind::Ptr && a->kind == ExprKind::Var)) t = CxxTypes::bare(t->base);
        return t->kind == TypeKind::Array ? t->count : -1;
    }
    static bool virtual_destructor(const StructDef* sd, int depth = 0) {
        return (sd->dtor && sd->dtor->is_virtual) || (depth < 16 && std::ranges::any_of(sd->bases, [&](const BaseSpec& b) { return b.ty && b.ty->sd && virtual_destructor(b.ty->sd, depth + 1); }));
    }
    // Whether a call hands its arguments on to a constructor inside the library.
    bool builds(const Func* f, const CxxCallee& c, const CxxClass* obj, usize first, usize n) {
        const auto text = [&](const Type* t) { return t && (CxxTypes::bare(t)->is_string() || ty.is(t, CxxIs::Text)); };
        if (!c.method) return c.does(CxxAct::Makes);
        if (!obj || !f->cls) return false;
        if (c.does(CxxAct::Builds) && c.does(CxxAct::Adds)) return !(n == first + 1 && text(CxxTypes::element_of(f, c)));
        Vec<const Type*> of;
        CxxTypes::each_bound(c.on ? c.on : CxxTypes::bare(f->cls)->sd, [&](const Type* t) { of.push_back(t); });
        if (c.does(CxxAct::Builds)) return c.does(CxxAct::Inserts) || !(n <= first + 2 && of.size() > 1 && text(of[1])); // try_emplace
        return (c.ctor || c.op_assign) && obj->is(CxxIs::BuildsPart) && (!obj->is(CxxIs::Inline) || obj->is(CxxIs::Tuple) || obj->borrows);
    }
    // Pointers handed to the built-in library, whose own headers would say they are not checked.
    bool raw_text(const Expr* e, const Func* f, const CxxCallee& c, const CxxClass* obj, usize first, usize n) {
        const bool text = obj && obj->is(CxxIs::Text, CxxIs::TextView);
        for (usize i = first; i < n; ++i) {
            const Type* pt = CxxTypes::bare(f->ty->params[i]);
            if (pt->kind == TypeKind::Ref) pt = CxxTypes::bare(pt->base);
            if (pt->nullp || (pt->kind != TypeKind::Ptr && pt->kind != TypeKind::Array) || (pt->kind == TypeKind::Ptr && pt->base->kind == TypeKind::Func)) continue;
            // An arena, which the object is meant to keep.
            if (const CxxClass* k = pt->kind == TypeKind::Ptr ? ty.cls(pt->base) : nullptr; k && k->is(CxxIs::Resource)) continue;
            const Expr* a = strip(e->args()[i]);
            if (a->kind == ExprKind::AddrOf) a = strip(a->a);
            // find("x", from) has a count only as its third argument.
            const usize count = c.does(CxxAct::LooksFrom) ? i + 2 : i + 1;
            const bool counted = count < n && f->ty->params[count]->is_integer();
            if (const Expr* m = counted ? strip(e->args()[count]) : nullptr; m && m->kind == ExprKind::Int && obj && obj->view && known_length(a) >= m->ival) continue;
            if (obj && a->kind != ExprKind::Int && obj->is(CxxIs::Smart)) return report(e->args()[i]->loc, 30, "nothing says that this raw pointer has no other owner, who would free it too: use std::make_unique or std::make_shared, or move the owner"), true;
            if (obj && !c.ctor && obj->is(CxxIs::Stream)) return report(e->args()[i]->loc, 30, "nothing checks how much memory there is at this raw pointer: use << with a std::string_view, or std::getline"), true;
            if (text && !counted && !c.does(CxxAct::Cuts)) continue; // the flow knows whether it ends (texts_end)
            if (text)
                return report(e->args()[i]->loc, 30, "nothing checks where the text at this raw pointer ends: use a std::string_view"), true;
            if (obj && obj->is(CxxIs::Fallible) && obj->is(CxxIs::Single) && c.op_assign) return report(e->loc, 30, "std::optional would build its value from a raw pointer nothing follows: name the type, as in std::string(\"...\")"), true;
            if (builds(f, c, obj, first, n))
                return report(e->args()[i]->loc, 32, "a pointer is handed to a constructor nothing here sees, which may keep it: build the value first"), true;
        }
        return false;
    }

    // Which container an iterator argument comes from, and whether it is its begin (b) or its end (e).
    Pair<const Var*, char> origin(const Expr* e) {
        Pair<const Var*, char> r{nullptr, '?'};
        std::function<void(const Expr*)> in = [&](const Expr* x) {
            if (!x || r.first) return;
            if (x->kind == ExprKind::Call && x->fn) {
                const CxxCallee& c = ty.callee(x->fn, x);
                const char k = c.does(CxxAct::First) ? 'b' : c.does(CxxAct::Last) ? 'e' : '?';
                if (k != '?' && x->args().size() > usize(max(c.sret, 0))) {
                    const Expr* o = strip(x->args()[usize(max(c.sret, 0))]);
                    for (;;)
                        if (o->a && (o->kind == ExprKind::AddrOf || o->kind == ExprKind::Member || o->kind == ExprKind::Deref || o->kind == ExprKind::Cast)) o = o->a;
                        else if (o->kind == ExprKind::Call && o->fn && ty.is(o->fn->cls, CxxIs::Smart) && ty.callee(o->fn, o).op == CxxOp::Arrow) o = strip(o->args()[0]);
                        else break;
                    if (o->kind == ExprKind::Var) r = {o->var, k};
                    return;
                }
            }
            in(x->a), in(x->b);
        };
        in(e);
        return r;
    }
    void iterators(const Expr* e, const Func* f, const CxxCallee& c, usize first, usize n) {
        auto iter = [&](usize i) { return iterator(f->ty->params[i]); };
        // As std::ranges::advance(it, bound) can: 'it' is changed, and the call has another position to give it.
        if ((c.op == CxxOp::Call || (c.op == CxxOp::None && !c.method)) && !c.does(CxxAct::Swaps) && n > first + 1 && iter(first) && f->ty->params[first]->kind == TypeKind::Ref && !f->ty->params[first]->rref && !f->ty->params[first]->copy_in && ty.param_writes(f, first))
            for (usize i = first + 1; i < n; ++i)
                if (iter(i)) return report(e->args()[first]->loc, 34, "this iterator could be left in another container, which may die first: advance it by a number, or assign the bound to it");
        if (c.op != CxxOp::None || c.does(CxxAct::Walks, CxxAct::SwapsAt, CxxAct::Wraps, CxxAct::AppendsTo, CxxAct::Moves)) return;
        const bool followed = ty.built_in_call(f); // the flow knows which container each is of
        for (usize i = first; i < n; ++i) {
            if (!iter(i)) continue;
            if (builds(f, c, ty.cls(f->cls ? CxxTypes::bare(f->cls) : f->ty->base), first, n))
                return report(e->args()[i]->loc, 32, "an iterator is handed to a constructor nothing here sees, which may keep it: build the value first");
            if (followed) continue;
            const auto x = origin(e->args()[i]);
            if (i + 1 < n && iter(i + 1)) {
                const auto y = origin(e->args()[i + 1]);
                // A position between the two, as std::rotate takes.
                const auto z = i + 2 < n && iter(i + 2) ? origin(e->args()[i + 2]) : Pair<const Var*, char>{nullptr, '?'};
                const bool middle = y.second == 'b' && z.second == 'e' && x.first && x.first == y.first && y.first == z.first;
                if ((x.second == 'b' && y.second == 'e' && x.first != y.first) || x.second == 'e' || (x.second == 'b' && y.second == 'b' && !c.method && !middle))
                    return report(e->loc, 132, "nothing checks that these two iterators are the start and end of one container: pass the whole container");
                if (x.second == 'b' && y.second == 'e') ++i;
                continue;
            }
            if (x.second == 'b' && i >= first + 2 && iter(i - 2) && origin(e->args()[i - 2]) == x) continue; // written over the range it was read from
            if (!c.method && !c.ctor && x.second == 'b') return report(e->args()[i]->loc, 140, "nothing checks that the container this iterator starts in is long enough: use std::back_inserter, or a loop");
        }
    }

    // A container variable or a parameter, given as a span: the flow walk follows a container of views only through its own variable.
    bool named_views(const Expr* e) {
        while (e->kind == ExprKind::Cast && e->a) e = e->a;
        if (e->kind != ExprKind::Comma) return false;
        const Expr* made = strip(e->a);
        const Expr* from = made->kind == ExprKind::Assign ? made->b : made->kind == ExprKind::Call && made->fn && ty.callee(made->fn, made).ctor && made->args().size() == 2 ? made->args()[1] : nullptr;
        if (!from) return false;
        while ((from->kind == ExprKind::Cast || from->kind == ExprKind::AddrOf || from->kind == ExprKind::Deref) && from->a) from = from->a;
        if (from->kind != ExprKind::Var || from->var->is_temp) return false;
        if (std::ranges::contains(fn->params, from->var)) return true;
        const CxxClass* k = ty.cls(from->var->ty);
        return from->var->ty->kind != TypeKind::Ref && k && k->owner;
    }
    void views_handed_on(const Expr* e, const Func* f, const CxxCallee& c, usize first, usize n) {
        if (c.std || c.system) return;
        for (usize i = first; i < n; ++i) {
            const Type* t = f->ty->params[i];
            if (t->kind == TypeKind::Ref && !t->copy_in) continue;
            t = CxxTypes::pointee(t);
            const CxxClass* k = ty.cls(t);
            if (!k || !k->is(CxxIs::Span, CxxIs::Iterator)) continue;
            const Type* of = CxxTypes::element_of(t);
            // std::reverse_iterator and the like are made from an iterator or a pointer.
            for (int d = 0; d < 8; ++d)
                if (ty.is(of, CxxIs::Iterator)) of = CxxTypes::element_of(of);
                else if (of->kind == TypeKind::Ptr) of = of->base;
            if (of && !CxxTypes::is_const(of) && ty.borrows(of) && k->writes && !named_views(e->args()[i]))
                report(e->args()[i]->loc, 118, "the function could store a view in the container this refers to, where nothing here would see it: pass the container variable itself, or a span of const");
        }
    }

    void callables(const Expr* e, const Func* f, const CxxCallee& c, const CxxClass* obj, usize self, usize first, usize n) {
        const bool wraps = obj && obj->is(CxxIs::Function) && (c.ctor || c.op_assign);
        for (usize i = first; i < n; ++i) {
            const Type* pt = CxxTypes::pointee(f->ty->params[i]);
            const CxxClass* k = ty.cls(pt);
            // The last owner, wherever it is, runs the deleter, and no owner's type names it.
            if (obj && obj->is(CxxIs::Shared) && i > first && k && k->borrows && (c.ctor || c.does(CxxAct::Resets)))
                return report(e->args()[i]->loc, 109, "a std::shared_ptr's deleter or allocator that holds a reference, view or iterator can outlive what it points to: hold values");
            const StructDef* sd = closure(e->args()[i], f->ty->params[i]);
            const Func* op = pt->is_struct() && pt->sd ? call_operator(pt->sd) : nullptr;
            const SrcLoc at = e->args()[i]->loc;
            if (wraps && k && !k->is(CxxIs::Function)) {
                if (k->borrows) report(at, 109, "a std::function that holds a reference, view or iterator can outlive what it points to: capture by value");
                else if (op && mutates_shared(op, pt))
                    report(at, 188, "code that shares a std::function as const could change this target's state: make the call operator const, or keep the state outside");
                continue;
            }
            const Func* maker = ty.called(e->args()[i], f->ty->params[i]);
            const bool folds = c.does(CxxAct::Folds) || (c.does(CxxAct::StoresResult) && n > first + 2 && !(maker && maker->ty->params.size() == maker->hidden));
            const auto through_pointer = [&](const Type* sig, SrcLoc at) {
                if (folds && ty.borrows(sig->base) && ty.cls(CxxTypes::pointee(sig->base))) report(at, 136, "the library stores this result over an argument it may refer to: return by value");
                if (sig->params.size() >= 2 && !c.does(CxxAct::Each) && std::ranges::any_of(sig->params, [&](const Type* q) { return ty.type_writes(q); }))
                    report(at, 31, "std::" + c.member + " may call this with one element as both arguments, and it can write through one of them: take const references");
            };
            const Expr* plain = strip(e->args()[i]);
            if (plain->kind == ExprKind::AddrOf) plain = strip(plain->a);
            if (c.std && folds && plain->kind == ExprKind::FuncRef && ty.borrows(plain->fn->ty->base) && ty.cls(CxxTypes::pointee(plain->fn->ty->base)))
                report(at, 136, "the library stores this result over an argument it may refer to: return by value");
            if (const Type* sig = pt->kind == TypeKind::Ptr ? CxxTypes::bare(pt->base) : pt; c.std && !c.ctor && !c.method && !sd && sig->kind == TypeKind::Func) {
                through_pointer(sig, at);
                continue;
            }
            if (!sd && (!c.std || (k && k->std))) continue;
            op = ty.called(e->args()[i], f->ty->params[i]);
            // One that is called through the function pointer it converts to.
            if (pt->is_struct() && pt->sd && !pt->sd->is_closure)
                for (const Func* m : pt->sd->methods)
                    if (const Type* p = CxxTypes::bare(m->ty->base); interner().name(m->method).starts_with("operator ") && p->kind == TypeKind::Ptr && p->base->kind == TypeKind::Func) through_pointer(p->base, at);
            if (!op) continue;
            if (!c.std && !c.system && !c.unsafe && k && k->closure && k->borrows && !(c.method && obj && obj->closure))
                report(at, 215, "a lambda that captures by reference may be kept past the end of this function: capture by value, or loop here");
            if (c.std && !c.unsafe && sd && k && k->closure && k->borrows && !c.does(CxxAct::UsesOnce))
                report(at, 215, "std::" + c.member + " may keep this lambda, and nothing follows what it refers to: capture by value, or write a loop");
            if (!c.std || !op || c.ctor || c.method) continue;
            if (sd && mutates(op) && k && k->borrows)
                for (const Field& x : sd->fields)
                    if (!c.does(CxxAct::Each) || (op->ty->params.size() > op->hidden && (op->ty->params[op->hidden]->copy_in || ty.param_writes(op, op->hidden))))
                    if (x.ty->kind == TypeKind::Struct && ty.borrows(x.ty))
                        report(at, 137, "a mutable lambda could keep a view of one element until the next call, when it is gone: keep an index");
            const Type* r = op->ty->base;
            if (folds && ty.borrows(r) && ty.cls(CxxTypes::pointee(r)))
                report(at, 136, "the library stores this result over an argument it may refer to: return by value");
            const usize at0 = op->hidden, count = op->ty->params.size();
            if (count >= at0 + 2 && !c.does(CxxAct::Each))
                for (usize j = at0; j < count; ++j)
                    if (ty.param_writes(op, j))
                        report(at, 31, "std::" + c.member + " may call this with one element as both arguments, and it can write through one of them: take const references");
        }
        (void)self;
    }

    static const Expr* find_call(const Stmt* s, StringView prefix) {
        if (!s) return nullptr;
        const Expr* found = nullptr;
        std::function<void(const Expr*)> in = [&](const Expr* e) {
            if (!e || found) return;
            if (e->kind == ExprKind::Call && e->fn && interner().name(e->fn->name).starts_with(prefix)) return void(found = e);
            in(e->a), in(e->b), in(e->third());
            for (const Expr* x : e->args()) in(x);
        };
        in(s->expr);
        for (const Stmt* x : s->list())
            if (!found) found = find_call(x, prefix);
        return found;
    }
    bool written_here(const Type* t) {
        t = CxxTypes::pointee(t);
        return t->is_struct() && t->sd && std::ranges::any_of(t->sd->methods, [](const Func* m) { return cxx_unit.sites.contains(CxxUnit::key(m->loc)) && !m->implicit && !diag_line_in_system_header(m->loc.line); });
    }
    // A coroutine runs on after its caller got the task back.
    void coroutine(const Stmt* body) {
        for (const Var* v : fn->params)
            if (v && v->name && interner().name(v->name) == "__ftl_pr" && written_here(v->ty))
                return report(fn->loc, 70, "the promise type decides when the coroutine's frame is freed: use safe::task or safe::generator, not a promise of your own");
        if (!find_call(body, "__ftl_co_run")) return;
        const Type* rt = CxxTypes::bare(fn->ty->base);
        const CxxClass* k = ty.cls(rt);
        const bool task = k && k->is(CxxIs::Task);
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        if (rt->is_struct() && rt->sd)
            for (auto& [n, a] : rt->sd->bindings)
                if (a.ty && ty.borrows(a.ty)) report(fn->loc, 222, "what this coroutine hands out could point into its own frame: hand out values");
        const CxxClass* in = fn->cls ? ty.cls(CxxTypes::bare(fn->cls)) : nullptr;
        if (in && in->closure) {
            if (!fn->cls->sd->fields.empty())
                report(fn->loc, 72, "the captures live in the lambda, which may be gone when the coroutine goes on: pass them as parameters");
        } else if (in && !fn->is_static && !fn->is_ctor) {
            if (!fn->const_method && !(in->facts && in->facts->shareable))
                report(fn->loc, 223, "the coroutine could change this object later, while its caller has a reference into it: make it const, or a function that takes the object by value");
            else if (task && !ty.sendable(fn->cls))
                report(fn->loc, 223, "the task may run on another thread, which would share this object's members without a lock: take the object by value");
        }
        for (usize i = fn->hidden; i < fn->ty->params.size(); ++i) {
            const Type* t = fn->ty->params[i];
            const SrcLoc at = ty.param_loc(fn, facts, i - fn->hidden);
            if (ty.borrows(t) && ty.param_writes(fn, i) && !(t->kind == TypeKind::Ref && ty.cls(t->base) && ty.cls(t->base)->facts && ty.cls(t->base)->facts->shareable))
                report(at, 223, "the coroutine could write through this later, while its caller has a reference to the same object: take it by value or by const reference");
            else if (task && !ty.sendable(t))
                report(at, 223, "the task may run on another thread, which would share this without a lock: take it by value");
        }
    }

    static constexpr CxxSays letter_text = {88, "writing through [] of a std::string could overwrite the zero that ends its text: use at(), front() or back()"};
    static bool letter(const Expr* e) {
        while (e && e->kind == ExprKind::Cast && e->a) e = e->a;
        if (e && e->kind == ExprKind::AddrOf) e = e->a;
        if (e && e->kind == ExprKind::Deref) return cxx_unit.letters.contains(e->a);
        return e && cxx_unit.letters.contains(e);
    }
    // s[s.size()] is the zero after the text. Anything but reading s[i] on the spot could change it.
    void letters(const Expr* e) {
        if (cxx_unit.letters.empty()) return;
        const auto bad = [&] { report(e->loc, letter_text); };
        if (e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc) {
            if (letter(e->a)) bad();
        }
        if (e->kind == ExprKind::AddrOf) {
            if (e->a->kind == ExprKind::Deref && cxx_unit.letters.contains(e->a->a)) bad();
        } else if (e->kind != ExprKind::Deref) {
            for (const Expr* x : {e->a, e->b, e->third()})
                if (x && cxx_unit.letters.contains(x)) bad();
            for (const Expr* x : e->args())
                if (cxx_unit.letters.contains(x)) bad();
        }
    }
    void own_field(const Expr* e) {
        const CxxClass* in = nullptr;
        const StructDef* sd = CxxTypes::pointee(e->a->ty)->sd;
        const Field* f = sd ? ty.field_at(sd, u32(e->ival), &in) : nullptr;
        if (!f || in->std || in->closure) return;
        // The values written at the fields, which a constructor or a declaration sets, are not written here.
        const usize at = cxx_token(p.toks_, p.user_start_, e->loc);
        if (std::ranges::none_of(std::span(p.toks_).subspan(at, 2), [](const Token& t) { return t.kind == Tok::Dot || t.kind == Tok::Arrow; }) && !(p.toks_[at].kind == Tok::Ident && p.toks_[at].sym == f->name)) return;
        if (in->facts && in->facts->owner && !written_in(declares(sd, u32(e->ival)))) report(e->loc, 94, "the class's __unsafe methods rely on what its own methods keep true of this field: use a method of the class");
        else if (const int code = ty.raw_field(*in, *f)) report(e->loc, code, "only the class's __unsafe code keeps this field valid: use it in a method annotated __unsafe, or keep a value or an index in it");
    }
    void expr(const Expr* e) {
        if (!e) return;
        letters(e);
        switch (e->kind) {
            case ExprKind::Call:
                if (e->fn) call(e);
                break;
            case ExprKind::Var:
                //@names-reported (compared)
                if (e->var->global && ty.built_in_var(e->var) && cxx_one_of(interner().name(e->var->name), {"cout", "cerr", "clog", "wcout", "wcerr", "wclog"}))
                    report(e->loc, 46, "every thread shares this stream's formatting state unlocked: use std::println");
                //@end
                else if (const Type* t = CxxTypes::pointee(e->var->ty); e->var->global && !ty.built_in_var(e->var) && diag_line_in_system_header(e->var->loc.line)
                    && (ty.borrows(e->var->ty->kind == TypeKind::Ptr && !CxxTypes::constant_text(e->var) ? e->var->ty : t) || t->kind == TypeKind::Ptr || !(e->var->is_const || CxxTypes::is_const(t) || (e->var->cv & Var::obj_const))))
                    report(e->loc, 47, "every thread shares this variable of a library, and nothing follows what refers to it: call a function that returns the value");
                break;
            case ExprKind::Member:
                own_field(e);
                // The borrow in 'm.insert(k).first' is in a class that could not be a variable either.
                if (const Expr* o = strip(e->a); o->kind == ExprKind::Var && o->var->is_temp && ty.borrows(e->ty) && !ty.followed(o->ty)) report(e->loc, CxxTypes::not_followed);
                break;
            case ExprKind::Assign:
                stored_callable(e);
                if (CxxTypes::is_main(fn) && e->a->kind == ExprKind::Deref && e->a->ty->kind == TypeKind::Ptr)
                    report(e->loc, 57, "argv's strings are raw memory that is read for the whole program: read argv[i] into a std::string and change that");
                break;
            case ExprKind::Div: case ExprKind::Rem:
                if (e->b->kind == ExprKind::Int && !e->b->ival && e->ty->is_integer()) report(e->loc, 226, "division by zero is undefined: check the divisor first");
                break;
            case ExprKind::Shl: case ExprKind::Shr:
                if (e->b->kind == ExprKind::Int && (e->b->ival < 0 || e->b->ival >= i64(e->ty->size) * 8))
                    report(e->loc, 226, "shifting by the width of the type or more is undefined: shift by less, or widen the value first");
                break;
            case ExprKind::Deref:
                if (const Expr* z = strip(e->a); z->kind == ExprKind::Add && CxxTypes::bare(e->ty)->kind == TypeKind::Bool && z->a)
                    if (const Expr* v = strip(z->a); v->kind == ExprKind::Member && CxxTypes::bare(v->a->ty)->is_vector() && !(v->a->kind == ExprKind::Var && v->a->var->is_temp))
                        report(e->loc, 26, "an element of std::vector<bool> is a reference to a bit, which nothing follows: use std::vector<char>");
                if (const Expr* z = strip(e->a); z->kind == ExprKind::Int && !z->ival) report(e->loc, 216, "this reads through a null pointer: refer to an object");
                else if (z->kind == ExprKind::Call && z->fn && z->fn->ty->base->kind == TypeKind::Ptr)
                    if (const CxxCallee& c = ty.callee(z->fn); !c.std && c.system && c.method && vouched(z->fn->cls))
                        report(z->loc, 123, "the pointer '" + c.member + "' returns may point one past the last element: use a method that returns a reference, or an index");
                break;
            case ExprKind::Cast:
                on_heap(e);
                if (e->a && e->a->kind == ExprKind::Float && e->ty->is_integer() && e->ty->kind != TypeKind::Bool && !(std::abs(e->a->fval) < std::ldexp(1.0, int(e->ty->size) * 8 - !e->ty->is_unsigned())))
                    report(e->loc, 226, "this value does not fit the integer type, which is undefined: use a value in range");
                break;
            default: break;
        }
        expr(e->a), expr(e->b), expr(e->third());
        for (const Expr* x : e->args()) expr(x);
        stmt(e->body_stmt());
    }
    void stmt(const Stmt* s) {
        if (!s) return;
        if (cxx_unit.sites.contains(CxxUnit::key(s->loc))) now = s->loc;
        if (s->kind == StmtKind::For && s->init) {
            const Expr* b = nullptr;
            std::function<void(const Expr*)> in = [&](const Expr* x) {
                if (!x || b) return;
                if (x->kind == ExprKind::Call && x->fn && x->fn->cls && !x->args().empty() && (ty.callee(x->fn).member == cxx_range_begin || ty.callee(x->fn).member == cxx_range_end) && !diag_line_in_system_header(x->fn->loc.line)) return void(b = x);
                in(x->a), in(x->b);
                for (const Expr* y : x->args()) in(y);
            };
            std::function<void(const Stmt*)> each = [&](const Stmt* x) {
                if (!x) return;
                in(x->expr);
                for (const Stmt* y : x->list()) each(y);
            };
            each(s->init);
            // An iterator that checks its own bounds stops a loop that runs from one container into another.
            if (const Type* it = b ? CxxTypes::result(b->fn, ty.callee(b->fn)) : nullptr; it && (it->kind == TypeKind::Ptr || ty.is(it, CxxIs::Unchecked) || !it->is_struct()))
                cxx_unit.ranges.push_back({b->loc, CxxTypes::bare(b->fn->cls)->sd});
        }
        if (s->expr && cxx_unit.letters.contains(s->expr)) report(s->expr->loc, letter_text);
        alone = s->kind == StmtKind::Expr ? s->expr : nullptr;
        expr(s->expr), expr(s->step_expr());
        stmt(s->init), stmt(s->body), stmt(s->else_stmt());
        for (const Stmt* x : s->list()) stmt(x);
    }
    // Whether the body hands parameter i on with std::forward or std::move.
    // The parser names the elements of 'T &&...v' v#0, v#1 and so on.
    static bool in_pack(const Var* v) { return v->name && interner().name(v->name).find('#') != StringView::npos; }
    bool passes_on(const Stmt* body, usize i) {
        const Var* v = i < fn->params.size() ? fn->params[i] : nullptr;
        if (v && in_pack(v)) return true; // it is there to be passed on
        bool found = false;
        std::function<void(const Expr*)> in = [&](const Expr* x) {
            if (!x || found) return;
            if (x->kind == ExprKind::Call && x->fn && x->args().size() == 1 && ty.callee(x->fn).does(CxxAct::Moves) && strip(x->args()[0])->kind == ExprKind::Var
                && strip(x->args()[0])->var == v)
                found = true;
            if (x->kind == ExprKind::Var && x->var == v && CxxTypes::moved_here(x)) found = true;
            // std::forward<T>(v) as an argument is 'v' given to a T&&.
            if (x->kind == ExprKind::Call && x->fn)
                for (usize j = 0; j < min(x->args().size(), x->fn->ty->params.size()); ++j)
                    if (const Type* to = x->fn->ty->params[j]; to->kind == TypeKind::Ref && to->rref && !to->copy_in && strip(x->args()[j])->kind == ExprKind::Var && strip(x->args()[j])->var == v) found = true;
            in(x->a), in(x->b);
            for (const Expr* y : x->args()) in(y);
        };
        std::function<void(const Stmt*)> each = [&](const Stmt* s) {
            if (!s) return;
            in(s->expr), each(s->init), each(s->body), each(s->else_stmt());
            for (const Stmt* x : s->list()) each(x);
        };
        each(body);
        return found || !v;
    }
    // What callers are checked against holds for an __unsafe function too.
    void unsafe_signature() {
        lends_copies();
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        const Type* r = ty.callee(fn).sret > 0 ? fn->ty->params[0]->base : fn->ty->base;
        const CxxClass* in = fn->cls ? ty.cls(CxxTypes::bare(fn->cls)) : nullptr;
        if ((in && in->unsafe) || !facts) return;
        const CxxClass* k = ty.cls(r);
        if (fn->is_ctor) {
            if (in && in->view && !in->std && !in->closure) say(fn->loc, 205, "this constructor says what the view borrows, so it has to be checked: remove __unsafe from it");
            return;
        }
        if (!(r->kind == TypeKind::Ref || (r->kind == TypeKind::Ptr && r->base->kind != TypeKind::Func) || (k && k->view)) || facts->bound || !facts->binds.empty() || ty.callee(fn).op_assign)
            return;
        bool scalars = !fn->cls || fn->is_static;
        for (usize i = fn->hidden; i < fn->ty->params.size(); ++i) scalars &= fn->ty->params[i]->is_arith();
        if (scalars && r->kind != TypeKind::Struct && CxxTypes::is_const(r->base)) return;
        say(fn->loc, 23, "this returns a borrow and callers go by its declaration, which does not say of what: annotate the parameter it comes from (or this) [[clang::lifetimebound]]");
    }
    // Callers went by the first declaration, so what only the definition says comes too late.
    void said_later(const Stmt* body) {
        const usize open = cxx_token(p.toks_, p.user_start_, body->loc);
        if (!open || (fn->cls && fn->cls->sd->is_closure)) return;
        const CxxFnFacts *first = cxx_unit.fn(fn->loc), *last = cxx_unit.fn(body->loc);
        const u64 end = CxxUnit::key(p.toks_[p.closer(open)].loc());
        const auto unsafe = std::ranges::find_if(cxx_unit.unsafe, [&](auto& x) { return x.second == end; });
        if (unsafe != cxx_unit.unsafe.end() && !(first && first->unsafe))
            say({u32(unsafe->first >> 32), u32(unsafe->first)}, 160, "callers were checked against a declaration without __unsafe: write it on the first declaration");
        for (usize i = 1; last && last != first && i <= last->params.size(); ++i)
            if (last->borrows_from(i) && !(first && first->borrows_from(i)))
                say(last->param_locs[i - 1], 162, "callers went by an earlier declaration, which does not say that the result borrows from this: write the same [[clang::lifetimebound]] on every declaration");
    }
    // As report, inside __unsafe too.
    void say(SrcLoc at, int code, const String& text) {
        if (cxx_unit.sites.contains(CxxUnit::key(at)) && !diag_line_in_system_header(at.line) && reported.insert(at.line).second) cxx_error(at, code, text);
    }
    // A parameter that borrows, whose default is an object made for the call.
    void default_arguments() {
        for (usize k = 0; k < min(fn->defaults.size(), fn->ty->params.size() - usize(fn->hidden)); ++k) {
            const Type* to = fn->ty->params[k + usize(fn->hidden)];
            if (!fn->defaults[k] || to->copy_in || !ty.borrows(to)) continue;
            const Expr* d = strip(p.default_arg(const_cast<Func*>(fn), fn->defaults[k], fn->loc));
            bool made = to->kind == TypeKind::Ref && (!d->is_lvalue() || d->kind == ExprKind::Str || CxxTypes::pointee(d->ty)->is_struct() != CxxTypes::pointee(to)->is_struct());
            CxxFlow::cxx_each(d, [&](const Expr* x) { made |= x->kind == ExprKind::Var && x->var->is_temp && ty.owns(x->ty); });
            if (made) report(ty.param_loc(fn, cxx_unit.fn(fn->loc), k), 179, "this default is a temporary, which is gone when the call returns while the result may refer to it: write an overload without the parameter");
        }
    }
    void declaration() {
        const StringView n = interner().name(fn->method ? fn->method : fn->name);
        const usize params = fn->ty->params.size() - fn->hidden;
        const Type* r = ty.callee(fn).sret > 0 ? fn->ty->params[0]->base : fn->ty->base;
        const Type* last = params ? fn->ty->params.back() : nullptr;
        if (fn->ty->variadic) report(fn->loc, 173, "nothing checks the type or number of a C variadic function's arguments: use a variadic template");
        if (fn->cls && ty.callee(fn).op_assign && params == 1 && last->kind == TypeKind::Ref && CxxTypes::pointee(last) == CxxTypes::bare(fn->cls))
            report(fn->loc, 18, "the library assigns objects to themselves, which this may not handle: write = default and let each member assign itself");
        if (fn->cls && fn->method == S_dtor && fn->noexcept_false) report(fn->loc, 17, "a destructor that throws leaves a container holding a destroyed element: report the error another way");
        if (fn->cls && n.starts_with("operator ") && !n.starts_with("operator new") && !n.starts_with("operator delete") && !n.starts_with("operator \"") && !n.starts_with("operator co_await")
            && ty.borrows(r))
            report(fn->loc, 175, "the borrow checks do not see implicit conversions: write a named method that returns this view");
        for (usize i = usize(fn->hidden); i < fn->ty->params.size(); ++i)
            if (const String bad = ty.unlisted(fn->ty->params[i]); !bad.empty()) report(ty.param_loc(fn, cxx_unit.fn(fn->loc), i - usize(fn->hidden)), 28, "'" + bad + "' is not on the list of library classes known to be safe: use another class");
        for (usize i = usize(fn->hidden); i < fn->ty->params.size(); ++i)
            if (!ty.followed(fn->ty->params[i])) report(ty.param_loc(fn, cxx_unit.fn(fn->loc), i - usize(fn->hidden)), 177, CxxTypes::not_followed.text);
        default_arguments();
        if (!ty.followed(r)) report(fn->loc, 180, CxxTypes::not_followed.text);
        if (const CxxClass* q = ty.cls(r); q && q->closure && q->borrows && r->kind != TypeKind::Ref && !CxxFlow::coroutine_body(CxxTypes::pointee(r))) report(fn->loc, 215, "this returns a lambda that refers to something, which may be gone when the lambda runs: capture by value");
        if (r->kind == TypeKind::Ref && !r->rref && !CxxTypes::is_const(r->base) && !(r->pcv & 1) && !r->const_pointee && !ty.callee(fn).op_assign && ty.callee(fn).op != CxxOp::Step) {
            const Type* to = CxxTypes::pointee(r);
            const CxxClass* q = ty.cls(to);
            if (to->kind == TypeKind::Ptr ? to->base->kind != TypeKind::Func : q && q->view) report(fn->loc, 178, "through this result a caller could make the view point at something shorter-lived: return the view itself");
        }
        const CxxClass* k = ty.cls(CxxTypes::pointee(r));
        if (k && k->is(CxxIs::Inserter, CxxIs::StreamIterator))
            report(fn->loc, 172, "this iterator keeps a reference to its container, which nothing follows out of the function: use it where it is made, or return the container");
        const CxxActs does = cxx_lib_acts(ty.callee(fn).member);
        bool alias = does.any(CxxAct::SwapsAt);
        if (does.any(CxxAct::Swaps) && params + (fn->cls && !fn->is_static) == 2) {
            const Type* x = fn->cls && !fn->is_static ? fn->cls : fn->ty->params[usize(fn->hidden)];
            alias = CxxTypes::pointee(x) == CxxTypes::pointee(last) || last->kind != TypeKind::Ref || CxxTypes::is_const(last->base);
        }
        if (alias) report(fn->loc, 170, "the library calls this with an object and itself, which it may not handle: use the standard one, which moves member by member");
    }
    // A shared_ptr made from one of another type: what threads may do is judged by its own type, so that has to say as much.
    void forgets_owners(const Expr* e, const Type* to, const Type* from) {
        if (!ty.is(from, CxxIs::Shared, CxxIs::Weak) || from->sd == to->sd) return;
        const Type *given = CxxTypes::element_of(from), *kept = CxxTypes::element_of(to);
        const Expr* x = e;
        while (x->a && (x->kind == ExprKind::Cast || x->kind == ExprKind::AddrOf || x->kind == ExprKind::Comma)) x = x->a; // what makes a temporary comes first
        const bool fresh = x->kind == ExprKind::Call && x->fn && ty.callee(x->fn, x).does(CxxAct::Makes);
        if (CxxTypes::is_const(kept) && !CxxTypes::is_const(given) && !fresh)
            report(e->loc, 112, "an owner that may change the object is left, and a thread given this one would read while it does: make it from std::make_shared directly");
        else if (CxxTypes::bare(kept)->sd != CxxTypes::bare(given)->sd && !ty.may_be_derived(kept) && !ty.sendable(given) && ty.sendable(kept))
            report(e->loc, 33, "this type hides what the object shares with this thread: keep the derived type");
    }
    void lends_copies() {
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        for (usize i = fn->hidden; facts && i < fn->ty->params.size(); ++i)
            if (const Type* t = fn->ty->params[i]; facts->bound >> min(i - fn->hidden + 1, usize(63)) & 1 && (t->kind != TypeKind::Ref || t->copy_in) && !ty.borrows(t))
                say(ty.param_loc(fn, facts, i - fn->hidden), 161, "this parameter is a copy, which is gone when the function returns: take a reference");
    }
    void signature(const Stmt* body, SrcLoc end, bool falls) {
        declaration();
        lends_copies();
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        const Type* r = fn->ty->base;
        const String n = String(interner().name(fn->name));
        bool coroutine = false;
        for (const Var* v : fn->params) coroutine |= v && interner().name(v->name) == "__ftl_pr";
        if (coroutine) return;
        if ((fn->attrs & FnAttr::NoReturn) && falls) report(end, 227, "this function says it never returns and can: call a function that never returns on every path");
        else if (r->kind != TypeKind::Void && !fn->is_ctor && !CxxTypes::is_main(fn) && falls && !fn->body_errors)
            report(end, 227, "this function can reach its end without returning a value: return a value on every path");
        // Library code compares objects it may hold as const, or compare with themselves.
        if (const CxxOp op = ty.callee(fn).op; op == CxxOp::Equal || op == CxxOp::Unequal || op == CxxOp::Order) {
            bool writes = fn->cls && !fn->is_static && !fn->const_method;
            for (usize i = fn->hidden; i < fn->ty->params.size(); ++i) writes |= fn->ty->params[i]->kind == TypeKind::Ref && !fn->ty->params[i]->copy_in && ty.param_writes(fn, i);
            if (writes) report(fn->loc, 171, "the library may compare an object with itself while others read it, and this operator can write: make it const and take const references");
        }
        for (usize i = fn->hidden; facts && i < fn->ty->params.size(); ++i)
            if (const Type* pt = fn->ty->params[i]; (pt->kind == TypeKind::Struct || pt->copy_in) && !(ty.cls(CxxTypes::pointee(pt)) && ty.cls(CxxTypes::pointee(pt))->view)
                && std::ranges::any_of(facts->stores, [&](auto& x) { return i - fn->hidden < facts->params.size() && x.second == facts->params[i - fn->hidden]; }))
                report(ty.param_loc(fn, facts, i - fn->hidden), 176, "this parameter is a copy the caller never sees, so nothing is stored for the caller: take it by reference");
        for (usize i = fn->hidden; i < fn->ty->params.size(); ++i) {
            const Type* pt = fn->ty->params[i];
            // What it may be pointed at is written.
            if (facts && std::ranges::any_of(facts->stores, [&](auto& x) { return i - fn->hidden < facts->params.size() && x.second == facts->params[i - fn->hidden]; })) continue;
            if (pt->kind != TypeKind::Ref || pt->copy_in || !ty.param_writes(fn, i)) continue;
            const Type* t = CxxTypes::pointee(pt);
            const CxxClass* k = ty.cls(t);
            if (!((t->kind == TypeKind::Ptr && t->base->kind != TypeKind::Func) || ty.borrows(t)) || (k && (k->closure || k->unsafe || k->name.starts_with("std::pmr::")))) continue;
            // A span or string_view, or a container of them, checks its bounds however it is changed, and the body is checked for what it stores.
            auto checked = [&](const Type* v) { return ty.is(v, CxxIs::Span, CxxIs::TextView); };
            if (!pt->rref && (checked(t) || (k && k->std && k->owner && checked(CxxTypes::element_of(t))))) continue;
            if (pt->rref && fn->inst_of && !passes_on(body, i)) continue;
            report(ty.param_loc(fn, facts, i - fn->hidden), 22,
                   "through this parameter the function could make the caller's view point at something shorter-lived: return the new view");
        }
    }
};

// ---- Globals, statics and classes, once the unit is parsed

// Whether its value is fixed at compile time and points only at others like it.
static bool cxx_const_table(const Var* v, int depth = 0) {
    if (depth > 8 || !v->global || v->tls || v->undefined || !(v->is_const || CxxTypes::is_const(v->ty) || (v->cv & Var::obj_const) || (v->ty->kind == TypeKind::Array && CxxTypes::is_const(v->ty->base)))) return false;
    if (v->ty->kind == TypeKind::Ref) return false;
    return std::ranges::all_of(v->relocs(), [&](const Var::Reloc& r) { return !r.target || (r.addend == 0 && cxx_const_table(r.target, depth + 1)); });
}

// The library view at this offset of a static's value.
static const Type* cxx_view_at(CxxTypes& ty, const Type* t, u32 at) {
    t = CxxTypes::bare(t);
    if (t->kind == TypeKind::Array) return cxx_view_at(ty, t->base, at % max(u32(CxxTypes::bare(t->base)->size), u32(1)));
    if (ty.is(t, CxxIs::Counted, CxxIs::TextView)) return at ? nullptr : t;
    if (t->is_struct() && t->sd)
        for (const Field& f : t->sd->fields)
            if (f.ty && at >= f.offset && at < f.offset + f.ty->size) return cxx_view_at(ty, f.ty, at - f.offset);
    return nullptr;
}
// Whether a view in a static, made when compiling, says that it is longer than what it points into.
static bool cxx_overlong(CxxTypes& ty, const Var* v, const Vec<String>& strings) {
    return std::ranges::any_of(v->relocs(), [&](const Var::Reloc& r) {
        const Type* t = cxx_view_at(ty, v->ty, r.offset);
        const i64 there = r.string_index >= 0 ? i64(strings[usize(r.string_index)].size()) : r.target ? i64(r.target->ty->size) : 0;
        i64 n = 0;
        if (!t || usize(r.offset) + 16 > v->data().size()) return false;
        std::memcpy(&n, v->data().data() + r.offset + 8, sizeof n);
        return n * i64(max(ty.element_of(t)->size, 1u)) > there - r.addend;
    });
}
// The field a begin() or end() takes its iterator from: its place, or -1 when it is not plain to see.
// Whether all that says how much there is in this class asks one member of it: each is '{ return member.begin(); }' with its
// own name. A class that says none of it is the range its library base is.
static bool cxx_one_container(CxxTypes& ty, const StructDef* sd, const Vec<const Func*>& all) {
    std::function<bool(const StructDef*)> silent = [&](const StructDef* d) {
        return ty.in_library(d) || ty.built_in(d)
            || (std::ranges::none_of(all, [&](const Func* m) { return m->cls ? m->cls->sd == d : CxxTypes::pointee(m->ty->params.back())->sd == d; })
                && std::ranges::all_of(d->bases, [&](const BaseSpec& b) { return !b.ty || !b.ty->sd || silent(b.ty->sd); }));
    };
    if (silent(sd)) return true;
    if (!sd->bases.empty()) return false;
    u32 field = 0;
    for (const Func* m : all) {
        if (!m->cls) {
            if (CxxTypes::pointee(m->ty->params.back())->sd == sd) return false;
            continue;
        }
        if (m->cls->sd != sd) continue;
        if (const CxxFnFacts* f = cxx_unit.fn(m->loc); f && f->unsafe && !m->is_virtual) continue; // its author answers for it
        const u32 name = ty.handed_on(m);
        if (!name || (field && name != field)) return false;
        field = name;
    }
    const auto of = std::ranges::find(sd->fields, field, &Field::name);
    return !field || of == sd->fields.end() || !ty.cls(CxxTypes::pointee(of->ty)) || ty.cls(CxxTypes::pointee(of->ty))->std;
}

void Parser::strict_cxx_globals() {
    CxxTypes ty{*this, {}, {}};
    UnorderedSet<u64> told;
    for (auto& [at, f] : cxx_unit.unseen)
        if (!f->body && cxx_unit.sites.contains(CxxUnit::key(at)) && !cxx_unit.in_unsafe(at) && told.insert(CxxUnit::key(at)).second)
            cxx_error(at, 43, "two views in this container could point to the same memory, and changing it through one can free what the other points to: hold "
                      "read-only views, or indices");
    Vec<const Func*> ranged;
    const auto counts = [](StringView n) { return std::ranges::contains(cxx_range_members, n); };
    if (!cxx_unit.ranges.empty())
        for (const Func* m : prog_.funcs)
            if (m && !m->cls && !m->ty->params.empty() && m->ty->params.size() == usize(m->hidden) + 1 && CxxTypes::pointee(m->ty->params.back())->is_struct() && !ty.built_in(m) && counts(ty.callee(m).member)) ranged.push_back(m);
    for (const CxxUnit::Range& r : cxx_unit.ranges) {
        std::function<void(const StructDef*)> add = [&](const StructDef* sd) {
            for (const Func* m : sd->methods)
                if (counts(interner().name(m->method)) && !std::ranges::contains(ranged, m)) ranged.push_back(m);
            for (const BaseSpec& b : sd->bases)
                if (b.ty && b.ty->sd) add(b.ty->sd);
        };
        add(r.sd);
        if (!cxx_unit.sites.contains(CxxUnit::key(r.at)) || cxx_unit.in_unsafe(r.at) || cxx_one_container(ty, r.sd, ranged)) continue;
        if (told.insert(CxxUnit::key(r.at)).second)
            cxx_error(r.at, 37, "begin() and end() of this class could come from different containers, and a loop between them runs off the first: have each return that of one member, or use the member");
    }
    auto say = [&](SrcLoc at, int code, const char* text) {
        if (cxx_unit.sites.contains(CxxUnit::key(at)) && !cxx_unit.in_unsafe(at) && !diag_line_in_system_header(at.line)) cxx_error(at, code, text);
    };
    // Globals that code run before main builds.
    UnorderedSet<const Var*> built;
    if (global_init_ && global_init_->body)
        for (const Stmt* s : global_init_->body->list()) {
            const Var* first = nullptr;
            std::function<void(const Expr*)> in = [&](const Expr* e) {
                if (!e || first) return;
                const Expr* to = e->kind == ExprKind::Assign ? e->a : nullptr;
                if (e->kind == ExprKind::Call && !e->args().empty()) to = CxxClassRules::bare_expr(e->args()[0]);
                while (to && to->a && (to->kind == ExprKind::Member || to->kind == ExprKind::Cast || to->kind == ExprKind::Deref || to->kind == ExprKind::AddrOf || to->kind == ExprKind::Add)) to = to->a;
                if (to && to->kind == ExprKind::Var && to->var->global && !interner().name(to->var->name).starts_with("__")) return void(first = to->var);
                in(e->a), in(e->b), in(e->third());
                for (const Expr* x : e->args()) in(x);
            };
            if (s) in(s->expr);
            if (first) built.insert(first);
        }
    for (const Var* v : prog_.globals) {
        if (!v || !v->ty || !v->name || !v->loc.line || interner().name(v->name).starts_with("__")) continue;
        // 'n.0' is a static inside a function, and 'C::x' one of a class.
        String own(interner().name(v->name));
        const bool inside = own.contains('.');
        own.resize(min(own.find('.'), own.size()));
        if (const usize cut = own.rfind("::"); cut != String::npos) own = own.substr(cut + 2);
        // The place is the declarator's, which may start before the name.
        usize at = cxx_token(toks_, user_start_, v->loc);
        for (usize i = at, end = at + 64; at && i < end; ++i) {
            const bool found = toks_[i].kind == Tok::Ident && interner().name(toks_[i].sym) == own;
            if (found) at = i, end = 0;
            else if (i + 1 == end || toks_[i].kind == Tok::Semi || toks_[i].kind == Tok::Eof) at = end = 0;
        }
        if (!at || diag_line_in_system_header(toks_[at].line)) continue;
        const Type* t = CxxTypes::bare(v->ty);
        while (t->kind == TypeKind::Array) t = CxxTypes::bare(t->base);
        const CxxClass* k = ty.cls(t);
        const bool fixed = v->ty->kind != TypeKind::Ref && (v->is_const || CxxTypes::is_const(v->ty) || (v->cv & Var::obj_const) || (v->ty->kind == TypeKind::Array && CxxTypes::is_const(v->ty->base)));
        const SrcLoc vloc = toks_[at].loc();
        // One that a compiler builds ahead is ready for the tables after it.
        if (!inside && fixed && built.contains(v) && CxxClassRules::ready_made(*this, ty, v->ty, at, built)) built.erase(v);
        if (!inside && fixed && built.contains(v))
            say(vloc, 199, "this is built before main starts, when another global it uses may not be there yet: make it constexpr, a static in a function, or a local of main");
        if (ty.borrows(t) && !(fixed && !v->undefined && !v->tls && !cxx_unit.declared_alone.contains(v))) say(vloc, 194, "a static that points to something keeps it for the whole program: hold a value, or make it a constexpr table");
        else if (cxx_overlong(ty, v, lx_.strings)) say(vloc, 30, "this view says that it is longer than what it points to: leave the length out");
        else if (!v->relocs().empty() && fixed && !cxx_const_table(v))
            say(vloc, 198, "this points to something that is not a constant table, which could change or end: point only to constants, or store an index");
        if (!fixed && !(v->tls && !v->undefined && t->is_arith()) && !(k && !v->undefined && k->is(CxxIs::Atomic)))
            say(vloc, 24, "any function could change this while another has a reference into it: pass it as a parameter, make it const, or use std::atomic for a number");
        if (k && !k->unsafe && !ty.plain_static(t))
            say(vloc, 25, "statics are destroyed in an order nothing checks, and this destructor could read one that is gone: make it a local of main");
    }
}

}
