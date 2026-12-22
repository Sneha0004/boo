// Starts the server on this computer and two Boos that are paired through it. Ends when both are quit.
import { spawn, execFileSync } from 'node:child_process'
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { randomBytes } from 'node:crypto'
import { createServer } from 'node:net'
import { join } from 'node:path'

const here = import.meta.dirname, names = process.argv.length > 3 ? process.argv.slice(2, 4) : ['You', 'Partner']
// Not in this folder: Windows limits how long paths may get, and this one is long already.
const store = join(process.env.LOCALAPPDATA, 'Boo try', names.join('-')), keyFile = join(store, 'key')
mkdirSync(store, { recursive: true })
if (!existsSync(keyFile)) writeFileSync(keyFile, randomBytes(24).toString('hex'))
const key = readFileSync(keyFile, 'utf8')
const freePort = () => new Promise((ok) => {
  const s = createServer().listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => ok(port)) })
})
const portFile = join(store, 'port')                     // the same one each time, since it's part of the pairing code
if (!existsSync(portFile)) writeFileSync(portFile, String(await freePort()))
const port = readFileSync(portFile, 'utf8')

// With BOO_CODE set to a pairing code, use that server instead of starting one here.
let code = process.env.BOO_CODE, stop = () => {}
if (!code) {
  console.log('Starting...')
  let log = ''
  const server = spawn(process.execPath, ['node_modules/wrangler/bin/wrangler.js', 'dev', '--ip', '127.0.0.1', '--port', port,
    '--inspector-port', String(await freePort()), '--persist-to', join(store, 'data'), '--var', `ROOM_KEY:${key}`, '--show-interactive-dev-session=false'],
    { cwd: join(here, 'boo-server'), env: { ...process.env, WRANGLER_SEND_METRICS: 'false' }, stdio: ['ignore', 'pipe', 'pipe'] })
  server.stdout.on('data', (d) => log += d); server.stderr.on('data', (d) => log += d)
  stop = () => { try { execFileSync('taskkill', ['/PID', String(server.pid), '/T', '/F'], { stdio: 'ignore' }) } catch { /* gone already */ } }
  process.on('SIGINT', () => { stop(); process.exit() })

  let up = false
  for (let i = 0; i < 150 && !up && server.exitCode === null; i++) {
    try { up = (await (await fetch(`http://127.0.0.1:${port}`)).text()) === 'Boo.' } catch { await new Promise((ok) => setTimeout(ok, 200)) }
  }
  if (!up) { stop(); console.error('The server did not start.\n' + log); process.exit(1) }
  code = `http://127.0.0.1:${port}#${key}`
}

const boos = names.map((name) => spawn(join(here, 'boo-windows', 'build', 'Boo.exe'),
  ['--profile', name, '--pair', code], { stdio: 'ignore' }))
console.log(`Two Boos are out: ${names.join(' and ')}. Right-click one and choose "Send a Message...".`)
console.log('Quit both from their menus when you are done. This window closes by itself.')
await Promise.all(boos.map((b) => new Promise((ok) => { b.on('exit', ok); b.on('error', (e) => { console.error(e.message); ok() }) })))
stop()
process.exit()
