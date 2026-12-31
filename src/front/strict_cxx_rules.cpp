// MIT License, see LICENSE
// --strict on C++ input: rules on single expressions, calls, classes and
// globals, which need types but not the order things run in.

#include "front/parser_impl.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

// ---- Called while parsing, for what the tree does not keep apart

// Whether the function being read belongs to the built-in library, whose lines can have the numbers of the program's.
bool Parser::strict_cxx_library() const {
    const Func* f = fn_;
    while (f && f->cls && f->cls->sd->is_closure && f->cls->sd->closure_of) f = f->cls->sd->closure_of;
    return f && CxxTypes{*this, {}, {}}.built_in_call(f);
}

// '&' written on an object; the operand ends at pos_, the '&' is token amp.
// A function named without calling it, so that something else can.
void Parser::strict_cxx_named(const Func* f, SrcLoc loc) {
    if (!strict_refuses(loc) || unevaluated() || in_pattern_) return;
    CxxTypes types{*this, {}, {}};
    if (const CxxCallee& c = types.callee(f); c.does(CxxAct::Classifies) && f->ty->params.size() == 1)
        cxx_error(loc, 232, ("whoever calls '" + c.member + "' through this could give it a number that is not in its table: write a lambda that casts, [](unsigned char c) { return std::" + c.member + "(c); }").c_str());
}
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
    if (t->mem_of || (a->is_struct() && b->is_struct() && a->sd != b->sd && cxx_has(b->sd, [&](const StructDef* in) { return in == a->sd; })))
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

