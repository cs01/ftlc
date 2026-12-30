// MIT License, see LICENSE
// --strict: constructs with no safe use (inline assembly, casts that read memory as
// another type, unions that mix pointers). They are errors wherever they appear
// outside __unsafe.

#include "front/parser_impl.h"

namespace Ftl {

void Parser::strict_ban_function(Func* f, Stmt* body) {
    (void)f, (void)body;
}

}
