// Generates small C functions that use Safe C's annotations and gives each to Safe C and to ftlc --strict. Prints every one
// Safe C refuses and --strict accepts, reduced to a few lines, and exits 1 if there is any.
//
// A function is made of operations that each need something to hold: a pointer that is not null, an index in bounds, an owner
// that is still live, a lock that is held. Most of the time the generator writes what the operation needs before it, in one
// of many forms; sometimes it leaves it out or writes something close to it. So many programs are accepted, and the
// refused ones are one step from right, which is where two checkers differ.
//
// Usage: strict/gen-c.ts [--n 5000] [--seed 1] [--mode proven|runtime|both] [--show N] [--no-reduce]
//        FTLC=name tries another compiler in build/.
import { verdicts, fresh, type Mode } from "./lax-lib.ts";

const arg = (name: string, or: string) => { const i = process.argv.indexOf(`--${name}`); return i < 0 ? or : process.argv[i + 1]; };
const N = Number(arg("n", "5000")), SEED = Number(arg("seed", "1")), SHOW = Number(arg("show", "12"));
const MODES: Mode[] = arg("mode", "both") === "both" ? ["proven", "runtime"] : [arg("mode", "both") as Mode];
const REDUCE = !process.argv.includes("--no-reduce");

export const prelude = `#include <stdlib.h>
#include <string.h>
#include <stdio.h>
struct _Capability("mutex") mutex { int x; };
void lock(struct mutex *l) _Acquires(l);
void unlock(struct mutex *l) _Releases(l);
struct mutex mu, mu2;
int hits _Guarded_by(mu);
int total _Guarded_by(mu2);
void bump(void) _Requires(mu);
struct node { int v; int n; struct node *_Owned _Nullable next; char *_Owned _Nullable name; };
struct vec { int len; int *_Owned _Nullable __counted_by(len) data; int tag; };
struct arr { int a[8]; int n; unsigned u; struct { int x, y; } in; };
struct bits { unsigned lo : 3; int hi : 5; int whole; };
struct _View view { const char *__counted_by(len) p; size_t len; };
struct pair { int *_Static _Nullable a; int *_Static _Nullable b; };
void use(int v);
void touch(void);
int *_Static _Nullable get(void);
void fill(int *__counted_by(n) p, int n);
void show(const char *__null_terminated s);
void set(int *p);
void maybe(int *_Nullable p);
void eat(char *_Owned p);
void eat_node(struct node *_Owned p);
char *_Owned _Nullable make(int n);
struct node *_Owned _Nullable make_node(void);
void make_into(char *_Owned _Nullable *p);
int less(int a, int b) _Pre(a < b);
__unsafe int trust(int *_Nullable p);
static const int ro[8] = {1, 2, 3, 4, 5, 6, 7, 8};
static const int tab[256];
`;

// ---- Random choices

class Rng {
  s: number;
  constructor(seed: number) { this.s = (Math.imul(seed, 2654435761) + 12345) >>> 0 || 1; }
  next() { let x = this.s; x ^= x << 13; x >>>= 0; x ^= x >>> 17; x ^= x << 5; this.s = x >>> 0; return this.s / 4294967296; }
  int(n: number) { return Math.floor(this.next() * n); }
  chance(p: number) { return this.next() < p; }
  pick<T>(xs: readonly T[]): T { return xs[this.int(xs.length)]; }
}

type Kind = "int" | "uint" | "size" | "null" | "ptr" | "counted" | "array" | "bytes" | "str" | "arr" | "node" | "nullnode" | "vec" | "bits" | "view"
  | "owner" | "ownnode" | "wide" | "char" | "out" | "outowner" | "flag" | "pair";
type V = { name: string; kind: Kind; len?: string; of?: string; state?: "live" | "gone" | "maybe"; param?: boolean };

class Gen {
  lines: string[] = [];
  vars: V[] = [];
  known = new Set<string>(); // what has been tested on every path to here
  held: string[] = [];
  depth = 0;
  loops = 0;
  names = 0;
  budget: number;
  unsafe = false;
  label = false;
  constructor(public r: Rng) { this.budget = 3 + r.int(7); }

  put(s: string) { this.lines.push("  ".repeat(this.depth + 1) + s); }
  name(p: string) { return p + this.names++; }
  of(...ks: Kind[]) { return this.vars.filter((v) => ks.includes(v.kind)); }
  a(...ks: Kind[]): V | undefined { const xs = this.of(...ks); return xs.length ? this.r.pick(xs) : undefined; }

  // What free is given for a place that owns: only _Take is right.
  taken(place: string) { return this.r.chance(0.8) ? `_Take(${place})` : place; }

  // A call, which may or may not be able to change what was tested.
  away() {
    const r = this.r;
    if (r.chance(0.5)) return "touch();";
    return r.pick(["use(abs(3));", "puts(\"a\");", "use(__builtin_popcount(3));", `use(__builtin_popcount(${this.a("uint")?.name ?? "1"}));`, "use((int)strlen(\"ab\"));", "fputs(\"a\", stdout);", "use(strcmp(\"a\", \"b\"));", "show(\"a\");", "use(__builtin_expect(1, 1));"]);
  }

  // ---- Conditions

