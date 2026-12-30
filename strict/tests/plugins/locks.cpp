// MIT License, see LICENSE
// A plugin with an 'analyze' function, for strict/plugin-test.sh: what 'lock(&m)'
// takes, 'unlock(&m)' gives back on every path. It uses plugin/analysis.h alone,
// so it also shows that the graph is enough without the typed tree behind it.

#include "plugin/analysis.h"

namespace locks {

using namespace Ftl::Plugin;
using EK = Element::Kind;

struct Held {
    const Ftl::Var* lock;
    u32 at; // the element that took it
    bool operator==(const Held&) const = default;
};

struct Locks {
    using State = Vec<Held>; // held on some path that comes here
    const FunctionIn& in;
    Diags& out;

    static Held* find(State& s, const Ftl::Var* v) {
        for (Held& h : s)
            if (h.lock == v) return &h;
        return nullptr;
    }
    void step(u32 i, State& s, bool settled) {
        const Element& e = in.elements[i];
        if (e.kind == EK::Return && settled)
            for (const Held& h : s) {
                out.error(in.elements[h.at].node.pos(), "'" + String(Node(h.lock).name()) + "' is still locked when the function returns");
                if (e.node) out.note(e.node.pos(), "returns here");
            }
        if (e.kind != EK::Call || !e.node.callee() || e.count != 1) return;
        const StringView callee = e.node.name();
        const Element& arg = in.elements[in.operands_of(e)[0]];
        if (arg.node.kind() != Node::Kind::AddrOf) return;
        const Ftl::Var* m = in.elements[in.operands_of(arg)[0]].node.var();
        if (!m) return;
        Held* h = find(s, m);
        if (callee == "lock") {
            if (h && settled) out.error(e.node.pos(), "'" + String(Node(m).name()) + "' may be locked already");
            if (!h) s.push_back({m, i});
        } else if (callee == "unlock" && h) {
            s.erase(s.begin() + (h - s.data()));
        }
    }
    bool branch(const Block&, const Edge&, State&) { return true; }
    bool join(State& into, State&& from, const Edge&, bool) {
        const usize n = into.size();
        for (const Held& h : from)
            if (!find(into, h.lock)) into.push_back(h);
        return into.size() != n;
    }
};

void analyze(const FunctionIn& in, Diags& out) {
    Locks a{in, out};
    if (!solve(in, {}, a)) out.error(in.body.pos(), "this function is too complicated to check its locks");
}
FTLC_PLUGIN({.name = "locks", .analyze = analyze, .flags = {"--check-locks"}});

}
