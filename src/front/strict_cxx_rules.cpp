// MIT License, see LICENSE
// --strict on C++ input: rules on single expressions, calls, classes and
// globals, which need types but not the order things run in.

#include "front/parser_impl.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

static bool cxx_pmr_arena(StringView n) {
    return (n.starts_with("std::pmr::") || n.starts_with("pmr::")) && n.ends_with("_resource") && !n.ends_with("pmr::memory_resource");
}

// ---- Called while parsing, for what the tree does not keep apart

// '&' written on an object; the operand ends at pos_, the '&' is token amp.
void Parser::strict_cxx_address(const Expr* e, usize amp) {
    if (!strict_refuses(toks_[amp].loc()) || unevaluated() || in_pattern_) return;
    const Type* of = CxxTypes::bare(e->ty);
    if (of->kind == TypeKind::Ref) of = CxxTypes::bare(of->base);
    if (of->kind == TypeKind::Func || !of || e->kind == ExprKind::FuncRef) return;
    CxxTypes types{*this, {}, {}};
    if (const CxxClass* k = types.cls(of); k && cxx_pmr_arena(k->name)) return;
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
    error(toks_[amp].loc(), "taking the address of an object makes a pointer that nothing follows: use a reference, or std::optional and std::span "
                            "where a pointer says 'maybe' or 'many'");
}

void Parser::strict_cxx_index(const Expr* e, const Expr* i, SrcLoc loc) {
    if (!strict_refuses(loc) || unevaluated()) return;
    const Type* t = CxxTypes::pointee(e->ty)->kind == TypeKind::Array && e->ty->kind == TypeKind::Ref ? CxxTypes::pointee(e->ty) : CxxTypes::bare(e->ty);
    const Expr* v = e;
    while (v->kind == ExprKind::Cast || v->kind == ExprKind::AddrOf || (v->kind == ExprKind::Comma && v->b)) v = v->kind == ExprKind::Comma ? v->b : v->a;
    if (t->kind != TypeKind::Array && t->kind != TypeKind::Ptr) return;
    const bool main_args = t->kind == TypeKind::Ptr && v->kind == ExprKind::Var && fn_ && name_of(fn_) == "main" && v->var->ty->kind == TypeKind::Ptr
        && v->var->ty->base->kind == TypeKind::Ptr;
    if (main_args) return;
    const Type* a = v->ty;
    if (v->kind == ExprKind::Var && v->var->global && a->kind == TypeKind::Array && a->count > 0 && a->base->kind != TypeKind::Array
        && (v->var->is_const || CxxTypes::is_const(a) || CxxTypes::is_const(a->base) || (v->var->cv & (Var::obj_const | Var::pointee_const)))) {
        if (i->kind == ExprKind::Int && (i->ival < 0 || i->ival >= a->count))
            error(loc, "this reads past the table, which has {} elements: use an index from 0 to {}", a->count, a->count - 1);
        return;
    }
    error(loc, "nothing checks that this index is inside the array: use std::array, std::vector or std::span");
}

void Parser::strict_cxx_binary(ExprKind op, const Expr* l, const Expr* r, SrcLoc loc) {
    if (!cxx_unit.signs.contains(CxxUnit::key(loc)) || !strict_refuses(loc) || unevaluated()) return;
    const Type *a = CxxTypes::bare(l->ty), *b = CxxTypes::bare(r->ty);
    if ((op == ExprKind::Add || op == ExprKind::Sub) && (a->kind == TypeKind::Ptr || b->kind == TypeKind::Ptr) && !a->mem_of && !b->mem_of)
        error(loc, "the result of pointer arithmetic can point outside the object: use std::span, or an index into a container");
}

// ---- A finished function

struct CxxRules {
    Parser& p;
    const Func* fn;
    CxxTypes& ty;
    UnorderedSet<u32> reported;

