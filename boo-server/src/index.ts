import { Hono } from 'hono'
import { Room } from './room'

export { Room }

type Env = { ROOM: DurableObjectNamespace<Room>; ROOM_KEY?: string }

const app = new Hono<{ Bindings: Env }>()

/** Compares digests, so the time taken says nothing about how much of the key was right. */
async function sameKey(a: string, b: string) {
  const digest = (s: string) => crypto.subtle.digest('SHA-256', new TextEncoder().encode(s))
  const [x, y] = await Promise.all([digest(a), digest(b)])
  return crypto.subtle.timingSafeEqual(x, y)
}

app.get('/', (c) => c.text('Boo.'))

app.use('/v1/*', async (c, next) => {
  const key = c.env.ROOM_KEY ?? ''
  if (key.length < 20) return c.json({ error: 'ROOM_KEY is missing or shorter than 20 characters' }, 503)
  const given = (c.req.header('Authorization') ?? '').replace(/^Bearer /, '')
  if (!(await sameKey(given, key))) return c.json({ error: 'wrong key' }, 401)
  await next()
})

// There is one room: yours.
app.all('/v1/*', (c) => c.env.ROOM.get(c.env.ROOM.idFromName('home')).fetch(c.req.raw))

export default app
