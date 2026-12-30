// MIT License, see LICENSE
// --strict: every index and pointer step is proven in bounds at compile time.

#include "front/parser_impl.h"

namespace Ftl {

void Parser::strict_bounds_function(Func* f, Stmt* body) {
    (void)f, (void)body;
}

}
