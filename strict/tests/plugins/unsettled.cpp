// MIT License, see LICENSE
// An analysis whose join still changes a loop head in the last sweep, for
// strict/plugin-test.sh: 'solve' must say so, or its errors would be about a
// state that is not the final one.

#include "plugin/analysis.h"

namespace unsettled {

using namespace Ftl::Plugin;

struct Restless {
    using State = int;
    void step(u32, State&, bool) {}
    bool branch(const Block&, const Edge&, State&) { return true; }
    bool join(State&, State&&, const Edge&, bool settled) { return settled; }
};

void analyze(const FunctionIn& in, Diags& out) {
    Restless a;
    if (!solve(in, 0, a)) out.error(in.body.pos(), "not settled");
}
FTLC_PLUGIN({.name = "unsettled", .analyze = analyze, .flags = {"--check-unsettled"}});

}
