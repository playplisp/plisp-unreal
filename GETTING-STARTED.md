# Getting started: p'lisp in Unreal in five minutes

You need Unreal Engine 5.8 on a Mac with Xcode or on Windows with Visual Studio 2022 (C++ workload), and VS Code with the Calva extension. The demo is a C++ project,
so the first open compiles the plugin; that takes a few minutes once.

## 1. Get the demo

Download `plisp-unreal-demo-<version>.zip` from the
[releases page](https://github.com/playplisp/plisp-unreal/releases) and unzip it.

**On a Mac, do this before you open the project.** The p'lisp library is not signed by Apple yet. If you skip
this step, macOS shows a box saying it "can't check libplisp_capi.dylib for malicious software" and offers
**Move to Trash**. Click **Done** (not Move to Trash), quit Unreal, and do this step. The library is ours, and
its source is public at https://github.com/playplisp/plisp.

In Terminal, clear the download mark from the unzipped folder once:

```sh
xattr -dr com.apple.quarantine ~/Downloads/plisp-unreal-demo-<version>
```

(Or clone this repository with git instead of downloading the zip; then build the library with
`PLISP_SRC=<a playplisp/plisp checkout> tools/build-plisp-capi.sh mac`, which needs Rust.)

## 2. Open it and press Play

1. Double-click `PlispTracer.uproject`. If Unreal asks which engine to use, pick 5.8. It says the modules are
   missing and asks to rebuild them: click **Yes**.
2. Press **Play**. The demo builds itself from `Plisp/scenes/demo.plisp`: 200 cubes orbit under a fixed camera.
3. Press **Space**. A cube drops through the orbiting cubes. The gate under the field counts what falls
   through it, and says so on screen.

If nothing appears, open **Window > Output Log** and filter on `LogPlisp`. Script errors also show on screen in red.

## 3. Connect your editor

1. Open the unzipped folder in VS Code.
2. Run **Calva: Connect to a Running REPL Server in the Project** (Cmd+Shift+P), pick **Generic**, and accept
   port **7888** (Calva reads it from `.nrepl-port`).
3. Leave the game running. Each Play starts a fresh p'lisp instance, so connect again after you stop and press
   Play again.

## 4. Change the game while it runs

Open `Plisp/orbiter.plisp`. Each step: edit, then put the cursor in the form and press **Option+Enter**.

1. Change `(def radius 30.0)` to `(def radius 300.0)` and evaluate it. The grid bursts into a swirl. Every cube
   keeps its place in its orbit: the state lives on.
2. In `tick`, replace the `z` in the `set-location!` vector with `(+ z (* 80 (ue/sin (* 2 t))))` and evaluate the
   `defn`. The swirl bobs.
3. Add this at the end of the file, inside a `comment` block so a save or the next Play never runs it, and
   evaluate the inner form:
   ```clojure
   (comment
     (dotimes [i 20] (ue/spawn "StaticMeshActor" [(+ 640 (* 120 (rem i 4))) (+ -270 (* 120 (quot i 4))) 900] {:mesh "/Engine/BasicShapes/Cube" :scale 0.4 :physics true})))
   ```
   Cubes rain onto the swirl.
4. Save the file. The plugin reloads saved scripts on its own. A save is also how a new function reaches the
   actors: `tick` changes take effect at once, but an event function you add (such as `on-hit`) starts working
   after the save.

Stop Play to reset everything. The files keep your edits.

## 5. Script your own actor

1. Select any actor in the level, click **Add**, and choose **p'lisp Script**.
2. Set **Script** to a `.plisp` file in the `Plisp/` folder, for example `Plisp/events.plisp`.
3. Optionally set **State** to an EDN map such as `{:label "door"}`. The script's `begin-play` gets it.
4. Press Play.

A script is a namespace with any of these functions. Each returns the actor's next state, a map.

```clojure
(ns game.spinner
  (:require [plisp.unreal :as ue]))

(defn begin-play [self state]
  (assoc state :t 0.0))

(defn tick [self state dt]
  (let [t (+ (:t state) dt)]
    (ue/call self :set-actor-rotation {:pitch 0.0 :yaw (* 90 t) :roll 0.0} false)
    (assoc state :t t)))

(defn on-hit [self state other hit]
  (ue/print "hit by" other)
  state)
```

`ue/call`, `ue/get` and `ue/set!` reach any function or property that Blueprint can, by its name in kebab case.
The README lists every function in `plisp.unreal`.

## 6. Your own project

**No compiler (Blueprint projects too):** download the prebuilt plugin for Unreal 5.8 from the
[releases page](https://github.com/playplisp/plisp-unreal/releases), `plisp-plugin-win64-5.8.zip` on Windows or
`plisp-plugin-mac-5.8.zip` on a Mac. Unzip it into your project's `Plugins` folder, so that you have
`Plugins/PLisp/PLisp.uplugin`, and open the project. On a Mac, clear the download mark first, as in step 1:
`xattr -dr com.apple.quarantine <your project>/Plugins/PLisp`. Your project needs no Visual Studio, no Xcode and
no C++ class.

**From source** (any 5.x engine, or to change the plugin): copy `Plugins/PLisp` (or unzip
`plisp-unreal-plugin-<version>.zip`) into your project's `Plugins` folder. The project needs at least one C++
class, because Unreal compiles source plugins only in C++ projects; in a Blueprint project, add one with
**Tools > New C++ Class** first. To build your level from code as the demo does, set
**Project Settings > Plugins > p'lisp > Startup Script**.

What works and what doesn't yet: [LIMITS.md](LIMITS.md).
