// Counts the quoted names of the C++ library in the rule code of --strict. They belong in the table of strict_cxx_lib.cpp.
// It may not grow: a new name goes into the table, as a row that says what the call or class does.
// Usage: bun strict/count-names.ts [--list]
import { readFileSync } from "fs";
const list = process.argv.includes("--list"), lib = readFileSync("src/front/strict_cxx_lib.cpp", "utf8");
const known = new Set(lib.match(/[\w]+/g));
let all = 0;
for (const f of ["rules.cpp", "flow.cpp", "builtin.h", "proven.h", "class.cpp", "arena.cpp"]) {
  let n = 0;
  const text = readFileSync(`src/front/strict_cxx_${f}`, "utf8").replace(/\/\/.*/g, "");
  for (const [, s] of text.matchAll(/"((?:[^"\\]|\\.)*)"/g)) {
    // A message has spaces; so has 'operator bool'.
    if (!/^(std::[\w:]*|operator.*|[A-Za-z]\w*|_[a-z]\w*|__(ranges|ctor|ftl)_\w*)$/.test(s) || /^operator$/.test(s)) continue;
    const word = s.replace(/^std::/, "");
    if (!s.startsWith("std::") && !s.startsWith("operator") && !s.startsWith("__") && !known.has(word) && !/_(iter|view|resource)$|iter/.test(s)) { if (list) console.log(`  not counted, ${f}: ${s}`); continue; }
    if (list) console.log(`${f}: ${s}`);
    n++;
  }
  console.log(`${f}: ${n}`), all += n;
}
const most = 63;
console.log(`library names in rule code: ${all}, at most ${most}`);
process.exit(all > most || !known.has("vector") ? 1 : 0);
