// Runs the real server locally and connects two pretend Boos to it.
import { test, before, after } from 'node:test'
import assert from 'node:assert/strict'
import { spawn, execFileSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { connect, createServer } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'

const KEY = 'only-for-tests-0123456789', WINDOWS = 'windows-boo', MAC = 'mac-boo-1'
const store = mkdtempSync(join(tmpdir(), 'boo-test-'))
const twirl = readFileSync(new URL('./twirl.png', import.meta.url))
const ms = Array(10).fill(70).join(',')
let server, base

const freePort = () => new Promise((ok) => {
  const s = createServer().listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => ok(port)) })
})

async function start() {
  const port = await freePort()
  base = `http://127.0.0.1:${port}`
  server = spawn(process.execPath, ['node_modules/wrangler/bin/wrangler.js', 'dev', '--ip', '127.0.0.1', '--port', port,
    '--inspector-port', await freePort(), '--persist-to', store, '--var', `ROOM_KEY:${KEY}`, '--show-interactive-dev-session=false'],
    { env: { ...process.env, WRANGLER_SEND_METRICS: 'false' }, detached: process.platform !== 'win32' })
  let log = ''
  server.stdout.on('data', (d) => log += d); server.stderr.on('data', (d) => log += d)
  for (let i = 0; i < 150; i++) {
    try { if ((await fetch(base)).ok) return } catch { /* not up yet */ }
    await new Promise((ok) => setTimeout(ok, 200))
  }
  throw new Error('server did not start:\n' + log)
}

async function stop() {
  const gone = new Promise((ok) => server.once('exit', ok))
  if (process.platform === 'win32') execFileSync('taskkill', ['/PID', String(server.pid), '/T', '/F'], { stdio: 'ignore' })
  else process.kill(-server.pid)
  await gone
}

const call = (path, options = {}) =>
  fetch(base + path, { ...options, headers: { Authorization: `Bearer ${KEY}`, ...options.headers } })
const put = (name, body = twirl, times = ms) => call(`/v1/animations/${name}?ms=${times}`, { method: 'PUT', body })

class Boo {
  constructor(device, key = KEY) {
    this.inbox = []; this.waiters = []
    this.ws = new WebSocket(base.replace('http', 'ws') + '/v1/connect',
      { headers: { Authorization: `Bearer ${key}`, 'X-Boo-Device': device } })
    this.closed = new Promise((ok) => this.ws.addEventListener('close', ok))
    this.failed = new Promise((ok) => this.ws.addEventListener('error', () => ok(true)))
    this.ws.addEventListener('message', ({ data }) => {
      const m = data === 'pong' ? data : JSON.parse(data), waiter = this.waiters.shift()
      waiter ? waiter(m) : this.inbox.push(m)
    })
  }
  next() {
    if (this.inbox.length) return Promise.resolve(this.inbox.shift())
    return new Promise((ok, no) => {
      const timer = setTimeout(() => no(new Error('nothing arrived')), 5000)
      this.waiters.push((m) => { clearTimeout(timer); ok(m) })
    })
  }
  send(m) { this.ws.send(typeof m === 'string' ? m : JSON.stringify(m)) }
  /** A ping's answer comes after anything sent before it, so this proves nothing else arrived. */
  async quiet() { this.send('ping'); assert.equal(await this.next(), 'pong') }
  async close() { this.ws.close(); await this.closed }
}

before(start)
after(async () => { await stop(); rmSync(store, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }) })

test('a wrong key gets nowhere', async () => {
  assert.equal((await fetch(base + '/v1/animations')).status, 401)
  assert.equal((await call('/v1/animations', { headers: { Authorization: 'Bearer nope' } })).status, 401)
  assert.equal(await new Boo(WINDOWS, 'nope').failed, true)
})

test('a message arrives at once, both ways, and the sender learns it was seen', async () => {
  const win = new Boo(WINDOWS), mac = new Boo(MAC)
  await win.next(); await mac.next()
  for (const [from, to, id] of [[win, mac, 'message-1'], [mac, win, 'message-2']]) {
    from.send({ type: 'message', id, text: 'good morning 👻', animation: 'wave' })
    const { type, message } = await to.next()
    assert.equal(type, 'message')
    assert.deepEqual([message.id, message.text, message.animation], [id, 'good morning 👻', 'wave'])
    assert.deepEqual(await from.next(), { type: 'sent', id })
    to.send({ type: 'seen', id })
    assert.deepEqual(await from.next(), { type: 'seen', id })
  }
  await win.close(); await mac.close()
})

