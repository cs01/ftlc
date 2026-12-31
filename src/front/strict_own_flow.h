// MIT License, see LICENSE
// --strict ownership: the flow analysis over one lowered body.
//
// Every pointer value and pointer variable is a node: an owner, a borrow of
// another node, static data, or dead and why. A state maps each to what it is
// on the paths that reach a block; states are joined and blocks rerun until
// nothing changes, and one last pass over the blocks reports the first error.
// The design, and where a rule draws its line, follow Safe C's own checker
// (clang/lib/CIR/FrontendAction/SafeCOwnership.cpp), whose verdicts these must match.

#pragma once
#include "front/strict_own.h"

namespace Ftl {
namespace {

using OwnV = u32; // a step of the body, or a number past them for a pointer of a '_View' variable

// How a block was made: which functions may free it.
struct OwnMaker {
    String name; // empty: it came from a place declared '_Owned'
    Vec<String> closers;
    String family; // what frees the memory in the end; empty: differs between paths
    bool unsaid = false;
};
// The pool a borrow points into: a variable, or an owning field of what one points to.
struct OwnHome {
    OwnV root = 0;
    Vec<u32> path;
    const StructDef* sd = nullptr;
    i32 field = -1;
    explicit operator bool() const { return root; }
    bool operator==(const OwnHome& o) const { return root == o.root && sd == o.sd && field == o.field && path == o.path; }
};
struct OwnNode {
    enum Kind : u8 { Own, Dead, Static, Borrow } k = Dead;
    bool capable = false;    // Borrow: may change what the object owns
    bool same = false;       // Borrow: the very pointer its parent is now
    bool block = false;      // Borrow: into a block of a pool
    bool null = false;       // Own: known to be null here
    bool leaky = false;      // Dead: on another path it still owns
    bool only_null = false;  // Static: null on every path
    bool untested = false;   // may be null since the call 'untested_by'
    const OwnMaker* made = nullptr;
    OwnV parent = 0;
    i32 field = -1; // Borrow: exactly this field of what parent means
    const StructDef* record = nullptr;
    u32 joined_at = 0; // Dead: only since the paths into this block disagree
    OwnV grew = 0;     // Own: the 'realloc' that made it, until its result is tested
    OwnV awaits = 0;   // Dead: given to that 'realloc', which leaves it alone if it fails
    const OwnMaker* before = nullptr;
    OwnHome home;
    String why, untested_by;
    bool same_as(const OwnNode& o) const {
        return k == o.k && parent == o.parent && field == o.field && record == o.record && same == o.same && null == o.null
            && leaky == o.leaky && made == o.made && grew == o.grew && awaits == o.awaits && (!awaits || before == o.before);
    }
    void hang(OwnV from) { parent = from, field = -1, record = nullptr, same = false; }
};
// Which owning fields of a struct are known to hold nothing.
struct OwnFields {
    bool all_empty = false;
    Vec<Pair<Vec<u32>, bool>> over;
    bool empty(const Vec<u32>& p) const {
        for (const auto& o : over)
            if (o.first == p) return o.second;
        return all_empty;
    }
    void set(const Vec<u32>& p, bool e) {
        for (usize i = over.size(); i-- > 0;)
            if (over[i].first == p) over.erase(over.begin() + i);
        if (e != all_empty) over.push_back({p, e});
    }
    bool operator==(const OwnFields& o) const {
        if (all_empty != o.all_empty || over.size() != o.over.size()) return false;
        for (const auto& x : over)
            if (o.empty(x.first) != x.second) return false;
        return true;
    }
    static OwnFields join(const OwnFields& a, const OwnFields& b) {
        OwnFields j;
        j.all_empty = a.all_empty && b.all_empty;
        for (const OwnFields* f : {&a, &b})
            for (const auto& o : f->over) j.set(o.first, a.empty(o.first) && b.empty(o.first));
        return j;
    }
};
// By variable, sorted. Every branch copies the state, so a table is shared until one of its owners writes to it. A loop
// over one may write the entries it has, and must not add any.
template <class T>
class OwnTable {
public:
    using Rows = Vec<Pair<OwnV, T>>;
    auto begin() const { return all().begin(); }
    auto end() const { return all().end(); }
    usize size() const { return all().size(); }
    auto find(OwnV v) const {
        auto it = place(v);
        return it != end() && it->first == v ? it : end();
    }
    T& operator[](OwnV v) {
        const isize at = place(v) - begin();
        if (!rows) rows = std::make_shared<Rows>();
        else if (rows.use_count() > 1) rows = std::make_shared<Rows>(*rows);
        auto it = rows->begin() + at;
        if (it == rows->end() || it->first != v) it = rows->insert(it, {v, T{}});
        return it->second;
    }
    void erase(OwnV v) {
        if (find(v) == end()) return;
        (*this)[v];
        rows->erase(rows->begin() + (place(v) - begin()));
    }
    bool shares(const OwnTable& o) const { return rows == o.rows; }
    bool operator==(const OwnTable& o) const { return shares(o) || all() == o.all(); }

private:
    Shared<Rows> rows;
    const Rows& all() const {
        static const Rows none;
        return rows ? *rows : none;
    }
    auto place(OwnV v) const { return std::ranges::lower_bound(all(), v, {}, &Pair<OwnV, T>::first); }
};
// What a local array of owners was given on some path here. Its elements are not told apart: a loop that frees each one
// looks like one that frees some, so 'Taken' stands for both. Where paths meet, the larger.
enum class OwnGiven : u8 { Once, Often, Taken };
struct OwnState {
    OwnTable<Shared<const OwnNode>> n;
    OwnTable<OwnFields> f; // by struct variable, or by the pointer variable that reaches the struct
    OwnTable<OwnGiven> arrays; // by variable
    Vec<const Var*> held;
    bool ended = false; // an error, or a call that does not come back: no path goes on from here
};
struct OwnVal {
    enum Kind : u8 { None, Pointer, Address, Local, Null, Owner, OwnerOf, Static, Function, Raw, View, ViewAt } k = None;
    bool zeroed = false, typed = false, fresh = false, table = false, thread_local_ = false, took = false;
    OwnV of = 0;
};

struct OwnFlow {
    Parser& p;
    OwnRules& r;
    const OwnBody& b;
    const Func* f;
    bool unsafe_fn;

    struct Var_ {
        const Var* v = nullptr;
        OwnT ty;
        u32 scope = 0;
        String name;
        bool pointer = false, owned = false, inferred = false, capable = true, unchecked = false, temporary = false, param = false;
        const StructDef* view = nullptr;
    };
    OrderedMap<OwnV, Var_> vars;
    Vec<OwnVal> vals;
    Vec<Vec<u32>> users;
    OrderedMap<String, OwnMaker> makers;
    OwnMaker mixed;
    i32 first_borrow = -1;
    OrderedMap<u64, OwnV> view_fields;
    UnorderedSet<OwnV> joined;
    bool locks_off = false, locks_only = false;
    Vec<const Var*> exit_held, kept_held;
    OwnState* s = nullptr;
    u32 cur = 0;
    Vec<OwnV> printing; // what the call being run was given, with a 'printf' as one call
    Vec<OwnV> temporaries, used; // results that end at the next call, and those the last call ended
    OwnV next_id;

    bool failed = false;
    SrcLoc fail_at{};
    String message;
    SrcLoc edge_at{}; // where paths meet: the jump that arrives
    bool told = false; // the error to report: the first one in the last sweep
    bool rehearsing = false;
    u32 split_at = 0;
    bool named_views = false;

    OwnFlow(Parser& p, OwnRules& r, const OwnBody& b) : p(p), r(r), b(b), f(b.f), unsafe_fn(r.unsafe(b.f)), next_id(u32(b.ins.size())) {
        vals.resize(b.ins.size() + 1);
        users.resize(b.ins.size());
        for (u32 i = 1; i < b.ins.size(); ++i)
            for (u32 v : b.ins[i].in) users[v].push_back(i);
    }

    const OwnIns& ins(OwnV v) const { return b.ins[v < b.ins.size() ? v : 0]; }
    bool is(OwnV v, OwnOp op) const { return v && v < b.ins.size() && b.ins[v].op == op; }
    bool is_cast(OwnV v) const { return is(v, OwnOp::Cast) && !ins(v).number && !ins(v).eq && !ins(v).in.empty(); }
    bool is_ptr(OwnV v) const { return ins(v).addr || OwnRules::ptr(ins(v).ty); }
    // What the pointer v points to.
    OwnT pointee(OwnV v) const { return ins(v).addr ? ins(v).ty : OwnRules::to(ins(v).ty); }

