// MIT License, see LICENSE
// --strict: a function is accepted only if every memory access in it is
// proven safe at compile time. An index is not checked at run time, so what this
// file can't prove is an error. The driver makes the code what the proofs
// take it for: overflow wraps, new memory is zero, and null traps.

#include "front/parser_impl.h"

namespace Ftl {

// The closing brace of a function that has to return a value, or that says it never returns.
void Parser::strict_end_of_function(Func* f, Stmt* body, const FlowGraph& g) {
    if (in_runtime() || diag_line_in_system_header(f->def_loc.line) || strict_unsafe(f) || !pos_) return;
    const StringView name = interner().name(f->name);
    const bool ends = strict_never_returns(f);
    if (!ends && (f->ty->base->kind == TypeKind::Void || name == "main")) return;
    const ReachesEnd how = reaches_end(g);
    if (how == ReachesEnd::Never) return;
    const SrcLoc at = toks_[pos_ - 1].loc();
    // An enum can hold a number that no case names: the program stops there, as it does in C++.
    if (how == ReachesEnd::Unnamed && body->kind == StmtKind::Block) return body->list().push_back(expr_stmt(call(runtime_func("__ftl_hard_end"), {}, at), at));
    if (ends)
        strict_error(at, SafeC::MissingReturn,
                     "'{}' says it never returns and can, and its callers would run into whatever code comes next: call a "
                     "function that never returns, such as 'abort', on every path", String(name));
    else
        strict_error(at, SafeC::MissingReturn,
                     "'{}' can reach its end without returning a value, and its caller would read whatever was there: return a "
                     "value on every path", String(name));
}

void Parser::strict_check_function(Func* f, Stmt* body) {
    if (soft_depth > 0 || !f || !body) return;
    // Each rule family has its own file and walks the body itself.
    strict_ban_function(f, body);
    // Null and bounds ask the same questions of a branch, so they share a graph. Ownership settles a '&&' as a whole and builds its own.
    FlowGraph g;
    FlowBuilder graph{*this, f, g};
    graph.as_written = true;
    graph.function(body);
    strict_end_of_function(f, body, g);
    strict_null_function(f, body, graph);
    strict_tags_function(f, body);
    strict_init_function(f, body);
    if (!strict_bounds_off) strict_bounds_function(f, body, graph);
    strict_library_function(f, body);
    strict_callback_function(f, body);
    strict_own_function(f, body);
}

}