  cond(): string {
    const r = this.r, i = this.a("int", "uint", "size", "flag", "char");
    const p = this.a("null", "nullnode", "owner", "ownnode");
    if (p && r.chance(0.2)) return this.nonnull(p.name);
    if (!i) return "touch_me";
    return r.pick([`${i.name} > ${r.int(5)}`, `${i.name} == ${r.int(4)}`, i.name, `${i.name} != 0`, `${i.name} & 1`, `!${i.name}`]);
  }
  nonnull(p: string): string {
    const r = this.r;
    if (r.chance(0.55)) return p;
    return r.pick([
      `${p} != 0`, `${p} != NULL`, `0 != ${p}`, `!!${p}`, `!(${p} == 0)`, `!(!${p})`, `(${p})`, `${p} != (void *)0`, `(${p} != 0)`,
      `${p} && ${this.plain()}`, `${this.plain()} && ${p}`, `(${p} ? 1 : 0)`, `(${p} != 0) == 1`, `(_Bool)${p}`, `${p} || ${this.plain()}`,
      `(1, ${p} != 0)`, `!(${p} == 0 || ${this.plain()})`, `(${p} != 0) & 1`, `__builtin_expect(!!${p}, 1)`, `(${p} != 0) > 0`,
    ]);
  }
  isnull(p: string): string {
    const r = this.r;
    if (r.chance(0.6)) return `!${p}`;
    return r.pick([`${p} == 0`, `${p} == NULL`, `0 == ${p}`, `!(${p} != 0)`, `!${p} || ${this.plain()}`, `${this.plain()} || !${p}`, `(${p} == 0) == 1`,
      `!${p} && ${this.plain()}`, `!!!${p}`, `(${p} ? 0 : 1)`]);
  }
  plain(): string {
    const i = this.a("int", "uint", "size", "flag");
    return i ? this.r.pick([i.name, `${i.name} > 1`, `${i.name} == 2`]) : "1 + 1";
  }
  signed(v: V | undefined) { return !v || v.kind === "int" || v.kind === "char" || v.kind === "flag"; }
  // 0 <= i < n
  inside(i: string, n: string, signed: boolean): string {
    const r = this.r, low = signed ? r.pick([`${i} >= 0 && `, `0 <= ${i} && `, `${i} > -1 && `]) : "";
    if (r.chance(0.6)) return `${low}${i} < ${n}`;
    return r.pick([
      `${low}${n} > ${i}`, `${low}${i} <= ${n} - 1`, `${low}${i} + 1 <= ${n}`, `!(${signed ? `${i} < 0 || ` : ""}${i} >= ${n})`, `(unsigned)${i} < ${n}`,
      `${i} < ${n}`, `${low}${i} <= ${n}`, `(${low}${i} < ${n}) == 1`, `${low}${i} != ${n}`, `${i} < ${n}${low ? ` && ${i} >= 0` : ""}`, `${low}!(${i} >= ${n})`,
      `${low}${i} < ${n} && ${this.plain()}`, `${low}(${i} < ${n} || ${this.plain()})`, `${low}${n} - ${i} > 0`, `${low}${i} * 2 < ${n}`, `(${low}${i} < ${n} ? 1 : 0)`,
    ]);
  }
  // Runs 'op' where 'fact' was tested, one way or another.
  need(fact: string, yes: () => string, no: () => string, op: () => void) {
    const r = this.r;
    if (this.known.has(fact) || r.chance(0.12)) return op();
    const how = r.int(10);
    if (how < 4) {
      this.put(`if (${no()}) ${this.leave(true)}`);
      this.known.add(fact);
      return op();
    }
    if (how === 4) {
      const ok = this.name("ok");
      const y = yes();
      this.put(`int ${ok} = ${/^\(?[\w>-]+\)?$/.test(y) ? `${y} != 0` : y};`);
      this.put(`if (${ok}) {`);
    } else if (how === 5 && !this.loops) {
      this.put(`while (${yes()}) {`);
      this.loops++;
      this.block(() => { op(); if (this.r.chance(0.8)) this.put("break;"); });
      this.loops--;
      return this.put("}");
    } else {
      this.put(`if (${yes()}) {`);
    }
    this.block(() => { this.known.add(fact); op(); });
    this.put("}");
  }
  block(fn: () => void) {
    const known = new Set(this.known), vars = this.vars.length, held = [...this.held];
    this.depth++;
    fn();
    for (const v of this.vars.slice(vars)) this.end(v);
    this.depth--;
    this.vars.length = vars, this.known = known, this.held = held;
  }
  end(v: V) {
    if (v.state === "live" && this.r.chance(0.93)) this.free(v);
  }
  free(v: V) {
    const r = this.r;
    if (v.kind === "ownnode") {
      this.put(r.chance(0.7) ? `eat_node(${v.name});` : `free(${v.name});`);
    } else this.put(r.pick([`free(${v.name});`, `free(${v.name});`, `if (${v.name}) eat(${v.name});`]));
    v.state = "gone";
  }
  // Ends the function here.
  leave(early = false): string {
    const r = this.r;
    let s = "";
    for (const v of this.vars) if (v.state === "live" && r.chance(0.92)) s += v.kind === "ownnode" ? `eat_node(${v.name}); ` : `free(${v.name}); `;
    for (const l of this.held) if (r.chance(0.9)) s += `unlock(&${l}); `;
    if (early && this.loops && r.chance(0.3)) return s ? `{ ${r.pick(["break", "continue"])}; }` : r.pick(["break;", "continue;"]);
    if (early && !this.loops && !this.held.length && r.chance(0.12)) { this.label = true; return s ? `{ ${s}goto out; }` : "goto out;"; }
    const v = r.pick(["0", "-1", this.a("int")?.name ?? "1"]);
    return s ? `{ ${s}return ${v}; }` : `return ${v};`;
  }
  changed(name: string) {
    for (const f of [...this.known]) if (new RegExp(`\\b${name}\\b`).test(f)) this.known.delete(f);
  }

  // ---- Operations

