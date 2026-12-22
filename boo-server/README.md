# Boo's server

Connects two Boos (Windows or Mac). Hono on Cloudflare Workers, with one Durable Object holding the room.

- `npm test` runs the server here and connects two pretend Boos. `npm run check` checks the types.
- To run it by hand: put `ROOM_KEY=<20+ characters>` in `.dev.vars`, then `npm run dev`.
- To put it online: `npx wrangler login`, `npm run deploy`, then `npx wrangler secret put ROOM_KEY` with a long random key.
  Until the key is set, it refuses everyone.

## What a Boo says to it

Every request carries `Authorization: Bearer <ROOM_KEY>`.

`GET /v1/connect` (WebSocket) also needs `X-Boo-Device: <an id each copy makes once and keeps>`.

| Boo sends | Meaning |
| --- | --- |
| `{"type":"message","id","text","animation"?}` | A message. Up to 500 characters. Safe to send again with the same id |
| `{"type":"seen","id"}` | It was read. The server erases the words |
| `ping` | Answered with `pong` |

| Boo receives | When |
| --- | --- |
| `{"type":"hello","messages","seen","animations"}` | On connecting: unread messages, which of its own were read, all animations |
| `{"type":"message","message":{"id","text","animation","at"}}` | The other Boo sent something |
| `{"type":"sent","id"}` / `{"type":"seen","id"}` | The server has it / the other person read it |
| `{"type":"animations","animations":[{"name","hash","ms"}]}` | Any animation changed. Download those whose `hash` is new |
| `{"type":"error","id"?,"error"}` | Refused |

Animations: `GET /v1/animations`, and `GET`, `PUT` or `DELETE /v1/animations/<name>`. `PUT` takes a PNG strip in the
same format as `mac/Resources/*.png`, and `?ms=200,200,...` with one time per frame.
