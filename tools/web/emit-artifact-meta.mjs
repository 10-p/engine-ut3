#!/usr/bin/env node
// Writes <out>/meta.json beside the page build's SDLLaunch.{js,wasm,data}: what the front end that hosts the
// engine reads to check an artifact (target, glue ABI version, loader style, checksums). Run by the link step of
// the page target (Source/Launch/CMakeLists.txt). Node's standard library only.
//
//   node tools/web/emit-artifact-meta.mjs --out=<dir> --abi=<UE_ABI_VERSION> --emcc=<version> --flags=<a b c>
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync, existsSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const args = Object.fromEntries(
  process.argv.slice(2).map((a) => { const i = a.indexOf('='); return [a.slice(2, i), a.slice(i + 1)]; })
);
const dir = args.out;
const here = dirname(fileURLToPath(import.meta.url));
const gitSha = (() => {
  try {
    return execFileSync('git', ['-C', here, 'rev-parse', '--short', 'HEAD'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
  } catch { return 'unknown'; }
})();
const sha = (f) => existsSync(join(dir, f))
  ? 'sha256-' + createHash('sha256').update(readFileSync(join(dir, f))).digest('hex')
  : null;
const checksums = { wasm: sha('SDLLaunch.wasm'), js: sha('SDLLaunch.js') };
const data = sha('SDLLaunch.data');
if (data) checksums.data = data;

const meta = {
  targetId: 'ut3',
  engineFamily: 'UE3',
  buildConfig: 'wasm-integrated',
  abiVersion: Number(args.abi),
  loaderStyle: 'global-module',
  provenance: { repo: 'engine-ut3', gitSha, builtAt: new Date().toISOString().replace(/\.\d+Z$/, 'Z') },
  toolchain: { emscripten: args.emcc || 'unknown' },
  buildFlags: (args.flags || '').split(' ').filter(Boolean),
  exports: { symbolContract: 1 },
  checksums,
  scripts: [],
};
writeFileSync(join(dir, 'meta.json'), JSON.stringify(meta, null, 2) + '\n');
console.log(`[meta] wrote ${join(dir, 'meta.json')} (abi ${meta.abiVersion})`);