  value(): string {
    const r = this.r, i = this.a("int", "char", "flag");
    if (!i || r.chance(0.3)) return String(r.int(6));
    return r.pick([i.name, i.name, `${i.name} + 1`, `${i.name} - 1`, `${i.name} & 7`, `${i.name} * 2`]);
  }
  sink(e: string): string {
    const s = this.a("int");
    return s && s.name.startsWith("s") && this.r.chance(0.6) ? `${s.name} += ${e};` : this.r.pick([`use(${e});`, `(void)${e};`, `use(${e});`]);
  }
  // Reads or writes the int at the place e.
  access(e: string, writable = true, plain = true) {
    const r = this.r;
    this.put(!writable || r.chance(0.6) ? this.sink(e) : r.pick([`${e} = ${this.value()};`, `${e}++;`, `${e} += 2;`, plain ? `set(&${e});` : `${e} = 'a';`]));
  }
  // An index into something of length n, and what was asked of it.
  index(n: string, fixed: number | undefined, fn: (i: string) => void) {
    const r = this.r;
    const v = this.a("int", "uint", "size", "char");
    if (fixed !== undefined && r.chance(0.3)) return fn(r.pick([String(r.int(fixed + (r.chance(0.1) ? 2 : 0))), v ? `${v.name} & ${r.pick([fixed - 1, 3, 1])}` : "0", v && !this.signed(v) ? `${v.name} % ${fixed}` : "1"]));
    if (!v || v.name === n) return fn(r.pick(["0", "1"]));
    if (r.chance(0.12)) {
      return this.need(`${v.name}>0 ${n}`, () => `${v.name} > 0 && ${v.name} ${r.pick(["<", "<="])} ${n}`, () => `${v.name} <= 0 || ${v.name} > ${n}`, () => fn(`${v.name} - 1`));
    }
    const s = this.signed(v);
    this.need(`${v.name} in ${n}`, () => this.inside(v.name, n, s),
      () => r.pick([`${s ? `${v.name} < 0 || ` : ""}${v.name} >= ${n}`, `${s ? `${v.name} < 0 || ` : ""}${v.name} >= ${n}`, `!(${this.inside(v.name, n, s)})`, `${s ? `${v.name} < 0 || ` : ""}${n} <= ${v.name}`, `${v.name} >= ${n}`]),
      () => {
        if (r.chance(0.12)) this.disturb(v, n);
        fn(r.chance(0.85) ? v.name : r.pick([`${v.name} / 2`, `${v.name} >> 1`, `${v.name} + 1`, `${v.name} ^ 1`, `${v.name} | 1`, `${n} - 1 - ${v.name}`, `(int)${v.name}`, `${v.name} % ${n}`, `${v.name}++`]));
      });
  }
  // Something between a test and what it was for.
  disturb(v: V, n: string) {
    const r = this.r;
    this.put(r.pick([`${v.name}++;`, this.away(), `${v.name} = ${v.name} + 1;`, `${v.name}--;`, `use(${v.name});`, `${v.name} /= 2;`, `${v.name} -= 1;`, /^\w+$/.test(n) && !/^\d/.test(n) ? `use(${n});` : this.away()]));
  }
  loop(n: string, fn: (i: string) => void) {
    const r = this.r, i = this.name("i"), t = r.pick(["int", "int", "size_t", "unsigned"]);
    const v: V = { name: i, kind: t === "int" ? "int" : t === "unsigned" ? "uint" : "size" };
    const how = r.int(8);
    const head = how < 4 ? `for (${t} ${i} = 0; ${i} < ${n}; ${i}++) {`
      : how === 4 ? `for (${t} ${i} = 0; ${r.pick([`${n} > ${i}`, `${i} != ${n}`, `${i} <= ${n}`, `${i} + 1 < ${n}`])}; ${r.pick([`++${i}`, `${i} += 1`, `${i} += 2`, `${i} = ${i} + 1`])}) {`
      : how === 5 ? `for (int ${i} = ${n} - 1; ${i} ${r.pick([">=", ">", ">="])} 0; ${i}--) {` : "";
    this.loops++;
    if (head) {
      this.put(head);
      this.block(() => { this.vars.push(v); this.known.add(`${i} in ${n}`); fn(i); });
      this.put("}");
    } else {
      this.put(`int ${i} = 0;`);
      if (how === 6) {
        this.put(`while (${i} < ${n}) {`);
        this.block(() => { this.known.add(`${i} in ${n}`); fn(i); this.put(r.pick([`${i}++;`, `${i} += 1;`, `++${i};`])); });
        this.put("}");
      } else {
        this.put(`if (${n} > 0) do {`);
        this.block(() => { this.known.add(`${i} in ${n}`); fn(i); if (r.chance(0.6)) this.put(`${i}++;`); else this.put(`${i} = ${i} + 1;`); });
        this.put(`} while (${i} < ${n});`);
      }
    }
    this.loops--;
  }

