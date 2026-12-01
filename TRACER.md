# Tracer notes

Questions from the plan (`docs/design/unreal-scripting.md` §12 in the p'lisp repo) and what is known so far.

## Measured without the engine (Linux container, tests/prelude_test.c, real plisp-capi)

| Case | 100 actors | 1,000 actors |
|---|---|---|
| Empty `tick`, first runtime (one `swap! assoc-in` per actor) | 1.6 ms/frame | 56 ms/frame |
| Empty `tick`, runtime that builds the table in one pass | 1.1 ms/frame | 8.7 ms/frame |
| `bench.plisp` tick (read location, add velocity, write), one crossing per frame | 4.4 ms/frame | 48–56 ms/frame |
| Same, one crossing per actor | 7–8 ms/frame | 83–113 ms/frame |

- **An assoc into a map that is shared copies it.** In calc-core, `(assoc m k v)` on a 1,000-entry map that
  something else also holds costs about 47 µs, and 4,000 entries cost about 180 µs. Building a map with `reduce`
  is fast. So a runtime that does one `swap!` per actor is O(actors²) per frame. The fix (in the prelude) builds
  the next table with `into` once per frame. The Unity plugin's runtime has the same shape.
- **The interpreter is the cost, not the crossing.** A small `tick` takes about 40–50 µs here. The 2 ms target
  for 1,000 actors is about 25 times away. The numbers on an Apple-silicon Mac come with the engine run.
- **Exact numbers.** A literal such as `[0.0 0.0 999.0]` is exact (CADR-0237), and `plisp_to_doubles` refuses it
  (CADR-0243). The host reads such items through their EDN text instead.
- Hot reload (`reloaded!`), error isolation (a bad `tick` fails only its actors, and they wait for a reload) and
  nREPL eval into a script's namespace work.

## Measured on an Apple M3 Pro (18 GB), same test, universal dylib

| Case | 100 actors | 1,000 actors |
|---|---|---|
| `bench.plisp` tick, one crossing per frame | 3.4 ms/frame | 33 ms/frame |
| Same, one crossing per actor | 3.6 ms/frame | 57 ms/frame |

About 33 µs per actor per frame, linear. At 60 fps a frame has 16.7 ms, so about 500 scripted actors fit today.
The library builds as a 6.3 MB universal dylib in about 37 s.

## Still to run with the engine (his Mac)

1. The library loads in the editor and is staged into a packaged Development build.
2. 100 and 1,000 actors in PIE (`plisp.bench`), with `plisp.PerActor` 0 and 1; one reflective `ue/call` against a
   fast native.
3. Start and stop PIE 20 times; two-player PIE gets two ports.
4. Save from VS Code while the editor is in the background; Calva eval; eval while paused.
5. Live Coding of project C++ during PIE.
6. A destroyed actor reads nil.
7. Disk and first-open time.