    void report(SrcLoc at, const String& text) {
        if (!cxx_unit.sites.contains(CxxUnit::key(at)) || cxx_unit.in_unsafe(at) || diag_line_in_system_header(at.line) || !reported.insert(at.line).second) return;
        error(at, "{}", text);
    }
    static const Expr* strip(const Expr* e) {
        while ((e->kind == ExprKind::Cast && e->a) || (e->kind == ExprKind::Comma && e->b)) e = e->kind == ExprKind::Cast ? e->a : e->b;
        return e;
    }
    // A value of this type may be any bit pattern.
    bool any_bits(const Type* t) {
        t = CxxTypes::pointee(t);
        while (t->kind == TypeKind::Array) t = CxxTypes::bare(t->base);
        if (const CxxClass* k = ty.cls(t)) {
            if (k->name != "std::array") return false;
            for (auto& [n, a] : t->sd->bindings)
                if (a.ty) return any_bits(a.ty);
            return !t->sd->fields.empty() && any_bits(t->sd->fields[0].ty);
        }
        if (t->is_enum) return Types::display(t).ends_with("std::byte") || Types::display(t).ends_with("byte");
        return t->is_arith() && t->kind != TypeKind::Bool && !Types::display(t).contains("long double");
    }
    static bool posix(StringView n) {
        return cxx_one_of(n, {"send", "sendto", "sendmsg", "recv", "recvfrom", "recvmsg", "read", "write", "pread", "pwrite", "readv", "writev", "poll", "ppoll", "select",
                              "setsockopt", "getsockopt", "bind", "connect", "accept", "accept4", "getsockname", "getpeername", "inet_pton",
                              "inet_ntop", "getaddrinfo", "ioctl", "fcntl", "epoll_wait", "epoll_ctl"});
    }
    const StructDef* closure(const Expr* e, const Type* t) {
        t = CxxTypes::pointee(t);
        if (!t->is_struct() || !t->sd || !t->sd->is_closure) t = CxxTypes::pointee(e->ty);
        return t->is_struct() && t->sd && t->sd->is_closure ? t->sd : nullptr;
    }
    // Whether calling it can change its own state.
    static bool mutates(const Func* op) { return op->cls && op->cls->sd->is_closure ? op->mutable_lambda : !op->const_method && !op->is_static; }
    // Members of a coroutine's promise and awaiters, which the compiler calls.
    static bool coroutine_member(StringView n) {
        return cxx_one_of(n, {"return_value", "return_void", "await_transform", "yield_value", "unhandled_exception", "initial_suspend", "final_suspend",
                              "get_return_object", "await_ready", "await_suspend", "await_resume"});
    }
    static const Func* call_operator(const StructDef* sd) {
        for (const Func* m : sd->methods)
            if (interner().name(m->method) == "operator()") return m;
        return nullptr;
    }

    // A class whose author says it can be used from checked code.
    bool vouched(const Type* t) {
        const CxxClass* k = ty.cls(CxxTypes::pointee(t));
        return k && (k->owner || k->view || k->unsafe || (k->facts && k->facts->trusted));
    }
    bool vouched(const Func* f, const CxxCallee& c) {
        if (f->implicit || f->defaulted || f->runtime || c.dtor || coroutine_member(c.member) || cxx_reserved(c.member)) return true;
        if (c.facts && (c.facts->unsafe || c.facts->trusted || c.facts->effect != CxxEffect::Unknown)) return true;
        if (c.cls == "safe" || c.cls.starts_with("safe::")) return true;
        if (f->cls) {
            for (const Type* t = f->cls; t && t->is_struct() && t->sd; t = t->sd->outer)
                if (vouched(t)) return true;
            return false;
        }
        if (c.cls.empty() && (f->extern_c || f->c_linkage || c.member.starts_with("operator"))) return true;
        // A library's function on its own trusted class is trusted as the class is, unless a raw pointer goes in or out.
        bool takes = false;
        for (usize i = f->hidden; i < f->ty->params.size(); ++i) {
            const Type* t = f->ty->params[i];
            if (t->kind == TypeKind::Ref) t = CxxTypes::pointee(t);
            if (t->kind == TypeKind::Ptr) return false;
            takes |= vouched(t);
        }
        return takes && CxxTypes::bare(f->ty->base)->kind != TypeKind::Ptr;
    }