  // The ways in and what each needs.
  op() {
    const r = this.r;
    const v = r.chance(0.92) ? r.pick(this.vars) : undefined;
    if (!v) return this.other();
    switch (v.kind) {
      case "int": case "uint": case "size": case "flag": case "char": return this.number(v);
      case "null":
        if (r.chance(0.15) && !v.of) return this.put(`maybe(${v.name});`);
        return this.need(`${v.name}!`, () => this.nonnull(v.name), () => this.isnull(v.name), () => {
          if (r.chance(0.1)) this.put(r.pick([this.away(), v.of ? `${v.name} = 0;` : `${v.name} = get();`, `use(${this.value()});`]));
          if (r.chance(0.12)) this.known.delete(`${v.name}!`);
          this.access(r.pick([`*${v.name}`, `*${v.name}`, `${v.name}[0]`, `*&*${v.name}`]), true, !v.of);
        });
      case "ptr": return this.access(r.pick([`*${v.name}`, `*${v.name}`, `${v.name}[0]`]), true);
      case "counted": case "wide": case "array": {
        const n = v.len!, fixed = v.kind === "array" ? Number(n) : undefined, how = r.int(12);
        if (how < 4) return this.loop(n, (i) => this.body(() => this.access(`${v.name}[${r.pick([i, i, i, i, `${i} + 1`, `${n} - 1 - ${i}`])}]`)));
        if (how === 4) return this.put(`fill(${v.name}, ${r.pick([n, n, `${n} - 1`, "2", `${n} / 2`])});`);
        if (how === 5) return this.slice(v);
        if (how === 6 && v.kind !== "array") return this.put(r.pick([`${v.name}++;`, `${v.name} = ${v.name} + 1;`, `(void)(${v.name} + 1);`, `(void)*${v.name};`]));
        return this.index(n, fixed, (i) => this.access(`${v.name}[${i}]`));
      }
      case "bytes": {
        const how = r.int(5);
        if (how === 0) return this.put(`memset(${v.name}, 0, ${r.pick([v.len!, `sizeof ${v.name}`, "4", "9"])});`);
        if (how === 1) { const s = this.a("str"); if (s) return this.put(r.pick([`strlcpy(${v.name}, ${s.name}, sizeof ${v.name});`, `memcpy(${v.name}, "abc", ${r.pick(["4", "3", "5"])});`])); }
        if (how === 2) return this.put(`show(${v.name});`);
        return this.index(v.len!, Number(v.len), (i) => this.access(`${v.name}[${i}]`, true, false));
      }
      case "str": return this.string(v);
      case "arr": case "bits": return this.fields(v);
      case "node": return this.node(v);
      case "nullnode": return this.need(`${v.name}!`, () => this.nonnull(v.name), () => this.isnull(v.name), () => this.node(v));
      case "vec": return this.vec(v);
      case "view": {
        if (r.chance(0.3)) return this.loop(`${v.name}.len`, (i) => this.access(`${v.name}.p[${i}]`, false));
        return this.index(`${v.name}.len`, undefined, (i) => this.access(`${v.name}.p[${i}]`, false));
      }
      case "owner": case "ownnode": return this.owner(v);
      case "out": return this.access(`*${v.name}`);
      case "outowner": return this.outowner(v);
      case "pair": {
        const f = `${v.name}->${r.pick(["a", "b"])}`;
        return this.need(`${f}!`, () => this.nonnull(f), () => this.isnull(f), () => {
          if (r.chance(0.25)) this.put(r.pick([this.away(), `${v.name}->b = 0;`, `use(1);`, `${v.name}->a = get();`]));
          this.access(`*${f}`);
        });
      }
    }
  }
  body(fn: () => void) {
    const r = this.r;
    if (r.chance(0.15)) this.put(`if (${this.cond()}) ${r.pick(["continue;", "break;"])}`);
    fn();
    if (this.budget > 0 && r.chance(0.25)) this.statement();
  }
  number(v: V) {
    const r = this.r, o = this.a("int", "uint", "size");
    if (r.chance(0.25)) { // the constant tables
      return r.chance(0.5) ? this.index("8", 8, (i) => this.access(`ro[${i}]`, false)) : this.put(this.sink(`tab[${r.pick([`(unsigned char)${v.name}`, `${v.name} & 255`, `(unsigned char)(${v.name} + 1)`, v.name])}]`));
    }
    if (o && r.chance(0.15)) return this.need(`${v.name}<${o.name}`, () => `${v.name} < ${o.name}`, () => `${v.name} >= ${o.name}`, () => this.put(`use(less(${v.name}, ${o.name}));`));
    if (this.vars.some((x) => x.len?.includes(v.name))) return this.put(`use(${v.name});`); // a count is changed only with its pointer
    this.changed(v.name);
    this.put(r.pick([`${v.name}++;`, `${v.name} = ${this.value()};`, `${v.name} += ${r.int(4)};`, `${v.name} -= 1;`, `if (${v.name} > 7) ${v.name} = 7;`, `if (${v.name} < 0) ${v.name} = 0;`,
      `${v.name} = ${v.name} > 3 ? 3 : ${v.name};`, `${v.name} %= 8;`, `${v.name} &= 7;`, `set((int *)&${v.name});`]));
  }
  slice(v: V) {
    const r = this.r, q = this.name("q"), n = v.len!;
    if (r.chance(0.5)) {
      this.put(`int *${q} = ${r.pick([v.name, `${v.name} + 1`, `&${v.name}[1]`, `${v.name} + ${n}`, `${this.plain()} ? ${v.name} : ${v.name}`, `1 ? ${v.name} : 0`, `${this.plain()} ? ${v.name} + 0 : ${v.name}`])};`);
      this.vars.push({ name: q, kind: "wide", len: n });
      return;
    }
    this.index(n, v.kind === "array" ? Number(n) : undefined, (i) => this.put(r.pick([`set(&${v.name}[${i}]);`, `set(${v.name} + ${i});`, `fill(${v.name} + ${i}, ${n} - ${i});`, `fill(&${v.name}[${i}], 1);`])));
  }
  string(v: V) {
    const r = this.r;
    switch (r.int(8)) {
      case 0: return this.put(`show(${v.name});`);
      case 1: return this.put(this.sink(`(int)strlen(${v.name})`));
      case 2: { const o = this.a("str"); return this.put(this.sink(`strcmp(${v.name}, ${o?.name ?? '"a"'})`)); }
      case 3: {
        this.put(`${r.pick([`while (*${v.name})`, `while (*${v.name} != 0)`, `while (*${v.name} == ' ')`, `while (*${v.name} && *${v.name} != 'x')`, `while (*${v.name} > 32)`, `for (; *${v.name};)`, `while (${this.plain()})`, `while (*${v.name} != 'x')`])} {`);
        this.loops++;
        this.block(() => { if (r.chance(0.4)) this.body(() => this.put(this.sink(`*${v.name}`))); if (r.chance(0.2)) this.put(this.away()); this.put(r.pick([`${v.name}++;`, `++${v.name};`, `${v.name} += 1;`])); });
        this.loops--;
        return this.put("}");
      }
      case 4: this.put(`if (${r.pick([`*${v.name}`, `*${v.name} == 'a'`, `${v.name}[0] != 0`, this.plain()])}) ${v.name}++;`); return;
      case 5: {
        const n = this.name("n");
        this.put(`size_t ${n} = strlen(${v.name});`);
        this.vars.push({ name: n, kind: "size" });
        return this.index(n, undefined, (i) => this.access(`__null_terminated_to_indexable(${v.name})[${i}]`, false));
      }
      case 6: {
        const t = this.name("t");
        this.put(`const char *_Nullable ${t} = strchr(${v.name}, 'c');`);
        return this.need(`${t}!`, () => this.nonnull(t), () => this.isnull(t), () => this.put(r.pick([`show(${t});`, this.sink(`*${t}`), this.sink(`*(${t} + 1)`)])));
      }
      default: return this.put(this.sink(r.pick([`*${v.name}`, `${v.name}[0]`, `${v.name}[1]`])));
    }
  }
  fields(v: V) {
    const r = this.r;
    if (v.kind === "bits") {
      const f = `${v.name}->${r.pick(["lo", "hi", "whole"])}`;
      if (r.chance(0.4)) return this.put(`${f} = ${this.value()};`);
      return this.need(`${f} in 8`, () => this.inside(f, "8", true), () => `${f} < 0 || ${f} >= 8`, () => this.put(this.sink(`ro[${f}]`)));
    }
    const dot = v.of === "." ? "." : "->", f = `${v.name}${dot}${r.pick(["n", "n", "u", "in.x"])}`, s = !f.endsWith("u");
    const how = r.int(8);
    if (how === 0) return this.access(f);
    if (how === 1) return this.loop(r.pick(["8", `${v.name}${dot}n`]), (i) => this.access(`${v.name}${dot}a[${i}]`));
    if (how === 2) return this.index("8", 8, (i) => this.access(`${v.name}${dot}a[${i}]`));
    this.need(`${f} in 8`, () => this.inside(f, "8", s), () => `${s ? `${f} < 0 || ` : ""}${f} >= 8`, () => {
      if (r.chance(0.35)) this.put(r.pick([this.away(), `${v.name}${dot}in.y = 1;`, `${v.name}${dot}a[1] = 2;`, `use(${f});`, `${f} = ${this.value()};`, this.a("ptr") ? `*${this.a("ptr")!.name} = 1;` : this.away(), `${f}++;`]));
      this.access(`${v.name}${dot}a[${f}]`);
    });
  }
  node(v: V) {
    const r = this.r, p = v.name;
    switch (r.int(9)) {
      case 0: case 1: return this.access(`${p}->${r.pick(["v", "n"])}`);
      case 2: return this.need(`${p}->next!`, () => this.nonnull(`${p}->next`), () => this.isnull(`${p}->next`), () => {
        if (r.chance(0.25)) this.put(r.pick([this.away(), `${p}->v = 1;`, `use(${p}->v);`]));
        this.access(`${p}->next->v`);
      });
      case 3: {
        const q = this.name("q");
        this.put(`struct node *${r.pick(["", "_Nullable "])}${q} = ${r.pick([`${p}->next`, p, `${p}->next`])};`);
        this.vars.push({ name: q, kind: "nullnode" });
        return;
      }
      case 4: {
        const o = this.name("o");
        this.put(`struct node *_Owned _Nullable ${o} = ${r.pick([`_Take(${p}->next)`, `_Take(${p}->next)`, `${p}->next`])};`);
        this.vars.push({ name: o, kind: "ownnode", state: "live" });
        return;
      }
      case 5: this.put(`free(${this.taken(`${p}->name`)});`); if (r.chance(0.8)) this.put(`${p}->name = ${r.pick(["0", "make(3)", "strdup(\"a\")"])};`); return;
      case 6: { const o = this.a("owner"); if (!o) return this.access(`${p}->v`); if (r.chance(0.85)) this.put(`free(${this.taken(`${p}->name`)});`); this.put(`${p}->name = ${o.name};`); o.state = "gone"; return; }
      case 7: return this.put(`for (struct node *_Nullable q = ${p}; q; q = q->next) use(q->v);`);
      default: { const n = this.name("c"); this.put(`char *_Nullable ${n} = ${p}->name;`); return this.need(`${n}!`, () => this.nonnull(n), () => this.isnull(n), () => this.access(`*${n}`, true, false)); }
    }
  }
  vec(v: V) {
    const r = this.r, p = v.name;
    switch (r.int(6)) {
      case 0: return this.put(r.pick([`free(${this.taken(`${p}->data`)}); ${p}->data = 0; ${p}->len = 0;`, `free(${this.taken(`${p}->data`)}); ${p}->len = 0; ${p}->data = 0;`, `free(${this.taken(`${p}->data`)});`, `${p}->len = 0;`, `${p}->tag = 1;`]));
      case 1: {
        const d = this.name("d"), n = r.pick(["4", "8"]);
        this.put(`int *_Owned _Nullable __counted_by(${n}) ${d} = calloc(${n}, sizeof(int));`);
        this.put(`if (!${d}) ${this.leave(true)}`);
        if (r.chance(0.85)) this.put(`free(${this.taken(`${p}->data`)});`);
        this.put(r.pick([`${p}->data = ${d}; ${p}->len = ${n};`, `${p}->len = ${n}; ${p}->data = ${d};`, `${p}->data = ${d}; ${p}->len = 9;`, `${p}->data = ${d};`]));
        return;
      }
      case 2: return this.need(`${p}->data!`, () => this.nonnull(`${p}->data`), () => this.isnull(`${p}->data`), () => this.loop(`${p}->len`, (i) => this.access(`${p}->data[${i}]`)));
      default: return this.need(`${p}->data!`, () => this.nonnull(`${p}->data`), () => this.isnull(`${p}->data`), () => this.index(`${p}->len`, undefined, (i) => {
        if (r.chance(0.2)) this.put(r.pick([this.away(), `${p}->tag = 1;`, "use(1);"]));
        this.access(`${p}->data[${i}]`);
      }));
    }
  }
  owner(v: V) {
    const r = this.r, node = v.kind === "ownnode";
    if (v.state !== "live" && r.chance(0.85)) {
      this.put(node ? `${v.name} = make_node();` : `${v.name} = ${r.pick(["make(2)", "malloc(8)", "strdup(\"x\")"])};`);
      v.state = "live";
      return;
    }
    const inner = this.loops > 0 && r.chance(0.8);
    switch (r.int(inner ? 4 : 9)) {
      case 0: case 1: case 2: return this.need(`${v.name}!`, () => this.nonnull(v.name), () => this.isnull(v.name), () => (node ? this.node({ ...v, kind: "node" }) : this.access(r.pick([`*${v.name}`, `${v.name}[0]`]), true, false)));
      case 3: {
        const b = this.name("b");
        this.put(node ? `struct node *_Nullable ${b} = ${v.name};` : `char *_Nullable ${b} = ${v.name};`);
        this.vars.push({ name: b, kind: node ? "nullnode" : "null", of: v.name });
        return;
      }
      case 4: case 5: this.free(v); this.known.delete(`${v.name}!`); return;
      case 6: {
        if (node) return this.free(v);
        const t = this.name("t");
        this.put(`char *_Owned _Nullable ${t} = realloc(${v.name}, 32);`);
        if (r.chance(0.8)) this.put(`if (!${t}) { ${r.chance(0.9) ? `free(${v.name}); ` : ""}return -1; }`);
        this.put(r.chance(0.8) ? `${v.name} = ${t};` : `free(${t});`);
        this.known.delete(`${v.name}!`);
        return;
      }
      case 7: {
        const t = this.name("t"), ty = node ? "struct node" : "char";
        this.put(`${ty} *_Owned _Nullable ${t} = ${r.pick([v.name, `_Take(${v.name})`])};`);
        v.state = "gone";
        this.vars.push({ name: t, kind: v.kind, state: "live" });
        return;
      }
      default:
        if (!node) return this.put(r.pick([`free(${v.name}); ${v.name} = 0;`, `make_into(&${v.name});`, `if (${this.cond()}) { free(${v.name}); ${v.name} = 0; }`]));
        this.put(`if (${this.cond()}) { eat_node(${v.name}); ${v.name} = 0; }`);
    }
  }
  outowner(v: V) {
    const r = this.r, o = this.a("owner");
    if (o && r.chance(0.6)) { if (r.chance(0.8)) this.put(`free(${this.taken(`*${v.name}`)});`); this.put(`*${v.name} = ${o.name};`); o.state = "gone"; return; }
    this.put(r.pick([`free(${this.taken(`*${v.name}`)}); *${v.name} = 0;`, `free(${this.taken(`*${v.name}`)}); *${v.name} = make(1);`, `*${v.name} = 0;`, `free(${this.taken(`*${v.name}`)});`, `if (*${v.name}) use(**${v.name});`]));
  }
  other() {
    const r = this.r;
    switch (r.int(8)) {
      case 0: case 1: case 2: {
        const l = r.pick(["mu", "mu", "mu2"]), g = r.chance(0.92) === (l === "mu") ? "hits" : "total";
        if (this.held.includes(l) || r.chance(0.12)) return this.access(g);
        if (this.held.length) return this.put(this.away());
        this.put(`lock(&${l});`);
        this.held.push(l);
        if (r.chance(0.2)) this.put(`if (${this.cond()}) ${this.leave(true)}`);
        this.put(r.pick([`${g}++;`, `use(${g});`, `${g} = ${this.value()};`, l === "mu" ? "bump();" : `${g} = 0;`, `int *_Nullable z = &${g};`]));
        this.held = this.held.filter((x) => x !== l);
        if (r.chance(0.94)) this.put(`unlock(&${l});`);
        return;
      }
      case 3: {
        const x = this.a("int", "flag", "uint");
        if (!x) return this.put(this.away());
        this.put(`switch (${r.pick([x.name, x.name, `${x.name} & 3`])}) {`);
        const n = 2 + r.int(2);
        for (let k = 0; k < n; k++) {
          this.put(r.chance(0.9) ? `case ${k}:` : `case ${10 * k + 1} ... ${10 * k + 5}:`);
          this.block(() => { this.put(this.sink(`ro[${r.pick([x.name, x.name, String(k)])}]`)); if (r.chance(0.75)) this.put("break;"); });
        }
        if (r.chance(0.5)) { this.put("default:"); this.block(() => { if (this.budget > 0) this.statement(); this.put("break;"); }); }
        return this.put("}");
      }
      case 4: if (!this.unsafe) { this.unsafe = true; this.put("__unsafe {"); this.block(() => this.op()); this.put("}"); this.unsafe = false; } return;
      case 5: { this.put(`if (${this.cond()}) {`); this.block(() => this.statement()); if (r.chance(0.5)) { this.put("} else {"); this.block(() => this.statement()); } return this.put("}"); }
      case 6: return this.declare();
      default: return this.put(r.pick([this.away(), `if (${this.cond()}) ${this.leave(true)}`]));
    }
  }
  declare() {
    const r = this.r;
    const n = this.name("v");
    const p = this.a("arr");
    switch (r.int(8)) {
      case 0: this.put(`int ${n} = ${this.value()};`); this.vars.push({ name: n, kind: "int" }); return;
      case 1: { const k = r.pick(["4", "8"]); this.put(`int ${n}[${k}] = {${r.int(3)}};`); this.vars.push({ name: n, kind: "array", len: k }); return; }
      case 2: { const k = r.pick(["8", "16"]); this.put(`char ${n}[${k}] = {0};`); this.vars.push({ name: n, kind: "bytes", len: k }); return; }
      case 3: this.put(`struct arr ${n} = ${p && p.of !== "." ? r.pick([`*${p.name}`, "{0}"]) : "{0}"};`); this.vars.push({ name: n, kind: "arr", of: "." }); return;
      case 4: { const q = this.a("null", "ptr", "int"); if (!q) return; this.put(`int *_Nullable ${n} = ${q.kind === "int" ? r.pick([`&${q.name}`, `${this.plain()} ? &${q.name} : 0`]) : q.of ? "0" : r.pick([q.name, "get()", "0"])};`); this.vars.push({ name: n, kind: "null" }); return; }
      case 5: this.put(`char *_Owned _Nullable ${n} = ${r.pick(["malloc(8)", "make(4)", "strdup(\"hi\")", "0"])};`); this.vars.push({ name: n, kind: "owner", state: "live" }); return;
      case 6: this.put(`struct node *_Owned _Nullable ${n} = make_node();`); this.vars.push({ name: n, kind: "ownnode", state: "live" }); return;
      default: { const k = r.pick(["4", "8"]); this.put(`int *_Owned _Nullable __counted_by(${k}) ${n} = malloc(${r.pick([k, k, k, "2"])} * sizeof(int));`); this.put(`if (!${n}) ${this.leave(true)}`); this.vars.push({ name: n, kind: "owner", state: "live" }); this.index(k, Number(k), (i) => this.access(`${n}[${i}]`)); return; }
    }
  }
  statement() {
    this.budget--;
    if (this.r.chance(0.13)) this.declare();
    else this.op();
  }

