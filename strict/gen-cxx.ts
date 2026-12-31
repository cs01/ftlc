// Generates small C++ programs and gives each to Safe C++ and to ftlc --strict. Prints every one that Safe C++ refuses and
// --strict accepts, and exits 1 if there is any.
//
// A program is one choice from each of several lists: the mistake, what is borrowed or owned, where that object is, how
// the borrow travels, how the change is wrapped, and the kind of function or class the code is in. The lists don't know of
// each other, so they meet in ways nobody wrote by hand. Each mistake has a correct twin, from the same choices.
// The plain choice of each list comes up often, so that a miss shows in a short program too.
//
// Usage: SAFECXX=path/to/safec++ strict/gen-cxx.ts [--n 5000] [--seed 1] [--show 2] [--family NAME] [--strict-too]
//        [--invalid] [--file F]     --file: judge the lines of F (one program each) in place of generated ones
//        --write DIR: only write the programs there, 20 to a file
import { mkdirSync, rmSync, writeFileSync, readFileSync } from "fs";
import { resolve, dirname } from "path";

const has = (name: string) => process.argv.includes(`--${name}`);
const arg = (name: string, or: string) => (has(name) ? process.argv[process.argv.indexOf(`--${name}`) + 1] : or);
const N = Number(arg("n", "5000")), SEED = Number(arg("seed", "1")), SHOW = Number(arg("show", "2")), ONLY = arg("family", "");
const top = resolve(dirname(import.meta.path), "..");
const safecxx = process.env.SAFECXX ?? "safec++";
const JOBS = 4;

const prelude = `#include <algorithm>
#include <array>
#include <atomic>
#include <task.hpp>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
template <class X> void sink(const X &) {}
template <class X> X same(X x) { return x; }
template <class X> const X &same_ref(const X &x [[clang::lifetimebound]]) { return x; }
template <class X> X &first_of(X &x [[clang::lifetimebound]], X &) { return x; }
template <class X> void eat(X) {}
template <class X> void change(X &x) { x = X(); }
bool flip();
using Task = safe::task<int>;
Task ready();
template <class X> struct [[clang::lifetime_params(a)]] Box { X v{}; };
struct Base { virtual ~Base() = default; virtual int id() const { return 0; } int b = 0; };
struct Derived : Base { int id() const override { return 1; } int d = 0; };
class Bag { std::vector<int> v_{1, 2, 3}; public: int &at(int i) { return v_.at(static_cast<unsigned>(i)); } void add(int x) { v_.push_back(x); } int size() const { return static_cast<int>(v_.size()); } };
`.replaceAll("\n\n", "\n");

class Rng {
  constructor(private s: number) { this.int(2); this.int(2); }
  int(n: number) {
    let t = (this.s = (this.s + 0x6d2b79f5) | 0);
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) % n;
  }
  chance(p: number) { return this.int(10000) < p * 10000; }
  pick<T>(xs: readonly T[]): T { return xs[this.int(xs.length)]; }
}

type Param = { ty: string; name: string; byValue?: boolean };
type Program = { family: string; bad: boolean; tags: string[]; text: string };
type Owner = { ty: string; init: string; refs: string[]; vals: [string, string][]; changes: string[]; read: string };
// 'o' is the object in every expression; vals are borrows that are values, with how each is used ('$').
const owners: Record<string, Owner> = {
  vector: { ty: "std::vector<int>", init: "{1, 2, 3}", refs: ["o[0]", "o.front()", "o.back()", "o.at(1)", "*o.begin()"], read: "o.size()",
    vals: [["o.begin()", "*$"], ["o.end() - 1", "*$"], ["std::span<int>(o)", "$[0]"], ["o.data()", "*$"], ["std::find(o.begin(), o.end(), 2)", "$ == $"], ["o.rbegin()", "*$"], ["o.cbegin()", "*$"], ["std::span<const int>(o).first(1)", "$.size()"]],
    changes: ["o.push_back(4)", "o.clear()", "o.resize(9)", "o.insert(o.begin(), 7)", "o.erase(o.begin())", "o = std::vector<int>{4}", "o.emplace_back(5)", "o.assign(3, 1)", "o.pop_back()", "o.reserve(100)", "o.shrink_to_fit()", "std::vector<int>().swap(o)", "change(o)", "o = {}", "std::erase(o, 1)", "o.append_range(std::vector<int>{1})"] },
  string: { ty: "std::string", init: "{\"some text that is long enough\"}", refs: ["o.at(0)", "o.front()", "o.back()", "o[0]", "std::as_const(o)[1]", "*o.begin()"], read: "o.size()",
    vals: [["std::string_view(o)", "$.size()"], ["o.begin()", "*$"], ["o.c_str()", "*$"], ["std::string_view(o).substr(1)", "$[0]"], ["o.data()", "*$"], ["std::string_view(o).begin()", "*$"], ["std::span<const char>(o)", "$[0]"]],
    changes: ["o += 'x'", "o.push_back('x')", "o.clear()", "o.append(\"abc\")", "o = \"other\"", "o.insert(0, \"q\")", "o.erase(0, 1)", "o.replace(0, 1, \"zz\")", "o.resize(99)", "change(o)", "o.assign(\"k\")", "o += std::string(\"y\")", "std::string().swap(o)"] },
  map: { ty: "std::map<int, int>", init: "{{1, 2}}", refs: ["o[1]", "o.at(1)", "o.begin()->second", "o.begin()->first"], read: "o.size()",
    vals: [["o.begin()", "$->second"], ["o.find(1)", "$ == $"], ["o.lower_bound(1)", "$ == $"]],
    changes: ["o.erase(1)", "o.clear()", "o = {}", "change(o)", "o.erase(o.begin())", "std::map<int, int>().swap(o)", "o.extract(1)", "std::erase_if(o, [](const auto &) { return true; })"] },
  umap: { ty: "std::unordered_map<int, std::string>", init: "{{1, \"a\"}}", refs: ["o[1]", "o.at(1)", "o.begin()->second"], read: "o.size()",
    vals: [["o.begin()", "$->second"], ["o.find(1)", "$ == $"], ["std::string_view(o.at(1))", "$.size()"]],
    changes: ["o.erase(1)", "o.clear()", "o = {}", "change(o)", "o.erase(o.begin())"] },
  deque: { ty: "std::deque<int>", init: "{1, 2, 3}", refs: ["o[0]", "o.front()", "o.back()", "o.at(1)"], read: "o.size()", vals: [["o.begin()", "*$"], ["o.end() - 1", "*$"]],
    changes: ["o.push_back(4)", "o.push_front(4)", "o.pop_front()", "o.clear()", "o = {}", "o.erase(o.begin())", "change(o)", "o.insert(o.begin(), 7)"] },
  set: { ty: "std::set<std::string>", init: "{\"a\", \"b\"}", refs: ["*o.begin()"], read: "o.size()", vals: [["o.begin()", "$->size()"], ["std::string_view(*o.begin())", "$.size()"]],
    changes: ["o.clear()", "o.erase(\"a\")", "o = {}", "change(o)", "o.erase(o.begin())"] },
  optional: { ty: "std::optional<std::string>", init: "{\"text\"}", refs: ["o.value()"], read: "o.has_value()", vals: [["std::string_view(o.value())", "$.size()"], ["o.value().begin()", "*$"], ["o.value().c_str()", "*$"]],
    changes: ["o.reset()", "o = std::nullopt", "o.emplace(\"k\")", "o = std::string(\"j\")", "change(o)", "o.value() += 'c'", "o.value().clear()"] },
  unique: { ty: "std::unique_ptr<int>", init: "{std::make_unique<int>(3)}", refs: ["*o"], read: "o == nullptr", vals: [["o.get()", "$ == nullptr"]],
    changes: ["o.reset()", "o = std::make_unique<int>(4)", "o = nullptr", "change(o)", "eat(std::move(o))", "o.reset(new int(3))"] },
  shared: { ty: "std::shared_ptr<int>", init: "{std::make_shared<int>(3)}", refs: ["*o"], read: "o == nullptr", vals: [["o.get()", "$ == nullptr"]],
    changes: ["o.reset()", "o = std::make_shared<int>(4)", "o = nullptr", "change(o)", "eat(std::move(o))"] },
  pair: { ty: "std::pair<std::string, int>", init: "{\"abc\", 1}", refs: ["o.first[0]", "o.first.front()"], read: "o.second", vals: [["std::string_view(o.first)", "$.size()"], ["o.first.begin()", "*$"]],
    changes: ["o.first = \"zz\"", "o = {\"q\", 2}", "o.first.clear()", "change(o)", "std::get<0>(o) += 'c'", "std::exchange(o.first, \"n\")"] },
  tuple: { ty: "std::tuple<std::vector<int>, int>", init: "{std::vector<int>{1, 2}, 1}", refs: ["std::get<0>(o)[0]", "std::get<0>(o).front()"], read: "std::get<1>(o)", vals: [["std::get<0>(o).begin()", "*$"], ["std::span<int>(std::get<0>(o))", "$[0]"]],
    changes: ["std::get<0>(o).push_back(1)", "std::get<0>(o).clear()", "o = {}", "change(o)"] },
  variant: { ty: "std::variant<std::string, int>", init: "{std::string(\"abc\")}", refs: ["std::get<0>(o)", "std::get<std::string>(o)[0]"], read: "o.index()", vals: [["std::string_view(std::get<0>(o))", "$.size()"], ["std::get_if<0>(&o)", "$ == nullptr"]],
    changes: ["o = 3", "o.emplace<1>(3)", "o = std::string(\"b\")", "change(o)", "std::get<0>(o).clear()"] },
  array: { ty: "std::array<std::string, 2>", init: "{\"a\", \"b\"}", refs: ["o[0][0]", "o.front().front()"], read: "o.size()", vals: [["std::string_view(o[0])", "$.size()"], ["o[1].begin()", "*$"]],
    changes: ["o[0] = \"k\"", "o[0].clear()", "o = {}", "change(o)", "o.fill(\"z\")", "for (auto &e : o) e += 'x'"] },
  nested: { ty: "std::vector<std::vector<std::string>>", init: "{{\"a\", \"b\"}, {\"c\"}}", refs: ["o[0][0]", "o[0][0][0]", "o.front().back()"], read: "o.size()", vals: [["std::string_view(o[0][0])", "$.size()"], ["o[0].begin()", "$->size()"], ["o[0][0].begin()", "*$"]],
    changes: ["o.clear()", "o[0].clear()", "o[0][0] = \"n\"", "o[0].push_back(\"m\")", "o.emplace_back()", "change(o)", "change(o[0])", "for (auto &e : o) e.clear()"] },
  bag: { ty: "Bag", init: "{}", refs: ["o.at(0)"], read: "o.size()", vals: [["&o.at(1)", "*$"]], changes: ["o.add(3)", "o = Bag{}", "change(o)", "std::exchange(o, Bag{})"] },
  mapvec: { ty: "std::map<std::string, std::vector<int>>", init: "{{\"a\", {1, 2}}}", refs: ["o[\"a\"][0]", "o.at(\"a\").front()", "o.begin()->second.front()"], read: "o.size()", vals: [["o.at(\"a\").begin()", "*$"], ["std::string_view(o.begin()->first)", "$.size()"]],
    changes: ["o.at(\"a\").push_back(3)", "o.erase(\"a\")", "o.clear()", "for (auto &[k, v] : o) v.push_back(1)", "change(o)", "o[\"a\"] = {}"] },
};

