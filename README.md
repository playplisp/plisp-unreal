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

(def radius 200.0)

(defn begin-play [self state]
  (assoc state :origin (ue/location self) :t 0.0))

(defn tick [self state dt]
  (let [t (+ (:t state) dt)
        [x y z] (:origin state)]
    (ue/set-location! self [(+ x (* radius (ue/cos t))) (+ y (* radius (ue/sin t))) z])
    (assoc state :t t)))
```

Add a **Plisp** component to an actor and set its Script to `Plisp/orbiter.plisp`.

## What's in the tracer

- `UPlispSubsystem`: one p'lisp instance per game instance (a fresh one at each Play), nREPL on 127.0.0.1 only,
  polled once per frame on the game thread, and every script's `tick` in one call per frame.
- `UPlispComponent`: runs one namespace on its actor (`begin-play`, `tick`, `end-play`).
- `plisp.unreal`: `location`, `set-location!`, `add-offset!`, `rotation`, `dt`, `time`, `sin`, `cos`, `log`,
  `spawn-mesh`, `destroy`, `find-all`, `component`, and the reflective `call`, `call-static`, `get`, `set!`, which
  reach anything Blueprint can.
- Scripts reload when saved.
- `tests/prelude_test.c`: the p'lisp half, tested against the real C library with no engine
  (`tools/test-prelude.sh`).

MIT licence.