  function(): string {
    const r = this.r, ps: string[] = [], want = 1 + r.int(4);
    const params: [Kind, () => void][] = [
      ["int", () => { ps.push("int k"); this.vars.push({ name: "k", kind: "int" }); }],
      ["uint", () => { ps.push("unsigned u"); this.vars.push({ name: "u", kind: "uint" }); }],
      ["null", () => { ps.push("int *_Nullable p"); this.vars.push({ name: "p", kind: "null" }); }],
      ["ptr", () => { ps.push("int *w"); this.vars.push({ name: "w", kind: "ptr" }); }],
      ["counted", () => { const t = r.pick(["int", "int", "size_t", "unsigned"]); ps.push(`int *__counted_by(n) d, ${t} n`); this.vars.push({ name: "d", kind: "counted", len: "n" }, { name: "n", kind: t === "int" ? "int" : t === "unsigned" ? "uint" : "size" }); }],
      ["str", () => { ps.push("const char *s"); this.vars.push({ name: "s", kind: "str" }); }],
      ["arr", () => { ps.push("struct arr *a"); this.vars.push({ name: "a", kind: "arr" }); }],
      ["bits", () => { ps.push("struct bits *b"); this.vars.push({ name: "b", kind: "bits" }); }],
      ["node", () => { ps.push("struct node *t"); this.vars.push({ name: "t", kind: "node" }); }],
      ["nullnode", () => { ps.push("struct node *_Nullable m"); this.vars.push({ name: "m", kind: "nullnode" }); }],
      ["vec", () => { ps.push("struct vec *x"); this.vars.push({ name: "x", kind: "vec" }); }],
      ["view", () => { ps.push("struct view y"); this.vars.push({ name: "y", kind: "view" }); }],
      ["owner", () => { ps.push("char *_Owned _Nullable o"); this.vars.push({ name: "o", kind: "owner", state: "live" }); }],
      ["out", () => { ps.push("int *r"); this.vars.push({ name: "r", kind: "out" }); }],
      ["outowner", () => { ps.push("char *_Owned _Nullable *z"); this.vars.push({ name: "z", kind: "outowner" }); }],
      ["pair", () => { ps.push("struct pair *g"); this.vars.push({ name: "g", kind: "pair" }); }],
    ];
    const seen = new Set<Kind>();
    while (seen.size < want) { const [k, f] = r.pick(params); if (!seen.has(k)) seen.add(k), f(); }
    if (!this.a("int")) { ps.push("int c"); this.vars.push({ name: "c", kind: "int" }); }
    if (r.chance(0.35)) { this.put("int s0 = 0;"); this.vars.push({ name: "s0", kind: "int" }); }
    while (this.budget > 0 && this.lines.length < 13) this.statement();
    for (const v of this.vars) this.end(v);
    const v = this.a("int")?.name ?? "0";
    if (this.label) this.put("out:");
    this.put(`return ${v};`);
    // A name declared in a condition's place has no value of its own.
    return `${r.chance(0.03) ? "__unsafe " : ""}int f@(${ps.join(", ")}) {\n${this.lines.join("\n").replaceAll("touch_me", "1")}\n}\n`;
  }
}