    void fail(SafeC code, String m) {
        if (failed) return;
        failed = true, message = with_code(m, code), fail_at = cur ? ins(cur).loc : edge_at;
        if (!fail_at.line) fail_at = b.loc;
    }
    // Safe C tells this at the return when it checks ownership, else at the end of the body.
    void fail_at_end(SafeC code, String m) {
        if (failed) return;
        fail(code, std::move(m));
        if (locks_only && b.end.line) fail_at = b.end;
    }
    bool in_unsafe() const { return unsafe_fn || (cur && ins(cur).unsafe); }
    bool in_unsafe_block() const { return !unsafe_fn && in_unsafe(); }
    String here() const {
        const char* file = "";
        u32 line = cur ? ins(cur).loc.line : 0;
        if (!line) return "";
        diag_line_file(line, &file, &line);
        return " on line " + std::to_string(line);
    }

    const Var_* var(OwnV v) const {
        auto it = vars.find(v);
        return it == vars.end() ? nullptr : &it->second;
    }
    String name_of(OwnV v) const {
        const Var_* x = var(v);
        if (x && x->name.empty() && !x->pointer) return x->ty.t && x->ty.t->kind == TypeKind::Array ? "this unnamed array" : "this unnamed struct";
        return !x || x->name.empty() ? String("this pointer") : "'" + x->name + "'";
    }
    const OwnNode* node(OwnV v) const { return node(*s, v); }
    static const OwnNode* node(const OwnState& st, OwnV v) {
        auto it = st.n.find(v);
        return it == st.n.end() ? nullptr : it->second.get();
    }
    static void put(OwnState& st, OwnV v, OwnNode n) { st.n[v] = std::make_shared<const OwnNode>(std::move(n)); }
    void put(OwnV v, OwnNode n) {
        // An owner known null points to nothing, so none of its fields owns anything.
        if (n.k == OwnNode::Own && n.null)
            if (s->f.find(v) != s->f.end()) s->f[v] = OwnFields{true, {}};
        put(*s, v, std::move(n));
    }
    template <class F>
    static void edit(OwnState& st, OwnV v, F&& change) {
        auto it = st.n.find(v);
        if (it == st.n.end()) return;
        OwnNode n = *it->second;
        change(n);
        st.n[v] = std::make_shared<const OwnNode>(std::move(n));
    }
    template <class F>
    void edit(OwnV v, F&& change) { edit(*s, v, change); }

    static bool ancestor(const OwnState& st, OwnV a, OwnV of) {
        for (usize i = 0; of && i <= st.n.size(); ++i) {
            if (of == a) return true;
            const OwnNode* n = node(st, of);
            of = n ? n->parent : 0;
        }
        return false;
    }
    static Vec<OwnV> ancestors(const OwnState& st, OwnV v) {
        Vec<OwnV> out;
        const OwnNode* n = node(st, v);
        for (OwnV q = n ? n->parent : 0; q && out.size() <= st.n.size();) {
            out.push_back(q);
            n = node(st, q);
            q = n ? n->parent : 0;
        }
        return out;
    }
    static OwnV root_of(const OwnState& st, OwnV v) {
        const Vec<OwnV> a = ancestors(st, v);
        return a.empty() ? v : a.back();
    }

    // What the program calls the pointer v.
    String written(OwnV v, int depth = 0) const {
        if (const Var_* x = var(v); x && !x->name.empty()) return x->name;
        if (depth > 8 || !v || v >= b.ins.size()) return "";
        const OwnIns& i = ins(v);
        if (i.op == OwnOp::Arg) return i.k < i64(f->params.size()) ? param_name(u32(i.k)) : String();
        if (i.op == OwnOp::Load) {
            const OwnV at = i.in[0];
            if (is(at, OwnOp::Field) && !var(at)) {
                const String base = written(ins(at).in[0], depth + 1);
                return base.empty() || ins(at).field < 0
                    ? String() : base + (is(ins(at).in[0], OwnOp::Slot) ? "." : "->") + OwnRules::field_name(ins(at).sd, ins(at).field);
            }
            return written(at, depth + 1);
        }
        if (is_cast(v) || i.op == OwnOp::Elem) return written(i.in[0], depth + 1);
        return "";
    }
    String param_name(u32 i) const {
        const usize k = i + (f->params.size() > r.params(f) ? f->hidden : 0);
        return k < f->params.size() ? String(OwnRules::name(f->params[k])) : String();
    }
    static String verb(StringView what) {
        return what == "use" || what == "the result" ? "used" : what == "write" ? "written through" : what == "test" ? "tested"
             : what == "copy" ? "copied" : what == "change" ? "changed" : String(what);
    }
    String ended(OwnV v, StringView what, StringView why) const {
        String n = written(v);
        bool past = false;
        for (StringView w : {"freed", "closed", "moved", "stored", "passed", "returned", "copied"}) past |= why.starts_with(w);
        return (n.empty() ? String("this pointer") : "'" + n + "'") + " is " + verb(what) + " after " + (past ? "it was " : "") + String(why)
             + "; use it before that, or get it again after";
    }
    const OwnNode* live(OwnV v, StringView what) {
        const OwnNode* n = node(v);
        if (!n) return fail(SafeC::ReadBeforeSet, name_of(v) + " may be unset here; give it a value on every path first"), nullptr;
        if (n->k != OwnNode::Dead) return n;
        if (!failed) split_at = n->joined_at;
        fail(SafeC::UseAfterEnd, ended(v, what, n->why.empty() ? StringView("it ended") : StringView(n->why)));
        return nullptr;
    }
    static OwnNode dead(String why) {
        OwnNode n;
        n.why = std::move(why);
        return n;
    }
    static OwnNode plain(OwnNode::Kind k) {
        OwnNode n;
        n.k = k;
        return n;
    }
    void kill(OwnV v, const String& why) {
        const OwnNode* n = node(v);
        if (n && n->k != OwnNode::Static) put(v, dead(why));
    }
    template <class F>
    void kill_if(F&& which, const String& why) {
        Vec<OwnV> out;
        for (const auto& [v, n] : s->n)
            if (n->k == OwnNode::Borrow && which(v)) out.push_back(v);
        if (out.empty()) return;
        // What hangs off one that ends ends too: nothing could end it later.
        Vec<OwnV> more;
        for (const auto& [v, n] : s->n)
            if (n->k == OwnNode::Borrow && !contains(out, v) && any_of(ancestors(*s, v), [&](OwnV a) { return contains(out, a); }))
                more.push_back(v);
        for (OwnV v : out) kill(v, why);
        for (OwnV v : more) kill(v, why);
    }
    void kill_descendants(OwnV of, const String& why) {
        kill_if([&](OwnV v) { return v != of && ancestor(*s, of, v); }, why);
    }
    // v and what it was borrowed from, up to the root.
    struct Line {
        Vec<Pair<OwnV, const OwnNode*>> of; // without those that are the pointer they were loaded from
        OwnV root = 0;
    };
    Line line(OwnV v) const {
        Line l{{}, v};
        for (usize i = 0; v && i <= s->n.size(); ++i) {
            const OwnNode* n = node(l.root = v);
            if (!(n && n->k == OwnNode::Borrow && n->same)) l.of.push_back({v, n});
            v = n ? n->parent : 0;
        }
        return l;
    }
    // x and v are in different fields of one struct, whose owners are separate trees.
    static bool disjoint(const Line& x, const Line& v) {
        for (usize i = 0; i < x.of.size(); ++i) {
            const auto j = std::ranges::find(v.of, x.of[i].first, &Pair<OwnV, const OwnNode*>::first);
            if (j == v.of.end()) continue;
            if (!i || j == v.of.begin()) return false;
            const OwnNode *m = x.of[i - 1].second, *n = (j - 1)->second;
            return m && n && m->field >= 0 && n->field >= 0 && m->field != n->field && m->record == n->record;
        }
        return false;
    }
    bool disjoint(OwnV x, OwnV v) const { return disjoint(line(x), line(v)); }
    void mark_field(OwnV res) {
        if (!is(res, OwnOp::Field) || ins(res).field < 0 || !ins(res).sd || ins(res).sd->is_union) return;
        const OwnNode* n = node(res);
        if (n && n->k == OwnNode::Borrow) edit(res, [&](OwnNode& x) { x.field = ins(res).field, x.record = ins(res).sd; });
    }

    // ---- The owning fields of a struct, by path

