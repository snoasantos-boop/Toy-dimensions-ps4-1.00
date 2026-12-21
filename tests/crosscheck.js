// Compara o núcleo em C com a implementação de referência node-ld (ISC).
// Uso:  npm pack node-ld && mkdir ref && tar xzf node-ld-*.tgz -C ref
//       make -C tests && LD_DIST=$PWD/ref/package/dist/lib node tests/crosscheck.js
const { spawnSync } = require('child_process')
const path = require('path')
const dist = process.env.LD_DIST
if (!dist) { console.error('defina LD_DIST=.../node-ld/package/dist/lib'); process.exit(2) }
const CharCrypto = require(path.join(dist, 'CharCrypto')).default
const TEA = require(path.join(dist, 'TEA')).default
const Burtle = require(path.join(dist, 'Burtle')).default

const cc = new CharCrypto()
const rnd = n => Array.from({ length: n }, () => Math.floor(Math.random() * 256))
const hex = a => Buffer.from(a).toString('hex')
const w32 = v => ('00000000' + (v >>> 0).toString(16)).slice(-8)

let lines = [], expect = []
// 1) chave e cifra de personagem para UIDs aleatórios
for (let i = 0; i < 200; i++) {
  const uid = hex(rnd(7)), id = 1 + Math.floor(Math.random() * 900)
  lines.push(`key ${uid}`)
  const k = cc.genkey(uid)
  expect.push([0, 4, 8, 12].map(o => w32(k.readUInt32LE(o))).join(' '))
  lines.push(`enc ${uid} ${id}`)
  const e = cc.encrypt(uid, id)
  expect.push(w32(e.readUInt32LE(0)) + ' ' + w32(e.readUInt32LE(4)))
}

// 2) conversa B1 (seed) + B3 (challenge) com a chave do pad
const tea = new TEA()
tea.key = Buffer.from([0x55, 0xFE, 0xF6, 0xB0, 0x62, 0xBF, 0x0B, 0x41, 0xC9, 0xB3, 0x7C, 0xB4, 0x97, 0x3E, 0x29, 0x7B])
function frame(cmd, cid, payload) {
  const b = Buffer.alloc(32)
  b[0] = 0x55; b[1] = payload.length + 2; b[2] = cmd; b[3] = cid
  payload.copy(b, 4)
  b[payload.length + 4] = b.reduce((l, v) => (l + v) & 255, 0)
  return b
}
const seed = (Math.random() * 0xffffffff) >>> 0, conf = (Math.random() * 0xffffffff) >>> 0
const sp = Buffer.alloc(8); sp.writeUInt32LE(seed, 0); sp.writeUInt32BE(conf, 4)
lines.push(`req ${frame(0xB1, 1, tea.encrypt(sp)).toString('hex')}`)
const sr = Buffer.alloc(8); sr.writeUInt32BE(conf, 0)
const bu = new Burtle(); bu.init(seed)
expect.push(frame(0xB1, 1, Buffer.alloc(0)).toString('hex').slice(0, 0) + 'SEED:' + tea.encrypt(sr).toString('hex'))
for (let i = 0; i < 5; i++) {
  const c2 = (Math.random() * 0xffffffff) >>> 0
  const cp = Buffer.alloc(8); cp.writeUInt32BE(c2, 0)
  lines.push(`req ${frame(0xB3, 2 + i, tea.encrypt(cp)).toString('hex')}`)
  const out = Buffer.alloc(8); out.writeUInt32LE(bu.rand() >>> 0, 0); out.writeUInt32BE(c2, 4)
  expect.push('CHAL:' + tea.encrypt(out).toString('hex'))
}

const r = spawnSync(path.join(__dirname, 'test_core'), ['cli'], { input: lines.join('\n') + '\n' })
const got = r.stdout.toString().trim().split('\n')
let bad = 0
for (let i = 0; i < expect.length; i++) {
  let g = got[i], e = expect[i]
  if (e.startsWith('SEED:') || e.startsWith('CHAL:')) {
    // resposta C: quadro de 32 bytes; payload cifrado fica nos bytes 2+1 .. (cid em [2])
    const payload = g.slice(6, 6 + 16)
    g = e.slice(0, 5) + payload
  }
  if (g !== e) { bad++; if (bad < 5) console.log('DIFERENTE', i, '\n  C :', g, '\n  JS:', e) }
}
console.log(`${expect.length} comparações, ${bad} diferenças`)
process.exit(bad ? 1 : 0)