    void call(const Expr* e) {
        const Func* f = e->fn;
        const CxxCallee& c = ty.callee(f);
        if (interner().name(f->name).starts_with("__ftl_co")) return;
        const usize n = min(e->args().size(), f->ty->params.size()), self = usize(max(c.sret, 0)), first = self + c.method;
        if (c.facts && c.facts->buffer) report(e->loc, "'" + c.member + "' is annotated [[clang::unsafe_buffer_usage]]: call a function whose bounds are checked");
        if (!f->cls && c.member == "main" && c.cls.empty()) report(e->loc, "calling 'main' again would break what is assumed of its arguments: call another function");
        const CxxClass* obj = c.method ? ty.cls(CxxTypes::bare(f->cls)) : nullptr;

        if (!f->cls && c.cls.empty() && c.system) {
            if (c.member == "close") return report(e->loc, "a raw descriptor could be closed twice, or used after it is closed: keep it in safe::fd, whose destructor closes it");
            if (posix(c.member))
                for (usize i = 0; i < n; ++i)
                    if (f->ty->params[i]->kind == TypeKind::Ptr && strip(e->args()[i])->kind != ExprKind::Int)
                        return report(e->loc, "'" + c.member + "' reads or writes through a raw pointer with nothing checking its bounds: use the safe:: function of that name from <safe/fd.hpp>");
        }
        if (c.std && c.member == "bit_cast" && !c.method) {
            bool ok = c.sret ? any_bits(f->ty->params[0]) : any_bits(f->ty->base);
            for (usize i = first; i < n; ++i) ok &= any_bits(f->ty->params[i]);
            if (!ok) report(e->loc, "std::bit_cast can make a value its type does not have here: cast only between integers, std::byte, float, double and arrays of them");
            return;
        }
        if (c.std && (c.member == "bind" || c.member == "bind_front" || c.member == "bind_back"))
            return report(e->loc, "nothing follows what std::" + c.member + " copies into its result: use a lambda");
        if (c.std && !c.method && !f->cls && c.cls == "std" && !c.member.starts_with("operator") && !cxx_reserved(c.member) && !cxx_lib_function_listed(c.member)
            && !cxx_one_of(c.member, {"move", "forward", "declval", "bit_cast"}))
            return report(e->loc, "'std::" + c.member + "' is not on the list of library functions known to be safe: write a loop, or use a listed one");
        if (c.std && obj && !c.ctor && !c.dtor && !c.member.starts_with("operator")) {
            const String last = obj->name.substr(obj->name.rfind(':') + 1);
            if (c.effect == CxxEffect::Banned) return report(e->loc, "'" + c.cls + "::" + c.member + "' cannot be used safely: use another member");
            if (c.effect == CxxEffect::Unknown && obj->lib && !(obj->facts && obj->facts->unsafe) && !obj->lib->members.empty())
                return report(e->loc, "nothing is known of what '" + c.cls + "::" + c.member + "' keeps or changes: use another member");
            if (!obj->lib && !cxx_lib_type_listed(last) && !obj->view)
                return report(e->loc, "'" + obj->name + "' is not on the list of library classes known to be safe: use another class");
        }
        // The object may be of a trusted class that names this base's method in a using-declaration.
        if (!c.std && c.system && !vouched(f, c) && !(c.method && n > self && vouched(strip(e->args()[self])->ty)))
            return report(e->loc, "nothing is known of what '" + c.member + "' keeps or changes: describe it with __unsafe or API notes, or do not call it");
        callables(e, f, c, obj, self, first, n);
    }

    void callables(const Expr* e, const Func* f, const CxxCallee& c, const CxxClass* obj, usize self, usize first, usize n) {
        const bool wraps = obj && obj->name == "std::function" && (c.ctor || c.op_assign);
        for (usize i = first; i < n; ++i) {
            const Type* pt = CxxTypes::pointee(f->ty->params[i]);
            const CxxClass* k = ty.cls(pt);
            const StructDef* sd = closure(e->args()[i], f->ty->params[i]);
            const Func* op = pt->is_struct() && pt->sd ? call_operator(pt->sd) : nullptr;
            const SrcLoc at = e->args()[i]->loc;
            if (wraps && k && k->name != "std::function") {
                if (k->borrows) report(at, "a std::function that holds a reference, view or iterator can outlive what it points to: capture by value");
                else if (op && mutates(op))
                    report(at, "code that shares a std::function as const could change this target's state: make the call operator const, or keep the state outside");
                continue;
            }
            if (!sd) continue;
            op = call_operator(sd);
            if (!c.std && !c.system && !c.unsafe && k && k->closure && k->borrows && !(c.method && obj && obj->closure))
                report(at, "a lambda that captures by reference may be kept past the end of this function: capture by value, or loop here");
            if (!c.std || !op || c.ctor || c.method) continue;
            if (mutates(op) && k && k->borrows)
                for (const Field& x : sd->fields)
                    if (op->ty->params.size() > op->hidden && (!op->ty->params[op->hidden]->copy_in ? ty.param_writes(op, op->hidden) : true))
                    if (x.ty->kind == TypeKind::Struct && ty.borrows(x.ty))
                        report(at, "a mutable lambda could keep a view of one element until the next call, when it is gone: keep an index");
            const Type* r = op->ty->base;
            if (cxx_one_of(c.member, {"accumulate", "reduce", "fold_left", "inner_product", "transform_reduce"}) && ty.borrows(r) && ty.cls(CxxTypes::pointee(r)))
                report(at, "the library stores this result over an argument it may refer to: return by value");
            const usize at0 = op->hidden, count = op->ty->params.size();
            if (count >= at0 + 2 && c.member != "for_each")
                for (usize j = at0; j < count; ++j)
                    if (ty.param_writes(op, j))
                        report(at, "std::" + c.member + " may call this with one element as both arguments, and it can write through one of them: take const references");
        }
        (void)self;
    }

