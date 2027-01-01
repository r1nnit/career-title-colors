// The hub's half of window.cpp: node window.js <window.exe> <folder>
const net = require('net'), cp = require('child_process'), assert = require('assert'), name = 'rlcm-garage-test' + process.pid, got = [];
const head = (k, W, H, x, y, w, h, n) => { const b = Buffer.alloc(40); b.write('CGW1'); [k, W, H, x, y, w, h, n, 0].forEach((v, i) => b.writeUInt32LE(v, 4 + i * 4)); return b; };
const fill = (w, h, f) => { const b = Buffer.alloc(w * h * 4); for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) { const c = f(x, y); b[(y * w + x) * 4] = c[0]; b[(y * w + x) * 4 + 1] = c[1]; b[(y * w + x) * 4 + 2] = c[2]; b[(y * w + x) * 4 + 3] = c[3]; } return b; };
// BGRA, darkened by how see-through it is: nothing on the left, red, and below it yellow half seen
const page = (w, h) => fill(w, h, (x, y) => x < w * 0.62 ? [0, 0, 0, 1] : y < h * 0.4 ? [0, 0, 255, 255] : [0, 128, 128, 128]);
let line = null;
const server = net.createServer((s) => { line = s; let rest = ''; s.on('error', () => {}); s.on('data', (d) => { rest += d; const l = rest.split('\n'); rest = l.pop(); l.forEach(told); }); });
function told(t) {
  got.push(t); const p = t.split(' ');
  if (p[0] === 'hello') { const all = Buffer.concat([head(1, 1600, 900, 0, 0, 1600, 900, 1600 * 900 * 4), page(1600, 900)]); let i = 0; const next = () => { if (i < all.length) { const n = i < 200 ? 7 : 300001; line.write(all.subarray(i, i + n)); i += n; setImmediate(next); } }; next();   // in odd pieces
    setTimeout(() => { line.write(head(2, 0, 0, 1, 0, 0, 0, 0)); line.write(head(1, 1600, 900, 700, 800, 200, 90, 200 * 90 * 4)); line.write(fill(200, 90, () => [0, 255, 0, 255])); }, 1200); }
  if (p[0] === 'size') { const w = +p[1], h = +p[2]; line.write(head(1, w, h, 0, 0, w, h, w * h * 4)); line.write(page(w, h)); line.write(head(1, w, h, 600, 340, 80, 40, 80 * 40 * 4)); line.write(fill(80, 40, () => [255, 255, 255, 255])); }
  if (t === 'c 70') { const a = fill(1280, 720, () => [255, 255, 0, 255]), b = fill(1280, 720, () => [3, 2, 1, 255]); for (let i = 0; i < 100; i++) { line.write(head(1, 1280, 720, 0, 0, 1280, 720, a.length)); line.write(i === 99 ? b : a); } }
  if (t === 'c 88') line.write(head(3, 0, 0, 0, 0, 0, 0, 0));
}
server.listen('\\\\.\\pipe\\' + name, () => {
  const t = cp.spawn(process.argv[2], [name, process.argv[3]], { stdio: 'inherit' });
  t.on('exit', (code) => {
    const without = got.filter((x) => !/^k 8 1/.test(x)), again = got.length - without.length;
    console.log(without.join(' | ') + ' | backspace ' + again + ' times'); if (code) process.exit(code);
    assert.strictEqual(without[0], 'hello 0.4.0 1600 900'); assert(without.includes('shown'));
    assert.deepStrictEqual(without.slice(without.indexOf('shown') + 1, -2).filter((x) => !/^(shown|m 78 139 0|c 70)$/.test(x)), ['m 50000 50000 0', 'd 50000 50000 0 1 0', 'm 100000 100000 8', 'u 100000 100000 0 0', 'm 25000 25000 0', 'w 25000 25000 -1.000', 'k 65 1 1', 'k 65 0 0', 'c 233', 'k 8 0 0', 'size 1280 720']);
    assert(again > 3 && again < 20, 'a held key comes again'); console.log('window ok'); process.exit(0);
  });
});
setTimeout(() => { console.log('too slow', got.join(' | ')); process.exit(1); }, 90000).unref();
