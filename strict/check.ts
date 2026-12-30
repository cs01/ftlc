// Scores `ftlc --strict` against Safe C's own tests, by verdict per line:
// a line Safe C refuses must get an error here, and no other line may.
// Usage: bun strict/check.ts [--tests DIR] [--filter RE] [--show NAME]
import {readdirSync, readFileSync, writeFileSync, mkdirSync, rmSync, existsSync} from "fs";
import {spawnSync} from "child_process";
import {join, resolve} from "path";

const arg = (n: string, d = "") => { const i = process.argv.indexOf(n); return i > 0 ? process.argv[i + 1] : d; };
const top = resolve(import.meta.dir, "..");
const tests = resolve(arg("--tests", process.env.SAFEC_TESTS ?? `${process.env.HOME}/git/safe-c-release-0.5.26/src/clang/test/Sema`));
const filter = new RegExp(arg("--filter", "."));
const show = arg("--show");
const out = join(top, "build/strict-out");

type T = {name: string; expected: Set<number>; skip?: string};
const list: T[] = [];
for (const name of readdirSync(tests).filter(f => /^safe-c-.*\.c$/.test(f) && filter.test(f)).sort()) {
  const src = readFileSync(join(tests, name), "utf8");
  const lines = src.split("\n");
  const runs = lines.filter(l => /^\/\/ *RUN:/.test(l)).join(" ").replace(/\\\s*\/\/ *RUN:/g, " ");
  let skip: string | undefined;
  if (/split-file/.test(runs)) skip = "split-file";
  else if (!/-fsafe-c\b/.test(runs)) skip = "not -fsafe-c";
  else if (!/-verify(?![=-])/.test(runs)) skip = "no plain -verify";
  const expected = new Set<number>();
  lines.forEach((l, i) => {
    for (const m of l.matchAll(/\bexpected-error(?:-re)?(@[-+]?\d+)?(?:\s+\d+\+?)?\s*\{\{/g)) {
      const at = m[1];
      expected.add(!at ? i + 1 : /^@[-+]/.test(at) ? i + 1 + +at.slice(1) : +at.slice(1));
    }
  });
  list.push({name, expected, skip});
}
const run = list.filter(t => !t.skip);
rmSync(out, {recursive: true, force: true}); mkdirSync(out, {recursive: true});
writeFileSync(join(out, "list"), run.map(t => t.name).join("\n") + "\n");
// One container for the whole run: starting one per file would cost more than the checks.
const sh = `cd /w && xargs -P 8 -I{} sh -c 'FTLC_NOCACHE=1 timeout 20 build/ftlc --strict -fsyntax-only -I strict/include -I /t -I /t/Inputs -include strict/include/safec.h --diagnostics-format=json /t/{} > build/strict-out/{}.json 2>&1; echo $? > build/strict-out/{}.rc' < build/strict-out/list`;
const r = spawnSync("podman", ["run", "--rm", "--network", "none", "-v", `${top}:/w`, "-v", `${tests}:/t:ro`, "ftlc-llvm", "bash", "-c", sh], {encoding: "utf8"});
if (r.status !== 0) console.error(r.stderr.slice(0, 2000));

let exact = 0, caught = 0, missed = 0, extra = 0, crashed = 0;
const rows: string[] = [];
for (const t of run) {
  const rc = +readFileSync(join(out, t.name + ".rc"), "utf8");
  const got = new Set<number>(); const msgs: string[] = [];
  for (const l of readFileSync(join(out, t.name + ".json"), "utf8").split("\n")) {
    if (!l.startsWith("{")) continue;
    try {
      const d = JSON.parse(l);
      if (d.severity !== "error" || !d.file || !String(d.file).endsWith(t.name)) continue;
      got.add(d.line); msgs.push(`${d.line}: ${d.message}`);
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
