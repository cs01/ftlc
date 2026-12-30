// Runs many small C programs through Safe C and ftlc --strict and says which each one refuses. Both compilers check
// ownership only in a file with no other error, so programs are packed into files twice: first all of them, then the ones
// with no error so far, whose ownership errors then show. That is two rounds of a few hundred processes instead of
// thousands. A program's functions must not collide with another's: '@' in the text becomes its number.
import { mkdirSync, readdirSync, rmSync, statSync, writeFileSync, existsSync } from "fs";
import { resolve, dirname } from "path";
import { $ } from "bun";

export const top = resolve(dirname(import.meta.path), "..");
// A new directory each run: the podman VM can go on serving the old text of a file the Mac has written again.
const id = Date.now().toString(36);
const work = `${top}/build/lax-c/${id}`;
const home = process.env.HOME;
// 0.5.32 has proven bounds as a mode of the whole file; the older build is what strict/lax-c.sh uses.
export const safecc =
  process.env.SAFECC ?? `/private/tmp/claude-501/s/382439318764/scratchpad/sc/pkg/safe-c-macos-arm64/bin/safecc`;
export const FTLC = process.env.FTLC ?? "ftlc"; // which binary of build/

export type Verdict = { errors: string[] }; // the first is what refused it
export type Mode = "proven" | "runtime";
export type Who = "safec" | "ftlc" | "plain";
const JOBS = 4;

let sdk = "";
async function compile(who: Who, mode: Mode, files: string[]): Promise<string[]> {
  if (who === "safec") {
    sdk ||= (await $`xcrun --show-sdk-path`.text()).trim();
    const out: string[] = new Array(files.length);
    let next = 0;
    await Promise.all(Array.from({ length: JOBS }, async () => {
      for (let i; (i = next++) < files.length;) {
        const p = Bun.spawn([safecc, "-funsigned-char" /* as on Linux arm64 */, `-fsafe-c-bounds=${mode}`, "-fsyntax-only", "-ferror-limit=0", "-w", files[i]], {
          env: { ...process.env, SDKROOT: sdk }, stderr: "pipe", stdout: "ignore", cwd: work });
        out[i] = await new Response(p.stderr).text() + `\nexit ${await p.exited}\n`;
      }
    }));
    return out;
  }
  const flags = who === "plain" ? "-include /w/strict/include/safec.h"
    : `--strict --strict-bounds=${mode} -include /w/strict/include/safec.h`;
  const script = `mkdir -p /tmp/o; cd /w/build/lax-c/${id}\none() { timeout 60 /w/build/${FTLC} ${flags} -w -fsyntax-only -ferror-limit=0 $1 > /tmp/o/$1.out 2>&1; echo "exit $?" >> /tmp/o/$1.out; }\n` +
    `export -f one\nxargs -P ${JOBS} -I{} bash -c 'one {}'\ncd /tmp/o; for f in *.out; do echo "@@@ $f"; cat $f; done\n`;
  // The container's view of a folder made just now may be a moment behind.
  for (let left = 8;; left--) {
    const out = await contained(script, files);
    if (out) return out;
    if (!left) throw new Error(`ftlc did not run on all of ${files[0]} ...`);
    await Bun.sleep(300);
  }
}

async function contained(script: string, files: string[]): Promise<string[] | undefined> {
  const p = Bun.spawn(["podman", "run", "--rm", "-i", "--network", "none", "-v", `${top}:/w`, "-e", "FTLC_NOCACHE=1", "ftlc-llvm",
    "bash", "-c", script], { stdin: new Blob([files.join("\n") + "\n"]), stderr: "inherit", stdout: "pipe" });
  const said = new Map<string, string>();
  for (const part of (await new Response(p.stdout).text()).split(/^@@@ /m)) said.set(part.slice(0, part.indexOf("\n")), part.slice(part.indexOf("\n") + 1));
  const all = files.map((f) => said.get(`${f}.out`));
  return all.every((t) => t && !/no such file|cannot open/i.test(t)) ? (all as string[]) : undefined;
}

