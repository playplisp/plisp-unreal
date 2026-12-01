# Recording the Orbit GIF (by hand)

About 10 minutes on the Mac. You type the edits yourself; nothing is automated. For phones: a 4:5 portrait frame
with the game on top and the code underneath.

## Before

1. Build once (skip if nothing changed): `"/Users/Shared/Epic Games/UE_5.8/Engine/Build/BatchFiles/Mac/Build.sh" PlispTracerEditor Mac Development -project="$PWD/PlispTracer.uproject" -NoHotReloadFromIDE`
2. Start the game in the top-left corner:
   `"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$PWD/PlispTracer.uproject" -game -windowed -ResX=840 -ResY=473 -WinX=0 -WinY=33 -PlispBench=200 -PlispScript=Plisp/orbiter.plisp`
   200 cubes appear in a grid under a fixed camera. Move the log window out of the way.
3. Open `Plisp/orbiter.plisp` in VS Code and put the window under the game: x 0, y 538, 840 × 577. The workspace
   settings (font 16, no sidebars) only apply if `.vscode/settings.json` exists locally. Check that the file shows
   `(def radius 30.0)`.
4. In VS Code: Cmd+Shift+P, **Calva: Connect to a Running REPL Server in the Project**, **Generic**, port **7888**.
   Close any output panel Calva opens (Cmd+J).

## Record (about 25 seconds)

5. Cmd+Shift+5, **Record Selected Portion**, box at x 0, y 65, 840 × 1050. Start.
6. Change `30.0` to `300.0` on the radius line, then Option+Enter. The grid bursts into a swirl.
7. In `tick`, replace the lone `z` in the `set-location!` vector with `(+ z (* 80 (ue/sin (* 2 t))))`, then
   Option+Enter with the cursor inside the `defn`. The swirl bobs.
8. At the end of the file, paste and evaluate:
   `(dotimes [i 20] (ue/spawn-mesh "/Engine/BasicShapes/Cube" [(+ 640 (* 120 (rem i 4))) (+ -270 (* 120 (quot i 4))) 900] {:physics true}))`
   Cubes rain onto the swirl.
9. Stop the recording. Close the file without saving.

## Another take

Quit the game (Cmd+Q) and start again from step 2; the spawned cubes live only in the running game.

## Known

- Calva underlines the `ns` name (its linter does not know p'lisp); cosmetic.
- An automated take on 2026-12-01 (writing each version to disk, the game hot-reloading) exists as
  `~/Documents/GitHub/plisp-unreal-media/` on the Mac, but it looks worse than typing; use it only as a fallback.
