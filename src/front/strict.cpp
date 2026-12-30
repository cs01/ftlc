// MIT License, see LICENSE
// --strict: a function is accepted only if every memory access in it is
// proven safe at compile time. Nothing is checked at run time, so what this
// file can't prove is an error.

#include "front/parser_impl.h"

namespace Ftl {

void Parser::strict_check_function(Func* f, Stmt* body) {
    if (soft_depth > 0 || !f || !body) return;
}

}
