// MIT License, see LICENSE
// --strict on C++ input: Safe C++'s rules. This file holds the entry points and
// what the rule files share.

#include "front/parser_impl.h"
#include "front/strict_cxx_facts.h"

namespace Ftl {

// ---- The tree of a function as text (--strict-dump), for working on the checks

struct CxxDump {
    String out;
    UnorderedMap<const Var*, int> ids;

    static StringView kind_name(ExprKind k) {
        static constexpr StringView n[] = {
            "Int", "Float", "Str", "Var", "FuncRef", "Neg", "BitNot", "LogNot", "Deref", "AddrOf", "Add", "Sub", "Mul", "Div", "Rem",
            "Shl", "Shr", "BitAnd", "BitOr", "BitXor", "Eq", "Ne", "Lt", "Le", "Gt", "Ge", "LogAnd", "LogOr", "Assign", "Cond", "Call",
            "Cast", "Comma", "Member", "PreInc", "PostInc", "Syscall", "Sqrt", "Fma", "FRound", "InitList", "Desig", "StmtExpr", "Ovf"};
        return n[usize(k)];
    }
    String var(const Var* v) {
        if (!v) return "<none>";
        String s = v->name ? String(interner().name(v->name)) : String("$");
        if (!v->name || v->is_temp) s += "#" + std::to_string(ids.try_emplace(v, int(ids.size())).first->second);
        if (v->is_temp) s += v->is_temp == 1 ? "~" : "~~";
        return s;
    }
    void expr(const Expr* e) {
        if (!e) return void(out += "()");
        if (e->kind == ExprKind::Var) return void(out += var(e->var));
        if (e->kind == ExprKind::Int) return void(out += std::to_string(e->ival));
        if (e->kind == ExprKind::Str) return void(out += "Str");
        if (e->kind == ExprKind::FuncRef) return void(out += "&" + String(interner().name(e->fn->name)));
        out += "(";
        out += kind_name(e->kind);
        if (e->moved) out += "!moved";
        if (e->xvalue) out += "!x";
        if (e->kind == ExprKind::Member) out += "+" + std::to_string(e->ival);
        if (e->kind == ExprKind::Cast || e->kind == ExprKind::Deref) out += "<" + Types::display(e->ty) + ">";
        if (e->kind == ExprKind::Call && e->fn) out += " " + Types::signature(e->fn);
        for (const Expr* x : {e->a, e->b}) if (x) out += " ", expr(x);
        if (e->third()) out += " ", expr(e->third());
        for (const Expr* x : e->args()) out += " ", expr(x);
        if (const Stmt* s = e->body_stmt()) out += " {", stmt(s, 0), out += "}";
        out += ")";
    }
    void stmt(const Stmt* s, int in) {
        if (!s) return;
        static constexpr StringView n[] = {"Block", "Expr", "Decl", "If", "While", "DoWhile", "For", "Return", "Break", "Continue",
                                           "Switch", "Case", "Empty", "Try", "Goto", "Label"};
        out += "\n" + String(usize(in), ' ') + std::to_string(file_line(s->loc.line)) + " " + String(n[usize(s->kind)]) + " ";
        if (s->kind == StmtKind::Decl) out += var(s->var) + ": " + (s->var ? Types::display(s->var->ty) : "") + " = ";
        if (s->expr) expr(s->expr);
        if (s->step_expr()) out += " step ", expr(s->step_expr());
        if (s->init) stmt(s->init, in + 2);
        if (s->body) stmt(s->body, in + 2);
        if (s->else_stmt()) out += "\n" + String(usize(in), ' ') + "else", stmt(s->else_stmt(), in + 2);
        for (const Stmt* x : s->list()) stmt(x, in + 2);
    }
};

// A system header that opens 'namespace std' is a standard library. Safe C++ checks
// calls by the declarations it finds there, so the built-in library, its
// shortcuts for calls like std::swap included, must not answer for the same
// names: this library's namespace gets a name the rest of the compiler does
// not know.
void strict_cxx_library(LexResult& lx, usize from) {
    Vec<Token>& t = lx.tokens;
    bool own = false;

    for (usize i = from; i + 2 < t.size() && !own; ++i)
        own = t[i].kind == Tok::KwNamespace && t[i + 1].kind == Tok::Ident && t[i + 1].sym == S_std
            && t[i + 2].kind != Tok::Assign && diag_line_in_system_header(t[i].line);
    if (!own) return;
    // The compiler builds coroutines from its own <coroutine>, so that one header stays the built-in one.
    auto coroutine = [&](usize i) {
        if (i + 2 >= t.size() || t[i + 1].kind != Tok::ColonColon || t[i + 2].kind != Tok::Ident) return false;
        StringView n = interner().name(t[i + 2].sym);
        return n.starts_with("coroutine_") || n == "noop_coroutine" || n == "suspend_always" || n == "suspend_never";
    };
    const char* last = nullptr;
    bool drop = false;
    const u32 name = interner().intern("__ftl_own_std");
    for (usize i = from; i < t.size(); ++i) {
        const char* f;
        u32 l;
        map_line(t[i].line, &f, &l, false);
        if (f != last) last = f, drop = StringView(f).ends_with("/coroutine") && diag_line_in_system_header(t[i].line);
        if (drop && t[i].kind != Tok::Eof) t[i].kind = Tok::Semi;
        else if (t[i].kind == Tok::Ident && t[i].sym == S_std && !coroutine(i)) t[i].sym = name;
    }
}

void Parser::strict_cxx_dump(const Func* f, const Stmt* body) const {
    CxxDump d;
    d.out = "== " + Types::signature(f);
    auto at = [&](SrcLoc l) { return "@" + std::to_string(file_line(l.line)) + ":" + std::to_string(l.col); };
    d.out += at(f->loc);
    if (f->cls) d.out += " cls@" + at(toks_[f->cls->sd->def_pos].loc());
    for (const Var* p : f->params) d.out += " " + d.var(p) + at(p->loc) + (p->ty->copy_in ? "copy" : "") + ":" + Types::display(p->ty);
    d.stmt(body, 0);
    d.out += "\n";
    std::fwrite(d.out.data(), 1, d.out.size(), stdout);
}

bool Parser::strict_cxx_unused() {
    bool any = false;
    for (usize i = 0; i < prog_.funcs.size(); ++i) {
        Func* f = &*prog_.funcs[i];
        if (f->body || f->queued || !f->lazy || f->runtime || f->implicit || f->defaulted || !f->cls || f->cls->sd->tmpl || in_class_instance(f->cls)
            || f->tmpl_inst || !f->loc.line || diag_line_in_system_header(f->loc.line))
            continue;
        f->queued = any = true;
        lazy_queue_.push_back(f);
    }
    // A default member initializer runs in constructors that nothing may call, so a lambda in one would not be parsed.
    for (usize i = strict_cxx_inits_; i < strict_cxx_made_.size(); ++i)
        for (usize k = 0; k < strict_cxx_made_[i]->fields.size(); ++k) {
            const Field& f = strict_cxx_made_[i]->fields[k];
            if (!f.init_pos || f.init || f.init_pos < user_start_) continue;
            bool lambda = false;
            for (usize t = f.init_pos, e = initializer_end(t); t < e; ++t) lambda |= toks_[t].kind == Tok::LBrack && toks_[t - 1].kind != Tok::Ident && toks_[t - 1].kind != Tok::RBrack && toks_[t - 1].kind != Tok::RParen;
            if (!lambda) continue;
            any = true;
            Override in_fn(fn_, global_init_func());
            field_init(f, strict_cxx_made_types_[i]);
        }
    strict_cxx_inits_ = strict_cxx_made_.size();
    return any;
}

// A function made from a template is placed at the start of its declaration, not at its name, where its annotations are kept.
void Parser::strict_cxx_instance(usize pattern, SrcLoc loc) {
    for (usize i = pattern; i < toks_.size() && toks_[i].kind != Tok::Eof && toks_[i].kind != Tok::Semi && toks_[i].kind != Tok::LBrace; ++i)
        if (auto it = cxx_unit.fn_at.find(CxxUnit::key(toks_[i].loc())); it != cxx_unit.fn_at.end()) {
            const u32 facts = it->second;
            cxx_unit.fn_at.try_emplace(CxxUnit::key(loc), facts);
            return;
        }
}

void Parser::strict_cxx_function(Func* f, Stmt* body) {
    if (soft_depth > 0 || !f || !body) return;
    if (strict_dump && !diag_line_in_system_header(f->loc.line)) strict_cxx_dump(f, body);
    CxxTypes types{*this, {}, {}};
    const CxxCallee& me = types.callee(f);
    // A library may declare a function that the program defines.
    const bool defined_here = diag_line_in_system_header(f->loc.line) && !types.built_in_call(f) && cxx_unit.sites.contains(CxxUnit::key(body->loc)) && !diag_line_in_system_header(body->loc.line);
    if ((me.system && !defined_here) || in_runtime() || f->implicit || f->defaulted) return;
    CxxRules rules{{true, f->loc}, *this, f, types};
    rules.said_later(body);
    // An __unsafe class's functions are checked unless they are __unsafe themselves.
    if (me.facts ? me.facts->unsafe : me.unsafe && !f->cls) return rules.unsafe_signature();
    rules.signature(body, pos_ ? toks_[pos_ - 1].loc() : f->loc, falls_through(body));
    rules.stmt(body);
    rules.coroutine(body);
    rules.captured_views();
    rules.main_arguments(body);
    CxxClassRules{{false}, *this, types}.method(f, body);
    CxxArena{{false}, *this, f, types}.run(body);
    const SrcLoc end = pos_ ? toks_[pos_ - 1].loc() : f->loc;
    CxxFlow flow{*this, f, types};
    flow.run(body, end);
    if (flow.stops_at_end && body->kind == StmtKind::Block) body->list().push_back(expr_stmt(call(runtime_func("__ftl_hard_end"), {}, end), end));
}

}