    void leaves(const StructDef* sd, Vec<u32>& at, Vec<Vec<u32>>& out) const {
        if (!sd || !sd->complete || sd->is_union || !r.mine(sd) || at.size() > 8) return;
        for (usize i = 0; i < sd->fields.size(); ++i) {
            if (sd->fields[i].in_union) continue;
            const OwnT t = r.field(sd, i);
            at.push_back(u32(i));
            if (OwnRules::ptr(t) && OwnRules::owned(t)) out.push_back(at);
            else if (const StructDef* in_ = OwnRules::rec(t.t)) leaves(in_, at, out);
            at.pop_back();
        }
    }
    Vec<Vec<u32>> leaves(const StructDef* sd) const {
        Vec<Vec<u32>> out;
        Vec<u32> at;
        leaves(sd, at, out);
        return out;
    }
    struct Place {
        OwnV root = 0;
        Vec<u32> path;
        explicit operator bool() const { return root; }
    };
    Place place(OwnV at) const {
        Place pl;
        while (is(at, OwnOp::Field) && !var(at)) pl.path.push_back(u32(ins(at).field)), at = ins(at).in[0];
        std::reverse(pl.path.begin(), pl.path.end());
        if (const Var_* x = var(at); x && !x->pointer) pl.root = at;
        else if (is(at, OwnOp::Load))
            if (const Var_* y = var(ins(at).in[0]); y && y->pointer) pl.root = ins(at).in[0];
        return pl;
    }
    Place place_of(OwnV v) const {
        for (int i = 0; i < 8 && is_cast(v); ++i) v = ins(v).in[0];
        return place(v);
    }
    const StructDef* record_under(OwnV root) const {
        const Var_* x = var(root);
        return x ? OwnRules::rec(x->pointer ? (x->ty.t ? x->ty.t->base : nullptr) : x->ty.t) : nullptr;
    }
    const StructDef* place_record(OwnV root, const Vec<u32>& path) const {
        const StructDef* sd = record_under(root);
        for (u32 i : path) sd = sd && i < sd->fields.size() ? OwnRules::rec(sd->fields[i].ty) : nullptr;
        return sd;
    }
    String path_name(OwnV root, const Vec<u32>& path) const {
        const Var_* x = var(root);
        String out = x ? x->name : String();
        const bool ptr = x && x->pointer;
        if (path.empty() && ptr) return "'*" + out + "'";
        const StructDef* sd = record_under(root);
        if (out.empty() && sd) out = "(unnamed struct" + (sd->name ? " " + String(interner().name(sd->name)) : String()) + ")";
        bool first = true;
        for (u32 i : path) {
            out += first && ptr ? "->" : ".";
            out += sd && i < sd->fields.size() ? OwnRules::field_name(sd, i32(i)) : std::to_string(i);
            sd = sd && i < sd->fields.size() ? OwnRules::rec(sd->fields[i].ty) : nullptr;
            first = false;
        }
        return "'" + out + "'";
    }
    static Vec<u32> joined_path(const Vec<u32>& a, const Vec<u32>& c) {
        Vec<u32> out = a;
        for (u32 x : c) out.push_back(x);
        return out;
    }
    Optional<Vec<u32>> full_field(OwnV root, const Vec<u32>& prefix) const {
        auto it = s->f.find(root);
        for (const auto& l : leaves(place_record(root, prefix))) {
            Vec<u32> full = joined_path(prefix, l);
            if (it == s->f.end() || !it->second.empty(full)) return full;
        }
        return {};
    }
    void set_fields(OwnV root, const Vec<u32>& prefix, bool empty) {
        OwnFields& fs = s->f[root];
        if (prefix.empty()) {
            fs = {};
            fs.all_empty = empty;
            return;
        }
        for (const auto& l : leaves(place_record(root, prefix))) fs.set(joined_path(prefix, l), empty);
    }

    // ---- Owners

    static bool holds(const OwnNode& n) { return (n.k == OwnNode::Own && !n.null) || (n.k == OwnNode::Dead && n.leaky); }
    const OwnMaker* family_maker(const String& family) {
        return &makers.try_emplace("=" + family, OwnMaker{"", {family}, family}).first->second;
    }
    const OwnMaker* join_makers(const OwnMaker* x, const OwnMaker* y) {
        if (x == y || !x || !y) return x == y ? x : nullptr;
        if (x->family != y->family) return &mixed;
        return x->closers == y->closers ? x : family_maker(x->family);
    }
    bool lost(OwnV a, StringView when) {
        const OwnNode* n = node(a);
        if (!n || !holds(*n)) return false;
        if (n->awaits)
            return fail(SafeC::MayLeak,
                        name_of(a) + " still owns its memory " + String(when) + " if 'realloc' failed; keep the result in another variable, "
                        "and where that is null free " + name_of(a)), true;
        const Var_* x = var(a);
        fail(SafeC::MayLeak, name_of(a) + (n->k == OwnNode::Dead ? " may still own memory " : " still owns memory ") + String(when)
             + (n->k == OwnNode::Dead ? ", since not every path frees it" : "") + "; free it first, or give it away"
             + (x && x->inferred ? " (it is an owner, since what it starts with is one)" : ""));
        return true;
    }
    // The local variable whose array of owners the pointer 'at', which borrows from v, reaches: 0 for none. Fields of the
    // variable outside its arrays are in 'f'.
    OwnV owner_array(const OwnState& st, OwnV v, OwnV at) const {
        const OwnV root = root_of(st, v);
        const Var_* x = var(root);
        if (!x || x->pointer || !has_owner_array(x->ty)) return 0;
        return place_of(at).root != root || has_owner_array(pointee(bare(at))) ? root : 0;
    }
    bool has_owner_array(OwnT t) const {
        if (t.t && t.t->kind == TypeKind::Array) return r.static_owns(t);
        const StructDef* sd = OwnRules::rec(t.t);
        if (!sd || !sd->complete || !r.mine(sd)) return false;
        for (usize i = 0; i < sd->fields.size(); ++i)
            if (has_owner_array(r.field(sd, i))) return true;
        return false;
    }
    void taken_from(OwnV v, OwnV at) {
        if (const OwnV a = owner_array(*s, v, at); s->arrays.find(a) != s->arrays.end()) s->arrays[a] = OwnGiven::Taken;
    }
    // An array ends that was given an owner, and nothing was taken out of it.
    bool lost_elements(OwnV a, StringView when) {
        const auto it = s->arrays.find(a);
        if (it == s->arrays.end() || it->second == OwnGiven::Taken) return false;
        fail(SafeC::MayLeak, name_of(a) + " was given memory to own, and nothing is taken out of it " + String(when)
             + "; free each element (free(_Take(...))), or give it away");
        return true;
    }
    bool lost_field(OwnV v, StringView when) {
        const auto full = full_field(v, {});
        if (!full) return false;
        const Var_& x = *var(v);
        fail(SafeC::MayLeak, path_name(v, *full) + " may still own memory " + String(when) + "; "
             + (x.param ? "an '_Empties' parameter is left empty"
                : !x.v || x.name.empty() ? "give the struct a name, so that the field can be freed"
                         : "free it, or pass the struct to a function whose parameter is '_Empties'"));
        return true;
    }
    void leaks() {
        for (const auto& [v, n] : s->n) {
            if (!holds(*n)) continue;
            const Var_* x = var(v);
            const bool variable = x && x->owned && !x->name.empty();
            const OwnVal* val_ = val(v);
            const bool result = !variable && val_ && val_->k == OwnVal::Owner && !(val_->took && v < users.size() && users[v].empty());
            if (variable) return void(lost(v, "when the function returns"));
            if (result && n->awaits)
                return fail(SafeC::MayLeak, "if 'realloc' fails, the block it was given is still allocated and nothing holds it; put the block in an "
                            "'_Owned' variable first, and free that where the result is null");
            if (result) return fail(SafeC::MayLeak,
                                    "this call's result owns memory that is never freed; keep it in an '_Owned' variable, and free it");
        }
    }
    const Plugin::Block& block_of(u32 step) const { return b.blocks[ins(step).block]; }
    u32 block_end(u32 step) const { return block_of(step).first + block_of(step).count; }
    // 'if ((p = f()) == NULL)' tests the value that was stored, not a load of p.
    OwnV just_stored_to(OwnV v, u32 at) const {
        for (int i = 0; v && i < 4; ++i) {
            for (u32 k = block_of(at).first; k < at; ++k) {
                if (!is(k, OwnOp::Store) || ins(k).in[0] != v) continue;
                for (u32 q = k + 1; q <= at; ++q) {
                    if (q == at) return ins(k).in[1];
                    const OwnOp op = ins(q).op;
                    if (op != OwnOp::Null && op != OwnOp::Num && op != OwnOp::Const && op != OwnOp::Cast && op != OwnOp::Cmp && op != OwnOp::Not) break;
                }
            }
            v = is_cast(v) ? ins(v).in[0] : 0;
        }
        return 0;
    }
    bool null_constant(OwnV v) const {
        for (int i = 0; i < 4 && is_cast(v); ++i) v = ins(v).in[0];
        return is(v, OwnOp::Null);
    }
    struct NullTest {
        OwnV at = 0; // the variable or field that was read
        bool null_when = false;
        OwnV load = 0;
        explicit operator bool() const { return at; }
    };
    NullTest null_test(OwnV c, u32 branch) const {
        bool flip = false;
        for (int i = 0; i < 16 && c; ++i) {
            const OwnIns& x = ins(c);
            if (x.op == OwnOp::Not) {
                flip = !flip, c = x.in[0];
                continue;
            }
            OwnV ptr = 0;
            bool eq = false;
            if (x.op == OwnOp::Cast && x.eq) {
                ptr = x.in[0];
            } else if (x.op == OwnOp::Cmp && !x.ord) {
                ptr = null_constant(x.in[1]) ? x.in[0] : null_constant(x.in[0]) ? x.in[1] : 0;
                eq = x.eq;
            }
            if (!ptr) return {};
            const bool null_when = eq != flip;
            if (is(ptr, OwnOp::Load)) return {ins(ptr).in[0], null_when, ptr};
            return {just_stored_to(ptr, branch), null_when, 0};
        }
        return {};
    }
    // What v's object owns changes: every other borrow with its root ends.
    void mutate(OwnV v, const String& why, bool keep_blocks = false) {
        const OwnNode* n = live(v, "change");
        if (!n) return;
        if (n->k == OwnNode::Static) return fail(SafeC::NotTheOwner,
                                                 "this points to static data, which owns nothing, so nothing in it can be freed or moved");
        if (n->k == OwnNode::Borrow && !n->capable)
            return fail(SafeC::NotTheOwner,
                        "this pointer is 'const' or was made from one that is, so what its object owns can't be changed through it; "
                        "take a pointer that is not 'const'");
        const OwnV root = root_of(*s, v);
        if (!keep_blocks && is(root, OwnOp::Arg) && r.named_pool(f, u32(ins(root).k)))
            return fail(SafeC::PoolEnded,
                        "'" + param_name(u32(ins(root).k)) + "' is the pool of an '_In_pool_of' parameter, so callers rely on its blocks "
                        "staying alive across this call, and this may free some; only allocate from it here");
        const Vec<OwnV> anc = ancestors(*s, v);
        const Line to = line(v);
        kill_if(
            [&](OwnV x) {
                if (keep_blocks && in_block(x)) return false;
                // (A load of a pointer that goes on is that pointer.)
                const OwnNode* q = node(x);
                while (q && q->k == OwnNode::Borrow && q->same) x = q->parent, q = node(x);
                if (x == v || contains(anc, x)) return false;
                const Line l = line(x);
                return l.root == root && !disjoint(l, to);
            },
            why);
    }
    bool is_null(OwnV v) const {
        const OwnVal* x = val(v);
        if (!x) return false;
        if (x->k == OwnVal::Null) return true;
        const OwnNode* n = x->k == OwnVal::Pointer ? node(x->of) : nullptr;
        return n && n->k == OwnNode::Static && n->only_null;
    }

