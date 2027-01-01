// The projects of strict/ports.sh, and its comparison. 'list' prints one 'project|flags|file|key' per file, the key
// naming Safe C's answer: it changes with the compiler, the flags and every source file of the project's directories.
import { existsSync, readFileSync, readdirSync, statSync } from "fs";

const PROJECTS: [string, string, string[]][] = [
  ["lz4-safe-c", "-Ilib", ["lib/lz4.c", "lib/lz4hc.c", "lib/lz4frame.c", "lib/xxhash.c"]],
  ["littlefs-safe-c", "-std=c99 -I.", ["lfs.c", "lfs_util.c"]],
  ["md4c-safe", "-Isrc", ["src/md4c.c", "src/md4c-html.c", "src/entity.c"]],
  ["ref/libhydrogen2", "-I.", ["hydrogen.c"]],
  // Its command line only, at the draft of its port (a checkout of its pull request 1916). It includes its types file itself, except under FTLC.
  ["ref/manyan-safe-c", "-std=c11 -I. -include manyan-libc.h", ["manyan-cli.c"]],
  ["zstd-safe-c", "-Ilib -Ilib/common", [
    "lib/common/entropy_common.c", "lib/common/fse_decompress.c", "lib/common/pool.c", "lib/compress/huf_compress.c",
    "lib/compress/zstd_compress.c", "lib/decompress/huf_decompress.c", "lib/decompress/zstd_decompress.c",
    "lib/decompress/zstd_decompress_block.c"]],
];
const top = `${import.meta.dir}/..`, D = `${top}/build/ports`, HOME = process.env.PORTS!;
const present = PROJECTS.filter(([p]) => existsSync(`${HOME}/${p}`));
let bad = 0;
const fail = (s: string) => { console.log(s); bad++; };

if (process.argv[2] === "list") {
  const cc = process.env.CC!, version = Bun.spawnSync([cc, "--version"]).stdout.toString();
  for (const [project, flags, files] of present) {
    for (const f of files) if (!existsSync(`${HOME}/${project}/${f}`)) { console.error(`ports: ${project} has no ${f}`); process.exit(1); }
    const sources = new Bun.CryptoHasher("sha256").update(version + statSync(cc).size + statSync(cc).mtimeMs + flags);
    const walk = (dir: string, deep: boolean) => {
      for (const e of readdirSync(dir, { withFileTypes: true }).sort((a, b) => (a.name < b.name ? -1 : 1)))
        if (e.isDirectory()) { if (deep) walk(`${dir}/${e.name}`, true); }
        else if (/\.[ch]$/.test(e.name)) sources.update(e.name).update(readFileSync(`${dir}/${e.name}`));
    };
    // A project's own sources are at its top, or under one of these.
    walk(`${HOME}/${project}`, false);
    for (const d of ["lib", "src", "impl"]) if (existsSync(`${HOME}/${project}/${d}`)) walk(`${HOME}/${project}/${d}`, true);
    const hash = sources.digest("hex").slice(0, 12);
    for (const f of files) console.log(`${project}|${flags}|${f}|${`${project}/${f}`.replaceAll("/", "_")}.${hash}`);
  }
  process.exit(0);
}

const showLines = process.argv.includes("--lines");
// 'project/file:line only-strict|only-safe-c reason'
const LAX = "only-safe-c", STRICTER = "only-strict";
const known = new Map<string, string>(), used = new Set<string>();
for (const l of readFileSync(`${top}/strict/baseline/ports.txt`, "utf8").split("\n")) {
  if (!l || l.startsWith("#")) continue;
  const [at, side, ...why] = l.split(/\s+/);
  if (![LAX, STRICTER].includes(side) || !why.length) fail(`baseline/ports.txt: '${l}' is not 'project/file:line side reason'`);
  known.set(`${at} ${side}`, why.join(" "));
}

// The refused lines of the project's own files, headers too: 'file:line', with the first message there.
function said(who: string, key: string) {
  const out = readFileSync(`${D}/${who}/${key}`, "utf8"), lines = new Map<string, string>();
  for (const m of out.matchAll(/^(.+?):(\d+):\d+: (?:fatal )?error: (.*)$/gm)) {
    const at = `${m[1].replace(/^\.\//, "")}:${m[2]}`;
    if (!lines.has(at)) lines.set(at, m[3]);
  }
  return { exit: +(out.match(/^exit (\d+)$/m)?.[1] ?? -1), lines, stopped: out.match(/^.*fatal error: .*$/m)?.[0] };
}

const cause = (s: string) => s.replace(/'[^']*'/g, "X").replace(/\d+/g, "N").slice(0, 100);
const table: Record<string, Record<string, number>> = {}, causes = new Map<string, number>(), counted = new Set<string>();
for (const l of readFileSync(`${D}/files`, "utf8").trim().split("\n")) {
  const [project, , file, key] = l.split("|"), theirs = said("sc", key), ours = said("ours", key);
  for (const [who, s] of [["Safe C", theirs], ["--strict", ours]] as const)
    if ((s.exit !== 0 && s.exit !== 1) || s.stopped || (s.exit === 1 && !s.lines.size)) fail(`${project}/${file}: ${who} gave no verdict: ${s.stopped ?? `exit ${s.exit}`}`);
  const row = table[`${project}/${file}`] = { "Safe C": theirs.lines.size, "--strict": ours.lines.size, both: 0, [STRICTER]: 0, [LAX]: 0, listed: 0 };
  for (const at of new Set([...theirs.lines.keys(), ...ours.lines.keys()])) {
    if (theirs.lines.has(at) && ours.lines.has(at)) { row.both++; continue; }
    const side = ours.lines.has(at) ? STRICTER : LAX, id = `${project}/${at} ${side}`, text = (ours.lines.get(at) ?? theirs.lines.get(at))!;
    if (known.has(id)) { used.add(id); row.listed++; if (showLines) console.log(`listed ${id}: ${known.get(id)}`); continue; }
    row[side]++;
    if (counted.has(id)) continue; // a header's line, seen from another file
    counted.add(id);
    fail(`${id}: ${text.slice(0, 200)}`);
    causes.set(`${side} ${cause(text)}`, (causes.get(`${side} ${cause(text)}`) ?? 0) + 1);
  }
}
console.table(table);
for (const [c, n] of [...causes].sort((a, b) => b[1] - a[1]).slice(0, 25)) console.log(`  ${n}  ${c}`);
const skipped = PROJECTS.filter(p => !present.includes(p)).map(([p]) => p);
if (skipped.length) console.log(`ports: skipped, not on this machine: ${skipped.join(", ")}`);
// An entry of a skipped project says nothing about it.
for (const id of known.keys()) if (!used.has(id) && present.some(([p]) => id.startsWith(`${p}/`))) fail(`baseline/ports.txt lists '${id}', which is no longer so`);
if (!present.length) fail("ports: no project to compare");
console.log(bad ? `ports: FAIL, ${bad} not listed` : `ports: pass, ${Object.keys(table).length} files, ${used.size} lines listed with a reason`);
process.exit(bad ? 1 : 0);
