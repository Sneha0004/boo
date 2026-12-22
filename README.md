# Boo

A grumpy pixel ghost that lives on your desktop and carries messages between two computers.

| Folder | What it is | State |
| --- | --- | --- |
| `boo-server` | The server between the two Boos (Hono on Cloudflare Workers) | Works |
| `boo-windows` | Boo for Windows, C++ | Messages and pairing work |
| `boo-mac` | Boo for Mac, Swift | The original. No messages yet |
| `reference` | Pictures and recordings the Windows version is checked against | |

## Put the server online

Needs Node.js and a free Cloudflare account.

    cd boo-server
    npm install
    npx wrangler login
    npm run deploy
    npx wrangler secret put ROOM_KEY

`deploy` prints the server's address. For `ROOM_KEY`, paste a long random key of letters and digits, made with:

    node -e "console.log(require('crypto').randomBytes(24).toString('hex'))"

Never put the key in this repository.

## Pair two Boos

The pairing code is the address and the key with a `#` between them:

    https://boo.YOUR-NAME.workers.dev#YOUR-KEY

On each computer, right-click Boo, choose **Pair with Someone...**, paste the same code and press **Save**.
On the Mac this comes with the update that adds messages.

## Build

- Windows: `pip install ziglang`, then `python boo-windows/build.py`. The result is `boo-windows/build/Boo.exe`.
- Mac: `xcode-select --install` once, then `boo-mac/build.sh`. The result is `boo-mac/build/Boo.app`.

To try messages on one Windows PC: `npm install` in `boo-server`, build Boo, then open `Try messages.cmd`.
Set `BOO_CODE` to a pairing code first to try it through the online server.
