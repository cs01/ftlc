// Crash fuzzer: mutates the test programs and looks for inputs that kill or hang `ftlc --strict`.
// A crash that also happens without --strict is FTLC's own and is counted apart.
// Usage: bun strict/fuzz.ts [--n 1500] [--seed N]      exits 1 when --strict alone crashes or hangs
import { mkdtempSync, readFileSync, readdirSync, writeFileSync, rmSync, mkdirSync, copyFileSync } from "fs";
import { spawnSync } from "child_process";
import { join, resolve } from "path";
const arg = (n: string, d: number) => { const i = process.argv.indexOf(n); return i < 0 ? d : Number(process.argv[i + 1]); };
const top = resolve(import.meta.dir, ".."), n = arg("--n", 1500), seed = arg("--seed", Date.now() % 1e9);
let x = seed >>> 0 || 1;
const rnd = (k: number) => { x ^= x << 13; x >>>= 0; x ^= x >>> 17; x ^= x << 5; x >>>= 0; return x % k; };
const seeds: [string, string][] = [];
const add = (dir: string, re: RegExp) => { for (const f of readdirSync(dir)) if (re.test(f)) seeds.push([f, readFileSync(join(dir, f), "utf8")]); };
for (const d of ["ann", "null", "bounds", "own", "cxx", "flow"]) add(join(top, "strict/tests", d), /\.(c|cpp)$/);
const clang = join(process.env.SAFE_C_SRC ?? join(process.env.HOME!, "git/safe-c"), "clang/test");
add(join(clang, "Sema"), /^safe-c-.*\.c$/); add(join(clang, "SemaCXX"), /^safe-cxx.*\.cpp$/);
const toks = seeds.map(([, s]) => s.replace(/\/\/[^\n]*/g, "").match(/\s+|\w+|"[^"\n]*"|[^\s\w]/g) ?? []);
const work = join(top, "build/fuzz"); rmSync(work, { recursive: true, force: true }); mkdirSync(work, { recursive: true });
for (let i = 0; i < n; i++) {
  const a = rnd(seeds.length), t = [...toks[a]];
  for (let k = 1 + rnd(4); k--;) {
    const at = rnd(t.length || 1), len = 1 + rnd(12);
    switch (rnd(5)) {
      case 0: t.splice(at, len); break;
      case 1: t.splice(at, 0, ...t.slice(at, at + len)); break;
      case 2: { const b = toks[rnd(toks.length)], p = rnd(b.length || 1); t.splice(at, 0, ...b.slice(p, p + 5 + rnd(60))); break; }
      case 3: { const p = rnd(t.length || 1); [t[at], t[p]] = [t[p], t[at]]; break; }
      default: t.splice(at, 1, ["0", "-1", "*", "&", "(", ")", "{", "}", "[", "_Owned", "_Nullable", "__counted_by", "goto", "&&", "?", "int"][rnd(16)]);
    }
  }
  writeFileSync(join(work, `${i}.${seeds[a][0].endsWith(".c") ? "c" : "cpp"}`), t.join(""));
}
const script = `cd /w/build/fuzz
cp /w/build/ftlc /tmp/ftlc
run() { f=$1; shift; case $f in *.cpp) s=-std=c++20;; *) s=;; esac
  FTLC_NOCACHE=1 timeout 10 /tmp/ftlc $s "$@" -fsyntax-only -I /w/strict/include -include /w/strict/include/safec.h $f > /dev/null 2>&1; echo $?; }
one() { a=$(run $1 --strict); [ $a -le 1 ] && { echo "$1 $a -"; return; }; echo "$1 $a $(run $1)"; }
export -f run one
ls | xargs -P 5 -I{} bash -c 'one {}'`;
const r = spawnSync("podman", ["run", "--rm", "-i", "--network", "none", "-v", `${top}:/w:ro`, "ftlc-llvm", "bash", "-s"], { input: script, encoding: "utf8", maxBuffer: 1 << 26 });
const rows = r.stdout.trim().split("\n").filter(Boolean).map(l => l.split(" "));
const bad = rows.filter(w => Number(w[1]) > 1), ours = bad.filter(w => Number(w[2]) <= 1);
const clean = rows.filter(w => w[1] === "0").length;
console.log(`seed ${seed}: ${rows.length} programs, ${clean} accepted, ${bad.length - ours.length} crash with and without --strict, ${ours.length} with --strict only`);
for (const w of bad) console.log(`  build/fuzz/${w[0]} rc=${w[1]}${Number(w[2]) > 1 ? " (also without --strict)" : ""}`);
if (rows.length !== n) { console.log(`only ${rows.length} of ${n} ran`); process.exit(1); }
process.exit(ours.length ? 1 : 0);
