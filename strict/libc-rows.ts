// Every row of strict_libc.h that allows a call says what each pointer reaches. The C library's own headers say which
// functions take pointers (gcc's -aux-info), and the compiler judges: a call that passes its own parameters on gets the error
// "nothing says how much memory" exactly when a row leaves a pointer out. 'one' object is no answer for a 'void *' or
// 'char *', which has no size of its own, or for a number where a 'size_t' is passed too, except in the rows below.
// Usage: bun strict/libc-rows.ts            (after strict/build.sh)
import { mkdirSync, readFileSync, writeFileSync } from "fs";
import { spawnSync } from "child_process";
const top = `${import.meta.dir}/..`, dir = `${top}/build/libc-rows`;
mkdirSync(dir, { recursive: true });
const headers = "stdio stdlib string strings wchar ctype math time sys/time unistd fcntl poll dirent signal errno locale pthread netdb " +
  "sys/socket sys/select sys/stat sys/wait netinet/in arpa/inet";
const includes = "#define _GNU_SOURCE\n" + headers.split(" ").map(h => `#include <${h}.h>\n`).join("");
// No size of its own, and why that is right.
const unsized = new Map([["free", "takes back memory of any size"], ["realloc", "the same"], ["bsearch", "only the comparison reads the key"],
  ["recvfrom", "a call that gives an address is refused elsewhere"]]);
// Left out of the table's sizes on purpose, as nothing may call it: shows that a row with nothing to say is found.
const control = "mempcpy";

const table = readFileSync(`${top}/src/front/strict_libc.h`, "utf8");
const at = table.indexOf("constexpr Fn functions[]"), rows = new Map<string, string>();
for (const part of table.slice(at, table.indexOf("constexpr const Fn* find(")).split(/\{(?=")/).slice(1)) rows.set(part.match(/^"(\w+)"/)![1], part);
const run = (sh: string) => spawnSync("podman", ["run", "--rm", "--network", "none", "-v", `${top}:/w`, "-w", "/w/build/libc-rows", "-e", "FTLC_NOCACHE=1", "ftlc-llvm", "bash", "-c", sh], { encoding: "utf8", maxBuffer: 1 << 28 }).stdout;
writeFileSync(`${dir}/all.c`, includes);
run("gcc -std=gnu17 -aux-info aux -fsyntax-only all.c");
const params = new Map<string, string[]>();
for (const m of readFileSync(`${dir}/aux`, "utf8").matchAll(/extern .*?\b(\w+) \((.*)\);/g)) {
  let depth = 0, list = [""];
  for (const c of m[2]) {
    depth += c == "(" ? 1 : c == ")" ? -1 : 0;
    if (c == "," && !depth) list.push(""); else list[list.length - 1] += c;
  }
  params.set(m[1], list.map(x => x.trim()).filter(x => x != "void" && x != "..."));
}
let bad = 0, checked = 0;
const fail = (s: string) => { console.log(s); bad = 1; }, calls: string[] = [];
for (const [name, row] of rows) {
  const ps = params.get(name);
  if (!ps || !ps.some(p => p.includes("*")) || /AnyThread/.test(row) || (/Ban::(?!None)/.test(row))) continue;
  // Parameters, as an error about a null would stand in for the one looked for here.
  const named = ps.map((p, i) => p.includes("(*)") ? p.replace("(*)", `(*_Nonnull a${i})`) : p.endsWith("*") || p.endsWith("restrict") ? `${p} _Nonnull a${i}` : `${p} a${i}`);
  calls.push(`#undef ${name}\nvoid call_${name}(${named.join(", ")}) { (void)${name}(${ps.map((_, i) => `a${i}`).join(", ")}); }\n`), checked++;
  for (const [, k] of row.matchAll(/\bone\((\d)\)/g))
    if ((/^(void|char) \*(restrict)?$/.test(ps[+k]) || (/^\w+ \*(restrict)?$/.test(ps[+k]) && ps.includes("size_t"))) && !unsized.has(name)) fail(`${name}: its row says argument ${+k + 1}, a '${ps[+k]}', is one object: say how much memory it is`);
}
writeFileSync(`${dir}/calls.c`, includes + calls.join(""));
const out = run("/w/build/ftlc --strict -w -ferror-limit=0 -fsyntax-only -include /w/strict/include/safec.h calls.c 2>&1");
const silent = new Set([...out.matchAll(/error: nothing says how much memory '(\w+)' reaches through argument/g)].map(m => m[1]));
if (!silent.delete(control)) fail(`${control} has no sizes and was not found: this check sees nothing`);
for (const name of silent) fail(`${name}: its row does not say what a pointer it is given reaches`);
if (checked < 120) fail(`only ${checked} functions checked`);
for (const m of out.matchAll(/calls\.c:\d+:\d+: error: (use of undeclared|expected|too|unknown|cannot convert|incompatible).*/g)) fail(m[0]);
console.log(`libc rows: ${checked} functions with pointers, ${bad ? "FAIL" : "each says what they reach"}`);
process.exit(bad);
