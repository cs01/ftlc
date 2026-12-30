// Scores `ftlc --strict` against Safe C's own tests, by verdict per line:
// a line Safe C refuses must get an error here, and no other line may.
// Usage: bun strict/check.ts [--tests DIR] [--filter RE] [--show NAME]
import {readdirSync, readFileSync, writeFileSync} from "fs";
import {spawnSync} from "child_process";
import {join, resolve} from "path";

const arg = (n: string, d = "") => { const i = process.argv.indexOf(n); return i > 0 ? process.argv[i + 1] : d; };
const top = resolve(import.meta.dir, "..");
const tests = resolve(arg("--tests", process.env.SAFEC_TESTS ?? `${process.env.HOME}/git/safe-c-release-0.5.26/src/clang/test/Sema`));
const filter = new RegExp(arg("--filter", "."));
const show = arg("--show");

type T = {name: string; expected: Set<number>; optional: Set<number>; skip?: string; bounds: string};
const list: T[] = [];
for (const name of readdirSync(tests).filter(f => /^safe-c-.*\.c$/.test(f) && filter.test(f)).sort()) {
  const src = readFileSync(join(tests, name), "utf8");
  const lines = src.split("\n");
  const runs = lines.filter(l => /^\/\/ *RUN:/.test(l)).join(" ").replace(/\\\s*\/\/ *RUN:/g, " ");
  let skip: string | undefined;
  if (/split-file/.test(runs)) skip = "split-file";
  else if (!/-fsafe-c\b/.test(runs)) skip = "not -fsafe-c";
  else if (!/-verify(?![=-])/.test(runs)) skip = "no plain -verify";
  const expected = new Set<number>(), optional = new Set<number>();
  lines.forEach((l, i) => {
    // 'expected-error 0+' allows an error without asking for one.
    if (/\bexpected-error 0\+/.test(l) && !/\bexpected-error(?! 0\+)/.test(l)) return void optional.add(i + 1);
    for (const m of l.matchAll(/\bexpected-error(?:-re)?(@[-+]?\d+)?(?:\s+\d+\+?)?\s*\{\{/g)) {
      const at = m[1];
      expected.add(!at ? i + 1 : /^@[-+]/.test(at) ? i + 1 + +at.slice(1) : +at.slice(1));
    }
  });
  list.push({name, expected, optional, skip, bounds: (/-fsafe-c-bounds=proven/.test(runs) ? "proven" : "runtime") + (/safe-c-ownership=true/.test(runs) || /%clang(?!_cc1)/.test(runs) ? "" : " --strict-own=off")});
}
const run = list.filter(t => !t.skip);
// One container for the whole run: starting one per file would cost more than the checks.
// Results come back on stdout: files written to the mount right after a previous run's may not be seen.
const sh = `mkdir /tmp/o; cd /w && xargs -P 8 -L1 sh -c 'FTLC_NOCACHE=1 timeout 20 build/ftlc --strict --strict-bounds=$1 $2 -ferror-limit=0 -fsyntax-only -I strict/include -I /t -I /t/Inputs -include strict/include/safec.h --diagnostics-format=json /t/$0 > /tmp/o/$0.json 2>&1; echo "@@$0 $?" > /tmp/o/$0.rc'; cd /tmp/o && for f in *.rc; do cat $f "\${f%.rc}.json"; echo; done`;
const r = spawnSync("podman", ["run", "--rm", "-i", "--network", "none", "-v", `${top}:/w`, "-v", `${tests}:/t:ro`, "ftlc-llvm", "bash", "-c", sh], {encoding: "utf8", maxBuffer: 1 << 28, input: run.map(t => `${t.name} ${t.bounds}`).join("\n") + "\n"});
if (r.status !== 0) console.error(r.stderr.slice(0, 2000));

const results = new Map<string, {rc: number; lines: string[]}>();
for (const part of (r.stdout ?? "").split(/^@@/m).slice(1)) {
  const [head, ...lines] = part.split("\n");
  results.set(head.split(" ")[0], {rc: +head.split(" ")[1], lines});
}

let exact = 0, caught = 0, missed = 0, extra = 0, crashed = 0;
const rows: string[] = [];
for (const t of run) {
  const res = results.get(t.name);
  if (!res) throw new Error(`no result for ${t.name}`);
  const rc = res.rc;
  const got = new Set<number>(); const msgs: string[] = [];
  for (const l of res.lines) {
    if (!l.startsWith("{")) continue;
    try {
      const d = JSON.parse(l);
      if (d.severity !== "error" || !d.file || !String(d.file).endsWith(t.name)) continue;
      if (!t.optional.has(d.line)) got.add(d.line); msgs.push(`${d.line}: ${d.message}`);
    } catch {}
  }
  const c = [...t.expected].filter(x => got.has(x)).length;
  const m = t.expected.size - c, e = [...got].filter(x => !t.expected.has(x)).length;
  if (rc > 1) crashed++;
  caught += c; missed += m; extra += e;
  if (m == 0 && e == 0 && rc <= 1) exact++;
  rows.push(`${t.name}\t${rc}\t${c}\t${m}\t${e}`);
  if (show && t.name.includes(show)) {
    console.log(`${t.name}: rc ${rc}; missed lines ${[...t.expected].filter(x => !got.has(x)).join(" ")}`);
    console.log("extra:\n  " + msgs.filter(x => !t.expected.has(+x.split(":")[0])).slice(0, 40).join("\n  "));
  }
}
writeFileSync(join(top, "build/strict-score.tsv"), "test\trc\tcaught\tmissed\textra\n" + rows.join("\n") + "\n");
const skipped = list.filter(t => t.skip);
console.log(`tests ${run.length} (skipped ${skipped.length}: ${[...new Set(skipped.map(t => t.skip))].join(", ")})`);
console.log(`exact ${exact}/${run.length}   refused lines caught ${caught}/${caught + missed}   wrongly refused lines ${extra}   crashes ${crashed}`);