    void expr(const Expr* e) {
        if (!e) return;
        switch (e->kind) {
            case ExprKind::Call:
                if (e->fn) call(e);
                break;
            case ExprKind::Div: case ExprKind::Rem:
                if (e->b->kind == ExprKind::Int && !e->b->ival && e->ty->is_integer()) report(e->loc, "division by zero is undefined: check the divisor first");
                break;
            case ExprKind::Shl: case ExprKind::Shr:
                if (e->b->kind == ExprKind::Int && (e->b->ival < 0 || e->b->ival >= i64(e->ty->size) * 8))
                    report(e->loc, "shifting by the width of the type or more is undefined: shift by less, or widen the value first");
                break;
            case ExprKind::Deref:
                if (const Expr* z = strip(e->a); z->kind == ExprKind::Int && !z->ival) report(e->loc, "this reads through a null pointer: refer to an object");
                else if (z->kind == ExprKind::Call && z->fn && z->fn->ty->base->kind == TypeKind::Ptr)
                    if (const CxxCallee& c = ty.callee(z->fn); !c.std && c.system && c.method && vouched(z->fn->cls))
                        report(z->loc, "the pointer '" + c.member + "' returns may point one past the last element: use a method that returns a reference, or an index");
                break;
            case ExprKind::Cast:
                if (e->a && e->a->kind == ExprKind::Float && e->ty->is_integer() && e->ty->kind != TypeKind::Bool && !(std::abs(e->a->fval) < std::ldexp(1.0, int(e->ty->size) * 8 - !e->ty->is_unsigned())))
                    report(e->loc, "this value does not fit the integer type, which is undefined: use a value in range");
                break;
            default: break;
        }
        expr(e->a), expr(e->b), expr(e->third());
        for (const Expr* x : e->args()) expr(x);
        stmt(e->body_stmt());
    }
    void stmt(const Stmt* s) {
        if (!s) return;
        expr(s->expr), expr(s->step_expr());
        stmt(s->init), stmt(s->body), stmt(s->else_stmt());
        for (const Stmt* x : s->list()) stmt(x);
    }
    void signature(SrcLoc end, bool falls) {
        const CxxFnFacts* facts = cxx_unit.fn(fn->loc);
        const Type* r = fn->ty->base;
        const String n = String(interner().name(fn->name));
        bool coroutine = false;
        for (const Var* v : fn->params) coroutine |= v && interner().name(v->name) == "__ftl_pr";
        if (coroutine) return;
        if ((fn->attrs & FnAttr::NoReturn) && falls) report(end, "this function says it never returns and can: call a function that never returns on every path");
        else if (r->kind != TypeKind::Void && !fn->is_ctor && n != "main" && falls)
            report(end, "this function can reach its end without returning a value: return a value on every path");
        // Library code compares objects it may hold as const, or compare with themselves.
        const usize cut = n.find("operator");
        const StringView op = cut == String::npos ? StringView() : StringView(n).substr(cut + 8);
        if (cxx_one_of(op, {"==", "!=", "<", ">", "<=", ">=", "<=>"}) || (!op.empty() && cxx_one_of(op.substr(0, op.find('(')), {"==", "!=", "<", ">", "<=", ">=", "<=>"}))) {
            bool writes = fn->cls && !fn->is_static && !fn->const_method;
            for (usize i = fn->hidden; i < fn->ty->params.size(); ++i) writes |= fn->ty->params[i]->kind == TypeKind::Ref && !fn->ty->params[i]->copy_in && ty.param_writes(fn, i);
            if (writes) report(fn->loc, "the library may compare an object with itself while others read it, and this operator can write: make it const and take const references");
        }
        for (usize i = fn->hidden; i < fn->ty->params.size(); ++i) {
            const Type* pt = fn->ty->params[i];
            // What it may be pointed at is written.
            if (facts && std::ranges::any_of(facts->stores, [&](auto& x) { return i - fn->hidden < facts->params.size() && x.second == facts->params[i - fn->hidden]; })) continue;
            if (pt->kind != TypeKind::Ref || pt->copy_in || pt->rref || !ty.param_writes(fn, i)) continue;
            const Type* t = CxxTypes::pointee(pt);
            const CxxClass* k = ty.cls(t);
            if ((t->kind == TypeKind::Ptr && t->base->kind != TypeKind::Func) || (k && k->view && !k->closure && !k->name.starts_with("std::pmr")))
                report(facts && i - fn->hidden < facts->param_locs.size() ? facts->param_locs[i - fn->hidden] : fn->loc,
                       "through this parameter the function could make the caller's view point at something shorter-lived: return the new view");
        }
    }
};

}