test('messages wait for a computer that is off, even if the server restarts', async () => {
  let win = new Boo(WINDOWS)
  await win.next()
  for (const id of ['waiting-1', 'waiting-2', 'waiting-1']) {      // the last one is a repeat
    win.send({ type: 'message', id, text: id })
    assert.deepEqual(await win.next(), { type: 'sent', id })
  }
  await win.close()
  await stop(); await start()

  let mac = new Boo(MAC)
  assert.deepEqual((await mac.next()).messages.map((m) => m.text), ['waiting-1', 'waiting-2'])
  mac.send({ type: 'seen', id: 'waiting-1' })
  await mac.quiet(); await mac.close()

  win = new Boo(WINDOWS)
  const hello = await win.next()
  assert.ok(hello.seen.includes('waiting-1') && !hello.seen.includes('waiting-2'))
  assert.deepEqual(hello.messages, [])                             // never gets its own back
  mac = new Boo(MAC)
  assert.deepEqual((await mac.next()).messages.map((m) => m.id), ['waiting-2'])
  mac.send({ type: 'seen', id: 'waiting-2' })
  await win.next(); await win.close(); await mac.close()
})

test('bad messages are refused and not delivered', async () => {
  const win = new Boo(WINDOWS), mac = new Boo(MAC)
  await win.next(); await mac.next()
  for (const bad of ['{', 'null', { type: 'message', id: 'x', text: 'hi' }, { type: 'message', id: 'bad-0001', text: '  ' },
    { type: 'message', id: 'bad-0002', text: 'x'.repeat(501) }, { type: 'message', id: 'bad-0003', animation: '../x' },
    { type: 'what', id: 'bad-0004' }]) {
    win.send(bad)
    assert.equal((await win.next()).type, 'error', JSON.stringify(bad))
  }
  await mac.quiet()
  await win.close(); await mac.close()
})

test('a second connection from the same Boo replaces the first', async () => {
  // A plain socket for the old one: WebSocket only reports a close once the connection has fully
  // shut, about 10 s later, though the close frame itself arrives at once.
  const { hostname, port } = new URL(base)
  const old = connect(Number(port), hostname)
  let got = Buffer.alloc(0)
  const until = (what) => new Promise((ok, no) => {
    const timer = setTimeout(() => no(new Error('nothing arrived')), 5000)
    const look = () => { if (got.includes(what)) { clearTimeout(timer); old.off('data', look); ok() } }
    old.on('data', look); look()
  })
  old.on('data', (d) => got = Buffer.concat([got, d]))
  old.write(['GET /v1/connect HTTP/1.1', `Host: ${hostname}:${port}`, 'Upgrade: websocket', 'Connection: Upgrade',
    'Sec-WebSocket-Version: 13', `Sec-WebSocket-Key: ${Buffer.alloc(16).toString('base64')}`,
    `Authorization: Bearer ${KEY}`, `X-Boo-Device: ${WINDOWS}`, '', ''].join('\r\n'))
  await until('"type":"hello"')

  const now = new Boo(WINDOWS); await now.next()
  const reason = 'replaced by a newer connection'
  await until(Buffer.concat([Buffer.from([0x88, 2 + reason.length, 4000 >> 8, 4000 & 255]), Buffer.from(reason)]))
  old.destroy()
  await now.quiet(); await now.close()
})

test('animations can be added, changed, downloaded and removed', async () => {
  const mac = new Boo(MAC); await mac.next()
  assert.equal((await put('wave')).status, 200)
  let news = await mac.next()
  assert.equal(news.type, 'animations')
  assert.deepEqual(news.animations.map((a) => [a.name, a.ms.length]), [['wave', 10]])
  const file = await call('/v1/animations/wave')
  assert.deepEqual(Buffer.from(await file.arrayBuffer()), twirl)

  assert.equal((await put('wave', twirl, Array(10).fill(100).join(','))).status, 200)
  news = await mac.next()
  assert.equal(news.animations[0].ms[0], 100)
  assert.equal((await call('/v1/animations/wave', { method: 'DELETE' })).status, 200)
  assert.deepEqual((await mac.next()).animations, [])
  assert.equal((await call('/v1/animations/wave')).status, 404)
  await mac.close()
})

test('bad animations are refused', async () => {
  const wrongSize = Buffer.from(twirl); wrongSize.writeUInt32BE(100, 16)
  assert.equal((await put('wave', Buffer.from('GIF89a'))).status, 400)
  assert.equal((await put('wave', wrongSize)).status, 400)
  assert.equal((await put('wave', twirl, '70,70')).status, 400)
  assert.equal((await put('Wave!')).status, 400)
  assert.equal((await put('wave', Buffer.alloc(1_000_001))).status, 413)
  assert.deepEqual(await (await call('/v1/animations')).json(), [])
})
