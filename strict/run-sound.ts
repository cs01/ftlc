// Runs programs that --strict accepts, to find what the comparison with Safe C can't: a mistake both compilers make.
// A program is built with 'ftlc --strict', and with GCC's address and undefined-behavior sanitizers, where locals and new
// memory start as zero, as --strict promises. It is a hole when a sanitizer reports a wrong use of memory, when only the
// --strict build crashes, or when the two print different things, as they do after a read of memory that was not zero.
//
// Programs: the functions of strict/gen-c.ts, called with many arguments out of strict/run-sound/world.c, which is held to
// --strict too, and the programs of Safe C's corpora and of strict/tests that have a main.
//
// Usage: strict/run-sound.ts [--n 20000] [--seed 1] [--only gen|corpus|planted] [--keep]
import { mkdirSync, rmSync, readFileSync, writeFileSync, existsSync } from "fs";
import { prelude, generate } from "./gen-c.ts";
import { top } from "./lax-lib.ts";

const arg = (name: string, or: string) => { const i = process.argv.indexOf(`--${name}`); return i < 0 ? or : process.argv[i + 1]; };
const N = Number(arg("n", "20000")), SEED = Number(arg("seed", "1")), ONLY = arg("only", "");
const JOBS = 4, PACK = 40, CALLS = 60;
const id = Date.now().toString(36), work = `${top}/build/run-sound/${id}`;
mkdirSync(work, { recursive: true });

// ---- In the container

async function contained(script: string, input: string): Promise<string> {
  const s = process.env.SAFE_C_SRC;
  const p = Bun.spawn(["podman", "run", "--rm", "-i", "--network", "none", "-v", `${top}:/w`, ...(s ? ["-v", `${s}:/s:ro`] : []), "-e", "FTLC_NOCACHE=1", "ftlc-llvm", "bash", "-c",
    `cd /w/build/run-sound/${id}\n${script}\nexport -f one build; xargs -P ${JOBS} -L 1 bash -c 'one "$@"' _`], { stdin: new Blob([input]), stderr: "inherit", stdout: "pipe" });
  const out = await new Response(p.stdout).text();
  if (await p.exited > 1 && p.exitCode !== 123) throw new Error(`the container ended with ${p.exitCode}`);
  return out;
}

// build BUILD OUT FLAGS... FILE. Signed overflow wraps, as it does for --strict.
const build = `
build() {
  local how=$1 out=$2; shift 2
  local san="-w -g -O1 -fwrapv -fpermissive -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize=vptr -fno-builtin-malloc -fno-builtin-realloc -Wl,--wrap=malloc,--wrap=realloc -I /w/strict/include"
  case $how in
    strict) timeout 60 /w/build/ftlc --strict -O2 -w -I /w/strict/include "$@" -o $out -pthread -lm ;;
    off) timeout 60 /w/build/ftlc -I /w/strict/include -O2 -w "$@" -o $out -pthread -lm ;;
    zero) gcc $san -ftrivial-auto-var-init=zero "$@" /tmp/heap.o -o $out -pthread -lm ;;
    # What a local holds that nobody set is 0 with --strict, so only a program built without it can depend on that.
    pattern) gcc $san -ftrivial-auto-var-init=$([ $OFF ] && echo pattern || echo zero) "$@" /tmp/heap.o -o $out -pthread -lm ;;
  esac
}
run() {
  local fill=0; [[ $1 = *pattern ]] && fill=190
  ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=1:max_malloc_fill_size=1000000:malloc_fill_byte=$fill:abort_on_error=0 \\
    UBSAN_OPTIONS=print_stacktrace=0 timeout $T "$1" < /dev/null
}
export -f run
gcc -O1 -w -c /w/strict/run-sound/heap.c -o /tmp/heap.o
`;

type Run = { status: string; output: string; report: string };
// What a report is about: memory used wrongly, or only a result C doesn't define.
const reports = (err: string) => [...err.matchAll(/^.*(?:ERROR: AddressSanitizer: |runtime error: ).*$/gm)].map((m) => m[0]);
const arithmetic = (r: string) => /shift exponent|left shift|division by zero|cannot be represented|outside the range of representable/.test(r);