// An index into an array whose length is known here is checked as the program runs, like those of the library's containers.
void Parser::strict_cxx_index(Expr*& l, Expr*& r, SrcLoc loc) {
    if (!strict_refuses(loc) || unevaluated()) return;
    const auto points = [](const Expr* x) { return CxxTypes::bare(x->ty)->kind == TypeKind::Ptr || CxxTypes::pointee(x->ty)->kind == TypeKind::Array; };
    const bool turned = points(r); // 1[p]
    const Expr* v = turned ? r : l;
    Expr*& i = turned ? l : r;
    if (!points(v)) return;
    while (v->kind == ExprKind::Cast || v->kind == ExprKind::AddrOf || (v->kind == ExprKind::Comma && v->b)) v = v->kind == ExprKind::Comma ? v->b : v->a;
    const Type *a = v->ty, *n = CxxTypes::bare(i->ty);
    const auto checked = [&](Expr* count) { i = call(runtime_func("__ftl_hard_index"), {cast(rvalue(i), long_type), cast(count, long_type)}, loc); };
    if (v->kind == ExprKind::Var && (n->is_integer() || n->is_enum)) {
        if (fn_ && CxxTypes::is_main(fn_) && fn_->params.size() > 1 && v->var == fn_->params[1]) return checked(var_ref(fn_->params[0], loc));
        if (v->var->global && a->kind == TypeKind::Array && a->count > 0 && a->base->kind != TypeKind::Array
            && (v->var->is_const || CxxTypes::is_const(a) || CxxTypes::is_const(a->base) || (v->var->cv & (Var::obj_const | Var::pointee_const)))) {
            if (i->kind != ExprKind::Int) return checked(int_lit(a->count, long_type, loc));
            if (i->ival < 0 || i->ival >= a->count)
                cxx_error(loc, 36, "this reads past the table, which has " + std::to_string(a->count) + " elements: use an index from 0 to " + std::to_string(a->count - 1));
            return;
        }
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

struct CxxRules : CxxWritten {
    Parser& p;
    const Func* fn;
    CxxTypes& ty;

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

    // A value of this type may be any bit pattern. 'classes' also takes a class of the program in which every byte belongs to such a field.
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

    static constexpr const char* classifies = "looks its argument up in a table that has only 0 to 255 and EOF, and this may be another number: cast it, static_cast<unsigned char>(c)";
    // Whether e is known to be the value of an unsigned char, or EOF.
    bool is_character(const Expr* e) {
        while (e->kind == ExprKind::Comma) e = e->b;
        const Type* t = CxxTypes::bare(e->ty);
        if (e->kind == ExprKind::Int) return e->ival >= -1 && e->ival <= 255;
        if (t->kind == TypeKind::Bool || t->kind == TypeKind::UChar) return true;
        if (e->kind == ExprKind::Cond) return is_character(e->b) && is_character(e->third());
        if (e->kind == ExprKind::Call && e->fn) return ty.callee(e->fn, e).does(CxxAct::Classifies);
        return e->kind == ExprKind::Cast && t->is_integer() && t->size >= 4 && e->a && is_character(e->a);
    }
    const Expr* alone = nullptr; // the expression that is a statement by itself
    void call(const Expr* e) {
        const Func* f = e->fn;
        const CxxCallee& c = ty.callee(f, e);
        if (!c.std && CxxTypes::is_main(fn) && fn->params.size() > 1)
            for (const Expr* x : e->args())
                if (strip(x)->kind == ExprKind::Var && strip(x)->var == fn->params[1]) return report(e->loc, 44, "argv is a raw array, and nothing checks an index into it elsewhere: use argv[i] here, or pass a std::vector<std::string>");
        if (!c.system && !f->implicit && ty.token_of(f->name, f->loc) && cxx_reserved(c.member)) return report(e->loc, CxxTypes::says_reserved);
        if (c.does(CxxAct::Classifies) && f->ty->params.size() == 1 && !is_character(e->args()[0])) report(e->loc, 232, "'" + c.member + "' " + classifies);
        // Helpers of the built-in library: the flow walk has a rule for each, or refuses it.
        if (!f->cls && !c.std && interner().name(f->name).starts_with("__ftl_")) return;
        // 'm[key] = value' gives the element it makes a value before anything reads it.
        if (c.op_assign && e->args().size() > usize(f->hidden))
            if (const Expr* o = object(e->args()[usize(f->hidden) - 1]); o->kind == ExprKind::Call || o->kind == ExprKind::Deref) given_value.insert(strip(o->kind == ExprKind::Deref ? o->a : o));
        if (const Hollow x = made_inside(e, f, c); x && !given_value.contains(e) && (makes_array(c) || ty.built_in_call(f))) {
            if (!x.member) return report(e->loc, 216, "this makes a smart pointer element that is empty, and code that reads elements does not check: give each one a value, or hold std::optional elements");
            const String name(interner().name(x.member->name));
            return report(e->loc, 216, "this makes an object whose pointer '" + name + "' is empty, and code that uses it does not check: give '" + name + "' a value where it is declared, or declare it _Nullable");
        }
        if (makes_array(c)) return;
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
                cxx_each(e->args().back(), [&](const Expr* x) { if (x->kind == ExprKind::Assign && x->a->kind == ExprKind::Deref) argument(x->b); });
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
        if (CxxTypes::unknown_member(c, obj)) return report(e->loc, 28, "nothing is known of what '" + c.cls + "::" + c.member + "' keeps or changes: use another member");
        if (c.std && obj && (c.ctor ? ty.built_in_call(f) && !obj->closure : !c.dtor && c.op == CxxOp::None) && !obj->lib && !obj->view && !cxx_lib_type_listed(obj->name.substr(obj->name.rfind(':') + 1)))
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
                if (const Type* base = CxxTypes::bare(CxxTypes::element_of(f, c)); base->is_struct() && !cxx_has(base->sd, [](const StructDef* in) { return in->dtor && in->dtor->is_virtual; })) return report(e->loc, 141, "deleting through this base class would skip the rest of the object: make the base's destructor virtual");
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
        for (usize i = first; c.does(CxxAct::Starts) && i < n; ++i)
            if (!ty.sendable(f->ty->params[i])) return report(e->args()[i]->loc, 33, "another thread may use what this points to without a lock: give each thread a value of its own");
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
        if (made && ty.cls(made) && ty.cls(made)->std && ty.compares_writing(made)) return report(e->loc, 20, "the library may give this function one element as both arguments, and it can write through one of them: take const references");
        if (c.does(CxxAct::Compacts, CxxAct::Removes) && !c.method)
            for (usize i = first; i < n; ++i)
                if (ty.writes_to_owner(CxxTypes::element_of(CxxTypes::pointee(f->ty->params[i])))) return report(e->loc, 139, "the library copies one view over another and keeps both, and each can free what the other refers to: build a new container of the views to keep");
        callables(e, f, c, obj, first, n);
        views_handed_on(e, f, c, first, n);
        if (c.std) iterators(e, f, c, first, n);
        if (obj ? obj->is(CxxIs::CoroutineHandle) : cxx_lib_traits(c.cls).any(CxxIs::CoroutineHandle)) return report(e->loc, 28, "nothing follows what a coroutine handle refers to: await the task, or use a generator");
        if (c.std && ((!c.method && !f->cls && !cxx_reserved(c.member)) || (c.op == CxxOp::Call && c.ranges)))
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
        if ((c.ranges || (c.std && (!f->cls || (c.ctor && obj && obj->view)))) && !c.does(CxxAct::Selects, CxxAct::Moves, CxxAct::Swaps, CxxAct::Exchanges))
            for (usize i = first; i < n; ++i)
                if (const Type* pt = CxxTypes::pointee(f->ty->params[i]); pt->is_struct() && pt->sd && pt->sd->def_pos >= p.user_start_ && !ty.in_library(pt->sd) && !pt->sd->is_closure)
                    cxx_unit.ranges.push_back({e->loc, pt->sd});
        if (made && !c.ctor)
            if (const CxxClass* k = ty.cls(made))
                if (k->facts && k->facts->noted && k->borrows && n > first) return report(e->loc, 109, "the object may keep a pointer to an argument, and nothing follows it inside a library object: build it in a variable of its own");
        if (const Type* r = c.sret > 0 ? CxxTypes::pointee(f->ty->params[0]) : f->ty->base; c.op == CxxOp::Call && c.ranges && r->kind == TypeKind::Ptr && c.does(CxxAct::Finds))
            report(e->loc, 148, "this result is a raw pointer, and nothing checks it against the end: use a container whose iterators check their bounds, or an index");
        if (obj && obj->is(CxxIs::Function) && c.ctor && CxxTypes::any_bound(f->cls->sd, [&](const Type* result) { return ty.borrows(result); }))
            report(e->loc, 28, "nothing follows what the result of a std::function points to: return a value");
    }

    // A view or pointer captured by reference: what the lambda's body points it at is not seen where it is called.
    void captured_views() {
        if (!fn->cls || !fn->cls->sd || !fn->cls->sd->is_closure) return;
        // The front end makes a coroutine's body a closure over the copies its frame keeps, returned by a second one.
        const Type* made = fn->ty->base;
        if (CxxTypes::coroutine(fn) || (made && made->is_struct() && made->sd && made->sd->is_closure && std::ranges::any_of(made->sd->methods, CxxTypes::coroutine))) return;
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
    UnorderedSet<const Expr*> given_value;
    static const Expr* object(const Expr* e) { return e = strip(e), e->kind == ExprKind::AddrOf ? strip(e->a) : e; }
    // What an object made of nothing has empty: a member of its class, or a smart pointer that is itself what is made.
    struct Hollow {
        const Field* member = nullptr;
        bool any = false;
        explicit operator bool() const { return any; }
    };
    // An index into main's argv is checked against argc as the program runs, so argc has to stay what it was.
    void main_arguments(const Stmt* body) {
        if (!CxxTypes::is_main(fn) || fn->params.size() < 2) return;
        const auto argc = [&](const Expr* e) { return e = strip(e), e->kind == ExprKind::Var && e->var == fn->params[0]; };
        const auto writable = [&](const Type* t, const Expr* e) {
            e = strip(e);
            return (t->kind == TypeKind::Ref || t->kind == TypeKind::Ptr) && !t->copy_in && !CxxTypes::is_const(CxxTypes::pointee(t)) && e->kind == ExprKind::AddrOf && argc(e->a);
        };
        bool checked = false;
        cxx_each(body, [&](const Expr* e) { checked |= e->kind == ExprKind::Call && e->fn && e->args().size() == 2 && ty.callee(e->fn, e).does(CxxAct::Checks) && argc(e->args()[1]); });
        if (!checked) return;
        cxx_each(body, [&](const Expr* e) {
            const bool assigned = e->kind == ExprKind::Assign;
            bool changed = (assigned || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc) && (argc(e->a) || (assigned && writable(e->a->ty, e->b)));
            if (e->kind == ExprKind::Call && e->fn)
                for (usize i = e->fn->hidden; i < min(e->args().size(), e->fn->ty->params.size()); ++i) changed |= writable(e->fn->ty->params[i], e->args()[i]);
            if (changed) report(e->loc, 44, "argc says how many strings argv has: copy it into a variable of your own to change it");
        });
    }
    Hollow left_empty(const Type* t) {
        t = CxxTypes::pointee(t);
        const CxxClass* k = ty.cls(t);
        if (!k || k->closure || std::ranges::contains(filling, t->sd)) return {};
        if (k->is(CxxIs::Smart)) return {nullptr, true};
        filling.push_back(t->sd);
        struct Done { Vec<const StructDef*>& in; ~Done() { in.pop_back(); } } done{filling};
        if (k->is(CxxIs::MakesAll, CxxIs::MakesFirst)) {
            Hollow x;
            bool first = true;
            CxxTypes::each_bound(t->sd, [&](const Type* a) { x = x || !(first || k->is(CxxIs::MakesAll)) ? x : left_empty(a), first = false; });
            return x;
        }
        if (k->std || std::ranges::any_of(t->sd->methods, [](const Func* m) { return m->is_ctor && !m->implicit && !m->defaulted; })) return {};
        for (const Field& x : t->sd->fields) {
            if (k->nullable(x)) continue;
            const CxxClass* q = ty.cls(x.ty);
            const bool smart = q && q->is(CxxIs::Smart);
            usize at = x.init_pos;
            if (at && (p.toks_[at].kind == Tok::Assign || p.toks_[at].kind == Tok::LBrace)) ++at;
            const bool given = x.init ? !strip(x.init)->ty->nullp : at && p.toks_[at].kind != Tok::KwNullptr && p.toks_[at].kind != Tok::RBrace;
            if (smart && !given) return {&x, true};
            if (!smart && !given)
                if (const Hollow in = left_empty(x.ty)) return in.member ? in : Hollow{&x, true};
        }
        return {};
    }
    // The front end's loops over an array, which make each element with nothing given.
    static bool makes_array(const CxxCallee& c) { return c.member == "__ctor_array_fwd" || c.member == "__ctor_array"; }
    // Library calls that make an element without being given one: the constructor runs in the library's code, which is not checked.
    Hollow made_inside(const Expr* e, const Func* f, const CxxCallee& c) {
        const usize self = usize(max(c.sret, 0));
        const Type* made = nullptr;
        if (makes_array(c)) return f->ty->params.empty() ? Hollow() : left_empty(f->ty->params[0]);
        if (!c.std || ty.is(f->cls, CxxIs::Smart)) return {};
        // An object of a library class made of nothing, or of no more than a tag.
        if (c.ctor && std::ranges::all_of(f->ty->params.begin() + f->hidden, f->ty->params.end(), [&](const Type* t) { return ty.is(CxxTypes::pointee(t), CxxIs::Tag); }))
            return left_empty(f->ty->params.size() > usize(f->hidden) ? CxxTypes::element_of(CxxTypes::bare(f->cls)) : CxxTypes::bare(f->cls));
        if (c.does(CxxAct::Makes)) made = CxxTypes::element_of(CxxTypes::result(f, c));
        else if (c.does(CxxAct::Builds) && ty.is(f->cls, CxxIs::Choice)) made = CxxTypes::pointee(f->ty->base); // the alternative named
        else if (c.method && ((c.does(CxxAct::Resizes) && f->ty->params.size() == self + 2 && f->ty->params.back()->is_integer() && !(strip(e->args().back())->kind == ExprKind::Int && !strip(e->args().back())->ival)) || c.does(CxxAct::Builds) || (c.op == CxxOp::Index && ty.is(c.on ? c.on : f->cls->sd, CxxIs::Map)))) {
            // The value type comes last, after a map's key.
            const StructDef* sd = c.on ? c.on : CxxTypes::bare(f->cls)->sd;
            Hollow x;
            for (const Type* t : f->ty->params)
                if (left_empty(t) && t != f->ty->params[self]) return {};
            CxxTypes::each_bound(sd, [&](const Type* t) { x = x ? x : left_empty(t); });
            return x;
        }
        if (!made) return {};
        // A container given a number makes that many elements.
        if (const CxxClass* k = ty.cls(made); k && k->std && k->owner && !k->is(CxxIs::Single, CxxIs::MakesAll, CxxIs::MakesFirst))
            return std::ranges::count_if(f->ty->params.begin() + self, f->ty->params.end(), [](const Type* t) { return CxxTypes::pointee(t)->is_integer(); }) == 1 ? left_empty(CxxTypes::element_of(made)) : Hollow();
        for (usize i = self; i < f->ty->params.size(); ++i)
            if (const Type* t = CxxTypes::pointee(f->ty->params[i]); CxxTypes::bare(t) == CxxTypes::bare(made) || (ty.is(made, CxxIs::Smart) && ty.is(t, CxxIs::Smart))) return {};
        return left_empty(made);
    }
    // Where the front end puts a thrown object, or a std::function's callable that is too large for its storage.
    void on_heap(const Expr* e) {
        if (e->kind != ExprKind::Cast || e->ty->kind != TypeKind::Ptr) return;
        const Expr* a = strip(e->a);
        if (a->kind == ExprKind::Add) a = strip(a->a);
        if (a->kind != ExprKind::Call || !a->fn || !a->fn->name || !cxx_reserved(interner().name(a->fn->name)) || a->args().empty() || !a->args()[0]->ty->is_integer()) return;
        if (interner().name(a->fn->name) != "__ftl_alloc_exc") {
            if (const Type* t = CxxTypes::bare(e->ty->base); t->is_struct() && ty.call_operator(t->sd)) kept_target(t, e->loc);
        } else if (ty.borrows(e->ty->base)) report(e->loc, 83, "what is thrown borrows something, which may be destroyed before the exception is caught: throw the value itself");
    }
    // The built-in std::function has no constructor call to look at: the callable is written straight into its storage.
    void stored_callable(const Expr* e) {
        const Expr* to = strip(e->a);
        if (to->kind != ExprKind::Deref || to->a->kind != ExprKind::Cast || !CxxTypes::bare(to->ty)->is_struct() || !ty.call_operator(CxxTypes::bare(to->ty)->sd) || CxxTypes::pointee(strip(to->a)->ty) == CxxTypes::bare(to->ty)) return;
        kept_target(to->ty, e->loc);
    }

    // What a std::function is given to call.
    void kept_target(const Type* t, SrcLoc at) {
        const CxxClass* k = ty.cls(t);
        const Func* op = ty.call_operator(CxxTypes::bare(t)->sd);
        if (!k || k->is(CxxIs::Function)) return;
        if (k->borrows) report(at, 109, "a std::function that holds a reference, view or iterator can outlive what it points to: capture by value");
        else if (op && mutates_shared(op, t)) report(at, 188, "code that shares a std::function as const could change this target's state: make the call operator const, or keep the state outside");
    }
    // A string literal, or no pointer at all.
    static bool literal(const Expr* a) {
        a = object(a);
        if (a->kind == ExprKind::Cond) return literal(a->b) && literal(a->third());
        return a->kind == ExprKind::Str || (a->kind == ExprKind::Int && !a->ival);
    }
    static i64 known_length(const Expr* a) {
        if (a->kind == ExprKind::Deref) a = strip(a->a);
        const Type* t = CxxTypes::bare(a->ty);
        if (t->kind == TypeKind::Ref || (t->kind == TypeKind::Ptr && a->kind == ExprKind::Var)) t = CxxTypes::bare(t->base);
        return t->kind == TypeKind::Array ? t->count : -1;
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
    // v.emplace(position, "text") of a container of strings.
    bool places_text(const Expr* e, const Func* f, const CxxCallee& c, usize first, usize n) { return n == first + 2 && iterator(f->ty->params[first]) && literal(e->args()[first + 1]) && CxxTypes::element_of(f, c)->is_string(); }
    // Pointers handed to the built-in library, whose own headers would say they are not checked.
    bool raw_text(const Expr* e, const Func* f, const CxxCallee& c, const CxxClass* obj, usize first, usize n) {
        const bool text = obj && obj->is(CxxIs::Text, CxxIs::TextView);
        for (usize i = first; i < n; ++i) {
            const Type* pt = CxxTypes::bare(f->ty->params[i]);
            if (pt->kind == TypeKind::Ref) pt = CxxTypes::bare(pt->base);
            if (pt->nullp || (pt->kind != TypeKind::Ptr && pt->kind != TypeKind::Array) || (pt->kind == TypeKind::Ptr && pt->base->kind == TypeKind::Func)) continue;
            // An arena, which the object is meant to keep.
            if (const CxxClass* k = pt->kind == TypeKind::Ptr ? ty.cls(pt->base) : nullptr; k && k->is(CxxIs::Resource)) continue;
            const Expr* a = object(e->args()[i]);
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
            if (builds(f, c, obj, first, n) && !places_text(e, f, c, first, n))
                return report(e->args()[i]->loc, 32, "a pointer is handed to a constructor nothing here sees, which may keep it: build the value first"), true;
        }
        return false;
    }

    void iterators(const Expr* e, const Func* f, const CxxCallee& c, usize first, usize n) {
        auto iter = [&](usize i) { return iterator(f->ty->params[i]); };
        // As std::ranges::advance(it, bound) can: 'it' is changed, and the call has another position to give it.
        if ((c.op == CxxOp::Call || (c.op == CxxOp::None && !c.method)) && !c.does(CxxAct::Swaps) && n > first + 1 && iter(first) && f->ty->params[first]->kind == TypeKind::Ref && !f->ty->params[first]->rref && !f->ty->params[first]->copy_in && ty.param_writes(f, first))
            for (usize i = first + 1; i < n; ++i)
                if (iter(i)) return report(e->args()[first]->loc, 34, "this iterator could be left in another container, which may die first: advance it by a number, or assign the bound to it");
        if (c.op != CxxOp::None || c.does(CxxAct::Walks, CxxAct::SwapsAt, CxxAct::Wraps, CxxAct::AppendsTo, CxxAct::Moves)) return;
        for (usize i = first; i < n; ++i)
            if (iter(i) && builds(f, c, ty.cls(f->cls ? CxxTypes::bare(f->cls) : f->ty->base), first, n) && !places_text(e, f, c, first, n))
                return report(e->args()[i]->loc, 32, "an iterator is handed to a constructor nothing here sees, which may keep it: build the value first");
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
            const Type* of = ty.elements(t);
            if (!CxxTypes::is_const(of) && ty.borrows(of) && k->writes && !named_views(e->args()[i]))
                report(e->args()[i]->loc, 118, "the function could store a view in the container this refers to, where nothing here would see it: pass the container variable itself, or a span of const");
        }
    }

    void callables(const Expr* e, const Func* f, const CxxCallee& c, const CxxClass* obj, usize first, usize n) {
        const bool wraps = obj && obj->is(CxxIs::Function) && (c.ctor || c.op_assign);
        for (usize i = first; i < n; ++i) {
            const Type* pt = CxxTypes::pointee(f->ty->params[i]);
            const CxxClass* k = ty.cls(pt);
            // The last owner, wherever it is, runs the deleter, and no owner's type names it.
            if (obj && obj->is(CxxIs::Shared) && i > first && k && k->borrows && (c.ctor || c.does(CxxAct::Resets)))
                return report(e->args()[i]->loc, 109, "a std::shared_ptr's deleter or allocator that holds a reference, view or iterator can outlive what it points to: hold values");
            const StructDef* sd = closure(e->args()[i], f->ty->params[i]);
            const SrcLoc at = e->args()[i]->loc;
            if (wraps && k && !k->is(CxxIs::Function)) {
                kept_target(pt, at);
                continue;
            }
            const Func* maker = ty.called(e->args()[i], f->ty->params[i]);
            const bool folds = c.does(CxxAct::Folds) || (c.does(CxxAct::StoresResult) && n > first + 2 && !(maker && maker->ty->params.size() == maker->hidden));
            const auto gives = [&](const Type* result) {
                if (folds && ty.borrows(result) && ty.cls(CxxTypes::pointee(result))) report(at, 136, "the library stores this result over an argument it may refer to: return by value");
            };
            const auto takes_two = [&](bool writes) {
                if (writes && !c.does(CxxAct::Each)) report(at, 31, "std::" + c.member + " may call this with one element as both arguments, and it can write through one of them: take const references");
            };
            const auto through_pointer = [&](const Type* sig) { gives(sig->base), takes_two(sig->params.size() >= 2 && std::ranges::any_of(sig->params, [&](const Type* q) { return ty.type_writes(q); })); };
            if (const Expr* plain = object(e->args()[i]); c.std && plain->kind == ExprKind::FuncRef) gives(plain->fn->ty->base);
            if (const Type* sig = pt->kind == TypeKind::Ptr ? CxxTypes::bare(pt->base) : pt; c.std && !c.ctor && !c.method && !sd && sig->kind == TypeKind::Func) {
                through_pointer(sig);
                continue;
            }
            if (!sd && (!c.std || (k && k->std))) continue;
            const Func* op = maker;
            if (const Type* sig = k && !k->std ? ty.wrapped(pt) : nullptr) through_pointer(sig);
            takes_two(sd && c.std && !c.ctor && !c.method && ty.generic_writes(sd, std::ranges::any_of(f->ty->params, [&](const Type* q) { q = CxxTypes::element_of(CxxTypes::pointee(q)); return q && ty.type_writes(q); })));
            if (!op) continue;
            if (!c.std && !c.system && !c.unsafe && k && k->closure && k->borrows && !(c.method && obj && obj->closure) && !(c.facts && c.facts->noescape >> min(i - first, usize(63)) & 1))
                report(at, 215, "a lambda that captures by reference may be kept past the end of this function: capture by value, or loop here");
            if (c.std && !c.unsafe && sd && k && k->closure && k->borrows && !c.does(CxxAct::UsesOnce))
                report(at, 215, "std::" + c.member + " may keep this lambda, and nothing follows what it refers to: capture by value, or write a loop");
            if (!c.std || c.ctor || c.method) continue;
            if (sd && mutates(op) && k && k->borrows)
                for (const Field& x : sd->fields)
                    if (!c.does(CxxAct::Each) || (op->ty->params.size() > op->hidden && (op->ty->params[op->hidden]->copy_in || ty.param_writes(op, op->hidden))))
                    if (x.ty->kind == TypeKind::Struct && ty.borrows(x.ty))
                        report(at, 137, "a mutable lambda could keep a view of one element until the next call, when it is gone: keep an index");
            gives(op->ty->base);
            for (usize j = op->hidden, count = op->ty->params.size(); j < count; ++j) takes_two(count >= usize(op->hidden) + 2 && ty.param_writes(op, j));
        }
    }

    static const Expr* find_call(const Stmt* s, StringView prefix) {
        const Expr* found = nullptr;
        cxx_each(s, [&](const Expr* e) { if (!found && e->kind == ExprKind::Call && e->fn && interner().name(e->fn->name).starts_with(prefix)) found = e; });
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
        bool bad = (e->kind == ExprKind::Assign || e->kind == ExprKind::PreInc || e->kind == ExprKind::PostInc) && letter(e->a);
        if (e->kind == ExprKind::AddrOf) bad = e->a->kind == ExprKind::Deref && cxx_unit.letters.contains(e->a->a);
        else if (e->kind != ExprKind::Deref) {
            for (const Expr* x : {e->a, e->b, e->third()}) bad |= cxx_unit.letters.contains(x);
            for (const Expr* x : e->args()) bad |= cxx_unit.letters.contains(x);
        }
        if (bad) report(e->loc, letter_text);
    }
    void own_field(const Expr* e) {
        const StructDef* sd = CxxTypes::pointee(e->a->ty)->sd;
        const auto [f, in] = sd ? ty.field_at(sd, u32(e->ival)) : CxxFieldAt{};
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
                // The value of a constexpr local.
                if (e->var->global && interner().name(e->var->name).starts_with("__") && ty.overlong(e->var)) report(e->loc, CxxTypes::says_longer);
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
        if (s->kind == StmtKind::Decl && s->var) ty.reserved(s->var, [&](SrcLoc at) { report(at, CxxTypes::says_reserved); });
        if (s->kind == StmtKind::For && s->init) {
            const Expr* b = nullptr;
            cxx_each(s->init, [&](const Expr* x) {
                if (!b && x->kind == ExprKind::Call && x->fn && x->fn->cls && !x->args().empty() && (ty.callee(x->fn).member == cxx_range_begin || ty.callee(x->fn).member == cxx_range_end) && !diag_line_in_system_header(x->fn->loc.line)) b = x;
            });
            if (b && !b->fn->const_method && !ty.callee(b->fn).system && !ty.callee(b->fn).std && !ty.range_access(b->fn)) report(b->loc, 4, "this begin() or end() changes the object that the loop goes over: annotate it __unsafe if it frees no element, or have it return only that of a member");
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
    // The parser names the elements of 'T &&...v' v#0, v#1 and so on.
    static bool in_pack(const Var* v) { return v->name && interner().name(v->name).find('#') != StringView::npos; }
    // Whether the body hands parameter i on with std::forward or std::move.
    bool passes_on(const Stmt* body, usize i) {
        const Var* v = i < fn->params.size() ? fn->params[i] : nullptr;
        if (v && in_pack(v)) return true; // it is there to be passed on
        bool found = false;
        const auto names = [&](const Expr* x) { return strip(x)->kind == ExprKind::Var && strip(x)->var == v; };
        cxx_each(body, [&](const Expr* x) {
            found |= x->kind == ExprKind::Call && x->fn && x->args().size() == 1 && ty.callee(x->fn).does(CxxAct::Moves) && names(x->args()[0]);
            if (x->kind == ExprKind::Var && x->var == v && CxxTypes::moved_here(x)) found = true;
            // std::forward<T>(v) as an argument is 'v' given to a T&&.
            if (x->kind == ExprKind::Call && x->fn)
                for (usize j = 0; j < min(x->args().size(), x->fn->ty->params.size()); ++j)
                    if (const Type* to = x->fn->ty->params[j]; to->kind == TypeKind::Ref && to->rref && !to->copy_in && names(x->args()[j])) found = true;
        });
        return found || !v;
    }
    // What callers are checked against holds for an __unsafe function too.
    void unsafe_signature() {
        lends_copies();
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        const Type* r = ty.callee(fn).sret > 0 ? fn->ty->params[0]->base : fn->ty->base;
        const CxxClass* in = fn->cls ? ty.cls(CxxTypes::bare(fn->cls)) : nullptr;
        if ((in && in->unsafe) || !facts) return;
        points_elsewhere(facts, nullptr);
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
    void say(SrcLoc at, int code, const String& text) { report(at, code, text, true); }
    // A parameter that borrows, whose default is an object made for the call.
    void default_arguments() {
        for (usize k = 0; k < min(fn->defaults.size(), fn->ty->params.size() - usize(fn->hidden)); ++k) {
            const Type* to = fn->ty->params[k + usize(fn->hidden)];
            if (!fn->defaults[k] || to->copy_in || !ty.borrows(to)) continue;
            const Expr* d = strip(p.default_arg(const_cast<Func*>(fn), fn->defaults[k], fn->loc));
            bool made = to->kind == TypeKind::Ref && (!d->is_lvalue() || d->kind == ExprKind::Str || CxxTypes::pointee(d->ty)->is_struct() != CxxTypes::pointee(to)->is_struct());
            cxx_each(d, [&](const Expr* x) { made |= x->kind == ExprKind::Var && x->var->is_temp && ty.owns(x->ty); });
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
        if (CxxTypes::coroutine(fn)) return;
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
        points_elsewhere(facts, body);
    }
    // A caller's view that the function may give a new value. In an __unsafe function (no body here) nothing says which.
    void points_elsewhere(const CxxFnFacts* facts, const Stmt* body) {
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
            if (body && !pt->rref && (checked(t) || (k && k->std && k->owner && checked(CxxTypes::element_of(t))))) continue;
            if (body && pt->rref && fn->inst_of && !passes_on(body, i)) continue;
            say(ty.param_loc(fn, facts, i - fn->hidden), 22,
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
    const auto say = [&](SrcLoc at, int code, const char* text, bool once = false) {
        if (cxx_unit.sites.contains(CxxUnit::key(at)) && !cxx_unit.in_unsafe(at) && !diag_line_in_system_header(at.line) && (!once || told.insert(CxxUnit::key(at)).second)) cxx_error(at, code, text);
    };
    for (auto& [at, f] : cxx_unit.unseen)
        if (!f->body)
            say(at, 43, "two views in this container could point to the same memory, and changing it through one can free what the other points to: hold "
                      "read-only views, or indices", true);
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
        if (!cxx_one_container(ty, r.sd, ranged))
            say(r.at, 37, "begin() and end() of this class could come from different containers, and a loop between them runs off the first: have each return that of one member, or use the member", true);
    }
    // Globals that code run before main builds.
    UnorderedSet<const Var*> built;
    if (global_init_ && global_init_->body)
        for (const Stmt* s : global_init_->body->list()) {
            const Var* first = nullptr;
            cxx_each(s, [&](const Expr* e) {
                if (first) return;
                const Expr* to = e->kind == ExprKind::Assign ? e->a : nullptr;
                if (e->kind == ExprKind::Call && !e->args().empty()) to = CxxClassRules::bare_expr(e->args()[0]);
                while (to && to->a && (to->kind == ExprKind::Member || to->kind == ExprKind::Cast || to->kind == ExprKind::Deref || to->kind == ExprKind::AddrOf || to->kind == ExprKind::Add)) to = to->a;
                if (to && to->kind == ExprKind::Var && to->var->global && !interner().name(to->var->name).starts_with("__")) first = to->var;
            });
            if (first) built.insert(first);
        }
    for (const Var* v : prog_.globals) {
        if (v && v->ty) ty.reserved(v, [&](SrcLoc at) { say(at, CxxTypes::says_reserved.code, CxxTypes::says_reserved.text); });
        if (!v || !v->ty || !v->name || !v->loc.line || interner().name(v->name).starts_with("__")) continue;
        // 'n.0' is a static inside a function, and 'C::x' one of a class.
        const bool inside = interner().name(v->name).find('.') != StringView::npos;
        const usize at = ty.token_of(v->name, v->loc);
        if (!at) continue;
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
        else if (ty.overlong(v)) say(vloc, CxxTypes::says_longer.code, CxxTypes::says_longer.text);
        else if (!v->relocs().empty() && fixed && !cxx_const_table(v))
            say(vloc, 198, "this points to something that is not a constant table, which could change or end: point only to constants, or store an index");
        if (!fixed && !(v->tls && !v->undefined && t->is_arith()) && !(k && !v->undefined && k->is(CxxIs::Atomic)))
            say(vloc, 24, "any function could change this while another has a reference into it: pass it as a parameter, make it const, or use std::atomic for a number");
        if (k && !k->unsafe && !ty.plain_static(t))
            say(vloc, 25, "statics are destroyed in an order nothing checks, and this destructor could read one that is gone: make it a local of main");
    }
}

}
