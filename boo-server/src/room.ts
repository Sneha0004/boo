import { DurableObject } from 'cloudflare:workers'
import { Hono } from 'hono'
import { checkStrip, NAME } from './strip'

const MAX_TEXT = 500
const MAX_WAITING = 200
const MAX_ANIMATION_BYTES = 1_000_000        // a stored row can hold 2 MB
const MAX_ANIMATIONS = 100
const DAY = 86_400_000
const ID = /^[A-Za-z0-9-]{8,64}$/

type Animation = { name: string; hash: string; ms: number[] }
type Message = { id: string; text: string; animation: string | null; at: number }

/** Holds both Boos' connections, messages nobody has seen yet, and the animations. */
export class Room extends DurableObject {
  private sql = this.ctx.storage.sql
  private http = new Hono()

  constructor(ctx: DurableObjectState, env: unknown) {
    super(ctx, env as never)
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS messages (
        n INTEGER PRIMARY KEY AUTOINCREMENT, id TEXT UNIQUE NOT NULL, sender TEXT NOT NULL,
        text TEXT NOT NULL, animation TEXT, at INTEGER NOT NULL, seen INTEGER);
      CREATE TABLE IF NOT EXISTS animations (
        name TEXT PRIMARY KEY, hash TEXT NOT NULL, ms TEXT NOT NULL, png BLOB NOT NULL);
    `)
    // Answered without waking the room, so keeping the line open costs nothing.
    ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair('ping', 'pong'))

    this.http.get('/v1/connect', (c) => this.join(c.req.raw))
    this.http.get('/v1/animations', (c) => c.json(this.animations()))
    this.http.get('/v1/animations/:name', (c) => {
      const row = this.sql.exec<{ hash: string; png: ArrayBuffer }>(
        'SELECT hash, png FROM animations WHERE name = ?', c.req.param('name')).toArray()[0]
      if (!row) return c.json({ error: 'no such animation' }, 404)
      return c.body(row.png, 200, { 'Content-Type': 'image/png', ETag: `"${row.hash}"` })
    })
    this.http.put('/v1/animations/:name', async (c) => {
      const name = c.req.param('name')
      if (!NAME.test(name)) return c.json({ error: 'names use a-z, 0-9, - and _, up to 32 characters' }, 400)
      if (Number(c.req.header('Content-Length') ?? 0) > MAX_ANIMATION_BYTES) return c.json({ error: 'over 1 MB' }, 413)
      const png = await c.req.arrayBuffer()
      if (png.byteLength > MAX_ANIMATION_BYTES) return c.json({ error: 'over 1 MB' }, 413)
      const strip = checkStrip(png, c.req.query('ms') ?? '')
      if ('error' in strip) return c.json(strip, 400)

      const others = this.sql.exec<{ n: number }>('SELECT count(*) AS n FROM animations WHERE name != ?', name).one().n
      if (others >= MAX_ANIMATIONS) return c.json({ error: `the room is full (${MAX_ANIMATIONS} animations)` }, 409)
      const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', png))
      const hash = [...digest].map((b) => b.toString(16).padStart(2, '0')).join('')
      this.sql.exec('INSERT OR REPLACE INTO animations (name, hash, ms, png) VALUES (?, ?, ?, ?)',
        name, hash, JSON.stringify(strip.ms), png)
      this.tellAnimations()
      return c.json({ name, hash, ms: strip.ms })
    })
    this.http.delete('/v1/animations/:name', (c) => {
      const gone = this.sql.exec('DELETE FROM animations WHERE name = ? RETURNING name', c.req.param('name')).toArray()
      if (!gone.length) return c.json({ error: 'no such animation' }, 404)
      this.tellAnimations()
      return c.json({ deleted: c.req.param('name') })
    })
  }

  fetch(request: Request) { return this.http.fetch(request) }

  private join(request: Request) {
    if (request.headers.get('Upgrade')?.toLowerCase() !== 'websocket') {
      return Response.json({ error: 'expected a WebSocket' }, { status: 426 })
    }
    const device = request.headers.get('X-Boo-Device') ?? ''
    if (!ID.test(device)) return Response.json({ error: 'X-Boo-Device is missing or malformed' }, { status: 400 })

    // A Boo that lost its connection may be back before the old one is noticed to be dead.
    for (const old of this.ctx.getWebSockets(device)) old.close(4000, 'replaced by a newer connection')
    const { 0: client, 1: server } = new WebSocketPair()
    this.ctx.acceptWebSocket(server, [device])
    server.serializeAttachment(device)

    const waiting = this.sql.exec<Message>(
      'SELECT id, text, animation, at FROM messages WHERE sender != ? AND seen IS NULL ORDER BY n', device).toArray()
    const seen = this.sql.exec<{ id: string }>(
      'SELECT id FROM messages WHERE sender = ? AND seen IS NOT NULL ORDER BY n DESC LIMIT 100', device).toArray()
    this.send(server, { type: 'hello', messages: waiting, seen: seen.map((s) => s.id), animations: this.animations() })
    return new Response(null, { status: 101, webSocket: client })
  }

  webSocketMessage(ws: WebSocket, raw: string | ArrayBuffer) {
    const device = ws.deserializeAttachment() as string
    let m: Record<string, unknown>
    try {
      m = JSON.parse(raw as string)
      if (typeof m !== 'object' || m === null) throw 0
    } catch { return this.send(ws, { type: 'error', error: 'not JSON' }) }

    const id = m.id
    if (typeof id !== 'string' || !ID.test(id)) return this.send(ws, { type: 'error', error: 'bad id' })
    if (m.type === 'message') this.receive(ws, device, id, m)
    else if (m.type === 'seen') this.markSeen(device, id)
    else this.send(ws, { type: 'error', id, error: 'unknown type' })
  }

  webSocketClose(ws: WebSocket, code: number) {
    try { ws.close(code === 1005 || code === 1006 ? 1000 : code) } catch { /* already closed */ }
  }

  private receive(ws: WebSocket, device: string, id: string, m: Record<string, unknown>) {
    const refuse = (error: string) => this.send(ws, { type: 'error', id, error })
    const text = typeof m.text === 'string' ? m.text.trim() : ''
    const animation = m.animation ?? null
    if (animation !== null && (typeof animation !== 'string' || !NAME.test(animation))) return refuse('bad animation name')
    if (!text && !animation) return refuse('empty message')
    if ([...text].length > MAX_TEXT) return refuse(`over ${MAX_TEXT} characters`)

    // Sent twice when the first answer got lost. Say yes again, but deliver it once.
    if (!this.sql.exec('SELECT 1 FROM messages WHERE id = ?', id).toArray().length) {
      const waiting = this.sql.exec<{ n: number }>('SELECT count(*) AS n FROM messages WHERE seen IS NULL').one().n
      if (waiting >= MAX_WAITING) return refuse('too many messages waiting')
      const at = Date.now()
      this.sql.exec('DELETE FROM messages WHERE seen < ?', at - 30 * DAY)
      this.sql.exec('INSERT INTO messages (id, sender, text, animation, at) VALUES (?, ?, ?, ?, ?)',
        id, device, text, animation, at)
      this.tell({ type: 'message', message: { id, text, animation, at } }, device)
    }
    this.send(ws, { type: 'sent', id })
  }

  /** The words are erased once read. Only the id stays, for 30 days, so the sender can learn it was seen. */
  private markSeen(device: string, id: string) {
    const changed = this.sql.exec(
      `UPDATE messages SET seen = ?, text = '', animation = NULL WHERE id = ? AND sender != ? AND seen IS NULL RETURNING id`,
      Date.now(), id, device).toArray()
    if (changed.length) this.tell({ type: 'seen', id }, device)
  }

  private animations(): Animation[] {
    return this.sql.exec<{ name: string; hash: string; ms: string }>('SELECT name, hash, ms FROM animations ORDER BY name')
      .toArray().map((a) => ({ ...a, ms: JSON.parse(a.ms) }))
  }

  private tellAnimations() { this.tell({ type: 'animations', animations: this.animations() }) }

  private tell(what: unknown, except?: string) {
    for (const ws of this.ctx.getWebSockets()) if (ws.deserializeAttachment() !== except) this.send(ws, what)
  }

  private send(ws: WebSocket, what: unknown) {
    try { ws.send(JSON.stringify(what)) } catch { /* it's closing, and will catch up when it connects again */ }
  }
}