type Program = { name: string; text: string; runs: Record<string, Run> };
let holes = 0;
function judge(ps: Program[], what: string) {
  const count: Record<string, number> = {};
  const found = new Map<string, Program[]>();
  for (const p of ps) {
    const { strict, zero, pattern } = p.runs, all = [...reports(zero.report), ...reports(pattern.report)];
    const memory = all.find((r) => !arithmetic(r));
    const stopped = [strict, zero, pattern].some((r) => /exit 124|signal 14/.test(r.status));
    let is = "ran well";
    if (/signal 5|exit 133/.test(strict.status)) is = memory ? "--strict stopped it first" : "--strict stopped it, where GCC says nothing";
    else if (memory) is = "HOLE: " + memory.replace(/^.*?(runtime error|AddressSanitizer): /, "").replace(/0x[0-9a-f]+|\d+/g, "N").slice(0, 70);
    else if (stopped) is = "ran out of time";
    else if (all.length) is = "arithmetic: " + all[0].replace(/^.*?runtime error: /, "").replace(/-?\d+/g, "N").slice(0, 50);
    else if (zero.output !== pattern.output) is = "HOLE: the result depends on memory nobody set";
    else if (/signal (4|6|7|8|11)\b|exit (132|134|135|136|139)\b/.test(strict.status) && strict.status !== zero.status) is = "HOLE: only the --strict build crashes";
    else if (strict.output !== zero.output) is = "HOLE: the --strict build has another result";
    count[is] = (count[is] ?? 0) + 1;
    if (is !== "ran well") found.set(is, [...(found.get(is) ?? []), p]);
  }
  console.log(`${what}: ${ps.length} accepted programs run`);
  for (const [is, n] of Object.entries(count).sort((a, b) => b[1] - a[1])) console.log(`  ${String(n).padStart(6)}  ${is}`);
  for (const [is, at] of found) {
    if (is.startsWith("HOLE")) holes += at.length;
    if (is.startsWith("arithmetic") || is === "ran out of time" || is === "--strict stopped it first") continue;
    for (const p of at.sort((a, b) => a.text.length - b.text.length).slice(0, 3)) {
      const r = [...reports(p.runs.zero.report), ...reports(p.runs.pattern.report)][0] ?? `${p.runs.strict.status} / ${p.runs.zero.status} / ${p.runs.pattern.status}`;
      console.log(`--- ${is}\n${p.name}: ${r.slice(0, 200)}\n${p.text.split("\n").length > 40 ? "" : p.text}`);
    }
  }
}

// ---- Generated programs

