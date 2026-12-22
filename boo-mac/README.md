# Boo

A little ghost that lives on your desktop. Native Swift + AppKit, no dependencies.

    ./build.sh && open build/Boo.app

| Do this | Boo does this |
| --- | --- |
| Rub the pointer back and forth over it | Closes its eyes, hearts |
| Drag | Dangles from your pointer |
| Throw | Gets dizzy, bounces off the screen edges |
| Double-click | Twirls |
| Click | Flinches |
| Keep poking it | Lets out bats and leaves |
| Ignore it for 5 minutes | Falls asleep, turns 30% see-through and gathers cobwebs |
| Keep ignoring it (10-15 minutes in all) | Wakes up and goes to nudge something on screen |

Left alone, it keeps out of the way: it drifts within 15% of the screen on each side (adjustable),
slipping off one side and back in from the other, with the odd trip along the top or bottom.
Drag it somewhere else and it stays around there until you move it again.

It hides while something is full screen, like a video. A maximised window is fine.

Right-click it, or use the menu bar icon, for everything else, including **Settings...**: size, following, when it sleeps and wakes,
how see-through it gets, cobwebs, nudging and opening at login.
With **Follow My Cursor** on, it stays at the bottom right of the pointer.

## What it nudges

Dialogs first, then buttons and text, then window edges, then the edge of the screen.
Window edges work out of the box. For buttons and text, click
**Allow...** in Settings and allow it under
System Settings > Privacy & Security > Accessibility. It only reads where things are
and what kind of thing they are, not what they say. macOS may ask again after a rebuild.

## Changing things

- `Sources/Ghost.swift`: behaviour and movement
- `Sources/Surroundings.swift`: finds things on screen to nudge
- `Sources/GhostView.swift`: drawing and mouse handling
- `Sources/Sprites.swift`: sprites and the little emotes
- `Sources/Settings.swift`: the settings window
- `Sources/main.swift`: app window, menu, applying settings
- `art/*.gif`: the original GIFs. After changing them, run `python3 tools/make_sprites.py`
  (and `tools/make_icon.py` for the icon); both need Pillow.

## Staying light

Boo has no running loop. After each update the ghost says when it could next look different
(`Ghost.nextUpdate`) and the app sleeps until then: 2-3 times a second at rest, 30-60 only while
moving. macOS reports the pointer arriving, drawing is one 112x100 bitmap that the GPU scales up,
and everything stops while the display is off. Keep it that way: no polling, no fixed-rate timers.
