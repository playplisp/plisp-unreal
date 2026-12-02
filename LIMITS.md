# Known limits

p'lisp for Unreal is new. This is what works, what is untested, and what is missing.

## Platforms and engine versions

| | Status |
|---|---|
| Unreal Engine 5.8, macOS on Apple silicon | Tested: the editor tests pass (20 Play sessions; scripts, events, keys, nREPL) and the demo runs |
| Unreal Engine 5.8, macOS on Intel | The library is universal, but nobody has tried it |
| Windows (Win64) | The library is cross-built on Linux and **untested**. If you try it, please [open an issue](https://github.com/playplisp/plisp-unreal/issues) with what happened, good or bad |
| Unreal Engine 5.4 to 5.7 | Probably builds (no 5.8-only API on purpose), untested |
| Linux, Android, iOS, consoles | Not yet |
| Packaged (cooked) builds | Untested. The library is listed for staging, and scripts under `Plisp/` are not packaged yet |

## Speed

Scripts run in an interpreter. On an M3 Pro, one scripted actor with a small `tick` costs about 40 µs per frame,
so a few hundred scripted actors fit in a 60 fps frame, and 1,000 do not (about 40 ms). Use p'lisp for game logic
and live tuning, not for thousands of actors each frame. A faster runtime is planned.

## How it works today

- One p'lisp instance per game instance. Stopping Play throws it away; the next Play starts clean, and your
  editor reconnects. State in `def`s does not survive Stop.
- nREPL listens on 127.0.0.1 only (port 7888, or a free port when 7888 is taken), in the editor's Play and in
  Development builds. Shipping builds have no nREPL.
- `ue/call`, `ue/get` and `ue/set!` reach every reflected function and property by name, including ones that
  Blueprint cannot see or may only read. That is handy for live work and easy to misuse; prefer what Blueprint
  exposes. `ue/call-static` runs static functions only.
- A function you add over nREPL that the script did not have before (a new `end-play` or `on-hit`) starts
  working when you save the file. Changes to existing functions take effect at once.
- nREPL has no password, because it listens on this computer only, but any program on the computer can use it.
  Never give players a Development build; ship Shipping builds, which have no nREPL.
- A Blueprint or C++ function that a script calls cannot call back into p'lisp (Call Script) during that call.
  Engine events that happen during a script call (an overlap a move starts, a destroyed actor's `end-play`) are
  queued and run right after it.
- Numbers you type are exact decimals in p'lisp (`0.1` is exactly one tenth); they become doubles when they reach
  the engine.

## Missing (planned)

- Typed fields in the Details panel for a script's settings (today: one EDN **State** map per actor).
- Script signals that Blueprint can bind to, and Blueprint nodes to evaluate p'lisp.
- A REPL tab inside the editor, and an nREPL for the editor itself without Play.
- Scripts as Unreal assets, so they cook into packaged games.
- A notarized Mac library. Today a downloaded zip needs `xattr -dr com.apple.quarantine <folder>` once, or macOS
  offers to move the library to the Trash. The release workflow signs and notarizes it as soon as the project
  has an Apple Developer ID.
- A Fab listing with prebuilt binaries for Blueprint-only projects.