// Each parameter the generator writes, and what world.c has to give it. The rest is an array with its count.
const given: Record<string, string> = {
  "int k": "rs_int()", "int c": "rs_int()", "unsigned u": "(unsigned)rs_int()", "int *_Nullable p": "rs_any(3) ? &cell : 0", "int *w": "&rs_arr.n", "int *r": "&rs_cell[0]",
  "const char *s": `rs_any(2) ? "" : rs_any(2) ? "c" : " x acb"`, "struct arr *a": "&rs_arr", "struct bits *b": "&rs_bits", "struct node *t": "&t",
  "struct node *_Nullable m": "rs_any(3) ? &t : 0", "struct vec *x": "&x", "struct view y": "rs_any(2) ? (struct view){.p = rs_view, .len = 5} : (struct view){.p = rs_view, .len = 1}",
  "char *_Owned _Nullable o": "make(rs_any(3))", "char *_Owned _Nullable *z": "&z", "struct pair *g": "&g",
};
function caller(text: string, id: number): string {
  const ps = /int f@\((.*)\) \{/.exec(text)![1].split(", ");
  const unsafe = text.startsWith("__unsafe") ? "__unsafe " : "";
  const body: string[] = [], counted = ps.findIndex((p) => p.includes("__counted_by"));
  const args = ps.map((p) => given[p] ?? "");
  // The things of its own that a program changes, made before a call and ended after it.
  const own = [["struct node", "struct node t = {0}; rs_node_new(&t);", "struct node *_Owned _Nullable n = _Take(t.next); if (n) eat_node(n); free(_Take(t.name));"], ["struct vec", "struct vec x = {0}; rs_vec_new(&x);", "free(_Take(x.data));"],
    ["char *_Owned _Nullable *z", "char *_Owned _Nullable z = make(rs_any(3));", "free(z);"], ["struct pair", "struct pair g = {get(), get()};", ""], ["int *_Nullable p", "int cell = rs_int();", ""]].filter(([of]) => ps.some((p) => p.startsWith(of)));
  const call = () => `${unsafe}{ ${own.map((o) => o[1]).join(" ")} rs_note(f${id}(${args.join(", ")})); ${own.map((o) => o[2]).join(" ")} }`;
  if (counted < 0) body.push(call());
  else for (const n of [1, 3, 8]) { // the exact size, so that one element too far is outside
    args[counted] = "d", args[counted + 1] = String(n);
    body.push(`{ int *_Owned _Nullable __counted_by(${n}) d = calloc(${n}, sizeof(int)); if (d) ${call()} free(d); }`);
  }
  return `static void rs_${id}(void) { for (unsigned i = 0; i < ${CALLS}; i++) { rs_reset(i + ${id}); ${body.join(" ")} } }\n`;
}

async function generated() {
  const world = prelude + readFileSync(`${top}/strict/run-sound/world.c`, "utf8");
  const programs = generate(SEED, N), accepted: number[] = [];
  // A function only counts with its caller. A file is built from the ones --strict accepts, which takes three looks: its
  // ownership errors show when it has no others, and a pack is only used when --strict accepts all of it.
  // What __unsafe does is on the program.
  let left = programs.map((_, i) => i).filter((i) => !programs[i].includes("__unsafe"));
  const source = (ids: number[]) => {
    let text = world;
    const at: { id: number; to: number }[] = [];
    for (const i of ids) {
      text += programs[i].replaceAll("@", String(i)) + caller(programs[i], i);
      at.push({ id: i, to: text.split("\n").length - 1 });
    }
    return { at, text: text + `void (*const rs_programs[])(void) = {${ids.map((i) => `rs_${i}`).join(", ")}};\nconst int rs_numbers[] = {${ids.join(", ")}}, rs_count = ${ids.length};\n#include <rs_runner.h>\n` };
  };
  const check = `mkdir /tmp/sys; cp /w/strict/run-sound/runner.c /tmp/sys/rs_runner.h
one() { echo "$(timeout 60 /w/build/ftlc --strict -w -fsyntax-only -ferror-limit=0 -include /w/strict/include/safec.h -isystem /tmp/sys $1 2>&1 | grep -E ': error: ' | sed "s/^/$1 /"; echo "$1 done")"; }; build() { :; }`;
  const outside = new Set<string>();
  for (let round = 0; round < 4; round++) {
    const packs = [];
    for (let i = 0; i < left.length; i += PACK) {
      const name = `c${round}_${i}.c`, s = source(left.slice(i, i + PACK));
      writeFileSync(`${work}/${name}`, s.text);
      packs.push({ name, ...s });
    }
    const said = (await contained(check, packs.map((p) => p.name).join("\n") + "\n")).split("\n"), bad = new Set<number>();
    const start = world.split("\n").length;
    const by = new Map<string, string[]>();
    for (const l of said) by.set(l.split(" ")[0], [...(by.get(l.split(" ")[0]) ?? []), l]);
    for (const p of packs) for (const l of by.get(p.name) ?? [`${p.name} :0:0: error: no answer`]) {
      const line = Number(/:(\d+):\d+: error/.exec(l)?.[1] ?? -1);
      if (line < 0) continue;
      const a = line >= start ? p.at.find((x) => line <= x.to) : undefined;
      if (a) bad.add(a.id); else outside.add(l.replace(/^\S+ \S+?:/, "line ").slice(0, 200));
    }
    left = left.filter((i) => !bad.has(i));
    if (!bad.size) break;
  }
  for (const l of outside) console.log(`the harness is refused: ${l}`), holes++;
  if (outside.size) return;
  const packs: { name: string; ids: number[] }[] = [];
  for (let i = 0; i < left.length; i += PACK) {
    const name = `r${i}`, ids = left.slice(i, i + PACK);
    writeFileSync(`${work}/${name}.c`, source(ids).text);
    packs.push({ name, ids });
  }
  const script = `${build}
mkdir /tmp/sys; cp /w/strict/run-sound/runner.c /tmp/sys/rs_runner.h
one() { for how in strict zero pattern; do
  build $how /tmp/$1.$how -isystem /tmp/sys -include safec.h $1.c > $1.$how.build 2>&1 || echo "$1 $how: $(tail -3 $1.$how.build)"
  T=300 run /tmp/$1.$how > $1.$how.out 2> $1.$how.err; rm -f /tmp/$1.$how; done; }`;
  const failed = await contained(script, packs.map((p) => p.name).join("\n") + "\n");
  if (failed.trim()) console.log(`not built:\n${failed.slice(0, 1500)}`), holes++;
  const all: Program[] = [];
  for (const p of packs) {
    const of = ["strict", "zero", "pattern"].map((how) => {
      const status = new Map(readFileSync(`${work}/${p.name}.${how}.out`, "utf8").split("\n").map((l) => [l.split(" ")[0], l.split(" ")]));
      const report = new Map(readFileSync(`${work}/${p.name}.${how}.err`, "utf8").split(/^@@@ /m).map((t) => [t.split("\n")[0], t]));
      return (i: number): Run => ({ status: status.get(String(i))?.slice(1, 3).join(" ") ?? "did not run", output: status.get(String(i))?.[3] ?? "", report: report.get(String(i)) ?? "" });
    });
    for (const i of p.ids) all.push({ name: `program ${i} of seed ${SEED}`, text: programs[i], runs: { strict: of[0](i), zero: of[1](i), pattern: of[2](i) } });
  }
  const lost = all.filter((p) => Object.values(p.runs).some((r) => r.status === "did not run")).length;
  if (lost) console.log(`${lost} programs did not run`), holes++;
  judge(all, `generated, seed ${SEED}, ${N} programs`);
}

// ---- Whole programs

type Source = { file: string; flags: string }; // as the container sees them
async function whole(what: string, sources: Source[], how: "strict" | "off"): Promise<Program[]> {
  const script = `${build}
one() { local k=$1 how=$2 OFF=; shift 2; [ $how = off ] && OFF=1
  build $how /tmp/$k.strict "$@" > $k.strict.build 2>&1 || { echo "$k refused"; return; }
  for b in zero pattern; do build $b /tmp/$k.$b "$@" > $k.$b.build 2>&1 || { echo "$k gcc"; return; }; done
  for r in strict zero pattern zero.again; do
    T=10 run /tmp/$k.\${r%.again} > $k.$r.out 2> $k.$r.err; echo "exit $?" > $k.$r.status; done
  rm -f /tmp/$k.strict /tmp/$k.zero /tmp/$k.pattern; echo "$k ran"; }`;
  const said = await contained(script, sources.map((s, i) => `w${i} ${how} ${s.flags} ${s.file}`).join("\n") + "\n");
  const ended = new Map(said.trim().split("\n").map((l) => l.split(" ") as [string, string]));
  const n = (e: string) => sources.filter((_, i) => ended.get(`w${i}`) === e).length;
  console.log(`${what}: ${sources.length} programs with a main, ${n("refused")} refused, ${n("gcc")} that GCC doesn't build`);
  if (n("ran") + n("refused") + n("gcc") !== sources.length) console.log("some gave no answer"), holes++;
  return sources.flatMap((s, i) => {
    if (ended.get(`w${i}`) !== "ran") return [];
    const read = (r: string): Run => ({ status: readFileSync(`${work}/w${i}.${r}.status`, "utf8").trim(), output: readFileSync(`${work}/w${i}.${r}.out`, "latin1"), report: readFileSync(`${work}/w${i}.${r}.err`, "latin1") });
    const runs = { strict: read("strict"), zero: read("zero"), pattern: read("pattern") };
    // An output that changes from run to run of one build is about a clock, an address or a thread, not about memory.
    if (runs.zero.output !== read("zero.again").output) for (const r of Object.values(runs)) r.output = "";
    return [{ name: s.file, text: "", runs }];
  });
}
const mains = (dir: string) => [...new Bun.Glob("**/*.c").scanSync(dir)].sort().filter((f) => /^(static |extern )*(int|void)\s+main\s*\(/m.test(readFileSync(`${dir}/${f}`, "latin1")));

async function corpus() {
  const s = process.env.SAFE_C_SRC;
  if (!s) console.log("no SAFE_C_SRC: Safe C's corpora are left out"), holes++;
  // strict/corpus.sh gives each program's flags; its list names them by their place in clang/utils/safe-c.
  const at = "clang/utils/safe-c", list = `${top}/build/corpus/files`;
  if (!existsSync(list)) throw new Error("run strict/corpus.sh first: it lists the programs and their flags");
  const flags = new Map(readFileSync(list, "utf8").trim().split("\n").map((l) => [l.split(" ")[0], l.split(" ").slice(1).join(" ")]));
  const theirs = s ? mains(`${s}/${at}`).filter((f) => flags.has(f)).map((f) => ({ file: `/s/${at}/${f}`, flags: flags.get(f)!.replace(/-I (?!\/)/g, `-I /s/${at}/`) + " -I /w/build/corpus/std" })) : [];
  judge(await whole("Safe C's corpora", theirs, "strict"), "Safe C's corpora");
  judge(await whole("strict/tests", mains(`${top}/strict/tests`).map((f) => ({ file: `/w/strict/tests/${f}`, flags: "-include safec.h" })), "strict"), "strict/tests");
}

// Each planted program has one known mistake and is built with --strict off. All have to be found, or this finds nothing.
async function planted() {
  const files = [...new Bun.Glob("*.c").scanSync(`${top}/strict/run-sound/planted`)].sort();
  const before = holes;
  judge(await whole("planted", files.map((f) => ({ file: `/w/strict/run-sound/planted/${f}`, flags: "-include safec.h" })), "off"), "planted");
  const found = holes - before;
  holes = before + (found === files.length && files.length >= 3 ? 0 : 1);
  console.log(`planted: ${found} of ${files.length} mistakes found`);
}

if (!ONLY || ONLY === "planted") await planted();
if (!ONLY || ONLY === "gen") await generated();
if (!ONLY || ONLY === "corpus") await corpus();
if (!process.argv.includes("--keep")) rmSync(work, { recursive: true, force: true });
console.log(holes ? `run-sound: FAIL, ${holes}` : "run-sound: pass");
process.exit(holes ? 1 : 0);
