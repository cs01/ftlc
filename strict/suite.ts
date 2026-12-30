// Scores `ftlc --strict` against every Safe C and Safe C++ test that states its
// verdicts with -verify: Sema, Frontend and CIR for C, SemaCXX for C++.
// check.ts is the quick loop on the Sema tests; this is the whole picture.
// Usage: bun strict/suite.ts [--suite sema|frontend|cir|cxx] [--filter RE] [--show NAME] [--plain]
// --plain compiles without --strict: what fails then is FTLC's own C++ support, not a rule.
// build/strict-messages.tsv gets every error, with whether its line was expected.
import {readdirSync, readFileSync, writeFileSync} from "fs";
import {spawnSync} from "child_process";
import {join, resolve} from "path";

const arg = (n: string, d = "") => { const i = process.argv.indexOf(n); return i > 0 ? process.argv[i + 1] : d; };
const top = resolve(import.meta.dir, "..");
const root = resolve(process.env.SAFEC_TESTS_ROOT ?? `${process.env.HOME}/git/safe-c-release-0.5.26/src/clang/test`);
const only = arg("--suite"), filter = new RegExp(arg("--filter", ".")), show = arg("--show"), plain = process.argv.includes("--plain");
const suites = [
  {id: "sema", dir: "Sema", re: /^safe-c-.*\.c$/},
  {id: "frontend", dir: "Frontend", re: /^safe-c-.*\.c$/},
  {id: "cir", dir: "CIR", re: /\.c$/, deep: true},
  {id: "cxx", dir: "SemaCXX", re: /^safe-cxx-.*\.cpp$/},
].filter(s => !only || s.id == only);

// One compile whose verdicts a test states: a whole test file, or one part of a split-file test.
type Unit = {id: string; suite: string; test: string; part: string; expected: Set<number>; flags: string; why: Map<number, string>; proven: boolean};
const units: Unit[] = [];
const skipped = new Map<string, number>();
const skip = (why: string) => skipped.set(why, (skipped.get(why) ?? 0) + 1);