// ---- Reducing

// Each way to take one line, or one '{ ... }' with or without what is in it, out of a program.
function smaller(p: string): string[] {
  const ls = p.replace(/\n$/, "").split("\n"), out = new Set<string>();
  const drop = (cut: Set<number>) => out.add(ls.filter((_, i) => !cut.has(i)).join("\n") + "\n");
  for (let i = 1; i < ls.length - 1; i++) {
    if (/^\s*\}/.test(ls[i])) continue;
    if (!/\{$/.test(ls[i])) { drop(new Set([i])); continue; }
    const pad = /^\s*/.exec(ls[i])![0];
    let j = i + 1;
    while (j < ls.length && !(ls[j].startsWith(pad + "}") && !/\{$/.test(ls[j]))) j++;
    drop(new Set(Array.from({ length: j - i + 1 }, (_, k) => i + k)));
    drop(new Set([i, j]));
  }
  const head = /^(.*?\()(.*)(\) \{)$/.exec(ls[0]);
  if (head) {
    const ps = head[2].split(", ");
    if (ps.length > 1) for (let i = 0; i < ps.length; i++) out.add([head[1] + ps.filter((_, k) => k !== i).join(", ") + head[3], ...ls.slice(1)].join("\n") + "\n");
  }
  return [...out];
}

async function judge(mode: Mode, ps: string[]) {
  const [s, f] = await Promise.all([verdicts("safec", mode, prelude, ps), verdicts("ftlc", mode, prelude, ps)]);
  return ps.map((_, i) => ({ safec: s[i].errors, ftlc: f[i].errors }));
}
// What an error is about, without its names and numbers.
const cause = (e: string) => e.replace(/^\d+: /, "").replace(/'[^']*'/g, "_").replace(/\d+/g, "N").slice(0, 90);

async function reduce(mode: Mode, found: { p: string; why: string }[]) {
  let live = found.map((x) => ({ ...x, done: false }));
  for (let round = 0; round < 14 && live.some((x) => !x.done); round++) {
    const tries: string[] = [], of: number[] = [];
    live.forEach((x, i) => { if (!x.done) for (const t of smaller(x.p)) tries.push(t), of.push(i); });
    const [v, plain] = [await judge(mode, tries), await verdicts("plain", mode, prelude, tries)];
    const best = new Map<number, number>();
    tries.forEach((t, k) => {
      if (!v[k].safec.length || v[k].ftlc.length || plain[k].errors.length || cause(v[k].safec[0]) !== cause(live[of[k]].why)) return;
      const b = best.get(of[k]);
      if (b === undefined || t.length < tries[b].length) best.set(of[k], k);
    });
    live = live.map((x, i) => (x.done ? x : best.has(i) ? { p: tries[best.get(i)!], why: v[best.get(i)!].safec[0], done: false } : { ...x, done: true }));
  }
  return live;
}

// ---- Main

export const generate = (seed: number, n: number) => Array.from({ length: n }, (_, i) => new Gen(new Rng(seed * 1000003 + i)).function());

if (import.meta.main) await main();

async function main() {
fresh();
const start = Date.now();
const programs = generate(SEED, N);
const plain = await verdicts("plain", "proven", prelude, programs);
const good = programs.filter((_, i) => !plain[i].errors.length);
console.log(`gen-c: seed ${SEED}, ${N} programs, ${(100 * good.length / N).toFixed(1)}% are valid C`);
if (process.argv.includes("--why")) {
  const by = new Map<string, number>();
  plain.forEach((v) => v.errors[0] && by.set(cause(v.errors[0]), (by.get(cause(v.errors[0])) ?? 0) + 1));
  console.log([...by].sort((a, b) => b[1] - a[1]).slice(0, 12), programs.slice(0, 3).join("\n"));
}
let bad = 0;
if (good.length < 0.9 * N) console.log("too few of them are: the generator needs work"), bad = 1;
for (const mode of MODES) {
  const v = await judge(mode, good);
  const both = v.filter((x) => !x.safec.length && !x.ftlc.length).length, none = v.filter((x) => x.safec.length && x.ftlc.length).length;
  const strict = v.map((x, i) => i).filter((i) => !v[i].safec.length && v[i].ftlc.length), lax = v.map((x, i) => i).filter((i) => v[i].safec.length && !v[i].ftlc.length);
  const pct = (n: number) => `${(100 * n / good.length).toFixed(1)}%`;
  console.log(`${mode}: ${pct(both)} accepted by both, ${pct(none)} refused by both, ${strict.length} refused only by --strict, ${lax.length} accepted only by --strict`);
  const group = (at: number[], of: "safec" | "ftlc") => {
    const by = new Map<string, number[]>();
    for (const i of at) { const c = cause(v[i][of][0]); by.set(c, [...(by.get(c) ?? []), i]); }
    return [...by].sort((a, b) => b[1].length - a[1].length);
  };
  if (process.argv.includes("--strict-too")) for (const [c, at] of group(strict, "ftlc")) console.log(`  only --strict, ${at.length}: ${c}\n${good[at.reduce((a, b) => (good[a].length <= good[b].length ? a : b))]}    ${v[at.reduce((a, b) => (good[a].length <= good[b].length ? a : b))].ftlc[0]}`);
  if (!lax.length) continue;
  bad = 1;
  // The two shortest of each cause.
  const picks = group(lax, "safec").flatMap(([, at]) => at.sort((a, b) => good[a].length - good[b].length).slice(0, 2)).slice(0, SHOW);
  const shown = picks.map((i) => ({ p: good[i], why: v[i].safec[0] }));
  for (const x of REDUCE ? await reduce(mode, shown) : shown) console.log(`--- ${mode}: Safe C says ${x.why}\n${x.p}`);
}
console.log(`gen-c: ${((Date.now() - start) / 1000).toFixed(0)} s`);
process.exit(bad);
}
