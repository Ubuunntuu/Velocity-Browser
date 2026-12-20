// Packs an unpacked extension folder into a signed CRX3 file (new random
// key each time), for trying "Install .crx file…" on velocity://extensions.
//   node scripts/manual/pack_crx.mjs <extension folder> <out.crx> [--tamper]
// --tamper flips one byte after signing: VELOCITY must refuse that file.
import fs from 'node:fs';
import {buildCrx} from '../e2e/crx3.mjs';

const [dir, out, flag] = process.argv.slice(2);
if (!dir || !out) {
  console.error('usage: node scripts/manual/pack_crx.mjs <folder> <out.crx> [--tamper]');
  process.exit(2);
}
const {crx, id} = buildCrx(dir);
if (flag === '--tamper') crx[crx.length - 40] ^= 0xff;
fs.writeFileSync(out, crx);
console.log(`${out}: extension id ${id}${flag === '--tamper' ? ' (tampered)' : ''}`);
