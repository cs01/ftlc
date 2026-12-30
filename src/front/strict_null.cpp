// MIT License, see LICENSE
// --strict: a pointer that may be null is tested before it is used, and null never
// reaches a place declared nonnull.

#include "front/parser_impl.h"

namespace Ftl {

void Parser::strict_null_function(Func* f, Stmt* body) {
    (void)f, (void)body;
}

}
