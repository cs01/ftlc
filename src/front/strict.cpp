// MIT License, see LICENSE
// --strict: a function is accepted only if every memory access in it is
// proven safe at compile time. Nothing is checked at run time, so what this
// file can't prove is an error.

#include "front/parser_impl.h"

namespace Ftl {

void Parser::strict_check_function(Func* f, Stmt* body) {
    if (soft_depth > 0 || !f || !body) return;
    // Each rule family has its own file and walks the body itself.
    strict_ban_function(f, body);
    strict_null_function(f, body);
    strict_tags_function(f, body);
    strict_init_function(f, body);
    if (!strict_bounds_off) strict_bounds_function(f, body);
    strict_library_function(f, body);
    strict_callback_function(f, body);
    strict_own_function(f, body);
}

}
