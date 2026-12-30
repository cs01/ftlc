// Scores `ftlc --strict` against every Safe C and Safe C++ test that states its
// verdicts with -verify: Sema, Frontend and CIR for C, SemaCXX for C++.
// gate.sh is what fails; this prints the scores.
// Usage: bun strict/suite.ts [--suite sema|frontend|cir|cxx|c] [--filter RE] [--show NAME] [--misses] [--plain]
// --suite c is the three C suites. --misses prints every missed line and every extra error.
// --plain compiles without --strict: what fails then is FTLC's own front end, not a rule.
// FTLC names another compiler than build/ftlc, such as build/ftlc-base, and the files below then end in its name.
// build/strict-suite.tsv gets each unit's counts, build/strict-messages.tsv every error and every missed line.
import {readdirSync, readFileSync, writeFileSync} from "fs";
import {spawnSync} from "child_process";
import {join, resolve} from "path";

const arg = (n: string, d = "") => { const i = process.argv.indexOf(n); return i > 0 ? process.argv[i + 1] : d; };
const top = resolve(import.meta.dir, ".."), ftlc = process.env.FTLC ?? "build/ftlc", named = process.env.FTLC ? "-" + ftlc.split("/").pop() : "";
const root = resolve(`${process.env.SAFE_C_SRC ?? `${process.env.HOME}/git/safe-c`}/clang/test`);
const only = arg("--suite"), filter = new RegExp(arg("--filter", ".")), show = arg("--show"), misses = process.argv.includes("--misses"), plain = process.argv.includes("--plain");
const suites = [
  {id: "sema", dir: "Sema", re: /^safe-c-.*\.c$/},
  {id: "frontend", dir: "Frontend", re: /^safe-c-.*\.c$/},
  {id: "cir", dir: "CIR", re: /\.c$/, deep: true},
  {id: "cxx", dir: "SemaCXX", re: /^safe-cxx-.*\.cpp$/},
].filter(s => !only || s.id == only || (only == "c" && s.id != "cxx"));

// One compile whose verdicts a test states: a whole test file, or one part of a split-file test.
type Unit = {id: string; suite: string; test: string; part: string; expected: Set<string>; allowed: Set<string>; why: Map<string, string>; text: (at: string) => string; flags: string; proven: boolean; own: boolean; unbounded: boolean};
const units: Unit[] = [];
const skipped = new Map<string, number>();
const skip = (why: string) => skipped.set(why, (skipped.get(why) ?? 0) + 1);

