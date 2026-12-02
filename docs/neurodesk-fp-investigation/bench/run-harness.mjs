// node run-harness.mjs <zig-out prefix> <elf> [args...]: run a static A64 ELF on kwemu's wasm64 harness with the JIT host.
import { readFile } from "node:fs/promises";
import { join } from "node:path";
import { createJitHost } from "/home/ubuntu/work/scratch-large/unkernel-src/test/kwemu-jit-host.mjs";
const [prefix, elf, ...rest] = process.argv.slice(2);
const mod = await WebAssembly.compile(await readFile(join(prefix, "bin", "kwemu-harness-jit.wasm")));
const jit = createJitHost({ available: process.env.NOJIT !== "1" });
let mem, out = "", err = "";
const dec = new TextDecoder();
const inst = await WebAssembly.instantiate(mod, {
  env: { host_write: (fd, p, n) => { const s = dec.decode(new Uint8Array(mem.buffer, Number(p), Number(n))); if (fd === 2) err += s; else out += s; },
         host_now_ns: () => Number(process.hrtime.bigint()) },
  unkernel: jit.imports,
});
const ex = inst.exports; mem = ex.memory; jit.attach(ex);
const image = await readFile(elf);
const args = new TextEncoder().encode([elf, ...rest].join("\0") + "\0");
const ptr = Number(ex.kwh_buf(BigInt(image.length + args.length)));
new Uint8Array(mem.buffer, ptr, image.length).set(image);
new Uint8Array(mem.buffer, ptr + image.length, args.length).set(args);
const t0 = performance.now();
const status = ex.kwh_run(BigInt(image.length), BigInt(args.length), 1);
const ms = performance.now() - t0;
console.log(`${prefix.split("/").pop()} ${rest.join(" ") || "-"} status=${status} ${(ms / 1000).toFixed(2)} s  ${out.trim()}`);
console.log(err.trim().split("\n").filter(l => /kwemu-jit|kwemu-gen|kwemu-ax|kwemu-hb|MIPS|insns/.test(l)).join("\n"));
console.log(`jit host: ${jit.stats.compiles} compiles, ${(Number(jit.stats.compileNs) / 1e6).toFixed(0)} ms`);