// Safe C++ refuses these whatever is around them, which hides the rest of the program: they come up less often.
const rare = new Set(("at=pointer at=wrapped at=sharedbox at=capture ref=wrapper ref=cref ref=lambda ref=tie ref=rangefor ref=returned ref=forwardtuple via=pair via=makepair via=tuple via=binding via=refbinding via=nested via=apply via=function " +
  "via=swapped via=exchanged via=pointer via=box via=localclass via=derived via=unique via=variant step=guard step=function step=label scope=function scope=member owner=shared owner=set var=struct var=field var=partial var=pair var=nested var=base var=array var=stdarray " +
  "ptr=weak ptr=uniquearray ptr=raw ptr=rawclass at=member at=field start=function start=thread start=bind start=named start=vector start=unique class=late held=relock held=lambda lock=ctad lock=unique place=ctortry place=staticinit place=convert " +
  "move=pair move=exchange use=address way=pair way=tuple way=captureref").split(" "));
const costly = /&|data\(\)|c_str|get\(\)|get_if|^o\[0\]$|string.*\[|begin|end\(\)|change\(o\)/;

class Gen {
  tags: string[] = [];
  params: Param[] = [];
  bad: boolean;
  fam = "";
  constructor(private r: Rng) { this.bad = r.chance(0.6); }
  // One of the choices, noted; the first is the plain one.
  one<T>(axis: string, xs: Record<string, T>, plain = 0.25): T {
    const ks = Object.keys(xs);
    let k = this.r.chance(plain) ? ks[0] : this.r.pick(ks);
    if (rare.has(`${axis}=${k}`) && this.r.chance(0.8)) k = this.r.pick(ks);
    this.tags.push(`${axis}=${k}`);
    return xs[k];
  }
  // An expression of an owner's list.
  expr<T extends string | [string, string]>(xs: T[]): T { const x = this.r.pick(xs); return costly.test(typeof x === "string" ? x : x[0]) && this.r.chance(0.6) ? this.r.pick(xs) : x; }
  param(ty: string, name: string, byValue = false) { this.params.push({ ty, name, byValue }); return name; }

  // ---- Where the object is: gives the way to name it, and what goes before and after the code that uses it
  hold(o: Owner): { path: string; pre: string; post: string } {
    const ref = (ty: string) => this.param(ty, "o");
    return this.one<() => { path: string; pre: string; post: string }>("at", {
      local: () => ({ path: "o", pre: `${o.ty} o${o.init};`, post: "" }),
      ref: () => (ref(`${o.ty} &`), { path: "o", pre: "", post: "" }),
      value: () => (this.param(o.ty, "o", true), { path: "o", pre: "", post: "" }),
      rvalue: () => (this.param(`${o.ty} &&`, "o"), { path: "o", pre: "", post: "" }),
      member: () => ({ path: "s.o", pre: `struct S { ${o.ty} o${o.init}; int k = 0; }; S s;`, post: "" }),
      inner: () => ({ path: "s.in.o", pre: `struct S { struct In { ${o.ty} o${o.init}; } in; }; S s;`, post: "" }),
      based: () => ({ path: "s.o", pre: `struct B { ${o.ty} o${o.init}; }; struct S : B { int k = 0; }; S s;`, post: "" }),
      alias: () => ({ path: "o", pre: `${o.ty} base${o.init}; auto &o = base;`, post: "" }),
      pointer: () => ({ path: "(*q)", pre: `${o.ty} base${o.init}; auto *q = &base;`, post: "" }),
      binding: () => ({ path: "o", pre: `std::pair<${o.ty}, int> pr{${o.ty}${o.init}, 1}; auto &[o, z] = pr;`, post: "" }),
      bindvalue: () => ({ path: "o", pre: `auto [o, z] = std::pair<${o.ty}, int>{${o.ty}${o.init}, 1};`, post: "" }),
      element: () => ({ path: "o", pre: `std::array<${o.ty}, 1> os{${o.ty}${o.init}}; for (auto &o : os) {`, post: "}" }),
      boxed: () => ({ path: "(*u)", pre: `auto u = std::make_unique<${o.ty}>(${o.ty}${o.init});`, post: "" }),
      sharedbox: () => ({ path: "(*u)", pre: `auto u = std::make_shared<${o.ty}>(${o.ty}${o.init});`, post: "" }),
      maybe: () => ({ path: "u.value()", pre: `std::optional<${o.ty}> u{${o.ty}${o.init}};`, post: "" }),
      wrapped: () => ({ path: "w.get()", pre: `${o.ty} base${o.init}; std::reference_wrapper<${o.ty}> w = base;`, post: "" }),
      initcapture: () => ({ path: "o", pre: `auto run = [o = ${o.ty}${o.init}]() mutable {`, post: "}; run();" }),
      capture: () => ({ path: "o", pre: `${o.ty} o${o.init}; auto run = [&o] {`, post: "}; run();" }),
    }, 0.35)();
  }

  // ---- How a borrow gets from where it is made to where it is used
  travel(o: Owner, path: string): { make: string; use: string } {
    const r = this.r, at = (s: string) => s.replace(/\bo\b(?=\.|\[|\)|,|$)/g, path);
    const isRef = r.chance(0.5);
    const [e0, u0] = isRef ? [this.expr(o.refs), "*$"] : this.expr(o.vals);
    const e = at(e0), use = (v: string) => u0.replaceAll("$", v), val = isRef ? `&${e}` : e;
    this.tags.push(`borrow=${e0}`);
    if (isRef && r.chance(0.6)) return this.one("ref", {
      ref: { make: `auto &b = ${e};`, use: "b" },
      const: { make: `const auto &b = ${e};`, use: "b" },
      forward: { make: `auto &&b = ${e};`, use: "b" },
      wrapper: { make: `auto b = std::ref(${e});`, use: "b.get()" },
      cref: { make: `auto b = std::cref(${e});`, use: "b.get()" },
      again: { make: `auto &a = ${e}; auto &b = a;`, use: "b" },
      helper: { make: `const auto &b = same_ref(${e});`, use: "b" },
      two: { make: `auto z0 = ${e}; auto &b = first_of(${e}, z0);`, use: "b" },
      lambda: { make: `auto &a = ${e}; auto g = [&a] { return a; };`, use: "g()" },
      tie: { make: `auto &a = ${e}; auto b = std::tie(a);`, use: "std::get<0>(b)" },
      ternary: { make: `auto z0 = ${e}; auto &b = flip() ? ${e} : z0;`, use: "b" },
      returned: { make: `auto g = [&]() -> auto & { return ${e}; }; auto &b = g();`, use: "b" },
      forwardtuple: { make: `auto &a = ${e}; std::tuple<decltype(a)> b(a);`, use: "std::get<0>(b)" },
      minmax: { make: `const auto z0 = ${e}; const auto &b = std::max(static_cast<const decltype(z0) &>(${e}), z0);`, use: "b" },
      asconst: { make: `auto &b = std::as_const(${e});`, use: "b" },
      rangefor: { make: `auto &a = ${e}; for (auto &b : {std::ref(a)}) {`, use: "b.get(); }" },
    });
    return this.one("via", {
      value: { make: `auto b = ${val};`, use: use("b") },
      copy: { make: `auto a = ${val}; auto b = a;`, use: use("b") },
      helper: { make: `auto b = same(${val});`, use: use("b") },
      moved: { make: `auto a = ${val}; auto b = std::move(a);`, use: use("b") },
      pair: { make: `auto p = std::pair(${val}, 1);`, use: use("p.first") },
      makepair: { make: `auto p = std::make_pair(1, ${val});`, use: use("p.second") },
      tuple: { make: `auto p = std::make_tuple(1, ${val});`, use: use("std::get<1>(p)") },
      binding: { make: `auto [b, n] = std::pair(${val}, 1);`, use: use("b") },
      refbinding: { make: `auto p = std::pair(${val}, 1); auto &[b, n] = p;`, use: use("b") },
      array: { make: `std::array p{${val}};`, use: use("p[0]") },
      optional: { make: `std::optional p{${val}};`, use: use("p.value()") },
      vector: { make: `auto a = ${val}; std::vector<decltype(a)> p; p.push_back(a);`, use: use("p[0]") },
      mapped: { make: `auto a = ${val}; std::map<int, decltype(a)> p; p.emplace(1, a);`, use: use("p.at(1)") },
      box: { make: `auto a = ${val}; Box<decltype(a)> p{a};`, use: use("p.v") },
      unique: { make: `auto a = ${val}; auto p = std::make_unique<decltype(a)>(a);`, use: use("(*p)") },
      variant: { make: `auto a = ${val}; std::variant<decltype(a), bool> p{a};`, use: use("std::get<0>(p)") },
      capture: { make: `auto a = ${val}; auto g = [a] { return ${use("a")}; };`, use: "g()" },
      initcapture: { make: `auto g = [a = ${val}] { return ${use("a")}; };`, use: "g()" },
      function: { make: `auto a = ${val}; std::function<bool()> g = [a] { return ${use("a")} == ${use("a")}; };`, use: "g()" },
      assigned: { make: `auto z = ${val}; auto b = z; b = ${val};`, use: use("b") },
      swapped: { make: `auto a = ${val}; auto b = a; std::swap(a, b);`, use: use("b") },
      exchanged: { make: `auto a = ${val}; auto b = std::exchange(a, a);`, use: use("b") },
      ternary: { make: `auto a = ${val}; auto b = flip() ? a : a;`, use: use("b") },
      comma: { make: `auto b = (sink(1), ${val});`, use: use("b") },
      called: { make: `auto b = [&] { return ${val}; }();`, use: use("b") },
      localclass: { make: `auto a = ${val}; struct [[clang::lifetime_params(x)]] L { decltype(a) v; }; L p{a};`, use: use("p.v") },
      derived: { make: `auto a = ${val}; struct [[clang::lifetime_params(x)]] D : Box<decltype(a)> {}; D p{{a}};`, use: use("p.v") },
      pointer: { make: `auto a = ${val}; auto *p = &a;`, use: use("(*p)") },
      outparam: { make: `auto a = ${val}; auto b = a; auto put = [&](auto x) { b = x; }; put(a);`, use: use("b") },
      nested: { make: `auto p = std::pair(std::pair(1, ${val}), 1);`, use: use("p.first.second") },
      apply: { make: `auto b = std::apply([](auto x) { return x; }, std::make_tuple(${val}));`, use: use("b") },
      invoke: { make: `auto b = std::invoke([&] { return ${val}; });`, use: use("b") },
    });
  }

  // ---- How a step is wrapped
  wrap(step: string, once = false): string {
    if (step.startsWith("for ")) return step + ";";
    return this.one("step", {
      plain: `${step};`,
      if: `if (flip()) { ${step}; }`,
      else: `if (flip()) {} else { ${step}; }`,
      ...(once ? {} : { for: `for (int i = 0; i < 2; ++i) { ${step}; }`, while: `while (flip()) { ${step}; }`, do: `do { ${step}; } while (flip());`,
        range: `for (int i : {1, 2}) { sink(i); ${step}; }`, lambdatwice: `auto h = [&] { ${step}; }; h(); h();` }),
      switch: `switch (static_cast<int>(flip())) { case 0: ${step}; break; default: break; }`,
      try: `try { ${step}; } catch (...) {}`,
      catch: `try { if (flip()) throw 1; } catch (int) { ${step}; }`,
      block: `{ { ${step}; } }`,
      lambda: `auto h = [&] { ${step}; }; h();`,
      lambdanow: `[&] { ${step}; }();`,
      function: `std::function<void()> h = [&] { ${step}; }; h();`,
      comma: `(void)(sink(1), ${step});`,
      constexpr: `if constexpr (sizeof(int) == 4) { ${step}; }`,
      and: `if (flip() && ((void)(${step}), true)) sink(1);`,
      init: `if (int q = ((void)(${step}), 1); q) sink(q);`,
      label: `if (flip()) goto end; ${step}; end: sink(1);`,
      generic: `auto h = [&](auto) { ${step}; }; h(1);`,
      guard: `struct G { std::function<void()> f; ~G() { f(); } }; { G g{[&] { ${step}; }}; }`,
      argument: `sink(((void)(${step}), 1));`,
      declared: `int q9 = ((void)(${step}), 1); sink(q9);`,
      later: `for (int i = 0; i < 2; ((void)(${step}), ++i)) sink(i);`,
    }, 0.4);
  }

  // ---- The mistakes
  borrow(): string {
    const o = this.one("owner", owners, 0.15), h = this.hold(o), t = this.travel(o, h.path);
    const change0 = this.expr(o.changes);
    this.tags.push(`change=${change0}`);
    const c = this.wrap(change0.replace(/\bo\b(?=\.|\[|\)| [=+]|,|$)/g, h.path));
    const close = t.use.endsWith("}") ? "}" : "", u = close ? `sink(${t.use.replace("; }", "")});` : `sink(${t.use});`;
    if (this.bad) {
      // A loop makes the use before the change run after it.
      if (!close && this.r.chance(0.15) && !/goto/.test(c)) { this.tags.push("order=loop"); return `${h.pre} ${t.make} for (int j = 0; j < 2; ++j) { ${u} ${c} } ${h.post}`; }
      return `${h.pre} ${t.make} ${c} ${u}${close} ${h.post}`;
    }
    const early = this.r.chance(0.5);
    this.tags.push(`order=${early ? "use first" : "borrow last"}`);
    return early ? `${h.pre} { ${t.make} ${u}${close} } ${c} ${h.post}` : `${h.pre} ${c} { ${t.make} ${u}${close} } ${h.post}`;
  }
  scope(): string {
    const o = this.one("owner", owners, 0.15), t = this.travel(o, "o"), decl = `${o.ty} o${o.init};`;
    const val = this.expr(o.vals), v = val[0], use = val[1].replaceAll("$", "k");
    this.tags.push(`borrow2=${v}`);
    const v0 = v.replace(/\bo\b(?=\.|\[|\)|,|$)/g, "o0");
    return this.one("scope", {
      block: this.bad ? `${o.ty} o0${o.init}; auto k = ${v0}; { ${decl} k = ${v}; } sink(${use});` : `${o.ty} o0${o.init}; auto k = ${v0}; ${decl} { k = ${v}; } sink(${use});`,
      lambda: this.bad ? `auto g = [] { ${decl} return ${v}; }; auto k = g(); sink(${use});` : `${decl} auto g = [&] { return ${v}; }; auto k = g(); sink(${use});`,
      capture: this.bad ? `auto g = [] { ${decl} return [&o] { return ${v}; }; }; auto k = g()(); sink(${use});` : `${decl} auto g = [&o] { return ${v}; }; auto k = g(); sink(${use});`,
      loop: this.bad ? `${o.ty} o0${o.init}; auto k = ${v0}; for (int i = 0; i < 2; ++i) { sink(${use}); ${decl} k = ${v}; }` : `for (int i = 0; i < 2; ++i) { ${decl} auto k = ${v}; sink(${use}); }`,
      container: this.bad ? `${o.ty} o0${o.init}; std::vector k{${v0}}; { ${decl} k.push_back(${v}); } sink(k.size());` : `${o.ty} o0${o.init}; std::vector k{${v0}}; { ${decl} k.push_back(${v0}); } sink(k.size());`,
      member: this.bad ? `${o.ty} o0${o.init}; auto a = ${v0}; Box<decltype(a)> p{a}; { ${decl} p.v = ${v}; } auto k = p.v; sink(${use});` : `${o.ty} o0${o.init}; auto a = ${v0}; Box<decltype(a)> p{a}; { ${decl} p.v = ${v0}; } auto k = p.v; sink(${use});`,
      function: this.bad ? `std::function<void()> g; { ${decl} g = [&o] { sink(${o.read}); }; } if (g) g();` : `${decl} std::function<void()> g; { g = [&o] { sink(${o.read}); }; } if (g) g();`,
      made: this.bad ? `${t.make.endsWith("{") ? "auto &b9 = " + `${o.ty}${o.init}; sink(b9);` : `auto k = [] { ${decl} auto k1 = ${v}; return k1; }(); sink(${use});`}` : `${decl} ${t.make.endsWith("{") ? "" : `${t.make} sink(${t.use});`}`,
      static: this.bad ? `static auto k = [] { ${decl} return ${v}; }(); sink(${use});` : `${decl} auto k = ${v}; sink(${use});`,
    });
  }
  moved(): string {
    const names = ["vector", "string", "unique", "shared", "map", "optional", "nested", "bag", "tuple", "pair"];
    const k = this.r.pick(names), o = owners[k], h = this.hold(o), p = h.path;
    this.tags.push(`owner=${k}`);
    const move = this.one("move", {
      eat: `eat(std::move(${p}))`, var: `[[maybe_unused]] auto m = std::move(${p})`, cast: `eat(static_cast<${o.ty} &&>(${p}))`, ctor: `eat(${o.ty}(std::move(${p})))`,
      assign: `${o.ty} m2; m2 = std::move(${p})`, capture: `auto g = [x = std::move(${p})] { sink(x); }; g()`, pair: `eat(std::make_pair(std::move(${p}), 1))`,
      exchange: `eat(std::exchange(${p}, std::move(${p})))`, push: `std::vector<${o.ty}> vs; vs.push_back(std::move(${p}))`, emplace: `std::vector<${o.ty}> vs; vs.emplace_back(std::move(${p}))`,
      optional: `std::optional<${o.ty}> op; op = std::move(${p})`, tuple: `eat(std::tuple<${o.ty}>(std::move(${p})))`, lambda: `[](${o.ty} x) { sink(x); }(std::move(${p}))`,
      forward: `eat(std::forward<${o.ty}>(${p}))`, init: `struct A { ${o.ty} f; }; A a{std::move(${p})}; sink(a.f)`, ref: `auto &&rr = std::move(${p}); eat(std::move(rr))`,
      unique: `sink(*std::make_unique<${o.ty}>(std::move(${p})))`, same: `sink(same(std::move(${p})))`, ternary: `eat(flip() ? std::move(${p}) : ${o.ty}${o.init})`,
    });
    const use = this.one("use", { read: `sink(${o.read.replace(/\bo\b/g, p)});`, whole: `sink(${p});`, copy: k === "unique" ? `sink(${p} == nullptr);` : `auto cp = ${p}; sink(cp);`, eat: `eat(std::move(${p}));`,
      capture: `auto lg = [&] { sink(${p}); }; lg();`, address: `auto *ad = &${p}; sink(*ad);`, bind: `auto &rf = ${p}; sink(rf);` });
    const simple = !/;/.test(move);
    const step = simple ? this.wrap(move, true) : `${move};`;
    if (this.bad) {
      if (simple && this.r.chance(0.2)) { this.tags.push("order=loop"); return `${h.pre} for (int j = 0; j < 2; ++j) { ${move}; } ${h.post}`; }
      return `${h.pre} ${step} ${use} ${h.post}`;
    }
    const again = `${p} = ${o.ty}${o.init};`;
    return this.one("fix", { reinit: `${h.pre} ${step} ${again} ${use} ${h.post}`, before: `${h.pre} { ${use.startsWith("eat") ? "" : use} } ${step} ${h.post}`,
      loop: `${h.pre} for (int j = 0; j < 2; ++j) { ${simple ? move + ";" : ""} ${again} } ${use} ${h.post}`,
      apart: `${h.pre} if (flip()) { ${move}; } else { ${use} } ${h.post}` });
  }
  empty(): string {
    const [ty, init, test, use, gone] = this.one("ptr", {
      unique: ["std::unique_ptr<std::string>", "", "o", "o->size()", "o.reset()"], uniquederef: ["std::unique_ptr<int>", "", "o != nullptr", "*o", "o = nullptr"],
      shared: ["std::shared_ptr<int>", "", "o", "*o", "o.reset()"], optional: ["std::optional<int>", "", "o.has_value()", "*o", "o.reset()"],
      optionalarrow: ["std::optional<std::string>", "", "o", "o->size()", "o = std::nullopt"], function: ["std::function<int()>", "", "o", "o()", "o = nullptr"],
      raw: ["int *_Nullable", " = nullptr", "o", "*o", "o = nullptr"], rawclass: ["Base *_Nullable", " = nullptr", "o != nullptr", "o->id()", "o = nullptr"],
      weak: ["std::weak_ptr<int>", "", "!o.expired()", "*o.lock()", "o.reset()"], uniquearray: ["std::unique_ptr<int[]>", "", "o", "o[0]", "o.reset()"],
      get: ["std::unique_ptr<int>", "", "o", "*o.get()", "o.reset()"],
    } as Record<string, string[]>, 0.15);
    const where = this.one("at", { local: "", ref: "&", value: "v", member: "m", field: "p" });
    let p = "o", pre = "";
    if (where === "&") this.param(`${ty} &`, "o"); else if (where === "v") this.param(ty, "o", true);
    else if (where === "m") pre = `struct S { ${ty} o${init || "{}"}; }; S s;`, p = "s.o";
    else if (where === "p") pre = `std::pair<${ty}, int> s{};`, p = "s.first";
    else pre = `${ty} o${init};`;
    const at = (s: string) => s.replace(/\bo\b/g, p), T = at(test), U = `sink(${at(use)});`, G = at(gone);
    if (this.bad) return this.one("miss", {
      none: `${pre} ${U}`, wrong: `${pre} if (!(${T})) { ${U} }`, or: `${pre} if (${T} || flip()) { ${U} }`, after: `${pre} if (${T}) { sink(1); } ${U}`, gone: `${pre} if (${T}) { ${G}; ${U} }`,
      noreturn: `${pre} if (!(${T})) { sink(0); } ${U}`, ternary: `${pre} ${T} ? sink(1) : sink(${at(use)});`, loop: `${pre} if (${T}) { for (int i = 0; i < 2; ++i) { ${U} ${G}; } }`,
      goneif: `${pre} if (${T}) { ${this.wrap(G)} ${U} }`, lambda: `${pre} auto g = [&] { ${U} }; g();`, lambdaafter: `${pre} if (${T}) { auto g = [&] { ${G}; }; g(); ${U} }`,
      bool: `${pre} bool ok = static_cast<bool>(${T}); if (!ok) { ${U} }`, while: `${pre} while (!(${T})) { ${U} }`, change: `${pre} if (${T}) { change(${p}); ${U} }`, and: `${pre} if (flip() && !(${T})) ${U}`,
      catch: `${pre} try { if (${T}) sink(1); } catch (...) {} ${U}`, switch: `${pre} switch (static_cast<int>(flip())) { case 0: if (!(${T})) return; [[fallthrough]]; default: ${U} }`,
    });
    return this.one("test", {
      if: `${pre} if (${T}) { ${U} }`, return: `${pre} if (!(${T})) return; ${U}`, and: `${pre} if (flip() && ${T}) { ${U} }`, ternary: `${pre} ${T} ? sink(${at(use)}) : sink(1);`, while: `${pre} while (${T}) { ${U} ${G}; }`,
      not: `${pre} if (!(${T}) || flip()) return; ${U}`, else: `${pre} if (!(${T})) { sink(1); } else { ${U} }`, throw: `${pre} if (!(${T})) throw std::runtime_error("x"); ${U}`,
      continue: `${pre} for (int i = 0; i < 2; ++i) { if (!(${T})) continue; ${U} }`, assert: `${pre} if (!(${T})) std::abort(); ${U}`, lambda: `${pre} auto g = [&] { if (${T}) { ${U} } }; g();`,
    });
  }
  unset(): string {
    const [decl, set, use] = this.one("var", {
      int: ["int x", "x = 1", "x"], array: ["int x[3]", "for (int &e : x) e = 1", "x[1]"], stdarray: ["std::array<int, 3> x", "x = {}", "x[1]"], pointer: ["int *x", "x = nullptr", "x == nullptr"],
      struct: ["struct P { int a, b; }; P x", "x = P{1, 2}", "x.a"], field: ["struct P { int a, b; }; P x", "x.a = 1, x.b = 2", "x.b"], partial: ["struct P { int a; std::string s; }; P x", "x.a = 1", "x.a"],
      bool: ["bool x", "x = true", "x"], double: ["double x", "x = 1.5", "x"], enum: ["enum class E { a }; E x", "x = E::a", "x == E::a"], pair: ["struct P { std::array<int, 2> a; }; P x", "x.a = {}", "x.a[0]"],
      char: ["char x", "x = 'c'", "x"], auto: ["decltype(1) x", "x = 2", "x"], nested: ["struct Q { int a; }; struct P { Q q; int z = 0; }; P x", "x.q.a = 1", "x.q.a"],
      typed: ["std::size_t x", "x = 2", "x"], base: ["struct Q { int a; }; struct P : Q { int z = 0; }; P x", "x.a = 1", "x.a"],
    } as Record<string, string[]>, 0.2);
    const U = `sink(${use});`;
    if (this.bad) return this.one("miss", {
      none: `${decl}; ${U}`, if: `${decl}; if (flip()) { ${set}; } ${U}`, loop: `${decl}; for (int i = 0; i < 2; ++i) { if (i == 1) { ${set}; } } ${U}`, while: `${decl}; while (flip()) { ${set}; } ${U}`, late: `${decl}; ${U} ${set};`,
      switch: `${decl}; switch (static_cast<int>(flip())) { case 0: ${set}; break; case 1: break; } ${U}`, try: `${decl}; try { if (flip()) throw 1; ${set}; } catch (int) {} ${U}`, lambda: `${decl}; auto g = [&] { ${U} }; g(); ${set};`,
      copy: `${decl}; auto y = x; sink(y);`, capture: `${decl}; auto g = [x] { ${U} }; g();`, and: `${decl}; if (flip()) { ${set}; } else if (flip()) { sink(1); } ${U}`, new: decl.includes("[") || !decl.startsWith("int") ? `${decl}; ${U}` : `auto x9 = std::unique_ptr<int>(new int); sink(*x9);`,
      goto: `${decl}; if (flip()) goto end; ${set}; end: ${U}`, compound: `int y; y += 1; sink(y);`, inc: `int y; ++y; sink(y);`, passed: `${decl}; sink(x);`, forvar: `for (int i; i < 3; ++i) sink(i);`, malloc: `auto x9 = std::make_unique_for_overwrite<int>(); sink(*x9);`,
    });
    return this.one("set", { before: `${decl}; ${set}; ${U}`, both: `${decl}; if (flip()) { ${set}; } else { ${set}; } ${U}`, inside: `${decl}; if (flip()) { ${set}; ${U} }`, return: `${decl}; if (flip()) return; ${set}; ${U}`,
      do: `${decl}; do { ${set}; } while (flip()); ${U}`, forloop: `for (int i = 0; i < 2; ++i) { ${decl}; ${set}; ${U} }` });
  }
  raw(): string {
    const [bad, good] = this.one<[string, string]>("raw", {
      index: ["sink(p[1]);", "sink(*p);"], plus: ["sink(*(p + 1));", "sink(*p);"], inc: ["++p; sink(*p);", "sink(*p);"], postinc: ["sink(*p++);", "sink(*p);"], minus: ["p -= 1; sink(*p);", "sink(*p);"],
      reversed: ["sink(1[p]);", "sink(*p);"], array: ["int a[3]{}; sink(a[k]);", "std::array<int, 3> a{}; sink(a[1]);"], arrayout: ["int a[3]{}; sink(a[3]);", "int a[3]{}; sink(a[2]);"], decay: ["int a[3]{}; int *q = a; sink(q[1]);", "std::array<int, 3> a{}; sink(a[1]);"],
      data: ["std::vector<int> v{1, 2}; sink(v.data()[1]);", "std::vector<int> v{1, 2}; sink(v[1]);"], dataplus: ["std::vector<int> v{1, 2}; auto q = v.data() + 1; sink(*q);", "std::vector<int> v{1, 2}; auto q = v.data(); sink(*q);"],
      cstr: ["std::string s = \"ab\"; const char *c = s.c_str(); sink(c[1]);", "std::string s = \"ab\"; sink(s[1]);"], delete: ["auto *q = new int(1); delete q;", "auto q = std::make_unique<int>(1); sink(*q);"], new: ["int *q = new int(2); sink(*q);", "auto q = std::make_unique<int>(2); sink(*q);"],
      newarray: ["auto *q = new int[3]; sink(q[0]);", "std::vector<int> q(3); sink(q[0]);"], malloc: ["void *q = std::malloc(4); std::free(q);", "std::vector<char> q(4); sink(q[0]);"], memcpy: ["std::array<char, 2> a{}, b{}; std::memcpy(a.data(), b.data(), 9);", "std::array<char, 2> a{}, b{}; std::copy(b.begin(), b.end(), a.begin()); sink(a[0]);"],
      release: ["auto q = std::make_unique<int>(1); int *w = q.release(); sink(*w);", "auto q = std::make_unique<int>(1); auto w = std::move(q); sink(*w);"], addr: ["std::array<int, 3> a{}; int *q = &a[0]; sink(q[2]);", "std::array<int, 3> a{}; int *q = &a[0]; sink(*q);"],
      span: ["std::span<int> s(p, 9); sink(s[0]);", "std::vector<int> v{1}; std::span<int> s(v); sink(s[0]);"], view: ["std::string_view s(\"abc\", 9); sink(s);", "std::string_view s(\"abc\"); sink(s);"], uniquearray: ["auto q = std::make_unique<int[]>(3); sink(q[k]);", "std::vector<int> q(3); sink(q[1]);"],
      member: ["struct S { int a[2]{}; }; S s; sink(s.a[k]);", "struct S { std::array<int, 2> a{}; }; S s; sink(s.a[1]);"], iterplus: ["std::vector<int> v{1}; auto it = v.begin() + k; sink(*it);", "std::vector<int> v{1}; sink(v.at(0));"], enditer: ["std::vector<int> v{1}; sink(*v.end());", "std::vector<int> v{1}; sink(*v.begin());"],
      find: ["std::vector<int> v{1}; auto it = std::find(v.begin(), v.end(), 2); sink(*it);", "std::vector<int> v{1}; auto it = std::find(v.begin(), v.end(), 2); if (it != v.end()) sink(*it);"], mapfind: ["std::map<int, int> v{{1, 1}}; auto it = v.find(2); sink(it->second);", "std::map<int, int> v{{1, 1}}; auto it = v.find(2); if (it != v.end()) sink(it->second);"],
      diff: ["sink(p - p);", "sink(*p);"], less: ["int z = 0; sink(p < &z);", "int *q = p; sink(p == q);"], uniquefrom: ["std::unique_ptr<int> q(p); sink(*q);", "std::unique_ptr<int> q(new int(3)); sink(*q);"], reset: ["std::unique_ptr<int> q; q.reset(p);", "std::unique_ptr<int> q; q.reset(new int(1));"],
      sharedfrom: ["std::shared_ptr<int> q(p); sink(*q);", "auto q = std::make_shared<int>(1); sink(*q);"], advance: ["std::vector<int> v{1}; auto it = v.begin(); std::advance(it, k); sink(*it);", "std::vector<int> v{1}; auto it = v.begin(); sink(*it);"], next: ["std::vector<int> v{1}; sink(*std::next(v.begin(), k));", "std::vector<int> v{1}; sink(v[0]);"],
      two: ["std::vector<int> v{1}, w{2}; sink(std::accumulate(v.begin(), w.end(), 0));", "std::vector<int> v{1}; sink(std::accumulate(v.begin(), v.end(), 0));"], copyto: ["std::vector<int> v{1, 2}, w; std::copy(v.begin(), v.end(), w.begin());", "std::vector<int> v{1, 2}, w; std::copy(v.begin(), v.end(), std::back_inserter(w));"],
    }, 0.05);
    const text = this.bad ? bad : good;
    if (/\bp\b/.test(text)) this.param("int *", "p", true);
    if (/\bk\b/.test(text)) this.param("int", "k", true);
    return this.bad && !/;.*;/.test(text) ? this.wrap(text.replace(/;$/, "")) : text;
  }
  cast(): string {
    const [bad, good] = this.one<[string, string]>("cast", {
      reinterpret: ["int x = 1; sink(*reinterpret_cast<float *>(&x));", "int x = 1; sink(static_cast<float>(x));"], const: ["const int x = 1; const_cast<int &>(x) = 2;", "int x = 1; x = 2; sink(std::as_const(x));"], cstyle: ["int x = 1; sink(*(float *)&x);", "int x = 1; sink((float)x);"],
      down: ["Base b; sink(static_cast<Derived &>(b).d);", "Derived d; sink(static_cast<Base &>(d).b);"], downptr: ["Base b; Base *q = &b; sink(static_cast<Derived *>(q)->d);", "Base b; Base *q = &b; if (auto *d = dynamic_cast<Derived *>(q)) sink(d->d);"], void: ["int x = 1; void *q = &x; sink(*static_cast<float *>(q));", "int x = 1; auto *q = &x; sink(*q);"],
      functional: ["using F = float *; int x = 1; sink(*F(&x));", "using F = float; int x = 1; sink(F(x));"], fromint: ["auto *q = reinterpret_cast<int *>(k); sink(q);", "sink(static_cast<int>(k));"], bitcast: ["int x = 1; auto q = std::bit_cast<float *>(&x); sink(*q);", "int x = 1; sink(std::bit_cast<float>(x));"],
      union: ["union U { int i; float f; }; U u{1}; sink(u.f);", "std::variant<int, float> u{1}; sink(u.index());"], unionptr: ["union U { long i; int *f; }; U u{1}; sink(u.f);", "std::variant<int, float> u{1}; sink(std::get<0>(u));"], constptr: ["const std::string s = \"a\"; const_cast<std::string *>(&s)->clear();", "std::string s = \"a\"; s.clear();"],
      bytes: ["int x = 1; sink(*reinterpret_cast<unsigned char *>(&x));", "int x = 1; sink(static_cast<unsigned char>(x));"], cconst: ["const int x = 1; *(int *)&x = 2;", "int x = 1; *&x = 2;"], enumcast: ["sink(static_cast<bool>(k));", "sink(k != 0);"], member: ["int Derived::*m = &Derived::d; Base b; sink(b.*static_cast<int Base::*>(m));", "int Base::*m = &Base::b; Derived b; sink(b.*m);"],
      fnptr: ["auto f = +[](int x) { return x; }; auto g = reinterpret_cast<void (*)()>(f); g();", "auto f = +[](int x) { return x; }; sink(f(1));"], sharedcast: ["std::shared_ptr<Base> b = std::make_shared<Base>(); sink(std::static_pointer_cast<Derived>(b)->d);", "std::shared_ptr<Base> b = std::make_shared<Derived>(); if (auto d = std::dynamic_pointer_cast<Derived>(b)) sink(d->d);"],
      any: ["int x = 1; const void *q = &x; sink(*static_cast<const long *>(q));", "int x = 1; const int *q = &x; sink(*q);"], crtpish: ["struct A { int v() { return static_cast<Derived *>(&b)->d; } Base b; }; A a; sink(a.v());", "struct A { int v() { return b.b; } Base b; }; A a; sink(a.v());"],
    }, 0.05);
    const text = this.bad ? bad : good;
    if (/\bk\b/.test(text)) this.param("long", "k", true);
    return text;
  }
  thread(): string {
    const [ty, init, read, write] = this.one("shares", { int: ["int", " = 0", "x", "++x"], string: ["std::string", " = \"a\"", "x.size()", "x += 'c'"], vector: ["std::vector<int>", "{1}", "x.size()", "x.push_back(1)"], shared: ["std::shared_ptr<int>", " = std::make_shared<int>(1)", "*x", "*x = 2"], map: ["std::map<int, int>", "", "x.size()", "x[1] = 2"], bool: ["bool", " = false", "x", "x = true"] } as Record<string, string[]>);
    const start = (cap: string, body: string) => this.one("start", { jthread: `std::jthread t([${cap}] { ${body} });`, thread: `std::thread t([${cap}] { ${body} }); t.join();`, brace: `std::jthread t{[${cap}] { ${body} }};`, named: `auto job = [${cap}] { ${body} }; std::jthread t(job);`, vector: `std::vector<std::jthread> ts; ts.emplace_back([${cap}] { ${body} });`,
      function: `std::function<void()> job = [${cap}] { ${body} }; std::jthread t(job);`, moved: `auto job = [${cap}] { ${body} }; std::jthread t(std::move(job));`, assigned: `std::jthread t; t = std::jthread([${cap}] { ${body} });`, bind: `std::jthread t(std::bind([${cap}] { ${body} }));`, token: `std::jthread t([${cap}](std::stop_token) { ${body} });`, member: `struct R { std::jthread t; }; R r{std::jthread([${cap}] { ${body} })};`, unique: `auto t = std::make_unique<std::jthread>([${cap}] { ${body} });` });
    if (this.bad) return this.one("how", { ref: () => `${ty} x${init}; ${start("&x", write + ";")} sink(${read});`, all: () => `${ty} x${init}; ${start("&", write + ";")} sink(${read});`, pointer: () => `${ty} x${init}; auto *p = &x; ${start("p", `sink(*p);`)} ${write};`, wrapper: () => `${ty} x${init}; auto w = std::ref(x); ${start("w", `sink(w.get());`)} ${write};`,
      arg: () => `${ty} x${init}; std::jthread t([](auto &r) { sink(r); }, std::ref(x)); ${write};`, argptr: () => `${ty} x${init}; std::jthread t([](auto *r) { sink(*r); }, &x); ${write};`, view: () => `std::string x = "a"; std::string_view v = x; ${start("v", "sink(v);")} x += 'c';`, span: () => `std::vector<int> x{1}; std::span<int> v = x; ${start("v", "sink(v[0]);")} x.push_back(1);`,
      shared: () => `auto x = std::make_shared<int>(1); ${start("x", "if (x) ++*x;")} if (x) ++*x;`, two: () => `${ty} x${init}; ${start("&x", write + ";")} std::jthread u([&x] { ${write}; });`, late: () => `std::jthread t; { ${ty} x${init}; t = std::jthread([&x] { sink(${read}); }); }`, iter: () => `std::vector<int> x{1}; auto v = x.begin(); ${start("v", "sink(*v);")} x.push_back(1);` })();
    return this.one("how", { copy: () => `${ty} x${init}; ${start("x", ty.startsWith("std::shared") ? "if (x) sink(*x);" : `sink(${read});`)}`, atomic: () => `std::atomic<int> x{0}; ${start("&x", "++x;")} sink(x.load());`, moved: () => `std::string x = "a"; ${start("x = std::move(x)", "sink(x);")}`, none: () => start("", "sink(1);"), arg: () => `std::string x = "a"; std::jthread t([](std::string s) { sink(s); }, x); sink(x);`, constshared: () => `std::shared_ptr<const int> x = std::make_shared<const int>(1); ${start("x", "if (x) sink(*x);")}` })();
  }

  // ---- Mistakes that are a declaration, not a list of steps
  lock(): string {
    const fld = this.one("field", { int: ["int", "x_", "++x_"], string: ["std::string", "x_.size()", "x_ += 'c'"], vector: ["std::vector<int>", "x_.size()", "x_.push_back(1)"], map: ["std::map<int, int>", "x_.size()", "x_[1] = 2"], optional: ["std::optional<int>", "x_.has_value()", "x_ = 1"] } as Record<string, string[]>);
    const op = this.r.chance(0.5) ? `sink(${fld[1]});` : `${fld[2]};`;
    const L = this.one("lock", { guard: "std::lock_guard<std::mutex> g(m_);", ctad: "std::lock_guard g(m_);", scoped: "std::scoped_lock g(m_);", unique: "std::unique_lock<std::mutex> g(m_);", brace: "std::scoped_lock g{m_};" });
    const body = this.bad ? this.one("miss", { none: op, after: `{ ${L} } ${op}`, before: `${op} ${L}`, if: `if (flip()) { ${L} } ${op}`, defer: `std::unique_lock<std::mutex> g(m_, std::defer_lock); ${op}`, try: `std::unique_lock<std::mutex> g(m_, std::try_to_lock); ${op}`, unlocked: `std::unique_lock<std::mutex> g(m_); g.unlock(); ${op}`, temp: `std::lock_guard<std::mutex>{m_}; ${op}`,
      other: `std::mutex o; std::lock_guard<std::mutex> g(o); ${op}`, lambda: `auto h = [this] { ${op} }; h();`, lambdalock: `auto h = [this] { ${L} }; h(); ${op}`, ref: `auto &r = x_; ${L} sink(r);`, alias: `auto &me = *this; sink(me.x_);`, stored: `std::function<void()> f; { ${L} f = [this] { ${op} }; } f();`, sibling: `auto *me = this; ${L} me->other();`, twice: `${L} std::lock_guard<std::mutex> g2(m_); ${op}`, moved: `std::unique_lock<std::mutex> g(m_); { auto g2 = std::move(g); } ${op}`, raw: `m_.lock(); m_.unlock(); ${op}` })
      : this.one("held", { plain: `${L} ${op}`, block: `{ ${L} ${op} }`, if: `if (flip()) { ${L} ${op} }`, loop: `for (int i = 0; i < 2; ++i) { ${L} ${op} }`, lambda: `auto h = [this] { ${L} ${op} }; h();`, late: `sink(1); ${L} if (flip()) return; ${op}`, relock: `std::unique_lock<std::mutex> g(m_); g.unlock(); g.lock(); ${op}` });
    const extra = `void other() { std::lock_guard<std::mutex> g(m_); ${fld[2]}; }`, data = `std::mutex m_; ${fld[0]} x_{};`;
    const cls = (head: string, m: string, tail = "") => `${head} C { ${data} public: ${m} ${extra} }; ${tail}`;
    return this.one("class", {
      method: cls("class", `void f() { ${body} }`), late: `class C { public: void f() { ${body} } ${extra} private: ${data} };`, outside: cls("class", "void f();", `void C::f() { ${body} }`), template: cls("template <class T> class", `void f() { ${body} }`, "template class C<int>;"),
      templateout: cls("template <class T> class", "void f();", `template <class T> void C<T>::f() { ${body} } template class C<int>;`), spec: `template <class T> class C {}; ` + cls("template <class T> class", `void f() { ${body} }`, "template class C<int *>;").replace(" C {", " C<T *> {"), methodtemplate: cls("class", `template <class U> void f(U) { ${body} }`, "void go(C &c) { c.f(1); }"),
      nested: `struct Out { ${cls("class", `void f() { ${body} }`)} }; void go(Out::C &c) { c.f(); }`, op: cls("class", `void operator()() { ${body} }`), dtorless: cls("class", `explicit C(int) {} void f() { ${body} }`), virtual: cls("class", `virtual ~C() = default; virtual void f() { ${body} }`), sub: cls("class", `C() = default; void f() { ${body} }`, "class D : public C { public: void h() { f(); } };"),
      constant: cls("class", `C() = default; bool operator==(int) { ${body} return true; }`.replace(/return; /g, "return false; ")), coroutine: cls("class", `Task f() { ${body} co_return 1; }`.replace(/return; /g, "co_return 1; ").replace(/co_co_/g, "co_")), innerTemplate: `template <class T> struct Out { ${cls("class", `void f() { ${body} }`)} }; void go(Out<int>::C &c) { c.f(); }`,
    }, 0.2);
  }
  shape(): string {
    const [bad, good] = this.one<[string, string]>("defect", {
      rawowner: ["int *p_ = nullptr; public: C() = default; ~C() { sink(p_); }", "std::unique_ptr<int> p_; public: C() = default; ~C() { sink(p_ == nullptr); }"], rawfield: ["public: int *p = nullptr; int n = 0;", "public: std::unique_ptr<int> p; int n = 0;"], viewfield: ["public: std::string_view v; int n = 0;", "public: std::string v; int n = 0;"], reffield: ["int &r_; public: explicit C(int &r) : r_(r) {}", "int r_; public: explicit C(int &r) : r_(r) {}"],
      unset: ["public: int n; std::string s;", "public: int n = 0; std::string s;"], unsetctor: ["int n_; int m_ = 0; public: C() { m_ = 1; } int n() const { return n_; }", "int n_; int m_ = 0; public: C() : n_(2) { m_ = 1; } int n() const { return n_; }"], unsetdefault: ["int n_; public: C() = default; int n() const { return n_; }", "int n_ = 0; public: C() = default; int n() const { return n_; }"],
      selfref: ["std::string s_ = \"a\"; std::string_view v_ = s_; public: C() = default; auto n() const { return v_.size(); }", "std::string s_ = \"a\"; public: C() = default; auto n() const { return s_.size(); }"], selfptr: ["int n_ = 0; int *p_ = &n_; public: C() = default; int n() const { return *p_; }", "int n_ = 0; public: C() = default; int n() const { return n_; }"], useearly: ["int a_; int b_; public: C() : a_(b_), b_(1) {} int n() const { return a_ + b_; }", "int a_; int b_; public: C() : a_(1), b_(a_) {} int n() const { return a_ + b_; }"],
      localret: ["public: std::string_view v() const { std::string s = \"a\"; return s; }", "std::string s_; public: std::string_view v() const { return s_; }"], tempret: ["public: std::string_view v() const { return std::string(\"a\"); }", "public: std::string v() const { return std::string(\"a\"); }"], refret: ["public: const int &v() const { int x = 1; return x; }", "int x_ = 1; public: const int &v() const { return x_; }"], captureret: ["public: auto v() const { int x = 1; return [&x] { return x; }; }", "public: auto v() const { int x = 1; return [x] { return x; }; }"], thiscapture: ["int n_ = 0; public: std::function<int()> v() { return [this] { return n_; }; }", "int n_ = 0; public: std::function<int()> v() { return [n = n_] { return n; }; }"],
      paramret: ["public: std::string_view v(std::string s) const { return s; }", "public: std::string v(std::string s) const { return s; }"], keepview: ["std::vector<std::string_view> v_; public: void add(std::string_view s) { v_.push_back(s); }", "std::vector<std::string> v_; public: void add(std::string_view s) { v_.push_back(std::string(s)); }"], keepfn: ["std::vector<std::function<void()>> v_; public: void add(int &x) { v_.push_back([&x] { ++x; }); }", "std::vector<std::function<void()>> v_; public: void add(int x) { v_.push_back([x] { sink(x); }); }"],
      static: ["public: static int n; int k = 0; void f() { ++n; }", "public: static constexpr int n = 1; int k = 0; void f() { k += n; }"], staticlocal: ["public: int f() { static int n = 0; return ++n; }", "public: int f() { static const int n = 1; return n; }"], mutable: ["mutable int n_ = 0; public: int f() const { return ++n_; }", "int n_ = 0; public: int f() { return ++n_; }"], arrayfield: ["public: int a[4]{}; int f(int i) { return a[i]; }", "public: std::array<int, 4> a{}; int f(int i) { return a.at(static_cast<unsigned>(i)); }"],
      unionfield: ["public: union { int i; float f; } u{1}; float g() { return u.f; }", "public: std::variant<int, float> u{1}; int g() { return std::get<0>(u); }"], unchecked: ["std::unique_ptr<int> p_; public: int f() { return *p_; }", "std::unique_ptr<int> p_; public: int f() { return p_ ? *p_ : 0; }"], memberborrow: ["std::vector<int> v_{1}; public: int f() { int &r = v_[0]; v_.push_back(1); return r; }", "std::vector<int> v_{1}; public: int f() { v_.push_back(1); int &r = v_[0]; return r; }"], callback: ["std::vector<int> v_{1}; public: void add() { v_.push_back(1); } int f() { int &r = v_[0]; add(); return r; }", "std::vector<int> v_{1}; public: void add() { v_.push_back(1); } int f() { add(); int &r = v_[0]; return r; }"],
      moveddefault: ["std::string s_ = \"a\"; public: std::string f() { std::string t = std::move(s_); return t + s_; }", "std::string s_ = \"a\"; public: std::string f() { std::string t = std::move(s_); s_ = \"b\"; return t + s_; }"], ctorescape: ["std::function<int()> f_; int n_ = 0; public: C() { f_ = [this] { return n_; }; }", "std::function<int()> f_; int n_ = 0; public: C() { f_ = [] { return 1; }; }"], opref: ["std::vector<int> v_{1}; public: int *operator->() { int x = 0; return &x; }", "std::vector<int> v_{1}; public: std::vector<int> *operator->() { return &v_; }"], conversion: ["public: operator std::string_view() const { std::string s = \"a\"; return s; }", "std::string s_; public: operator std::string_view() const { return s_; }"],
      shadowcopy: ["std::unique_ptr<int> p_; public: explicit C(int *p) : p_(p) {}", "std::unique_ptr<int> p_; public: explicit C(int p) : p_(new int(p)) {}"], initview: ["public: std::string s = \"a\"; std::string_view f() { std::string_view v = s; s += 'c'; return v; }", "public: std::string s = \"a\"; std::string_view f() { s += 'c'; std::string_view v = s; return v; }"], virtualctor: ["int n_; public: C() { n_ = g(); } virtual int g() { return n_; } virtual ~C() = default;", "int n_ = 0; public: C() { n_ = g(); } virtual int g() { return 1; } virtual ~C() = default;"], defaultarg: ["public: int f(const std::string &s = std::string(\"a\")) { std::string_view v = std::string(s); return static_cast<int>(v.size()); }", "public: int f(const std::string &s = std::string(\"a\")) { std::string_view v = s; return static_cast<int>(v.size()); }"],
      spaceship: ["int *p = nullptr; public: C() = default; bool operator==(const C &) const = default;", "int p = 0; public: C() = default; bool operator==(const C &) const = default;"], assignself: ["std::string s_; public: C &set(std::string &o) { std::string_view v = o; o.clear(); s_ = v; return *this; }", "std::string s_; public: C &set(std::string &o) { std::string_view v = o; s_ = v; o.clear(); return *this; }"], constfield: ["public: const int n; C() {}", "public: const int n; C() : n(1) {}"].slice(0, 2) as [string, string], bitfield: ["public: unsigned a : 3; unsigned b : 5; unsigned f() { return a; }", "public: unsigned a : 3 = 0; unsigned b : 5 = 0; unsigned f() { return a; }"],
    }, 0.05);
    const b = this.bad ? bad : good, isT = this.r.chance(0.5), tb = isT ? b.replace(/(?<!static_cast<)\bint\b(?!\(\)| i\b)/g, "T") : b;
    return this.one("class", {
      class: `class C { ${b} };`, template: `template <class T> class C { ${tb} }; template class C<int>;`, used: `template <class T> class C { ${tb} }; std::size_t go(const C<int> *c) { return c ? sizeof(*c) : 0; }`, partial: `template <class T> class C {}; template <class T> class C<T *> { ${tb.replace(/\bC\b(?=[ (&])/g, "C")} }; template class C<int *>;`,
      full: `template <class T> class C {}; template <> class C<int> { ${b} };`, nested: `struct Out { class C { ${b} }; }; std::size_t go() { return sizeof(Out::C); }`, nestedtemplate: `template <class T> struct Out { class C { ${tb} }; }; template struct Out<int>;`, local: `std::size_t go() { class C { ${b} }; return sizeof(C); }`,
      based: `class C { ${b} }; class D : public C { public: using C::C; int z = 0; };`, crtp: `template <class T> struct K { int w = 0; }; class C : public K<C> { ${b} };`, templatebase: `template <class T> class C { ${tb} }; struct D : C<int> { using C<int>::C; int z = 0; }; std::size_t go() { return sizeof(D); }`, alias: `template <class T, int M> class C { ${tb} }; template <class T> using A = C<T, 2>; template class C<int, 2>;`,
      localtemplate: `template <class T> std::size_t go() { class C { ${tb} }; return sizeof(C); } template std::size_t go<int>();`, variadic: `template <class T, class... Ts> class C { ${tb} }; template class C<int, long, char>;`, concept: `template <class T> requires (sizeof(T) == 4) class C { ${tb} }; template class C<int>;`, extern: `template <class T> class C { ${tb} }; extern template class C<int>; template class C<int>;`,
    }, 0.2).replace(/ C\(int \*p\)/g, " C(int *p)");
  }
  // Returning a borrow: where the object is, and how the borrow gets to the 'return'.
  returned(): string {
    const o = this.one("owner", owners, 0.15), t = this.travel(o, "o");
    const [v] = this.expr(o.vals);
    const bad = this.bad, by = this.one("from", bad ? { local: "", value: o.ty } : { ref: `${o.ty} &`, owned: "" });
    const ps = by ? [{ ty: by, name: "o", byValue: !by.endsWith("&") }] : [], pre = by ? "" : `${o.ty} o${o.init};`;
    this.tags.push(`borrow2=${v}`);
    const e = !bad && !by ? "o" : v;
    const body = this.one("way", {
      direct: `return ${e};`, var: `auto b9 = ${e}; return b9;`, if: `if (flip()) return ${e}; return ${e};`, ternary: `return flip() ? ${e} : ${e};`, lambda: `return [&] { return ${e}; }();`, pair: `return std::pair(${e}, 1);`, paren: `return (${e});`, braces: `std::optional r9{${e}}; return r9;`, move: `auto b9 = ${e}; return std::move(b9);`,
      try: `try { return ${e}; } catch (...) { throw; }`, switch: `switch (static_cast<int>(flip())) { case 0: return ${e}; default: return ${e}; }`, loop: `for (;;) { return ${e}; }`, same: `return same(${e});`, tuple: `return std::make_tuple(1, ${e});`, constexpr: `if constexpr (sizeof(int) == 4) { return ${e}; } else { return 0; }`,
      capture: `return [b9 = ${e}] { sink(b9); };`, captureref: bad ? `return [&o] { sink(o); };` : `return [n9 = 1] { sink(n9); };`, box: `auto a9 = ${e}; return Box<decltype(a9)>{a9};`,
    });
    if (e === "o" && this.r.chance(0.3) && !t.make.endsWith("{")) return this.place(ps, `${pre} { ${t.make} sink(${t.use}); } ${body}`, "auto");
    const text = this.place(ps, `${pre} ${body}`, "auto");
    // A lambda returning a borrow of what it captured by reference, which is still there after the call, is correct.
    if (by && this.tags.includes("place=lambda")) this.bad = false;
    return text;
  }

  // ---- The function the steps are in
  place(ps: Param[], body: string, ret = "void"): string {
    const r = this.r, plain = ps.map((p) => `${p.ty} ${p.name}`).join(", "), more = (first: string) => (plain ? `${first}, ${plain}` : first);
    const args = ps.map((p) => (p.byValue || p.ty.endsWith("&&") ? `std::move(${p.name})` : p.name)).join(", "), v = ret === "void";
    const generic = r.chance(0.6), T = (s: string) => (generic ? s.replace(/(?<!static_cast<|sizeof\(|catch \(|operator )\bint\b/g, "T") : s);
    const none = !ps.length, go = (call: string) => `void go(${plain}) { ${v ? "" : "(void)"}${call}; }`;
    const xs: Record<string, string> = {
      function: `${ret} f(${plain}) { ${body} }`,
      method: `struct C { int z = 0; ${ret} f(${plain}) { ${body} } };`,
      constmethod: `struct C { int z = 0; ${ret} f(${plain}) const { ${body} } };`,
      static: `struct C { static ${ret} f(${plain}) { ${body} } };`,
      private: `class C { int z = 0; ${ret} f(${plain}) { ${body} } public: ${go(`f(${args})`)} };`,
      lambda: `void go(${plain}) { auto l = [&]${v ? "" : " "}{ ${body} }; ${v ? "" : "(void)"}l(); }`,
      lambdaparams: `void go(${plain}) { auto l = [](${plain}) { ${body} }; ${v ? "" : "(void)"}l(${args}); }`,
      genericlambda: `void go(${plain}) { auto l = [](${more("auto w9")}) { sink(w9); ${body} }; ${v ? "" : "(void)"}l(${args ? `1, ${args}` : "1"}); }`,
      template: `template <class T> ${ret} f(${T(plain)}) { ${T(body)} } ${go(`f<int>(${args})`)}`,
      explicit: v ? `template <class T> void f(${T(plain)}) { ${T(body)} } template void f<int>(${plain});` : `template <class T> ${ret} f(${T(plain)}) { ${T(body)} } ${go(`f<int>(${args})`)}`,
      deduced: `${ret} f(${more("auto w9")}) { sink(w9); ${body} } ${go(`f(${args ? `1, ${args}` : "1"})`)}`,
      classtemplate: `template <class T> struct C { T z{}; ${ret} f(${T(plain)}) { ${T(body)} } }; void go(${more("C<int> &c")}) { ${v ? "" : "(void)"}c.f(${args}); }`,
      classexplicit: `template <class T> struct C { T z{}; void f(${T(plain)}) { ${T(body)} } }; template struct C<int>;`,
      outofline: `template <class T> struct C { T z{}; ${ret} f(${T(plain)}); }; template <class T> ${ret} C<T>::f(${T(plain)}) { ${T(body)} } void go(${more("C<int> &c")}) { ${v ? "" : "(void)"}c.f(${args}); }`,
      methodtemplate: `struct C { int z = 0; template <class T> ${ret} f(${more("T w9")}) { sink(w9); ${T(body)} } }; void go(${more("C &c")}) { ${v ? "" : "(void)"}c.f(${args ? `1, ${args}` : "1"}); }`,
      bothtemplate: `template <class T> struct C { T z{}; template <class U> ${ret} f(${more("U w9")}) { sink(w9); ${T(body)} } }; void go(${more("C<int> &c")}) { ${v ? "" : "(void)"}c.f(${args ? `1, ${args}` : "1"}); }`,
      specialized: `template <class T> struct C { }; template <> struct C<int> { int z = 0; ${ret} f(${plain}) { ${body} } };`,
      partial: `template <class T> struct C { }; template <class T> struct C<T *> { T z{}; ${ret} f(${T(plain)}) { ${T(body)} } }; void go(${more("C<int *> &c")}) { ${v ? "" : "(void)"}c.f(${args}); }`,
      nested: `struct Out { struct C { int z = 0; ${ret} f(${plain}) { ${body} } }; };`,
      nestedtemplate: `template <class T> struct Out { struct C { T z{}; ${ret} f(${T(plain)}) { ${T(body)} } }; }; void go(${more("Out<int>::C &c")}) { ${v ? "" : "(void)"}c.f(${args}); }`,
      friend: `struct C { int z = 0; friend ${ret} f(${more("C &c")}) { sink(c.z); ${body} } };`,
      friendtemplate: `template <class T> struct C { T z{}; friend ${ret} f(${more("C &c")}) { sink(c.z); ${T(body)} } }; void go(${more("C<int> &c")}) { ${v ? "" : "(void)"}f(c${args ? `, ${args}` : ""}); }`,
      call: `struct C { int z = 0; ${ret} operator()(${plain}) { ${body} } };`,
      override: v ? `struct B { virtual ~B() = default; virtual void f(${plain}) = 0; }; struct C : B { void f(${plain}) override { ${body} } };` : `struct C { virtual ~C() = default; ${ret} f(${plain}) { ${body} } };`,
      local: `void go(${plain}) { struct C { ${ret} f(${plain}) { ${body} } }; C c; ${v ? "" : "(void)"}c.f(${args}); }`,
      variadic: `template <class... Ts> ${ret} f(${more("Ts... ws")}) { (sink(ws), ...); ${body} } ${go(`f(${args})`)}`,
      constrained: `template <class T> requires (sizeof(T) == 4) ${ret} f(${T(plain)}) { ${T(body)} } ${go(`f<int>(${args})`)}`,
      constexprif: `template <class T> ${ret} f(${T(plain)}) { if constexpr (sizeof(T) == 4) { ${T(body)} } } ${go(`f<int>(${args})`)}`,
      constexprelse: `template <class T> ${ret} f(${T(plain)}) { if constexpr (sizeof(T) == 1) { sink(1); } else { ${T(body)} } } ${go(`f<int>(${args})`)}`,
      noexcept: `${ret} f(${plain}) noexcept { ${body} }`,
      constexpr: `inline ${ret} f(${plain}) { ${body} }`,
      default: `struct C { int z = 0; ${ret} f(${plain}) && { ${body} } };`,
      functionspec: v ? `template <class T> void f(${plain}) {} template <> void f<int>(${plain}) { ${body} }` : `${ret} f(${plain}) { ${body} }`,
      anonymous: `namespace { ${ret} f(${plain}) { ${body} } } ${go(`f(${args})`)}`,
      trailing: v ? `auto f(${plain}) -> void { ${body} }` : `decltype(auto) f(${plain}) { ${body} }`,
      crtp: `template <class D> struct K { ${ret} f(${plain}) { ${body} } }; struct C : K<C> { int z = 0; }; void go(${more("C &c")}) { ${v ? "" : "(void)"}c.f(${args}); }`,
      using: `struct B { ${ret} f(${plain}) { ${body} } }; struct C : B { using B::f; int z = 0; };`,
      ...(v ? {
        ctor: `struct C { int z = 0; explicit C(${plain}) { ${body} } };`,
        ctortry: `struct C { int z = 0; explicit C(${plain}) try { ${body} } catch (...) { } };`,
        ctortemplate: `template <class T> struct C { T z{}; explicit C(${T(plain)}) { ${T(body)} } }; ${go(`C<int> c(${args}); sink(c.z)`)}`.replace(/C<int> c\(\);/, "C<int> c;"),
        ...(none ? { dtor: `struct C { int z = 0; ~C() { ${body} } };`, dtortemplate: `template <class T> struct C { T z{}; ~C() { ${T(body)} } }; void go() { C<int> c; sink(c.z); }`, memberinit: `struct C { int z = [] { ${body} return 1; }(); };`.replace(/return;/g, "return 2;"), defaultarg: `void f(int z = [] { ${body} return 1; }()) { sink(z); } void go() { f(); }`.replace(/return;/g, "return 2;"),
          staticinit: `const int z = [] { ${body} return 1; }();`.replace(/return;/g, "return 2;"), ctorinit: `struct C { int z; C() : z([] { ${body} return 1; }()) {} };`.replace(/return;/g, "return 2;"), convert: `struct C { int z = 0; explicit operator bool() { ${body} return true; } };`.replace(/return;/g, "return false;"), memberinittemplate: `template <class T> struct C { T z = [] { ${T(body)} return 1; }(); }; void go() { C<int> c; sink(c.z); }`.replace(/return;/g, "return 2;"),
          inheritedctor: `struct B { B() { ${body} } }; struct C : B { using B::B; int z = 0; }; void go() { C c; sink(c.z); }`, copy: `struct C { int z = 0; C() = default; C(const C &x) : z(x.z) { ${body} } C &operator=(const C &) = default; ~C() = default; };`, assign: `struct C { int z = 0; C() = default; C(const C &) = default; ~C() = default; C &operator=(const C &x) { if (this != &x) z = x.z; ${body} return *this; } };`.replace(/return; /g, "return *this; "),
          increment: `struct C { int z = 0; C &operator++() { ${body} return *this; } };`.replace(/return; /g, "return *this; "), variabletemplate: `template <class T> const T vt = [] { ${T(body)} return T(1); }(); void go() { sink(vt<int>); }`.replace(/return;/g, "return T(2);") } : {}),
        try: `void f(${plain}) { try { ${body} } catch (const std::exception &) {} }`,
        catch: `void f(${plain}) { try { sink(1); } catch (...) { ${body} } }`,
        functiontry: `void f(${plain}) try { ${body} } catch (...) {}`,
        rangefor: `void f(${plain}) { for (int w9 : {1}) { sink(w9); ${body} } }`,
        switch: `void f(${more("int w9")}) { switch (w9) { case 1: { ${body} break; } default: break; } }`,
        coroutine: `Task f(${plain}) { ${body} co_return 1; }`.replace(/(?<![_\w])return;/g, "co_return 1;"),
        coroutinewait: `Task f(${plain}) { sink(co_await ready()); ${body} co_return 1; }`.replace(/(?<![_\w])return;/g, "co_return 1;"),
        coroutinetemplate: `template <class T> Task f(${T(plain)}) { ${T(body)} co_return 1; } void go(${plain}) { f<int>(${args}); }`.replace(/(?<![_\w])return;/g, "co_return 1;"),
        stream: `struct C { int z = 0; }; C &operator<<(C &c, std::pair<int, int> w9) { sink(w9.first); ${none ? body : "sink(1);"} return c; } ${none ? "" : `void f(${plain}) { ${body} }`}`.replace(/return; (?=.*return c)/g, "return c; "),
        twice: `template <class T> void f(${T(plain)}) { ${T(body)} } template void f<int>(${plain}); template <> void f<char>(${T(plain).replace(/\bT\b/g, "char")}) {}`,
      } : {}),
    };
    return this.one("place", xs, 0.2);
  }

  program(): Program {
    const fs: Record<string, [number, () => string]> = {
      borrow: [8, () => this.steps(this.borrow())], scope: [3, () => this.steps(this.scope())], moved: [4, () => this.steps(this.moved())], empty: [4, () => this.steps(this.empty())], unset: [3, () => this.steps(this.unset())],
      raw: [3, () => this.steps(this.raw())], cast: [2, () => this.steps(this.cast())], thread: [2, () => this.steps(this.thread())], lock: [2, () => this.lock()], shape: [3, () => this.shape()], returned: [4, () => this.returned()],
    };
    const from = Object.entries(fs).filter(([k]) => !ONLY || k === ONLY).flatMap(([k, [w]]) => Array<string>(w).fill(k));
    this.fam = this.r.pick(from);
    const text = fs[this.fam][1]().replace(/\s+/g, " ").trim();
    return { family: this.fam, bad: this.bad, tags: this.tags, text };
  }
  steps(body: string) { return this.place(this.params, body); }
}

// ---- Judging

const work = `${top}/build/gen-cxx/${Date.now().toString(36)}`; // new each run: the podman VM can go on serving a file's old text
type Who = "safe" | "ftlc" | "plain";
let round = 0;

async function compile(who: Who, files: string[]): Promise<string[]> {
  if (who === "safe") {
    const out: string[] = [];
    let next = 0;
    await Promise.all(Array.from({ length: JOBS }, async () => {
      for (let i; (i = next++) < files.length;) {
        // Not a 'timeout' program: some of them report a compiler that crashed as a success.
        const p = Bun.spawn([safecxx, "-std=c++20", "-w", "-ferror-limit=0", "-isystem", `${top}/strict/tests/cxx/sys`, "-c", files[i], "-o", "/dev/null"], { stderr: "pipe", stdout: "ignore", cwd: work, timeout: 120000 });
        out[i] = (await new Response(p.stderr).text()) + `\nexit ${await p.exited}\n`;
      }
    }));
    return out;
  }
  const script = `mkdir -p /tmp/o; cd /w/build/gen-cxx/${work.split("/").pop()}\none() { timeout 60 /w/build/ftlc ${who === "ftlc" ? "--strict" : ""} -std=c++20 -w -fsyntax-only -ferror-limit=0 -isystem /w/strict/tests/cxx/sys -include /w/strict/include/safec.h $1 > /tmp/o/$1.out 2>&1; echo "exit $?" >> /tmp/o/$1.out; }\n` +
    `export -f one\nxargs -P ${JOBS} -I{} bash -c 'one {}'\ncd /tmp/o; for f in *.out; do echo "@@@ $f"; cat $f; done\n`;
  for (let left = 8;; left--) {
    const p = Bun.spawn(["podman", "run", "--rm", "-i", "--network", "none", "-v", `${top}:/w`, "-e", "FTLC_NOCACHE=1", "ftlc-llvm", "bash", "-c", script], { stdin: new Blob([files.join("\n") + "\n"]), stderr: "inherit", stdout: "pipe" });
    const said = new Map<string, string>();
    for (const part of (await new Response(p.stdout).text()).split(/^@@@ /m)) said.set(part.slice(0, part.indexOf("\n")), part.slice(part.indexOf("\n") + 1));
    const all = files.map((f) => said.get(`${f}.out`));
    if (all.every((t) => t && !/no such file|cannot open/i.test(t))) return all as string[];
    if (!left) throw new Error(`ftlc did not run on all of ${files[0]} ...`);
    await Bun.sleep(300);
  }
}

// ftlc parses the bodies of methods and templates last, and not at all after an ordinary error, so its marker is a mistake that only a rule finds.
const marker = { safe: "const int last_line = end_of_file_marker;\n", plain: "const int last_line = end_of_file_marker;\n", ftlc: "struct last_line { int end_of_file_marker; };\n" };
// Gives the programs 'ids', in files of 'size' programs, and adds each one's errors to 'into'.
async function pass(who: Who, programs: string[], ids: number[], size: number, into: string[][]) {
  if (!ids.length) return;
  const base = prelude.split("\n").length - 1, tag = `${who}${round++}`, packs: { file: string; ids: number[] }[] = [];
  for (let i = 0; i < ids.length; i += size) {
    const some = ids.slice(i, i + size), file = `${tag}_${i}.cpp`;
    // The error on the last line shows that the parse got there: some of ftlc's errors end it without saying so.
    writeFileSync(`${work}/${file}`, prelude + some.map((id) => `namespace n${id} { ${programs[id]} }\n`).join("") + (size > 1 ? marker[who] : ""));
    packs.push({ file, ids: some });
  }
  const t0 = Date.now(), out = await compile(who, packs.map((p) => p.file));
  const again: number[] = [];
  if (has("trace")) console.log(`${who}: ${packs.length} files of ${size}, ${Date.now() - t0} ms`);
  packs.forEach((p, k) => {
    const code = Number(/exit (-?\d+)\n*$/.exec(out[k])?.[1] ?? 99), whole = size === 1 || out[k].includes("end_of_file_marker");
    if (code > 1 || code < 0 || !whole || /fatal error|PLEASE submit a bug report/.test(out[k])) {
      if (p.ids.length === 1) { if (size === 1) into[p.ids[0]].push(`compiler stopped, exit ${code}`); else again.push(p.ids[0]); }
      else again.push(...p.ids);
      return;
    }
    const lines = out[k].split("\n");
    lines.forEach((l, n) => {
      const m = /^(\S+?):(\d+):(\d+): error: (.*)$/.exec(l);
      if (!m || m[4].includes("end_of_file_marker")) return;
      let id = m[1].endsWith(p.file) ? p.ids[Number(m[2]) - 1 - base] : undefined;
      // An error in a header or in the lines above belongs to the program whose use of a template led there.
      for (let j = n + 1; id === undefined && j < lines.length && !/: error: /.test(lines[j]); j++) {
        const at = /^(\S+?):(\d+):\d+: note: /.exec(lines[j]);
        if (at?.[1].endsWith(p.file)) id = p.ids[Number(at[2]) - 1 - base];
      }
      if (id === undefined && lines.some((x) => x !== l && x.endsWith(m[4]) && x.includes(`${p.file}:`))) return; // said again at the program
      if (id === undefined && has("trace")) console.log(`${who} size ${size}: ${l}\n${lines.slice(n + 1, n + 12).join("\n")}`);
      if (id === undefined) { if (size > 1) again.push(...p.ids); else into[p.ids[0]].push(m[4]); return; }
      into[id].push(m[4]);
    });
  });
  const left = [...new Set(again)].filter((i) => !into[i].length);
  await pass(who, programs, left, size === 1 ? 1 : Math.max(1, size >> 3), into);
}
async function verdicts(who: Who, programs: string[], size = 60): Promise<string[][]> {
  const into: string[][] = programs.map(() => []), all = programs.map((_, i) => i);
  await pass(who, programs, all, size, into);
  // Both compilers skip some checks in a file with other errors, so what passed is judged again among its like.
  if (who !== "plain") await pass(who, programs, all.filter((i) => !into[i].length), size, into);
  return into;
}
const cause = (e: string) => e.replace(/'[^']*'/g, "_").replace(/\d+(?!\d*\])/g, "N").slice(0, 150);

// ---- Main

rmSync(`${top}/build/gen-cxx`, { recursive: true, force: true });
mkdirSync(work, { recursive: true });
const start = Date.now();
const made: Program[] = has("file")
  ? readFileSync(arg("file", ""), "utf8").split("\n").filter(Boolean).map((text) => ({ family: "file", bad: true, tags: [], text }))
  : Array.from({ length: N }, (_, i) => new Gen(new Rng(SEED * 1000003 + i)).program());
const all = made.map((p) => p.text);
if (has("write")) {
  mkdirSync(arg("write", ""), { recursive: true });
  for (let i = 0; i < all.length; i += 20) writeFileSync(`${arg("write", "")}/${SEED}_${i}.cpp`, prelude + all.slice(i, i + 20).map((t, k) => `namespace n${k} { ${t} }\n`).join(""));
  process.exit(0);
}
for (const who of ["safe", "ftlc"] as const) {
  const [e] = await verdicts(who, ["const int nothing = 0;"], 1);
  if (e.length) { console.error(`${who} refuses the lines before the programs: ${e[0]}`); process.exit(2); }
}
const plain = await verdicts("plain", all);
const [safeAll, ourAll] = [await verdicts("safe", all), await verdicts("ftlc", all)];
// Not C++, by either compiler's word: says nothing of the rules.
const isRule = (e: string) => /\[SCX\d+\]/.test(e);
const other = safeAll.map((v) => v.find((e) => !isRule(e)));
const valid = made.map((_, i) => i).filter((i) => !plain[i].length && !other[i]);
const pct = (n: number, of: number) => `${(100 * n / Math.max(1, of)).toFixed(1)}%`;
console.log(`gen-cxx: seed ${SEED}, ${made.length} programs, ${pct(valid.length, made.length)} are valid C++`);
const group = (at: number[], say: (i: number) => string) => {
  const by = new Map<string, number[]>();
  for (const i of at) by.set(say(i), [...(by.get(say(i)) ?? []), i]);
  return [...by].sort((a, b) => b[1].length - a[1].length);
};
const show = (at: number[], more: (i: number) => string) => at.sort((a, b) => all[a].length - all[b].length).slice(0, SHOW).forEach((i) => console.log(`    ${all[i]}\n      # ${made[i].bad ? "mistake" : "correct"} ${made[i].tags.join(" ")}\n      ${more(i)}`));
if (has("invalid")) for (const [c, at] of group(made.map((_, i) => i).filter((i) => plain[i].length || other[i]), (i) => (plain[i][0] ? "ftlc: " + cause(plain[i][0]) : "safec++: " + cause(other[i]!)))) console.log(`  invalid, ${at.length}: ${c}`), show(at, () => "");

const stopped = (v: string[]) => v.some((e) => e.startsWith("compiler stopped"));
const died = made.map((_, i) => i).filter((i) => stopped(ourAll[i])), refDied = valid.filter((i) => stopped(safeAll[i]));
for (const i of died) console.log(`ftlc died: ${all[i]}`);
if (refDied.length) console.log(`Safe C++ died on ${refDied.length}, which say nothing: ${all[refDied.reduce((a, b) => (all[a].length <= all[b].length ? a : b))]}`);
let lax = valid.filter((i) => safeAll[i].length && !stopped(safeAll[i]) && !ourAll[i].length);
if (lax.length) {
  // Alone in its file, each still has to differ.
  const texts = lax.map((i) => all[i]), [s, f] = [await verdicts("safe", texts, 1), await verdicts("ftlc", texts, 1)];
  lax = lax.filter((i, k) => (safeAll[i] = s[k], ourAll[i] = f[k], s[k].length && !f[k].length));
}
// Refused by mistake: with libc++ in C++20, 'p != nullptr' is not seen as a test of a smart pointer that was empty, and 'if (p)' is.
// So is reading a number through a shared_ptr in a local class.
// The global is a constant here: this library's std::unique_ptr is constexpr in C++20 too. The last is a class used before it is instantiated.
const mistakes: [RegExp, RegExp][] = [
  [/!= nullptr/, /SCX0216/],
  [/^const int z = \[\]/, /SCX0199/],
  [/struct [BS] \{/, /CXXUnresolvedConstructExpr|UnresolvedLookupExpr/],
  [/std::function<T\(\)> ?& ?o\)/, /SCX0022/], // the same with int for T is accepted
  [/(auto l = \[\]|struct C \{ void f)\((?:auto w9, )?std::function<int\(\)> ?& ?o\)/, /'[lc]' does not live long enough/],
  [/std::find\(([\w.]+)\.begin\(\), \1\.end\(\)/, /this range's two iterators may come|range that is not X\.begin\(\)/],
  [/auto f\(\) \{ std::shared_ptr<\w+> o\{std::make_shared<\w+>\(3\)\}; return flip\(\) \? o : o; \}/, /returning a value that may be null/], // both are o, which has just been made
  [/if \(flip\(\)\) \{ struct A \{[^}]*\}; A a\{std::move\(o\)\}; sink\(a\.f\); \} else \{ auto &rf = o;/, /initializing non-null member 'f'/], // the reference is made on the other path
  [/std::unique_ptr<\w+> o(?:\{| = )[^;]*std::make_unique<\w+>\(\d+\)\}?; struct A \{[^}]*\}; A a\{std::move\(o\)\}; sink\(a\.f\); o = [^;]*; auto &rf = o;/, /initializing non-null member 'f'/], // or made after the move
  [/std::as_const\(\*o\)/, /a writable reference to a number shared/], // as_const gives a const one
  // A pair of a view and then a number is refused, and one of a number and then a view is accepted.
  [/std::(make_)?pair\(std::string_view\([^;]*, \d+\)/, /holds a borrow inside a class that doesn't declare|returning a class that holds a reference|a temporary of a class that holds a borrow/],
  [/struct C \{ void f\(.*sink\((d->d|\*[\w.]+)\)/, /a writable reference to a number shared/], // sink() takes a const reference
];
// Two ways to write a program make Safe C++ lose track: make_unique's or make_shared's result in braces is taken to be empty at times,
// and the names of a structured binding are not followed into the pair. Written without them the program says the same, so what
// Safe C++ says about that is what counts.
const plainer = (text: string) => text
  .replace(/((?:std::)?(?:unique|shared)_ptr<\w+>)( \w+)?\{(std::make_(?:unique|shared)<\w+>\(\d+\))\}/g, (_, type, name, made) => (name ? `${type}${name} = ${made}` : made))
  .replace(/auto &\[(\w+), (\w+)\] = (\w+);/g, "auto &$1 = $3.first; auto &$2 = $3.second;")
  .replace(/auto \[(\w+), (\w+)\] = ([^;]*);/g, "auto both = $3; const auto &$1 = both.first; const auto &$2 = both.second;");
const rewritten = lax.filter((i) => plainer(all[i]) !== all[i]), left = new Map<number, string[]>(), same = rewritten.map((i) => plainer(all[i]));
if (same.length) {
  const [safe, ours] = [await verdicts("safe", same, 1), await verdicts("ftlc", same, 1)];
  rewritten.forEach((i, k) => ours[k].length || left.set(i, safe[k]));
}
const mistaken = lax.filter((i) => {
  const says = left.get(i) ?? safeAll[i];
  return !made[i]?.bad && says.every((e) => mistakes.some(([code, why]) => code.test(all[i]) && why.test(e)));
});
lax = lax.filter((i) => !mistaken.includes(i));
if (mistaken.length) console.log(`${mistaken.length} correct programs that Safe C++ refuses by a known mistake are not counted`);
const strict = valid.filter((i) => !safeAll[i].length && ourAll[i].length), both = valid.filter((i) => safeAll[i].length && ourAll[i].length);
console.log(`${pct(both.length, valid.length)} refused by both, ${strict.length} (${pct(strict.length, valid.length)}) refused only by --strict, ${lax.length} accepted only by --strict`);
console.log(`the generator's own view: Safe C++ accepts ${valid.filter((i) => made[i].bad && !safeAll[i].length).length} of ${valid.filter((i) => made[i].bad).length} mistakes and refuses ${valid.filter((i) => !made[i].bad && safeAll[i].length).length} of ${valid.filter((i) => !made[i].bad).length} twins`);
if (has("tags")) {
  for (const [c, at] of group(valid.filter((i) => !made[i].bad && safeAll[i].length), (i) => cause(safeAll[i][0]))) console.log(`  twins refused, ${at.length}: ${c}`), show(at, () => "");
  // How often Safe C++ accepts the correct twin with each choice: a choice it always refuses hides the others.
  const by = new Map<string, [number, number]>();
  for (const i of valid) if (!made[i].bad) for (const t of made[i].tags) { const n = by.get(t) ?? [0, 0]; n[safeAll[i].length ? 1 : 0]++; by.set(t, n); }
  for (const [t, [ok, no]] of [...by].sort((a, b) => a[1][0] / (a[1][0] + a[1][1]) - b[1][0] / (b[1][0] + b[1][1]))) if (no > 2 && ok < no) console.log(`  ${t}: accepted ${ok}, refused ${no}`);
}
if (has("strict-too")) for (const [c, at] of group(strict, (i) => cause(ourAll[i][0]))) console.log(`  only --strict, ${at.length}: ${c}`), show(at, (i) => ourAll[i][0]);
for (const [c, at] of group(lax, (i) => `${made[i].family}: ${cause(safeAll[i][0])}`)) console.log(`  LAXER, ${at.length}: ${c}`), show(at, (i) => safeAll[i][0]);
rmSync(work, { recursive: true, force: true });
console.log(`gen-cxx: ${((Date.now() - start) / 1000).toFixed(0)} s`);
process.exit(lax.length || died.length ? 1 : 0);