    // ---- Pools

    bool in_block(OwnV x) const { return in_block(*s, x); }
    static bool in_block(const OwnState& st, OwnV x) {
        for (int i = 0; x && i < 1000; ++i) {
            const OwnNode* n = node(st, x);
            if (!n || n->k != OwnNode::Borrow) return false;
            if (n->block) return true;
            x = n->parent;
        }
        return false;
    }
    bool in_pool_field_of_param(OwnV v, i32 k) const {
        if (!is(v, OwnOp::Load)) return false;
        const OwnV slot = ins(v).in[0];
        const Var_* x = var(slot);
        if (!x || x->v || !is(slot, OwnOp::Slot)) return field_of_param(v, k);
        bool any = false;
        for (u32 u : users[slot]) {
            if (ins(u).op == OwnOp::Load) continue;
            if (ins(u).op != OwnOp::Store || ins(u).in[1] != slot) return false;
            if (is(ins(u).in[0], OwnOp::Null)) continue;
            if (!field_of_param(ins(u).in[0], k)) return false;
            any = true;
        }
        return any;
    }
    bool field_of_param(OwnV v, i32 k) const {
        for (int depth = 0; depth < 64; ++depth) {
            if (!is(v, OwnOp::Load)) return false;
            const OwnV at = ins(v).in[0];
            if (is(at, OwnOp::Field)) {
                if (OwnRules::kind(ins(at).ty) != OwnKind::InPool) return false;
                v = ins(at).in[0];
                continue;
            }
            auto sl = b.slots.find(at);
            if (!depth || sl == b.slots.end() || sl->second.param != k) return false;
            for (u32 u : users[at])
                if (ins(u).op != OwnOp::Load && !(ins(u).op == OwnOp::Store && ins(u).in[1] == at && is(ins(u).in[0], OwnOp::Arg))) return false;
            return true;
        }
        return false;
    }
    bool block_pointer(OwnV v) const {
        const OwnVal* x = val(v);
        if (!x || x->k != OwnVal::Pointer) return false;
        return in_block(x->of) || r.pool_struct(pointee(v).t);
    }
    OwnHome home_of(OwnV v) const {
        const OwnVal* x = val(v);
        if (!x || (x->k != OwnVal::Pointer && x->k != OwnVal::Address)) return {};
        const OwnNode* n = node(x->of);
        return n && n->k == OwnNode::Borrow ? n->home : OwnHome{};
    }
    OwnHome handle_home(OwnV arg) const {
        if (const OwnVal* x = val(arg); x && x->k == OwnVal::OwnerOf) return {x->of, {}, nullptr, -1};
        if (is(arg, OwnOp::Load) && is(ins(arg).in[0], OwnOp::Field) && OwnRules::owned(ins(ins(arg).in[0]).ty))
            return field_home(ins(arg).in[0], ins(ins(arg).in[0]).field);
        return home_of(arg);
    }
    // The pool owned by field i of the struct that the field address at is in.
    OwnHome field_home(OwnV at, i32 i) const {
        Place pl = place(at);
        if (i < 0 || !pl || pl.path.empty()) return {};
        pl.path.pop_back();
        return {pl.root, pl.path, ins(at).sd, i};
    }
    String field_name(const OwnHome& h) const {
        const Var_* x = var(h.root);
        Vec<u32> path = h.path;
        path.push_back(u32(h.field));
        return x ? path_name(h.root, path) : String("'this field'");
    }
    // The owning field at 'at' was emptied: each '_In_pool_of' field that names it is
    // set to null before any call, branch or return.
    void dependents_nulled(u32 op, OwnV at, StringView what) {
        if (!is(at, OwnOp::Field)) return;
        Vec<i32> need = r.pool_dependents(ins(at).sd, ins(at).field);
        if (need.empty() || failed) return;
        const OwnHome h = field_home(at, ins(at).field);
        if (!h)
            return fail(SafeC::PoolLifetime,
                        "'" + OwnRules::field_name(ins(at).sd, need[0]) + "' points into the pool '" + OwnRules::field_name(ins(at).sd, ins(at).field)
                        + "' owns, and is set to null with it; reach the struct through a variable");
        for (u32 i = op + 1; i < block_end(op) && !need.empty(); ++i) {
            const OwnIns& q = ins(i);
            if (q.op == OwnOp::Store) {
                if (is(q.in[0], OwnOp::Null) && is(q.in[1], OwnOp::Field)) {
                    const OwnHome sh = field_home(q.in[1], ins(q.in[1]).field);
                    if (sh.root == h.root && sh.path == h.path) std::erase(need, ins(q.in[1]).field);
                }
                continue;
            }
            if (q.op == OwnOp::Load && is(q.in[0], OwnOp::Field) && contains(need, ins(q.in[0]).field)) break;
            if (q.op == OwnOp::Call || q.op >= OwnOp::If) break;
        }
        if (need.empty()) return;
        OwnHome d = h;
        d.field = need[0];
        fail(SafeC::PoolLifetime, field_name(d) + " points into the pool " + field_name(h) + " held, which " + String(what) + "; set " + field_name(d)
             + " to null right after, before any call, branch or return");
    }
    String home_name(const OwnHome& h) const {
        if (h.field >= 0) return "the pool " + field_name(h);
        if (is(h.root, OwnOp::Arg)) return "the pool of parameter '" + param_name(u32(ins(h.root).k)) + "'";
        return "the pool " + name_of(h.root);
    }
    void forget_homes(OwnV a) {
        for (auto& [v, n] : s->n)
            if (n->home.root == a) edit(v, [](OwnNode& x) { x.home = {}; });
    }

    // ---- Moving

