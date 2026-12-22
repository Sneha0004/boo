# Boo for Windows, source

Native C++, no dependencies. `src/ghost.cpp` is a line-by-line port of `Ghost.swift`.

Build: `pip install ziglang`, then `python build.py`. The result is `build/Boo.exe`.

Settings are saved in `%LOCALAPPDATA%\Boo\settings.json`.

After changing the sprites: `python make_sprites_data.py <folder with idle.png, nudge.png, twirl.png, sleep.png>` (needs Pillow), then build.

`test/test.cpp` replays the Mac recordings; `test/check.py` compares the results with the `reference` folder.

## Messages

Two Boos with the same pairing code (`https://<server>#<key>`) can message each other. The server is in `../boo-server`.

- `src/link.cpp`: the connection. Reconnects by itself, and asks "still there?" after 50 quiet seconds.
- `src/mailbox.cpp`: what was sent, received and read. Nothing is lost or shown twice when the line drops.
- `src/post.cpp`: ties the two to Windows. The code and unsent messages are in `messages.dat`, encrypted by Windows.
- `src/bubble.cpp`, `src/prompt.cpp`: the speech bubble, and the window for writing and pairing.

`Boo.exe --profile Name` runs a separate Boo beside the usual one, with its own settings in `%LOCALAPPDATA%\Boo Name`.
`../Try messages.cmd` starts a local server and two such Boos, paired. Its data is in `%LOCALAPPDATA%\Boo try`.

Tests: `test/mailbox.cpp` (compile with `src/mailbox.cpp src/json.cpp`), `test/two_boos.py build/shots` (two real Boos), `test/bad_line.mjs` (drops, silence, a wrong code; 75 s).
