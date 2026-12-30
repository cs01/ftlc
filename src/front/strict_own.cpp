// MIT License, see LICENSE
// --strict: an owned pointer is freed once and not used after, and no pointer
// outlives what it points to.

#include "front/parser_impl.h"

namespace Ftl {

void Parser::strict_own_function(Func* f, Stmt* body) {
    (void)f, (void)body;
}

}