    // v is about to mean something else: its borrows now hang off its parent.
    void reparent(OwnV v) {
        const OwnNode* n = node(v);
        const OwnV up = n ? n->parent : 0;
        const bool blk = in_block(v);
        for (auto& [k, x] : s->n)
            if (x->parent == v) {
                if (up) edit(k, [&](OwnNode& y) { y.hang(up), y.block |= blk; });
                else put(k, dead("its source was given another value"));
            }
    }
    void move_owner(OwnV v, const String& why) {
        const OwnNode* n = live(v, why);
        if (!n) return;
        if (n->k != OwnNode::Own) return fail(SafeC::NotTheOwner, "this is not an owner");
        const String w = why + here();
        kill_descendants(v, w);
        put(v, dead(w));
    }
    void set_node(OwnV v, OwnNode n) { reparent(v), put(v, std::move(n)); }
    OwnNode borrow(OwnV parent, bool capable) const { return borrow(*s, parent, capable); }
    static OwnNode borrow(const OwnState& st, OwnV parent, bool capable) {
        if (parent) {
            const OwnNode* q = node(st, parent);
            if (!q || q->k == OwnNode::Dead) return dead(q ? q->why : String("its source ended"));
        }
        OwnNode n;
        n.k = OwnNode::Borrow, n.parent = parent, n.capable = capable;
        return n;
    }
    static bool capable(const OwnNode* n) { return n && (n->k == OwnNode::Own || n->capable); }
    OwnVal* val(OwnV v) { return v && v < vals.size() && vals[v].k != OwnVal::None ? &vals[v] : nullptr; }
    const OwnVal* val(OwnV v) const { return const_cast<OwnFlow*>(this)->val(v); }
    static OwnVal mk(OwnVal::Kind k, OwnV of = 0) {
        OwnVal v;
        v.k = k, v.of = of;
        return v;
    }
    // The live node behind a pointer: 0 for null and static data. False once something failed.
    bool base(OwnV v, StringView what, OwnV& out) {
        out = 0;
        const OwnVal* x = val(v);
        if (!x) return fail(SafeC::NoOwnershipRule, String(what) + ": --strict has no rule for where this pointer comes from"), false;
        switch (x->k) {
            case OwnVal::Pointer:
            case OwnVal::Address: return out = x->of, live(out, what) != nullptr;
            case OwnVal::OwnerOf: return out = v, live(out, what) != nullptr;
            case OwnVal::Local: return out = x->of, true;
            case OwnVal::Raw:
                if (in_unsafe()) return true;
                return fail(SafeC::UncheckedPointer, "an '_Unchecked' pointer is followed only inside '__unsafe'"), false;
            case OwnVal::View:
            case OwnVal::ViewAt: return fail(SafeC::ViewUse, "a '_View' struct is used field by field"), false;
            case OwnVal::Owner:
                if (!node(v)) return fail(SafeC::UseAfterEnd, "this owner was already moved; it can't be used again"), false;
                return out = v, live(v, what) != nullptr;
            default: return true;
        }
    }
    bool static_base(OwnV at) const {
        const OwnNode* n = at ? node(at) : nullptr;
        return !at || (n && n->k == OwnNode::Static);
    }
    OwnV bare(OwnV v) const {
        for (int i = 0; i < 8 && is_cast(v); ++i) v = ins(v).in[0];
        return v;
    }
    const OwnNode* owner_node(OwnV arg) const {
        const OwnV a = bare(arg);
        const OwnVal* x = val(a);
        const OwnNode* n = x && x->k == OwnVal::OwnerOf ? node(x->of) : node(a);
        return n ? n : node(arg);
    }
    // Reports freeing arg with a function that what made it does not name.
    bool made_for_another(OwnV arg, const String& family, const String& name) {
        const OwnNode* n = owner_node(arg);
        if (!n || n->k != OwnNode::Own || !n->made || n->null || contains(n->made->closers, family)) return false;
        const OwnMaker& m = *n->made;
        if (m.unsaid)
            fail(SafeC::WrongDeallocator,
                 "several functions free this library's struct; say on the declaration which one does, as in '_Owned_by(\"" + name + "\")'");
        else if (m.closers.empty())
            fail(SafeC::WrongDeallocator,
                 "this comes from different allocators on different paths, which different functions free; free it on each path");
        else if (m.name.empty())
            fail(SafeC::WrongDeallocator, "this is declared as freed by '" + m.closers[0] + "', not '" + name + "'"
                 + (family == "free" ? "" : "; if '" + name + "' frees it, declare it '_Owned_by(\"" + name + "\")'"));
        else
            fail(SafeC::WrongDeallocator, "this was made by '" + m.name + "', so '" + m.closers[0] + "' must free it, not '" + name + "'");
        return true;
    }
    UnorderedMap<String, const Func*> by_name;
    const Func* function_named(const String& n) {
        if (by_name.empty())
            for (const OwnFnDecl& d : r.decls) by_name.try_emplace(String(OwnRules::name(d.f)), d.f);
        auto it = by_name.find(n);
        return it == by_name.end() ? nullptr : it->second;
    }
    bool library_record(OwnT a) const { // a: a pointer
        a = OwnRules::elem(a);
        const StructDef* sd = OwnRules::ptr(a) ? OwnRules::rec(a.t->base) : nullptr;
        return sd && !r.mine(sd);
    }
    String family_of(const Vec<String>& closers) {
        if (contains(closers, String("free"))) return "free";
        auto it = r.dealloc_arg.find(closers[0]);
        const Func* d = it == r.dealloc_arg.end() ? nullptr : function_named(closers[0]);
        if (d && r.ours(d) && !r.contracted(d) && it->second < r.params(d)) {
            const OwnT t = r.param(d, it->second);
            if (!OwnRules::owned_by(t).empty() || !library_record(t)) return OwnRules::freed_by(t);
            const String usual = library_closer(t);
            return usual.empty() ? closers[0] : usual;
        }
        return closers[0];
    }
    // What frees a library's struct when its declaration names nothing: '?' if several functions do.
    String library_closer(OwnT a) {
        a = OwnRules::elem(a);
        const StructDef* sd = OwnRules::ptr(a) ? OwnRules::rec(a.t->base) : nullptr;
        const StringView tag = sd ? interner().name(sd->name) : StringView();
        if (tag == "__ftl_FILE" || tag == "_IO_FILE" || tag == "__sFILE" || tag == "FILE") return "fclose";
        String out;
        for (const auto& [n, i] : r.dealloc_arg) {
            const Func* d = function_named(n);
            if (!d || (r.ours(d) && !r.contracted(d)) || i >= r.params(d)) continue;
            const OwnT t = r.param(d, i);
            if (!OwnRules::ptr(t) || !OwnRules::same(t.t->base, a.t->base)) continue;
            if (!out.empty() && out != n) return "?";
            out = n;
        }
        return out;
    }
    // The maker of an owner that came out of a place of this type. Null for a library's struct.
    const OwnMaker* declared_maker(OwnT t) {
        if (!t || !OwnRules::owned(t)) return nullptr;
        if (OwnRules::owned_by(t).empty() && library_record(t)) {
            const String usual = library_closer(t);
            if (usual == "?") return &makers.try_emplace("?", OwnMaker{"", {}, "", true}).first->second;
            return usual.empty() ? nullptr : family_maker(usual);
        }
        return family_maker(OwnRules::freed_by(t));
    }
    // The declared type of the owner at an address.
    OwnT declared_type(OwnV at) const {
        if (field_in(at)) return ins(field_in(at)).ty;
        if (is(at, OwnOp::Load) && owner_out_value(at)) return OwnRules::to(var(ins(at).in[0])->ty);
        if (const OwnV g = addr_root(at); is(g, OwnOp::Global)) return ins(g).ty;
        if (const Var_* x = var(at); x && x->v && !OwnRules::owned_by(x->ty).empty()) return x->ty;
        return {};
    }
    bool forgets_maker(OwnV arg, OwnT dest, const String& where, String need = "") {
        const OwnV a = bare(arg);
        const OwnNode* n = owner_node(arg);
        if (!n || n->k != OwnNode::Own || !n->made || n->null) return false;
        const OwnMaker& m = *n->made;
        const OwnT at{ins(a).addr ? nullptr : ins(a).ty.t, ins(a).ty.s, ins(a).ty.l};
        const bool library = at.t && library_record(at);
        if (need.empty() && OwnRules::owned_by(dest).empty() && (library || (dest && library_record(dest)))) {
            const String usual = library_closer(library || !dest ? at : dest);
            if (m.unsaid || (m.family != "free" && (usual.empty() || m.family == usual))) return false;
            if (m.family != "free")
                fail(SafeC::WrongDeallocator,
                     "only '" + m.family + "' may free this, but " + where + (usual == "?" ? " does not say so" : " is freed by '" + usual + "'")
                     + "; annotate it '_Owned_by(\"" + m.family + "\")'");
            else
                fail(SafeC::WrongDeallocator,
                     "'malloc' made this library's struct, but " + where + " is read as one the library made; free it in this function");
            return true;
        }
        if (need.empty()) need = OwnRules::freed_by(dest);
        if (m.family == need) return false;
        if (m.closers.empty()) return made_for_another(arg, need, need);
        fail(SafeC::WrongDeallocator,
             (m.name.empty() ? "this is declared as freed by '" + m.family + "'" : "this was made by '" + m.name + "', so '" + m.closers[0] + "' must free it")
             + ", but " + where + " is freed by '" + need + "'" + (m.family == "free" ? "" : "; annotate it '_Owned_by(\"" + m.family + "\")'"));
        return true;
    }
    void take_owner(OwnV v, const String& why) {
        const OwnVal* x = val(v);
        if (!x) return fail(SafeC::NoOwnershipRule, "--strict has no rule for where this pointer comes from, so it can't be " + why);
        if (x->k == OwnVal::Null) return;
        if (x->k == OwnVal::Owner) {
            const OwnNode* n = node(v);
            if (!n || n->k != OwnNode::Own) return fail(SafeC::UseAfterEnd, "this can't be " + why + ": it was already moved");
            return move_owner(v, why);
        }
        if (x->k == OwnVal::OwnerOf) {
            const OwnV of = x->of;
            if (live(v, why)) move_owner(of, why);
            return;
        }
        if (joined.contains(v))
            return fail(SafeC::NotTheOwner,
                        "this can't be " + why + ": an owner picked with '?:' is borrowed, not moved; pick it in an 'if' and an 'else'");
        if (x->k == OwnVal::Pointer && in_block(x->of))
            return fail(SafeC::NotTheOwner,
                        "this can't be " + why + ": it is a block of a pool, and other blocks may still point to it; a pool's blocks are "
                        "freed together, by destroying the pool");
        fail(SafeC::NotTheOwner,
             "this can't be " + why + ": it is a borrow, not an owner; move a field out with '_Take(...)', or pass an '_Owned' variable");
    }