// Lines are "12" in the unit's own file and "sys/a.h:12" in another part of its split test.
// The prefixes are the ones '-verify=a,b' names; '-verify' alone reads 'expected'.
function expectedLines(lines: string[], prefixes: string[], part = "") {
  const expected: string[] = [], allowed: string[] = [], why = new Map<string, string>();
  const want = new RegExp(`(?<![\\w-])(?:${prefixes.join("|")})-error(?:-re)?(@[-+]?\\d+|@#\\w+)?(?:\\s+\\d+(?:\\+|-\\d+)?)?\\s*\\{\\{`, "g");
  lines.forEach((l, line) => {
    // A // comment ending in a backslash goes on, and clang counts all of it as being where it starts.
    let i = line;
    while (i > 0 && /\/\/.*\\$/.test(lines[i - 1])) i--;
    for (const m of l.matchAll(want)) {
      const at = m[1];
      const n = !at ? i + 1 : at[1] == "#" ? lines.findIndex(x => new RegExp(`//.*(?<!@)${at.slice(1)}\\b`).test(x)) + 1 : /^@[-+]/.test(at) ? i + 1 + +at.slice(1) : +at.slice(1);
      const id = part ? `${part}:${n}` : `${n}`;
      if (/\s0\+\s*\{\{$/.test(m[0])) continue; // "0+": neither asked for nor counted as allowed
      if (/\s0(-\d+)?\s*\{\{$/.test(m[0])) { allowed.push(id); continue; }
      expected.push(id);
      why.set(id, (why.has(id) ? why.get(id) + " ## " : "") + l.slice(m.index! + m[0].length).split("}}")[0]);
    }
  });
  return {expected, allowed, why};
}
const verifies = (run: string) => {
  const m = run.match(/-verify(?:=([\w,-]+))?(?=["\s]|$)/);
  return m ? (m[1] ?? "expected").split(",") : [];
};
// -verify reads the comments of every file the compile includes, so these are the parts of a split test
// that 'from' pulls in through the run's own include paths (relative to %t, in order).
function included(parts: Map<string, string[]>, from: string, dirs: string[]): Set<string> {
  const seen = new Set<string>();
  const visit = (part: string) => {
    if (seen.has(part)) return;
    seen.add(part);
    const here = part.includes("/") ? part.slice(0, part.lastIndexOf("/")) : "";
    for (const l of parts.get(part)!) {
      const m = l.match(/^\s*#\s*include(_next)?\s*(["<])([^">]+)[">]/);
      if (!m) continue;
      const search = m[1] ? dirs.slice(dirs.indexOf(here) + 1) : m[2] == '"' ? [here, ...dirs] : dirs;
      const hit = search.map(d => d ? `${d}/${m[3]}` : m[3]).find(p => parts.has(p));
      if (hit) visit(hit);
    }
  };
  visit(from);
  seen.delete(from);
  return seen;
}
function walk(dir: string, deep: boolean): string[] {
  const out: string[] = [];
  for (const e of readdirSync(join(root, dir), {withFileTypes: true})) {
    if (e.isDirectory()) { if (deep && e.name != "Inputs") out.push(...walk(join(dir, e.name), deep)); }
    else out.push(join(dir, e.name));
  }
  return out;
}
for (const s of suites) {
  for (const rel of walk(s.dir, !!s.deep).sort()) {
    const name = rel.split("/").pop()!;
    if (!s.re.test(name) || !filter.test(name)) continue;
    const src = readFileSync(join(root, rel), "utf8"), lines = src.split("\n");
    // A RUN line may continue on the next with a backslash.
    const runs = lines.filter(l => /^\/\/ *RUN:/.test(l)).map(l => l.replace(/^\/\/ *RUN:/, "")).join("\n").replace(/\\\n/g, " ").split("\n");
    const safe = runs.filter(r => /-fsafe-c(xx)?\b/.test(r) && verifies(r).includes("expected"));
    if (!/-fsafe-c/.test(src)) continue;
    if (!safe.length) { skip("no plain -verify run"); continue; }
    const split = runs.some(r => /split-file/.test(r));
    const parts = new Map<string, string[]>();
    if (split) {
      let cur: string[] | undefined;
      for (const l of lines) {
        const m = l.match(/^\/\/--- (\S+)/);
        if (m) parts.set(m[1], cur = []); else cur?.push(l);
      }
    }
    const seen = new Set<string>();
    for (const r of safe) {
      const m = r.match(/(%s|%t\/[\w./+-]+)(?=\s|$)/g)?.filter(x => x == "%s" || parts.has(x.slice(3))) ?? [];
      const input = m[m.length - 1];
      if (!input || (input != "%s" && !split)) { skip("input not found"); continue; }
      const part = input == "%s" ? "" : input.slice(3);
      if (seen.has(part)) continue;
      seen.add(part);
      // ftlc has no -iquote for C, where nothing depends on the difference.
      const dirs = [...r.matchAll(/(-I|-isystem|-iquote|--embed-dir=)\s*(%t|%S)(\/[\w./+-]+)?/g)].map(x => {
        const as = x[1] == "-iquote" && s.id != "cxx" ? "-I" : x[1];
        return `${as}${as.endsWith("=") ? "" : " "}${x[2] == "%t" ? "@T@" : "@S@"}${x[3] ?? ""}`;
      }).join(" ") + (/-fapinotes\b/.test(r) ? " -fapinotes" : "");
      // What the test defines and the C version it asks for change what the file says.
      const defs = [...r.matchAll(/(?<=\s)-(?:[DU]\s*\w+(?:=\S*)?|std=\S+)/g)].map(x => x[0]).join(" ");
      const own = part ? parts.get(part)! : lines, prefixes = verifies(r);
      const searched = [...r.matchAll(/(?:-I|-isystem)\s*%t(\/[\w./+-]+)?(?=\s|$)/g)]
        .sort((a, b) => +a[0].startsWith("-isystem") - +b[0].startsWith("-isystem")).map(x => (x[1] ?? "").slice(1));
      const headers = part ? [...included(parts, part, searched)] : [];
      const stated = [expectedLines(own, prefixes), ...headers.map(h => expectedLines(parts.get(h)!, prefixes, h))];
      units.push({id: `${s.id}:${rel}${part ? "#" + part : ""}`, suite: s.id, test: rel, part,
        expected: new Set(stated.flatMap(x => x.expected)), allowed: new Set(stated.flatMap(x => x.allowed)), why: new Map(stated.flatMap(x => [...x.why])),
        text: at => { const k = at.lastIndexOf(":"); return ((k < 0 ? own : parts.get(at.slice(0, k)))?.[+at.slice(k + 1) - 1] ?? "").trim(); },
        flags: [dirs, defs, /safe-c-redeclared=false|-ffreestanding|%clang_cc1/.test(r) ? "--strict-redeclared=off" : "", /%clang_cc1/.test(r) && !/-include safec\.h/.test(r) ? "--strict-macros=off" : ""].filter(Boolean).join(" "), own: /safe-c-ownership=true/.test(r) || /%clang(?!_cc1)/.test(r), proven: /-fsafe-c-bounds=proven/.test(r),
        // The driver turns bounds safety on by itself, cc1 only where the test says so.
        unbounded: s.id != "cxx" && /%clang_cc1/.test(r) && !/-fbounds-safety/.test(r)});
    }
  }
}

// Lines that need a Mac or a language that isn't C or C++ count neither way. Each is listed with its reason and with some of
// its text, so that an entry whose test changed is an error and not a line left out by mistake.
const outside = new Map<string, Set<string>>();
let ignored = 0;
for (const l of readFileSync(join(top, "strict/out-of-scope.txt"), "utf8").split("\n")) {
  if (!l || l.startsWith("#")) continue;
  const [id, at, text, why] = l.split("\t"), u = units.find(u => u.id == id);
  if (!u && filter.source != "(?:)") continue;
  if (!u || !why || !u.text(at).includes(text)) { console.error(`strict/out-of-scope.txt is out of date: ${l}`); process.exit(1); }
  (outside.get(id) ?? outside.set(id, new Set()).get(id)!).add(at);
  if (u.expected.delete(at)) ignored++;
}

// One container for everything. Split tests are cut up inside it, so no file written here has to be seen there.
const script = [`mkdir -p /tmp/o /tmp/s; cd /w
split() { # test file, directory
  mkdir -p "$2"; awk -v d="$2" '/^\\/\\/--- /{f=d"/"$2; cmd="mkdir -p \\"$(dirname \\""f"\\")\\""; system(cmd); printf "" > f; next} f{print > f}' "$1"
}
one() { # index, source, flags...
  i=$1; src=$2; shift 2
  FTLC_NOCACHE=1 timeout 20 ${ftlc} ${plain ? "" : "--strict"} -fsyntax-only -I strict/include "$@" -idirafter strict/include/mac -include strict/include/safec.h --diagnostics-format=json "$src" > /tmp/o/$i 2>&1
  echo $? > /tmp/o/$i.rc
}
`];
const done = new Set<string>();
units.forEach((u, i) => {
  const S = `/t/${u.test.split("/").slice(0, -1).join("/")}`, T = `/tmp/s/${i}`;
  if (u.part) script.push(`split /t/${u.test} ${T}`);
  const src = u.part ? `${T}/${u.part}` : `/t/${u.test}`;
  const bounds = u.proven ? "--strict-bounds=proven" : u.unbounded ? "--strict-bounds=off" : "--strict-bounds=runtime";
  script.push(`one ${i} ${src} ${bounds} ${u.own ? "" : "--strict-own=off"} -I ${S} -I ${S}/Inputs ${u.flags.replaceAll("@T@", T).replaceAll("@S@", S)} &`);
  if (i % 8 == 7) script.push("wait");
});
script.push("wait", `for i in $(seq 0 ${units.length - 1}); do echo "@@$i $(cat /tmp/o/$i.rc)"; cat /tmp/o/$i; done`);
const hasBoundsFlag = /strict-bounds/.test(readFileSync(join(top, "src/driver/main.cpp"), "utf8"));
const r = spawnSync("podman", ["run", "--rm", "-i", "--network", "none", "-v", `${top}:/w`, "-v", `${root}:/t:ro`,
  // Where %S/../../../safe-cxx-std leads from inside the container.
  "-v", `${resolve(root, "../../safe-cxx-std")}:/safe-cxx-std:ro`, "ftlc-llvm", "bash", "-s"],
  {encoding: "utf8", maxBuffer: 1 << 29, input: hasBoundsFlag ? script.join("\n") : script.join("\n").replaceAll("--strict-bounds=runtime", "")});
if (r.status !== 0) console.error(r.stderr.slice(0, 2000));
const results = new Map<number, {rc: number; lines: string[]}>();
for (const p of (r.stdout ?? "").split(/^@@/m).slice(1)) {
  const [head, ...ls] = p.split("\n");
  results.set(+head.split(" ")[0], {rc: +head.split(" ")[1], lines: ls});
}

const tot = new Map<string, {units: number; exact: number; caught: number; missed: number; extra: number; crashed: number}>();
const rows: string[] = [], said: string[] = [];
units.forEach((u, i) => {
  const res = results.get(i) ?? {rc: 99, lines: []};
  const file = (u.part || u.test).split("/").pop()!;
  const got = new Set<string>(); const msgs: [string, string][] = [];
  for (const l of res.lines) {
    if (!l.startsWith("{")) continue;
    try {
      const d = JSON.parse(l);
      if (d.severity !== "error") continue;
      // An error in a header that is not part of the test is a refusal of the unit, on no line of its own.
      // Safe C++ puts an error about a borrow the caller made at the parameter; ours is at the use and shows the parameter.
      const given = d.notes?.find((n: {message: string}) => n.message == "given to the function here");
      if (given) d.line = given.line;
      const own = d.file && String(d.file).endsWith("/" + file), cut = `/tmp/s/${i}/`;
      const at = own ? `${d.line}` : String(d.file).startsWith(cut) ? `${String(d.file).slice(cut.length)}:${d.line}` : "0";
      if (outside.get(u.id)?.has(at)) continue;
      got.add(at); msgs.push([at, at == "0" ? `${d.file}:${d.line}: ${d.message}` : d.message]);
    } catch {}
  }
  const c = [...u.expected].filter(x => got.has(x)).length, m = u.expected.size - c;
  const wrong = (x: string) => !u.expected.has(x) && !u.allowed.has(x);
  const e = [...got].filter(wrong).length;
  const t = tot.get(u.suite) ?? tot.set(u.suite, {units: 0, exact: 0, caught: 0, missed: 0, extra: 0, crashed: 0}).get(u.suite)!;
  t.units++; t.caught += c; t.missed += m; t.extra += e;
  if (res.rc > 1) t.crashed++;
  if (!m && !e && res.rc <= 1) t.exact++;
  for (const [at, x] of msgs) said.push(`${wrong(at) ? "extra" : "expected"}\t${u.id}\t${at}: ${x}`);
  for (const x of u.expected) said.push(`${got.has(x) ? "caughtline" : "missed"}\t${u.id}\t${x}: ${u.why.get(x) ?? ""}`);
  rows.push(`${u.id}\t${res.rc}\t${c}\t${m}\t${e}`);
  if (misses && (m || e)) {
    console.log(`== ${u.id} missed ${m} extra ${e}`);
    for (const x of [...u.expected].filter(x => !got.has(x))) console.log(`  M${x}: ${u.text(x)}`);
    for (const [at, x] of msgs.filter(x => wrong(x[0]))) console.log(`  E${at}: ${x} | ${u.text(at)}`);
  }
  if (show && u.id.includes(show)) {
    console.log(`${u.id}: rc ${res.rc}; missed lines ${[...u.expected].filter(x => !got.has(x)).join(" ")}`);
    console.log("extra:\n  " + msgs.filter(x => wrong(x[0])).map(x => x.join(": ")).slice(0, 40).join("\n  "));
  }
});
writeFileSync(join(top, `build/strict-suite${named}.tsv`), "unit\trc\tcaught\tmissed\textra\n" + rows.join("\n") + "\n");
writeFileSync(join(top, `build/strict-messages${named}.tsv`), said.join("\n") + "\n");
console.log("suite     units  exact  refused lines caught  wrongly refused  crashes");
const sum = {units: 0, exact: 0, caught: 0, missed: 0, extra: 0, crashed: 0};
for (const [k, t] of tot) {
  console.log(`${k.padEnd(9)} ${String(t.units).padStart(5)}  ${String(t.exact).padStart(5)}  ${`${t.caught}/${t.caught + t.missed}`.padStart(20)}  ${String(t.extra).padStart(15)}  ${String(t.crashed).padStart(7)}`);
  for (const f of Object.keys(sum) as (keyof typeof sum)[]) sum[f] += t[f];
}
console.log(`${"all".padEnd(9)} ${String(sum.units).padStart(5)}  ${String(sum.exact).padStart(5)}  ${`${sum.caught}/${sum.caught + sum.missed}`.padStart(20)}  ${String(sum.extra).padStart(15)}  ${String(sum.crashed).padStart(7)}`);
console.log(`out of scope: ${ignored} refused lines, listed in strict/out-of-scope.txt`);
if (skipped.size) console.log("skipped: " + [...skipped].map(([k, v]) => `${v} ${k}`).join(", "));
