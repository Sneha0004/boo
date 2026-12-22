// A bad connection, about 75 seconds: the line drops, then the server goes silent. And a wrong key.
import { createRequire } from 'node:module'
import { spawn } from 'node:child_process'
import { createServer } from 'node:http'
import { join } from 'node:path'
const root = join(import.meta.dirname, '..', '..')
const { WebSocketServer } = createRequire(join(root, 'boo-server', 'package.json'))('ws')
const key = 'x'.repeat(24), t0 = Date.now(), log = []
const note = (s) => { log.push([s, (Date.now() - t0) / 1000]); console.log(((Date.now() - t0) / 1000).toFixed(1) + ' s', s) }
const good = new WebSocketServer({ port: 0, host: '127.0.0.1' })
let visits = 0
good.on('connection', (ws, request) => {
  const visit = ++visits
  note(`connection ${visit}` + (request.headers.authorization === `Bearer ${key}` && /^[0-9a-f]{32}$/.test(request.headers['x-boo-device']) ? '' : ' WITH BAD HEADERS'))
  ws.send('{"type":"hello","messages":[],"seen":[],"animations":[]}')
  ws.on('message', (m) => { note(`${visit} said ${m}`); if (visit > 2) ws.send('pong') })
  if (visit === 1) setTimeout(() => ws.terminate(), 500)
})
let refusals = 0
const bad = createServer().on('upgrade', (_, s) => { refusals++; s.end('HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\nConnection: close\r\n\r\n') }).listen(0, '127.0.0.1')
await new Promise((ok) => setTimeout(ok, 100))
const boos = [[good, 'Test C'], [bad, 'Test D']].map(([s, name]) => spawn(join(root, 'boo-windows', 'build', 'Boo.exe'),
  ['--profile', name, '--pair', `http://127.0.0.1:${s.address().port}#${key}`]))
while (visits < 3 && Date.now() - t0 < 85000) await new Promise((ok) => setTimeout(ok, 200))
await new Promise((ok) => setTimeout(ok, 1500))
const at = (s) => log.find((l) => l[0] === s)?.[1] ?? NaN
const checks = { 'comes back after a drop': at('connection 2') - at('connection 1') < 5, 'notices silence': at('connection 3') - at('2 said ping') < 25,
  'asks a wrong key once, not over and over': refusals === 1, 'still running': boos.every((b) => b.exitCode === null) }
console.log(checks)
boos.forEach((b) => b.kill())
process.exit(Object.values(checks).every(Boolean) ? 0 : 1)
