# p'lisp for Unreal Engine

Clojure-style scripting for Unreal Engine 5, with an nREPL into the running game. Attach a `.plisp` script to
an actor, press Play, connect Calva or CIDER, and change the game while it runs: no compile, state kept.

**Status: early.** Tested on Unreal Engine 5.8 on macOS and Windows. See
[LIMITS.md](LIMITS.md).

## Try it

Download the demo from [Releases](https://github.com/playplisp/plisp-unreal/releases), open
`PlispTracer.uproject`, press Play, and follow [GETTING-STARTED.md](GETTING-STARTED.md): five minutes from unzip
to changing a running game from VS Code.

**Your own project, no compiler:** the releases also carry the plugin prebuilt for Unreal 5.8 on Windows and
Mac. Unzip it into your project's `Plugins` folder; it works in Blueprint-only projects
([GETTING-STARTED.md](GETTING-STARTED.md#6-your-own-project)).

From a clone instead: build the p'lisp library with
`PLISP_SRC=<a playplisp/plisp checkout> tools/build-plisp-capi.sh mac` (needs Rust), then open the project.

**Benchmark:** in the game's console (the backtick key), `plisp.bench 1000` spawns 1,000 cubes running
`Plisp/bench.plisp` and logs the time per frame. **The GIF:** [RECORDING.md](RECORDING.md).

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
3. The script's exports appear under **Exports** as typed fields: a slider for a number with bounds, a text box,
   a check box, a vector, an actor or asset picker. Each placed actor has its own values, and `begin-play` gets
   them in `state`. Edit them while playing (select the actor in the Outliner during Play) and the running script
   sees the new value at once. Optional: **State** takes an EDN map, such as `{:label "door"}`, for anything else.
4. Press Play. Script errors show on screen in red and in the Output Log; the actor waits until you save a fix.
5. Connect Calva to the port in `.nrepl-port` (7888). Each Play starts a fresh p'lisp instance, so reconnect
   after you stop and start Play.

## Exports and signals

```clojure
(def ^{:export [:double {:min 0 :max 30}]} radius 10.0)  ; a slider from 0 to 30
(def ^:export lives 3)                                   ; an integer, typed from the default
(def ^{:export [:enum :red :blue]} team :red)            ; one of the names
(def ^{:export [:engine/node "Actor"]} target nil)       ; an actor in the level

(ue/defsignal :scored [:points [:int] :by [:engine/node "Actor"]])
(defn on-begin-overlap [self state other]
  (ue/emit self :scored (:lives state) other)            ; Blueprint: On p'lisp Signal on the component
  state)
```

The value of an export lives in each actor's state under its keyword (`(:radius state)`); the `def` holds the
default. The editor reads exports from the file without running it, and a saved file updates the fields: values
you changed stay, the rest follow the new defaults. Schemas: `docs/design/data-schemas.md` in the p'lisp repo.
In Blueprint, bind **On p'lisp Signal** and read its arguments with the **p'lisp|Signal** functions.

**The editor's own REPL.** With no Play running, connect to port 7889: that instance acts on the level open in
the editor, for example `(count (ue/find-all "StaticMeshActor"))`. Play has its own instance on 7888.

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

## What's in it

- `UPlispSubsystem`: one p'lisp instance per game instance (a fresh one at each Play), nREPL on 127.0.0.1 only,
  polled once per frame on the game thread, and every script's `tick` in one call per frame.
- A **Startup Script** (Project Settings > Plugins > p'lisp) runs when play starts and can build the level from
  code: the demo's `Plisp/scenes/demo.plisp` places everything you see.
- `UPlispComponent` ("p'lisp Script"): runs one namespace on its actor, with its starting state and events.
- `plisp.unreal`: `location`, `set-location!`, `add-offset!`, `rotation`, `dt`, `time`, `sin`, `cos`, `log`,
  `spawn` (any actor class, with `:mesh`, `:scale`, `:rotation`, `:physics`, `:overlaps`, `:script` and `:state`),
  `spawn-mesh`, `destroy`, `find-all`, `component`, `player`, `print`, the input functions above, and the
  reflective `call`, `call-static`, `get`, `set!`, which reach anything Blueprint can. On a script's own `self`
  they reach its actor.
- Calls that the engine makes while p'lisp is running (a script destroys an actor, a move starts an overlap) wait
  until p'lisp returns, then run in order.
- Scripts reload when saved.
- `tests/prelude_test.c`: the p'lisp half, tested against the real C library with no engine
  (`tools/test-prelude.sh`).
- `PLisp.PIE.StartStop` (editor automation test): places scripted actors in a new level, then starts and stops
  Play 20 times, checking ticks, overlap and hit events, a script that destroys its own actor, the Details-panel
  state, keys, and that nREPL comes back on the same port. `PLisp.Sample.Scene` plays the demo scene and drops a
  cube. Run both with no window: `tools/run-editor-tests.sh` on a Mac, `tools\run-editor-tests.ps1` on Windows.
- CI (Linux, every push) tests the p'lisp half against the real library: `tests/prelude_test.c` and
  `tests/scene_test.c`. Releases (`v*` tags) build the Mac and Windows libraries and attach the demo and plugin
  zips. The prebuilt plugins (`plisp-plugin-<platform>-5.8.zip`) are built with Unreal's BuildPlugin and tested
  in a Blueprint-only project before they are attached.

MIT licence. The bundled p'lisp library and its Rust dependencies: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).


## Support p'lisp

If p'lisp is useful to you, you can support it on Ko-fi: https://ko-fi.com/playplisp