    // ---- Addresses

    // The field an address is in, or is an element of: the step that made its address.
    OwnV field_in(OwnV at) const {
        while (at && at < b.ins.size()) {
            const OwnIns& i = ins(at);
            if (i.op == OwnOp::Field) return i.field >= 0 ? at : 0;
            if (i.op != OwnOp::Elem) return 0;
            at = i.in[0];
        }
        return 0;
    }
    bool in_static_field(OwnV at) const {
        const OwnV x = field_in(at);
        return x && OwnRules::kind(ins(x).ty) == OwnKind::Static;
    }
    bool is_static(OwnV v) const {
        const OwnVal* x = val(v);
        if (!x || thread_local_value(v)) return false;
        if (x->k == OwnVal::Null || (x->k == OwnVal::Static && !x->thread_local_)) return true;
        const OwnNode* n = x->k == OwnVal::Pointer ? node(x->of) : nullptr;
        return n && n->k == OwnNode::Static;
    }
    OwnV addr_root(OwnV v) const {
        for (int i = 0; v && i < 16; ++i) {
            const OwnOp op = ins(v).op;
            if ((op == OwnOp::Cast || op == OwnOp::Field || op == OwnOp::Elem) && !ins(v).in.empty()) v = ins(v).in[0];
            else break;
        }
        return v;
    }
    bool named_global(OwnV at) const {
        const OwnV x = addr_root(at);
        return is(x, OwnOp::Global) || (is(x, OwnOp::Call) && ins(x).fn && OwnRules::errno_fn(OwnRules::name(ins(x).fn)));
    }
    bool thread_local_value(OwnV v) const {
        if (const OwnVal* x = val(v); x && x->thread_local_) return true;
        const OwnV q = addr_root(v);
        if (const OwnVal* x = val(q); x && x->thread_local_) return true;
        return is(q, OwnOp::Global) && ins(q).var && ins(q).var->tls;
    }
    const OwnRules::Object* object(const Var* g) const {
        auto it = r.global_at.find(g);
        return it == r.global_at.end() ? nullptr : &r.globals[it->second];
    }
    bool unsafe_var(const Var* g) const {
        const OwnRules::Object* o = object(g);
        const StrictDecl* d = p.strict_ann(g);
        return (o && o->unsafe) || (d && d->own.has(Ann::Unsafe));
    }
    // The type of the function pointer kept here is this program's.
    bool typed_place(OwnV at) const {
        if (const Var_* x = var(at)) return x->v;
        if (const OwnV q = field_in(at)) return r.mine(ins(q).sd);
        const OwnV g = addr_root(at);
        const OwnRules::Object* o = is(g, OwnOp::Global) ? object(ins(g).var) : nullptr;
        return o && r.mine(o->loc);
    }
    bool fits_bytes(const Type* t) const { return OwnRules::rec(t) && r.bytes_struct(t); }
    // Is this a pointer of a view parameter that may not change it?
    bool fixed_part(OwnV at) const {
        if (!is(at, OwnOp::Field)) return false;
        const OwnVal* x = val(ins(at).in[0]);
        return x && x->k == OwnVal::ViewAt && OwnRules::view_pointers(view_in(x->of)).size() != 1;
    }
    // The other half of a '_Take'.
    u32 take_store(u32 load) const {
        for (u32 i = load + 1; i < block_end(load); ++i)
            if (ins(i).op == OwnOp::Store && ins(i).take) return i;
        return load;
    }
    u32 take_load(u32 store) const {
        for (u32 i = store; i-- > block_of(store).first;)
            if (ins(i).op == OwnOp::Load && ins(i).take) return i;
        return 0;
    }
    const OwnSlot* param_slot(OwnV slot) const {
        auto it = b.slots.find(slot);
        return it != b.slots.end() && it->second.param >= 0 ? &it->second : nullptr;
    }
    bool is_main() const { return OwnRules::name(f) == "main"; }
    // The parameter 'char *_Static const *argv' that at is in: 'argv[i]'.
    const OwnSlot* static_table(OwnV at) const {
        while (is(at, OwnOp::Elem)) at = ins(at).in[0];
        const OwnSlot* x = is(at, OwnOp::Load) ? param_slot(ins(at).in[0]) : nullptr;
        return x && (OwnRules::to_static(x->ty) || is_main()) ? x : nullptr;
    }
    bool marked_unchecked(OwnV at) const {
        if (const Var_* x = var(at)) return x->unchecked || (x->v && OwnRules::kind(x->ty) == OwnKind::Unchecked);
        if (is(at, OwnOp::Load))
            if (const OwnSlot* x = param_slot(ins(at).in[0])) return OwnRules::to_unchecked(x->ty);
        const OwnV q = field_in(at);
        return q && OwnRules::kind(ins(q).ty) == OwnKind::Unchecked;
    }
    void to_unchecked(OwnV v) {
        const OwnVal* x = val(v);
        if (!x) return fail(SafeC::NoOwnershipRule, "--strict has no rule for where this pointer comes from");
        if (x->k == OwnVal::Raw) return;
        if (x->k == OwnVal::Owner) return fail(SafeC::MayLeak, "this owner would be lost; keep it in an '_Owned' variable");
        if (x->k == OwnVal::Function || (x->k == OwnVal::Local && var(x->of) && var(x->of)->pointer))
            return fail(SafeC::UncheckedPointer, "this can't be kept as an '_Unchecked' pointer");
        OwnV at;
        base(v, "copied", at);
    }
    const Func* named_function(OwnV a) const {
        a = bare(a);
        return is(a, OwnOp::Fn) ? ins(a).fn : nullptr;
    }
    bool checked_callback(const OwnIns& c, const OwnCallback& cb) const {
        const usize skip = c.fn ? 0 : 1;
        if (cb.cb + skip >= c.in.size()) return false;
        const Func* g = named_function(c.in[cb.cb + skip]);
        const Var* v = g ? param_var(g, cb.pos) : nullptr;
        return v && r.callback_users.contains(v);
    }
    const Var* param_var(const Func* g, u32 i) const {
        const usize k = i + (g->params.size() > r.params(g) ? g->hidden : 0);
        return k < g->params.size() ? g->params[k] : nullptr;
    }
    bool callback_user_only(OwnV v) const {
        if (users[v].empty()) return false;
        for (u32 u : users[v]) {
            const OwnIns& c = ins(u);
            const Optional<OwnCallback> cb = c.op == OwnOp::Call && c.fn ? r.callback(c.fn) : Optional<OwnCallback>{};
            if (!cb || !checked_callback(c, *cb)) return false;
            for (usize i = 0; i < c.in.size(); ++i)
                if (c.in[i] == v && i != cb->user) return false;
        }
        return true;
    }
    bool owner_out_var(OwnV a) const {
        const OwnSlot* x = param_slot(a);
        return x && OwnRules::owner_out(x->ty);
    }
    bool owner_out_value(OwnV v) const { return is(v, OwnOp::Load) && owner_out_var(ins(v).in[0]); }