// The expected lines, and the text each wants.
function expectedLines(lines: string[], why = new Map<number, string>()): Set<number> {
  const e = new Set<number>();
  lines.forEach((l, line) => {
    // A // comment ending in a backslash goes on, and clang counts all of it as being where it starts.
    let i = line;
    while (i > 0 && /\/\/.*\\$/.test(lines[i - 1])) i--;
    for (const m of l.matchAll(/\bexpected-error(?:-re)?(@[-+]?\d+|@#\w+)?(?:\s+\d+(?:\+|-\d+)?)?\s*\{\{/g)) {
      if (/\s0\+\s*\{\{$/.test(m[0])) continue; // "0+" is optional
      const at = m[1];
      const optional = /\s0(-\d+)?\s*\{\{$/.test(m[0]);
      const n = !at ? i + 1 : at[1] == "#" ? lines.findIndex(x => new RegExp(`//.*(?<!@)${at.slice(1)}\\b`).test(x)) + 1 : /^@[-+]/.test(at) ? i + 1 + +at.slice(1) : +at.slice(1);
      const text = l.slice(m.index! + m[0].length).split("}}")[0];
      if (optional) { why.set(-n, ""); continue; }
      e.add(n); why.set(n, (why.has(n) ? why.get(n) + " ## " : "") + text);
    }
  });
  return e;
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
    const safe = runs.filter(r => /-fsafe-c(xx)?\b/.test(r) && /-verify(?![=-])/.test(r));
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
      // The C suites keep their -I order: with -isystem, 8 of them also need '#pragma clang safe_c types', which is not done yet.
      const asI = s.id == "cxx" ? (x: string) => x : (x: string) => x.replaceAll(/-isystem|-iquote/g, "-I").replaceAll(/--embed-dir=\S+/g, "");
      const dirs = asI([...r.matchAll(/(-I|-isystem|-iquote|--embed-dir=)\s*(%t|%S)(\/[\w./+-]+)?/g)].map(x => `${x[1]}${x[1].endsWith("=") ? "" : " "}${x[2] == "%t" ? "@T@" : "@S@"}${x[3] ?? ""}`).join(" ")) + (s.id == "cxx" && /-fapinotes\b/.test(r) ? " -fapinotes" : "");
      const why = new Map<number, string>();
      units.push({id: `${s.id}:${rel}${part ? "#" + part : ""}`, suite: s.id, test: rel, part,
        expected: expectedLines(part ? parts.get(part)! : lines, why), why, flags: dirs, proven: /-fsafe-c-bounds=proven/.test(r)});
    }
  }
}

// One container for everything. Split tests are cut up inside it, so no file written here has to be seen there.
const script = [`mkdir -p /tmp/o /tmp/s; cd /w
split() { # test file, directory
  mkdir -p "$2"; awk -v d="$2" '/^\\/\\/--- /{f=d"/"$2; cmd="mkdir -p \\"$(dirname \\""f"\\")\\""; system(cmd); printf "" > f; next} f{print > f}' "$1"
}
one() { # index, source, flags...
  i=$1; src=$2; shift 2
  FTLC_NOCACHE=1 timeout 20 build/ftlc ${plain ? "" : "--strict"} -fsyntax-only -I strict/include "$@" -include strict/include/safec.h --diagnostics-format=json "$src" > /tmp/o/$i 2>&1
  echo $? > /tmp/o/$i.rc
}
`];
const done = new Set<string>();
units.forEach((u, i) => {
  const S = `/t/${u.test.split("/").slice(0, -1).join("/")}`, T = `/tmp/s/${i}`;
  if (u.part) script.push(`split /t/${u.test} ${T}`);
  const src = u.part ? `${T}/${u.part}` : `/t/${u.test}`;
  const bounds = u.proven ? "" : "--strict-bounds=runtime";
  script.push(`one ${i} ${src} ${bounds} -I ${S} -I ${S}/Inputs ${u.flags.replaceAll("@T@", T).replaceAll("@S@", S)} &`);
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
  const got = new Set<number>(); const msgs: string[] = [];
  for (const l of res.lines) {
    if (!l.startsWith("{")) continue;
    try {
      const d = JSON.parse(l);
      if (d.severity !== "error") continue;
      // An error in a header the unit includes is a refusal of the unit, on no line of its own.
      const own = d.file && String(d.file).endsWith("/" + file);
      got.add(own ? d.line : 0); msgs.push(`${own ? d.line : d.file + ":" + d.line}: ${d.message}`);
    } catch {}
  }
  const c = [...u.expected].filter(x => got.has(x)).length, m = u.expected.size - c;
  for (const x of [...got]) if (u.why.has(-x) && !u.expected.has(x)) got.delete(x); // allowed either way
  const e = [...got].filter(x => !u.expected.has(x)).length;
  const t = tot.get(u.suite) ?? tot.set(u.suite, {units: 0, exact: 0, caught: 0, missed: 0, extra: 0, crashed: 0}).get(u.suite)!;
  t.units++; t.caught += c; t.missed += m; t.extra += e;
  if (res.rc > 1) t.crashed++;
  if (!m && !e && res.rc <= 1) t.exact++;
  for (const x of msgs) said.push(`${u.expected.has(+x.split(":")[0]) ? "expected" : "extra"}\t${u.id}\t${x}`);
  for (const x of u.expected) said.push(`${got.has(x) ? "caughtline" : "missed"}\t${u.id}\t${x}: ${u.why.get(x) ?? ""}`);
  rows.push(`${u.id}\t${res.rc}\t${c}\t${m}\t${e}`);
  if (show && u.id.includes(show)) {
    console.log(`${u.id}: rc ${res.rc}; missed lines ${[...u.expected].filter(x => !got.has(x)).join(" ")}`);
    console.log("extra:\n  " + msgs.filter(x => !u.expected.has(+x.split(":")[0])).slice(0, 40).join("\n  "));
  }
});
writeFileSync(join(top, "build/strict-suite.tsv"), "unit\trc\tcaught\tmissed\textra\n" + rows.join("\n") + "\n");
writeFileSync(join(top, "build/strict-messages.tsv"), said.join("\n") + "\n");
console.log("suite     units  exact  refused lines caught  wrongly refused  crashes");
const sum = {units: 0, exact: 0, caught: 0, missed: 0, extra: 0, crashed: 0};
for (const [k, t] of tot) {
  console.log(`${k.padEnd(9)} ${String(t.units).padStart(5)}  ${String(t.exact).padStart(5)}  ${`${t.caught}/${t.caught + t.missed}`.padStart(20)}  ${String(t.extra).padStart(15)}  ${String(t.crashed).padStart(7)}`);
  for (const f of Object.keys(sum) as (keyof typeof sum)[]) sum[f] += t[f];
}
console.log(`${"all".padEnd(9)} ${String(sum.units).padStart(5)}  ${String(sum.exact).padStart(5)}  ${`${sum.caught}/${sum.caught + sum.missed}`.padStart(20)}  ${String(sum.extra).padStart(15)}  ${String(sum.crashed).padStart(7)}`);
if (skipped.size) console.log("skipped: " + [...skipped].map(([k, v]) => `${v} ${k}`).join(", "));
