// Builds signed CRX3 extension packages for e2e tests (Node built-ins
// only). Format: "Cr24", version 3, header length, a CrxFileHeader
// protobuf, then the zip. The header holds the RSA public key and an
// RSA-SHA256 signature over
//   "CRX3 SignedData\0" + LE32(len(signed_header_data)) + signed_header_data + zip
// where signed_header_data is a SignedData protobuf with the crx id (the
// first 16 bytes of SHA-256 of the public key).
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

function varint(n) {
  const out = [];
  while (n > 0x7f) { out.push((n & 0x7f) | 0x80); n = Math.floor(n / 128); }
  out.push(n);
  return Buffer.from(out);
}
// Length-delimited protobuf field.
const field = (num, bytes) =>
  Buffer.concat([varint(num * 8 + 2), varint(bytes.length), bytes]);

// Minimal zip (deflate) of every file under `dir`.
export function zipDir(dir) {
  const locals = [], centrals = [];
  let offset = 0;
  const walk = (d) => fs.readdirSync(d, {withFileTypes: true}).flatMap((e) =>
    e.isDirectory() ? walk(path.join(d, e.name)) : [path.join(d, e.name)]);
  for (const file of walk(dir).sort()) {
    const name = Buffer.from(path.relative(dir, file).split(path.sep).join('/'));
    const data = fs.readFileSync(file);
    const comp = zlib.deflateRawSync(data);
    const crc = zlib.crc32(data);
    const local = Buffer.alloc(30);
    local.writeUInt32LE(0x04034b50, 0); local.writeUInt16LE(20, 4);
    local.writeUInt16LE(8, 8); local.writeUInt32LE(crc, 14);
    local.writeUInt32LE(comp.length, 18); local.writeUInt32LE(data.length, 22);
    local.writeUInt16LE(name.length, 26);
    const central = Buffer.alloc(46);
    central.writeUInt32LE(0x02014b50, 0); central.writeUInt16LE(20, 4);
    central.writeUInt16LE(20, 6); central.writeUInt16LE(8, 10);
    central.writeUInt32LE(crc, 16); central.writeUInt32LE(comp.length, 20);
    central.writeUInt32LE(data.length, 24); central.writeUInt16LE(name.length, 28);
    central.writeUInt32LE(offset, 42);
    locals.push(local, name, comp);
    centrals.push(central, name);
    offset += local.length + name.length + comp.length;
  }
  const cd = Buffer.concat(centrals);
  const end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0);
  end.writeUInt16LE(centrals.length / 2, 8); end.writeUInt16LE(centrals.length / 2, 10);
  end.writeUInt32LE(cd.length, 12); end.writeUInt32LE(offset, 16);
  return Buffer.concat([...locals, cd, end]);
}

// Returns {crx: Buffer, id} for the extension in `dir`, signed with a new
// key, or with `keys` ({publicKey, privateKey} from newKeys()) so several
// versions share one id.
export function newKeys() {
  return crypto.generateKeyPairSync('rsa', {modulusLength: 2048});
}
export function buildCrx(dir, keys = newKeys()) {
  const {publicKey, privateKey} = keys;
  const spki = publicKey.export({type: 'spki', format: 'der'});
  const crxId = crypto.createHash('sha256').update(spki).digest().subarray(0, 16);
  const id = [...crxId.toString('hex')]
      .map((c) => String.fromCharCode(97 + parseInt(c, 16))).join('');
  const zip = zipDir(dir);
  const signedData = field(1, crxId);
  const len = Buffer.alloc(4);
  len.writeUInt32LE(signedData.length);
  const signature = crypto.sign('sha256', Buffer.concat([
    Buffer.from('CRX3 SignedData\0'), len, signedData, zip]), privateKey);
  const header = Buffer.concat([
    field(2, Buffer.concat([field(1, spki), field(2, signature)])),  // sha256_with_rsa
    field(10000, signedData),                                        // signed_header_data
  ]);
  const prefix = Buffer.alloc(12);
  prefix.write('Cr24', 0); prefix.writeUInt32LE(3, 4); prefix.writeUInt32LE(header.length, 8);
  return {crx: Buffer.concat([prefix, header, zip]), id};
}