    bool untested_use_ok(OwnV v, int depth = 0) const {
        for (u32 u : users[v]) {
            const OwnIns& x = ins(u);
            if (x.op == OwnOp::Cast) {
                if (x.eq || (depth < 8 && untested_use_ok(u, depth + 1))) continue;
                return false;
            }
            if (x.op == OwnOp::Cmp) continue;
            if (x.op == OwnOp::Call && x.fn) {
                if (OwnRules::plain(OwnRules::name(x.fn)) == "free") continue;
                bool ok = r.ours(x.fn);
                for (usize i = 0; i < x.in.size(); ++i)
                    if (x.in[i] == v) ok &= i < r.params(x.fn) && OwnRules::nullable(r.param(x.fn, i));
                if (ok) continue;
            }
            return false;
        }
        return true;
    }
    void untested(OwnV slot, OwnV res, const String& what) {
        const OwnNode* n = node(slot);
        if (n && n->untested && !untested_use_ok(res))
            fail(SafeC::MayBeNull, what + " may be null after the call to " + n->untested_by + ", which may free it; test it before using it");
    }
    void owner_out_argument(OwnV a, OwnT pt, const String& name) {
        const OwnVal* x = val(a);
        if (x && x->k == OwnVal::Local) {
            const Var_& v = *var(x->of);
            if (!v.pointer || !v.v)
                return fail(SafeC::OwnerOutArgument, "an owner out argument of '" + name + "' is '&x' for an '_Owned' pointer variable x");
            const OwnNode* n = node(x->of);
            if (v.owned && n && n->untested && !OwnRules::nullable(OwnRules::to(pt)))
                return fail(SafeC::MayBeNull, name_of(x->of) + " may be null after the call to " + n->untested_by + ", and '" + name
                            + "' takes a nonnull owner; test it first");
            if (v.owned) return;
            return fail(SafeC::NotTheOwner,
                        name_of(x->of) + " is a borrow, so '" + name + "' could free what it points to; pass the address of the '_Owned' "
                        "variable that owns it");
        }
        if (owner_out_value(a)) {
            const Var_& v = *var(ins(a).in[0]);
            const bool mine = OwnRules::nullable(OwnRules::to(v.ty)), theirs = OwnRules::nullable(OwnRules::to(pt));
            if (!mine && theirs)
                return fail(SafeC::MayBeNull, "'" + v.name + "' leaves its caller a nonnull owner, and '" + name + "' may leave null in it");
            if (mine && !theirs) return fail(SafeC::MayBeNull, "'*" + v.name + "' may be null, and '" + name + "' takes a nonnull owner");
            return;
        }
        if (is(a, OwnOp::Field))
            return fail(SafeC::OwnerOutArgument,
                        "the address of a field is passed as an owner out argument of '" + name + "'; pass the struct that holds it");
        if (x && x->k == OwnVal::Static)
            return fail(SafeC::OwnerOutArgument,
                        "the address of a global is passed as an owner out argument of '" + name + "'; keep the owner in a local variable");
        fail(SafeC::OwnerOutArgument,
             "an owner out argument of '" + name + "' is '&x' for an '_Owned' variable x, or an owner out parameter passed on");
    }
    // Is v a function that promises exactly what the type 'formal' does?
    void function_argument(OwnV v, OwnT formal) {
        Vec<String> want, has;
        if (!r.marks(formal, want)) return fail(SafeC::NoOwnershipRule,
                                                "this function pointer's type has a parameter or result that --strict has no ownership rule for");
        const OwnV a = bare(v);
        OwnT got;
        if (is(a, OwnOp::Load) && OwnRules::fn_ptr(ins(a).ty)) {
            got = ins(a).ty;
        } else {
            const Func* g = named_function(a);
            if (!g || (!r.has_body(g) && (!r.ours(g) || OwnRules::library(OwnRules::name(g)) != OwnLib::None)))
                return fail(SafeC::FunctionType,
                            "only a function of this program may be passed, by name or from a parameter; write a small function that calls this one");
            got = {ins(a).ty.t, p.strict_ann(g) ? &p.strict_ann(g)->type : nullptr, 0};
            if (!OwnRules::same(g->ty, formal.t->base)) return fail(SafeC::FunctionType,
                                                                    "this function's type differs from what the function pointer expects");
            if (!function_marks(g, has) || has != want)
                return fail(SafeC::FunctionType,
                            "this function's parameters or result are annotated differently from the function pointer's; write the same in both");
            return;
        }
        if (!OwnRules::same(got.t, formal.t)) return fail(SafeC::FunctionType, "this function's type differs from what the function pointer expects");
        if (!r.marks(got, has) || has != want)
            fail(SafeC::FunctionType,
                 "this function's parameters or result are annotated differently from the function pointer's; write the same in both");
    }
    bool function_marks(const Func* g, Vec<String>& out) const {
        StrictType t;
        const StrictDecl* d = p.strict_ann(g);
        t.levels.resize(1);
        t.fn = d ? d->type.fn : nullptr;
        Type q = *g->ty;
        q.kind = TypeKind::Ptr, q.base = g->ty;
        return r.marks(OwnT{&q, &t, 0}, out);
    }

    // ---- Views

    const StructDef* view_in(OwnV v) const {
        if (const Var_* x = var(v); x && x->view) return x->view;
        return is_ptr(v) ? r.view(pointee(v).t) : nullptr;
    }
    static u64 part_key(OwnV v, i32 i) { return u64(v) << 32 | u32(i); }
    OwnV view_field(OwnV v, i32 i) const {
        auto it = view_fields.find(part_key(v, i));
        return it == view_fields.end() ? 0 : it->second;
    }
    // The slot a view was just read from.
    // Whether only this function's own loads and stores reach a variable, so that no call changes it.
    bool address_kept(OwnV v) const {
        return none_of(users[v], [&](u32 u) {
            const OwnOp op = ins(u).op;
            return op == OwnOp::Field ? !address_kept(u) : op == OwnOp::Store ? ins(u).in[0] == v : op != OwnOp::Load && op != OwnOp::Copy;
        });
    }
    OwnV view_slot(OwnV v) const {
        if (!is(v, OwnOp::Load) || !cur || ins(v).block != ins(cur).block) return 0;
        // An argument is a copy of a variable, and C doesn't say that it is made before the other arguments run.
        const OwnV slot = ins(v).in[0];
        const bool kept = address_kept(slot) && none_of(users[slot], [&](u32 u) { return ins(u).op == OwnOp::Copy && ins(u).in[0] == slot && !address_kept(ins(u).in[1]); });
        for (u32 i = v + 1; i < cur; ++i) {
            const OwnOp op = ins(i).op;
            if (op != OwnOp::Load && op != OwnOp::Const && op != OwnOp::Null && op != OwnOp::Num && op != OwnOp::Fn && op != OwnOp::Cast
                && op != OwnOp::Field && op != OwnOp::Global && op != OwnOp::Slot && !(kept && (op == OwnOp::Call || (op == OwnOp::Copy && ins(i).in[0] != slot && var(ins(i).in[0]) && var(ins(i).in[0])->temporary)))) return 0;
        }
        const OwnVal* x = val(ins(v).in[0]);
        return x && x->k == OwnVal::Local && var(x->of)->view ? x->of : 0;
    }
    bool of_const_view(OwnV v) const {
        const OwnV root = root_of(*s, v);
        return is(root, OwnOp::Arg) && r.const_view(ins(root).ty);
    }
    bool view_parts(OwnV v, StringView what, Vec<OwnV>& out) {
        for (i32 i : OwnRules::view_pointers(view_in(v))) {
            const OwnV k = view_field(v, i);
            if (!k || !node(k))
                return fail(SafeC::ReadBeforeSet,
                            "'" + (var(v) ? var(v)->name : String("this")) + "." + OwnRules::field_name(view_in(v), i) + "' may be unset here"), false;
            if (!live(k, what)) return false;
            out.push_back(k);
        }
        return true;
    }
    void assign_part(OwnV a, OwnV from) {
        const OwnNode* n = live(from, "copied");
        if (!n) return;
        if (n->k == OwnNode::Static) return reparent(a), put(a, plain(OwnNode::Static));
        assign_borrow(a, from, capable(n) && var(a)->capable);
    }
    void assign_view(OwnV v, OwnV from) {
        const StructDef* sd = var(v)->view;
        const OwnVal* x = val(from);
        if (is(from, OwnOp::Const)) {
            for (i32 i : OwnRules::view_pointers(sd))
                if (const OwnV k = view_field(v, i)) reparent(k), put(k, plain(OwnNode::Static));
            return;
        }
        if (!x || x->k != OwnVal::View) return fail(SafeC::ViewUse, "a '_View' is set from another, or field by field");
        const OwnV slot = view_slot(from);
        if (!slot && !node(from)) return fail(SafeC::ViewUse, "copy this '_View' into a variable first");
        if (!slot && !live(from, "copied")) return;
        for (i32 i : OwnRules::view_pointers(sd)) {
            const OwnV k = view_field(v, i), q = slot ? view_field(slot, i) : from;
            if (slot && (!q || !node(q)))
                return fail(SafeC::ReadBeforeSet, "'" + var(slot)->name + "." + OwnRules::field_name(sd, i) + "' may be unset here");
            assign_part(k, q);
            if (failed) return;
        }
    }

