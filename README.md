# p'lisp for Unreal Engine

Clojure-style scripting for Unreal Engine 5, with an nREPL into the running game. Attach a `.plisp` script to
an actor, press Play, connect Calva or CIDER, and change the game while it runs: no compile, state kept.

**Status: tracer.** This is the first, throwaway cut that answers the questions in the plan before the real
plugin is built. It works in C++ projects on macOS and Windows.

## Try it

1. Build the p'lisp library (needs Rust): `PLISP_SRC=<path to a playplisp/plisp checkout> tools/build-plisp-capi.sh mac`
   (on Windows, `win64`, cross-built on Linux).
2. Open `PlispTracer.uproject`. Unreal asks to build the modules: say yes.
3. Press Play. The Output Log shows `nREPL listening on 127.0.0.1:7888`.
4. In the console (the backtick key), type `plisp.bench 1000`: 1,000 cubes run `Plisp/bench.plisp`, and the
   log prints the time per frame every 2 seconds.
5. For the demo, type `plisp.bench 200 Plisp/orbiter.plisp`: 200 cubes orbit.
6. In VS Code with Calva, open this folder, run "Connect to a running REPL Server" (generic), and pick the port
   from `.nrepl-port`. Evaluate forms in `Plisp/orbiter.plisp` while the game runs.

## A script

```clojure
(ns demo.orbiter
  (:require [plisp.unreal :as ue]))

(def radius 30.0)

(defn begin-play [self state]
  (assoc state :origin (ue/location self) :t 0.0))

(defn tick [self state dt]
  (let [t (+ (:t state) dt)
        [x y z] (:origin state)]
    (ue/set-location! self [(+ x (* radius (ue/cos t))) (+ y (* radius (ue/sin t))) z])
    (assoc state :t t)))
```

## Use it in your level

1. Select any actor in the level, click **Add**, and pick **p'lisp Script**.
2. In the Details panel, set **Script** to a `.plisp` file in the project's `Plisp/` folder.
3. Optional: set **State** to an EDN map, such as `{:radius 300.0}`. `begin-play` gets it as `state`, so each
   placed actor can have its own values.
4. Press Play. Script errors show on screen in red and in the Output Log; the actor waits until you save a fix.
5. Connect Calva to the port in `.nrepl-port` (7888). Each Play starts a fresh p'lisp instance, so reconnect
   after you stop and start Play.

## Functions a script can define

| Function | When |
|---|---|
| `(begin-play self state)` | The actor begins play. Returns the state |
| `(tick self state dt)` | Every frame. Returns the state |
| `(end-play self state reason)` | The actor leaves (`:destroyed`, `:end-play-in-editor`, ...) |
| `(on-begin-overlap self state other)` | Another actor starts to overlap this one. Returns the state |
| `(on-end-overlap self state other)` | It stops overlapping. Returns the state |
| `(on-hit self state other hit)` | A blocking hit; `hit` is `{:impulse [x y z] :location [x y z] :normal [x y z]}`. Turns on "Simulation Generates Hit Events" for the actor |

The plugin listens only for the events a script defines, so the others cost nothing. Blueprint can call any
other function with **Call Script** on the component.

**Keys and mouse** are read in `tick`: `(ue/key-down? :w)`, `(ue/key-pressed? :space-bar)`,
`(ue/key-released? "LeftMouseButton")`, `(ue/key-value "Gamepad_LeftX")`, `(ue/mouse-delta)`. Key names are
Unreal's (`EKeys`), in any case, with or without dashes. `(ue/print ...)` writes on screen in Play.

## What's in the tracer

- `UPlispSubsystem`: one p'lisp instance per game instance (a fresh one at each Play), nREPL on 127.0.0.1 only,
  polled once per frame on the game thread, and every script's `tick` in one call per frame.
- `UPlispComponent` ("p'lisp Script"): runs one namespace on its actor, with its starting state and events.
- `plisp.unreal`: `location`, `set-location!`, `add-offset!`, `rotation`, `dt`, `time`, `sin`, `cos`, `log`,
  `spawn-mesh`, `destroy`, `find-all`, `component`, `print`, the input functions above, and the reflective
  `call`, `call-static`, `get`, `set!`, which reach anything Blueprint can.
- Calls that the engine makes while p'lisp is running (a script destroys an actor, a move starts an overlap) wait
  until p'lisp returns, then run in order.
- Scripts reload when saved.
- `tests/prelude_test.c`: the p'lisp half, tested against the real C library with no engine
  (`tools/test-prelude.sh`).
- `PLisp.PIE.StartStop` (editor automation test): places scripted actors in a new level, then starts and stops
  Play 20 times, checking ticks, overlap and hit events, a script that destroys its own actor, the Details-panel
  state, keys, and that nREPL comes back on the same port. Run it with no window (`tools/run-editor-tests.sh`).

MIT licence.
