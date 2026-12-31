// MIT License, see LICENSE
// --strict: a function is accepted only if every memory access in it is
// proven safe at compile time. An index is not checked at run time, so what this
// file can't prove is an error. The driver makes the code what the proofs
// take it for: overflow wraps, new memory is zero, and null traps.

#include "front/parser_impl.h"

namespace Ftl {

void Parser::strict_check_function(Func* f, Stmt* body) {
    if (soft_depth > 0 || !f || !body) return;
    // Each rule family has its own file and walks the body itself.
    strict_ban_function(f, body);
    // Null and bounds ask the same questions of a branch, so they share a graph. Ownership settles a '&&' as a whole and builds its own.
    FlowGraph g;
    FlowBuilder graph{*this, f, g};
    graph.as_written = true;
    graph.function(body);
    strict_null_function(f, body, graph);
    strict_tags_function(f, body);
    strict_init_function(f, body);
    if (!strict_bounds_off) strict_bounds_function(f, body, graph);
    strict_library_function(f, body);
    strict_callback_function(f, body);
    strict_own_function(f, body);
}

}