let round = 0;
// One round: the programs in packs, and each program's errors. A pack whose compiler did not finish is split.
async function pass(who: Who, mode: Mode, prelude: string, programs: string[], ids: number[], size: number, into: Verdict[], sentinel = false) {
  if (!ids.length) return;
  const packs: { file: string; at: { id: number; from: number; to: number }[] }[] = [];
  const tag = `${who}${round++}`;
  for (let i = 0; i < ids.length; i += size) {
    let text = prelude, line = prelude.split("\n").length;
    const at = [];
    for (const id of ids.slice(i, i + size)) {
      const t = programs[id].replaceAll("@", String(id)).replace(/\n*$/, "\n");
      const n = t.split("\n").length - 1;
      at.push({ id, from: line, to: line + n - 1 });
      text += t, line += n;
    }
    const file = `${tag}_${i}.c`;
    writeFileSync(`${work}/${file}`, sentinel ? text + "int strict_lax_last = strict_lax_end;\n" : text);
    packs.push({ file, at });
  }
  const out = await compile(who, mode, packs.map((p) => p.file));
  const again: number[] = [];
  packs.forEach((p, k) => {
    const code = Number(/exit (\d+)\n*$/.exec(out[k])?.[1] ?? 99);
    // Its own verdict of a file is 0 or 1; a fatal error, a crash or a timeout says nothing of the programs after it.
    // Some of ftlc's errors end the parse without saying so: then the last line's error is missing.
    if (sentinel && p.at.length > 1 && !out[k].includes("strict_lax_end")) { again.push(...p.at.map((a) => a.id)); return; }
    if (code > 1 || /fatal error|PLEASE submit a bug report/.test(out[k])) {
      if (p.at.length === 1) into[p.at[0].id].errors.push(`compiler stopped, exit ${code}: ${(/.*(?:fatal error|rror).*/.exec(out[k]) ?? [""])[0]}`);
      else again.push(...p.at.map((a) => a.id));
      return;
    }
    for (const m of out[k].matchAll(/^(\S+?):(\d+):\d+: error: (.*)$/gm)) {
      const line = Number(m[2]);
      const a = m[1].endsWith(p.file) ? p.at.find((x) => x.from <= line && line <= x.to) : undefined;
      if (m[3].includes("strict_lax_end")) continue;
      if (!a) { console.error(`error outside every program: ${m[0]}`); continue; }
      into[a.id].errors.push(`${line - a.from + 1}: ${m[3]}`);
    }
  });
  if (again.length) await pass(who, mode, prelude, programs, again, Math.max(1, size >> 2), into, sentinel);
}

export async function verdicts(who: Who, mode: Mode, prelude: string, programs: string[], size = 24): Promise<Verdict[]> {
  const into: Verdict[] = programs.map(() => ({ errors: [] }));
  if (!prelude.endsWith("\n")) prelude += "\n";
  prelude = prelude.replace(/\n$/, "") + "\n";
  await pass(who, mode, prelude, programs, programs.map((_, i) => i), size, into, who !== "safec");
  if (who !== "plain") await pass(who, mode, prelude, programs, programs.map((_, i) => i).filter((i) => !into[i].errors.length), size, into);
  return into;
}

export function fresh() {
  mkdirSync(work, { recursive: true });
  // What runs before this one left, but not what one running now still needs.
  for (const d of readdirSync(`${top}/build/lax-c`)) {
    const at = `${top}/build/lax-c/${d}`;
    if (Date.now() - (statSync(at, { throwIfNoEntry: false })?.mtimeMs ?? Date.now()) > 1200e3) rmSync(at, { recursive: true, force: true });
  }
  if (!existsSync(safecc)) { console.error(`no Safe C compiler at ${safecc}`); process.exit(2); }
}
