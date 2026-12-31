// Compares what --strict's table says of the standard library's classes (src/front/strict_cxx_lib.cpp) with the API notes
// Safe C++ loads (safecxx-std.apinotes), so that the two cannot drift apart unseen. Every difference has a line with its
// reason in strict/lib-notes.txt; a difference with no line, and a line with no difference, is an error.
// Usage: SAFE_C_SRC=... bun strict/lib-notes.ts [--list]     (--list: print the differences as lines for that file)
import { readFileSync } from "fs";
import { join } from "path";

const top = join(import.meta.dir, ".."), src = process.env.SAFE_C_SRC;
if (!src) { console.error("set SAFE_C_SRC to a checkout of Safe C"); process.exit(2); }
type Facts = Map<string, string>; // "class member" or "class" -> what it says

const ours: Facts = new Map();
const text = readFileSync(join(top, "src/front/strict_cxx_lib.cpp"), "utf8");
const effects: Record<string, string> = { r: "reads", k: "keeps-elements", i: "invalidates", a: "allowed", b: "banned" };
const kinds: Record<string, string> = { o: "owner", n: "holds a borrow", v: "view", w: "immutable_view", "?": "not said" };
for (const line of text.match(/cxx_lib_table = R"\(([^]*?)\)"/)![1].trim().split("\n")) {
  const [name, kind, ...groups] = line.split(" ");
  ours.set(name, kinds[kind] ?? `kind ${kind}`);
  for (const g of groups) for (const m of g.slice(2).split(",")) ours.set(`${name} ${m}`, effects[g[0]] ?? `effect ${g[0]}`);
}
// A listed class with no line of its own owns what it holds.
for (const name of text.match(/cxx_lib_types = R"\(([^]*?)\)"/)![1].trim().split(/\s+/)) if (!name.endsWith("?") && !ours.has(name)) ours.set(name, kinds.o);

// Which threads may have one is a trait there.
const threads: Record<string, string> = { OneThread: "one_thread", Shared: "shared_owner", Weak: "shared_owner", Atomic: "shareable", Movable: "movable" };
for (const [, is, names] of text.matchAll(/\{CxxIs::(\w+), "([^"]*)"\}/g)) if (threads[is]) for (const n of names.split(" ")) ours.set(`${n.replace(/.*::/, "")} ThreadAccess`, threads[is]);

// The notes are YAML with one item to a line; an item is '- Name: x' and lines below it, or '- {Name: x, Key: value}'.
const theirs: Facts = new Map();
const open: { indent: number; name: string; keys: Map<string, string> }[] = [];
let sections: { indent: number; key: string }[] = [], lines = 0;
const items: { path: string[]; section: string; keys: Map<string, string> }[] = [];
for (const raw of readFileSync(join(src, "clang/lib/Headers/safecxx-std.apinotes"), "utf8").split("\n")) {
  const line = raw.replace(/(^|\s)#.*/, "");
  if (!line.trim()) continue;
  ++lines;
  const indent = line.search(/\S/), item = /^\s*- /.test(line), body = line.trim().replace(/^- /, ""), at = item ? indent + 2 : indent;
  sections = sections.filter((s) => s.indent < indent || (s.indent === indent && item));
  while (open.length && open[open.length - 1].indent > at - (item ? 1 : 0)) open.pop();
  const pairs = body.startsWith("{") ? [...body.matchAll(/([A-Za-z]+): *('[^']*'|"[^"]*"|[^,}]+)/g)].map((m) => [m[1], m[2]]) : [[body.slice(0, body.indexOf(":")), body.slice(body.indexOf(":") + 1)]];
  const clean = pairs.map(([k, v]) => [k.trim(), v.trim().replace(/^(['"])(.*)\1$/, "$2")] as const);
  if (item) {
    const keys = new Map(clean.filter(([, v]) => v));
    const it = { path: [...open.map((o) => o.name), keys.get("Name") ?? "?"], section: sections.at(-1)?.key ?? "", keys };
    items.push(it), open.push({ indent: at, name: it.path.at(-1)!, keys });
  } else if (clean[0][1] && open.length) open[open.length - 1].keys.set(...clean[0]);
  if (!clean[0][1] && !body.startsWith("{")) sections.push({ indent: at, key: clean[0][0] });
}
const picked = new Map<string, string[]>(); // members with a note for one overload only
for (const { path, section, keys } of items) {
  // Our table names a class without its namespace or outer class.
  const cls = (section === "Methods" ? path.at(-2) : path.at(-1))!;
  if (section === "Tags") {
    const kind = keys.get("SafeCXXKind"), owns = keys.get("SafeCXXOwns");
    theirs.set(cls, kind ?? (owns === "true" ? "owner" : owns === "false" ? "holds a borrow" : "not said"));
    for (const k of keys.keys()) if (!["Name", "SafeCXXKind", "SafeCXXOwns"].includes(k)) theirs.set(`${cls} ${k}`, keys.get(k)!);
  } else if (section === "Methods") {
    const name = `${cls} ${path.at(-1)}`, says = keys.get("SafeCXXMember") === "banned" ? "banned" : keys.get("SafeCXXEffect") ?? keys.get("SafeCXXMember") ?? "not said";
    picked.set(name, [...(picked.get(name) ?? []), says]);
  }
}
for (const [name, says] of picked) theirs.set(name, [...new Set(says)].join(" or "));
if (ours.size < 500 || theirs.size < 500) { console.error(`lib-notes: only ${ours.size} facts of ours and ${theirs.size} of Safe C++'s were read`); process.exit(1); }

const differ = new Map<string, string>();
for (const name of new Set([...ours.keys(), ...theirs.keys()])) {
  const a = ours.get(name) ?? "nothing", b = theirs.get(name) ?? "nothing";
  if (a !== b) differ.set(name, `${a}\t${b}`);
}
if (process.argv.includes("--list")) { for (const [n, d] of differ) console.log(`${n}\t${d}`); process.exit(0); }
const listed = new Map<string, string>();
let bad = 0;
for (const l of readFileSync(join(top, "strict/lib-notes.txt"), "utf8").split("\n")) {
  if (!l || l.startsWith("#")) continue;
  const [name, a, b, why] = l.split("\t");
  if (!why) console.log(`strict/lib-notes.txt: no reason: ${l}`), ++bad;
  listed.set(name, `${a}\t${b}`);
}
for (const [n, d] of differ) if (listed.get(n) !== d) console.log(`differs: ${n}: --strict says ${d.replace("\t", ", Safe C++ ")}`), ++bad;
for (const n of listed.keys()) if (!differ.has(n)) console.log(`strict/lib-notes.txt: no longer differs: ${n}`), ++bad;
console.log(`lib-notes: ${ours.size} facts of ours, ${theirs.size} of Safe C++'s, ${differ.size} differ, ${bad} not listed`);
process.exit(bad ? 1 : 0);
