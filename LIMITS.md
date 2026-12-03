# Known limits

p'lisp for Unreal is new. This is what works, what is untested, and what is missing.

## Platforms and engine versions

| | Status |
|---|---|
| Unreal Engine 5.8, macOS on Apple silicon | Tested: the editor tests pass (20 Play sessions; scripts, events, keys, nREPL) and the demo runs |
| Unreal Engine 5.8, macOS on Intel | The library is universal, but nobody has tried it |
| Unreal Engine 5.8, Windows (Win64) | Tested: the editor tests pass (20 Play sessions; scripts, events, keys, nREPL), the demo runs standalone, and the editor build has no warnings |
| Prebuilt plugin, Unreal Engine 5.8 (Win64, macOS) | Tested: loads in a Blueprint-only project with no compiler, and the demo scene test passes there. Prebuilt only for 5.8; other versions build from source |
| Unreal Engine 5.4 to 5.7 | Probably builds (no 5.8-only API on purpose), untested |
| Unreal Engine 5.8, Linux (x86_64, Fedora) | Tested: the editor tests pass headless (20 Play sessions, the demo scene, exports and signals). Build the library first with `tools/build-plisp-capi.sh linux` (needs Rust); no prebuilt Linux plugin yet |
| Android, iOS, consoles | Not yet |
| Packaged (cooked) builds | Tested on macOS (Development): the scripts in `Plisp/` and the prelude ship as loose files, and nREPL runs. Package with `-pak`. Everything in `Plisp/` ships, so keep scratch files elsewhere |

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

- Exports: an enum shows as a name field (a wrong name goes back to the default) rather than a drop-down;
  `:export/group` categories are not shown; a p'lisp Script inside a Blueprint class reads its exports only
  when placed in a level.
- Signal arguments reach Blueprint as text plus objects, read with the p'lisp|Signal functions, not as typed
  pins on the event node.
- `ue/defsignal` takes keywords (`(ue/defsignal :hit [:damage [:int]])`), because this embed has no macros.
- Signal names are shared by every script in a world: two scripts that declare `:hit` with different arguments overwrite each other.
- A REPL tab inside the editor (the editor's nREPL on 7889 works today), and Blueprint nodes to evaluate p'lisp.
- Scripts as Unreal assets (today they ship as loose files next to the game).
- A notarized Mac library. Today a downloaded zip needs `xattr -dr com.apple.quarantine <folder>` once, or macOS
  offers to move the library to the Trash. The release workflow signs and notarizes it as soon as the project
  has an Apple Developer ID.
- A Fab listing with prebuilt binaries for Blueprint-only projects.