    // ---- Locks

    static bool lock_var(const Var* v) { return v && v->global && !v->tls; }
    static const Expr* bare_place(const Expr* e) {
        while (e->kind == ExprKind::Cast || e->kind == ExprKind::AddrOf || e->kind == ExprKind::Deref) e = e->a;
        return e;
    }
    const Var* named_lock(const Expr* e) const {
        e = bare_place(e);
        return e->kind == ExprKind::Var && lock_var(e->var) && p.strict_param_index(e->var) < 0 ? e->var : nullptr;
    }
    static void add_lock(Vec<const Var*>& h, const Var* l) {
        if (contains(h, l)) return;
        usize i = 0;
        while (i < h.size() && h[i]->id < l->id) ++i;
        h.insert(h.begin() + isize(i), l);
    }
    static String lock_name(const Var* l) { return "'" + String(OwnRules::name(l)) + "'"; }
    static const Var* differ(const Vec<const Var*>& a, const Vec<const Var*>& c) {
        for (const Var* l : a)
            if (!contains(c, l)) return l;
        for (const Var* l : c)
            if (!contains(a, l)) return l;
        return nullptr;
    }
    bool lock_argument(const OwnIns& c, usize i) const {
        if (c.op != OwnOp::Call || !c.fn) return false;
        return r.any_decl(c.fn, [&](const OwnFnDecl& d) {
            if (!d.d) return false;
            for (const StrictNote* n : d.d->own.notes)
                if (n->kind == Ann::Acquires || n->kind == Ann::Releases || n->kind == Ann::Requires)
                    for (const Expr* e : n->exprs)
                        if (const Expr* x = bare_place(e); x->kind == ExprKind::Var && p.strict_param_index(x->var) == int(i)) return true;
            return false;
        });
    }
    void guarded(const StrictLevel& l, const String& name) {
        if (locks_off) return;
        if (l.has(Ann::PtGuardedBy))
            return fail(SafeC::Guarded,
                        "'" + name + "' is '_Pt_guarded_by', which has no rule yet; keep the data in a global annotated '_Guarded_by'");
        for (const StrictNote* n : l.notes) {
            if (n->kind != Ann::GuardedBy) continue;
            for (const Expr* e : n->exprs) {
                const Var* lock = named_lock(e);
                if (!lock)
                    return fail(SafeC::Guarded,
                                "'" + name + "' is guarded by something that is not a global lock, which has no rule yet; guard it with a global lock");
                if (!contains(s->held, lock))
                    return fail(SafeC::Guarded, "'" + name + "' is guarded by " + lock_name(lock) + ", which is not held here; call 'mutex_lock(&"
                                + String(OwnRules::name(lock)) + ")' first");
            }
            if (n->exprs.empty())
                return fail(SafeC::Guarded,
                            "'" + name + "' is guarded by something that is not a global lock, which has no rule yet; guard it with a global lock");
        }
    }
    void guarded_member(const OwnIns& m) {
        if (!m.sd || locks_off) return;
        if (m.field >= 0 && m.sd->fields[usize(m.field)].name) {
            if (const StrictDecl* d = p.strict_ann(m.sd, m.sd->fields[usize(m.field)])) guarded(d->own, OwnRules::field_name(m.sd, m.field));
            return;
        }
        for (const Field& x : m.sd->fields)
            if (const StrictDecl* d = p.strict_ann(m.sd, x); d && (d->own.has(Ann::GuardedBy) || d->own.has(Ann::PtGuardedBy)))
                return fail(SafeC::Guarded,
                            "'" + String(interner().name(x.name)) + "' is guarded by a lock, and this part of its struct has no rule yet; "
                            "make it a field of its own that is not a bit-field");
    }
    struct LockAttrs {
        Vec<const Var*> needs, takes, gives;
    };
    static constexpr const char* only_global = "a lock is taken or given back only as '&lock' of a global lock";
    bool lock_attrs(const Func* g, const Vec<u32>* args, LockAttrs& out) {
        auto resolve = [&](const Expr* e, Vec<const Var*>& to, bool own_requires) {
            if (const Var* l = named_lock(e)) return add_lock(to, l), true;
            const Expr* x = bare_place(e);
            // '_Acquires(*l)' names the struct and not the lock 'l' points to: Safe C has no rule for it.
            const Expr* w = e;
            while (w->kind == ExprKind::Cast) w = w->a;
            if (w->kind == ExprKind::Deref) return fail(SafeC::LockUnknown, only_global), false;
            const int k = x->kind == ExprKind::Var ? p.strict_param_index(x->var) : -1;
            if (k >= 0) {
                if (!args) return own_requires || (fail(SafeC::LockUnknown, only_global), false);
                const OwnV a = usize(k) < args->size() ? (*args)[usize(k)] : 0;
                if (is(a, OwnOp::Global) && lock_var(ins(a).var)) return add_lock(to, ins(a).var), true;
            }
            return fail(SafeC::LockUnknown, only_global), false;
        };
        bool ok = true;
        r.any_decl(g, [&](const OwnFnDecl& d) {
            if (!d.d) return false;
            for (const StrictNote* n : d.d->own.notes) {
                Vec<const Var*>* to = n->kind == Ann::Requires ? &out.needs : n->kind == Ann::Acquires ? &out.takes : n->kind == Ann::Releases ? &out.gives : nullptr;
                if (!to) continue;
                if (n->exprs.empty() && to != &out.needs)
                    return ok = false, fail(SafeC::LockUnknown,
                                            "say which global lock '" + String(OwnRules::name(g)) + "' takes or gives back, as in '_Acquires(&lock)'"), true;
                for (const Expr* e : n->exprs)
                    if (!resolve(e, *to, to == &out.needs)) return ok = false, true;
            }
            return false;
        });
        return ok;
    }
    static String held_on_some(const Var* l) {
        return lock_name(l) + " is held on some paths into here and not on others; lock and unlock it on every path";
    }
    void guarded_global(const Var* g) {
        const OwnRules::Object* o = object(g);
        if (const StrictDecl* d = p.strict_ann(g); d && !(o && o->is_static_local)) guarded(d->own, String(OwnRules::name(g)));
    }
    void lock_call(const Func* g, const Vec<u32>& args) {
        if (locks_off) return;
        LockAttrs a;
        if (!lock_attrs(g, &args, a)) return;
        const String name(OwnRules::name(g));
        for (const Var* l : a.needs)
            if (!contains(s->held, l))
                return fail(SafeC::LockNotHeld,
                            "'" + name + "' is called only with " + lock_name(l) + " held, and it is not held here; call 'mutex_lock(&"
                            + String(OwnRules::name(l)) + ")' first");
        for (const Var* l : a.gives) {
            if (!contains(s->held, l)) return fail(SafeC::LockNotHeld, "'" + name + "' gives back " + lock_name(l) + ", which is not held here");
            if (contains(kept_held, l))
                return fail(SafeC::LockNotHeld,
                            "'" + String(OwnRules::name(f)) + "' requires " + lock_name(l) + ", so it keeps it for the whole call: its caller may have "
                            "passed it pointers to what the lock guards; give it back only in a function annotated '_Releases'");
            std::erase(s->held, l);
        }
        for (const Var* l : a.takes) {
            if (contains(s->held, l))
                return fail(SafeC::LockNotHeld, lock_name(l) + " is already held here, so taking it again would wait forever; give it back first");
            add_lock(s->held, l);
        }
    }

    // Defined in strict_own.cpp.
    void assign_borrow(OwnV a, OwnV from, bool cap);
    // What Plugin::solve runs.
    using State = OwnState;
    void step(u32 i, OwnState& st, bool settled);
    bool branch(const Plugin::Block& at, const Plugin::Edge& to, OwnState& st);
    bool join(OwnState& into, OwnState&& from, const Plugin::Edge& by, bool settled);
    void end_path(OwnState& st, bool settled);
    void solve(OwnState entry);
    void meet(OwnState& old, const OwnState& o, u32 to, bool& changed);
    void choose(u32 i);
    void lock_step(u32 i);
    void slot(u32 i);
    void cast(u32 i);
    void load(u32 i);
    void store(u32 i);
    void call(u32 i);
    void ret(u32 i);
    void rule(u32 i);
    void test_edge(OwnState& e, const NullTest& t, bool null);
    void signal_handler(OwnV v);
    bool constant_ok(const OwnIns& c, const Type* t) const;
    bool into_local(OwnV v) const;
    void run();
    void locks();
    bool locks_at_start();
    void locks_at_end();
    void guarded_uses(const OwnIns& i);
};

}
}
