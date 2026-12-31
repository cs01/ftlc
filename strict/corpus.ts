// The comparison of strict/corpus.sh, which has run both compilers and holds the usage.
import { existsSync, readFileSync } from "fs";

const top = `${import.meta.dir}/..`, D = `${top}/build/corpus`, MODES = ["runtime", "proven"] as const;
const showLines = process.argv.includes("--lines");
// 'program verdict reason', the verdict being one of the three below.
const LAX = "only-safe-c", STRICTER = "only-strict", UNCOMPARED = "not-compared", LISTED = [LAX, STRICTER, UNCOMPARED];
const known = new Map<string, string>(), used = new Set<string>();
const baseline = `${top}/strict/baseline/corpus.txt`;
let bad = 0;
const fail = (s: string) => { console.log(s); bad++; };
if (existsSync(baseline)) for (const l of readFileSync(baseline, "utf8").split("\n")) {
  if (!l || l.startsWith("#")) continue;
  const [file, verdict, ...why] = l.split(/\s+/);
  if (!LISTED.includes(verdict) || !why.length) fail(`baseline/corpus.txt: '${l}' is not 'program verdict reason'`);
  known.set(`${file} ${verdict}`, why.join(" "));
}

type Said = { exit: number; errors: { line: number; text: string }[]; missing?: string };
// Errors in the program itself count by line; one in a header still refuses the program.
function said(mode: string, who: string, file: string): Said {
  const out = readFileSync(`${D}/${mode}/${who}/${file.replaceAll("/", "_")}`, "utf8");
  const errors = [];
  for (const m of out.matchAll(/^(.+?):(\d+):\d+: (?:fatal )?error: (.*)$/gm)) errors.push({ line: m[1] === file ? +m[2] : 0, text: m[3] });
  return { exit: +(out.match(/^exit (\d+)$/m)?.[1] ?? -1), errors, missing: out.match(/^.*error: (.*file not found.*)$/m)?.[1] };
}

const files = readFileSync(`${D}/files`, "utf8").trim().split("\n").map(l => l.split(" ")[0]);
const cause = (s: string) => s.replace(/'[^']*'/g, "X").replace(/\d+/g, "N").slice(0, 90);
for (const mode of MODES) {
  const table: Record<string, Record<string, number>> = {}, causes = new Map<string, number>();
  const count = { compared: 0, refused: 0, lines: 0, missed: 0, listed: 0 };
  for (const file of files) {
    const theirs = said(mode, "sc", file), ours = said(mode, "ours", file);
    const row = table[file.split("/")[0]] ??= { "both refuse": 0, "both accept": 0, [LAX]: 0, [STRICTER]: 0, [UNCOMPARED]: 0 };
    // A compiler that crashed or ran out of time gave no verdict, and a header that is not there is an error of the setup.
    const broken = [theirs, ours].find(s => s.exit !== 0 && s.exit !== 1 || s.missing || (s.exit === 1 && !s.errors.length));
    const verdict = broken ? UNCOMPARED : theirs.exit && ours.exit ? "both refuse" : theirs.exit ? LAX : ours.exit ? STRICTER : "both accept";
    row[verdict]++;
    if (LISTED.includes(verdict)) {
      const id = `${file} ${verdict}`;
      if (known.has(id)) { used.add(id); count.listed++; }
      else fail(`${mode} ${id}: ${broken ? broken.missing ?? `exit ${broken.exit}` : (theirs.exit ? theirs : ours).errors[0].text.slice(0, 160)}`);
    }
    if (verdict === UNCOMPARED) continue;
    count.compared++;
    if (theirs.exit) count.refused++;
    const mine = new Set(ours.errors.map(e => e.line)), seen = new Set<number>();
    for (const e of theirs.errors) {
      if (seen.has(e.line)) continue;
      seen.add(e.line); count.lines++;
      if (mine.has(e.line)) continue;
      count.missed++; causes.set(cause(e.text), (causes.get(cause(e.text)) ?? 0) + 1);
      if (showLines) console.log(`${mode} ${file}:${e.line} ${e.text.slice(0, 160)}`);
    }
  }
  console.table(table);
  console.log(`corpus ${mode}: ${count.compared} programs compared, ${count.refused} refused by Safe C, ${count.listed} listed with a reason; ` +
    `${count.missed} of ${count.lines} refused lines not reported by --strict, most often:`);
  for (const [c, n] of [...causes].sort((a, b) => b[1] - a[1]).slice(0, 8)) console.log(`  ${n}  ${c}`);
  if (count.compared < 1900 || count.refused < 800) fail(`corpus ${mode}: too few programs were compared`);
}
for (const id of known.keys()) if (!used.has(id)) fail(`baseline/corpus.txt lists '${id}', which is no longer so`);
console.log(bad ? `corpus: FAIL, ${bad} not listed` : "corpus: pass");
process.exit(bad ? 1 : 0);
