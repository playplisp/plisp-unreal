/* The p'lisp half of the plugin, tested against the real C library with stub host functions, no engine:
 * tools/test-prelude.sh. Runs the prelude, bench.plisp and orbiter.plisp; times the batched step against one
 * crossing per actor; checks hot reload, error isolation and nREPL. Tracer questions 2 and 4 (unreal-scripting.md §12). */
#include "plisp.h"
#include "plisp_nrepl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#ifndef N
#define N 1000
#endif
static double pos[N + 2][3];

static char *slurp(const char *path) {
  FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
  fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
  char *b = malloc(n + 1); fread(b, 1, n, f); b[n] = 0; fclose(f); return b;
}
static plisp_val KW;
static int64_t id_of(plisp *p, plisp_val v) { plisp_val i; int64_t n = 0; plisp_get(p, v, KW, &i); plisp_to_int(p, i, &n); return n; }
static plisp_status loc(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) { return plisp_doubles(p, pos[id_of(p, a[0])], 3, o); }
static plisp_status setloc(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) {
  size_t g; double *d = pos[id_of(p, a[0])];
  if (plisp_to_doubles(p, a[1], d, 3, &g) == PLISP_OK) return PLISP_OK;
  for (int i = 0; i < 3; i++) { plisp_val it; char b[64]; size_t l; plisp_nth(p, a[1], i, &it);
    if (plisp_to_double(p, it, &d[i]) != PLISP_OK) { plisp_print_edn(p, it, b, sizeof b, &l); d[i] = strtod(b, NULL); } }
  return PLISP_OK; }
static plisp_status fsin(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) { double x; plisp_to_double(p, a[0], &x); return plisp_double(p, sin(x), o); }
static plisp_status fcos(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) { double x; plisp_to_double(p, a[0], &x); return plisp_double(p, cos(x), o); }
static plisp_status flog(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) {
  for (size_t i = 0; i < n; i++) { char b[512]; size_t l; if (plisp_to_string(p, a[i], b, sizeof b, &l) != PLISP_OK) plisp_print_edn(p, a[i], b, sizeof b, &l); printf("%s ", b); }
  printf("\n"); return PLISP_OK; }
static void chk(plisp *p, plisp_status s, const char *what) { if (s != PLISP_OK) { printf("FAIL %s: %d %s\n", what, s, plisp_error(p)); exit(1); } }
static void ev(plisp *p, const char *src, const char *what) { plisp_val o; chk(p, plisp_eval(p, src, strlen(src), &o), what); }
static void show(plisp *p, const char *src) { plisp_val o; char b[1024]; size_t l; chk(p, plisp_eval(p, src, strlen(src), &o), src); plisp_print_edn(p, o, b, sizeof b, &l); printf("%s => %s\n", src, b); }

static plisp_status nokey(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) { return plisp_bool(p, false, o); }

int main(int argc, char **argv) {
  const char *root = argv[1];
  plisp_config cfg = {5000000, 0}; plisp *p; chk(NULL, plisp_open(&cfg, &p), "open");
  plisp_register(p, "plisp.unreal", "location", loc, 0);
  plisp_register(p, "plisp.unreal", "set-location!", setloc, 0);
  plisp_register(p, "plisp.unreal", "sin", fsin, 0);
  plisp_register(p, "plisp.unreal", "cos", fcos, 0);
  plisp_register(p, "plisp.unreal", "log", flog, 0);
  plisp_register(p, "plisp.unreal", "print", flog, 0);
  plisp_register(p, "plisp.unreal", "key-pressed?", nokey, 0);
  char path[1024];
  snprintf(path, sizeof path, "%s/Plugins/PLisp/Resources/Prelude/plisp-exports.plisp", root); ev(p, slurp(path), "exports");
  snprintf(path, sizeof path, "%s/Plugins/PLisp/Resources/Prelude/plisp-unreal.plisp", root); ev(p, slurp(path), "prelude");
  snprintf(path, sizeof path, "%s/Plisp/bench.plisp", root); ev(p, slurp(path), "bench.plisp");
  snprintf(path, sizeof path, "%s/Plisp/orbiter.plisp", root); ev(p, slurp(path), "orbiter.plisp");
  plisp_keyword(p, "ue/id", 5, &KW);
  plisp_val step, add, run; plisp_eval(p, "plisp.unreal.rt/step", 20, &step); plisp_eval(p, "plisp.unreal.rt/add!", 20, &add); plisp_eval(p, "plisp.unreal.rt/run", 19, &run);
  for (int i = 1; i <= N; i++) {
    plisp_frame f = plisp_frame_push(p);
    plisp_val a[4], kv[2] = {KW, 0}, out;
    plisp_int(p, i, &a[0]);
    const char *ns = i == N ? "demo.orbiter" : "tracer.bench";
    plisp_string(p, ns, strlen(ns), &a[1]);
    plisp_int(p, i, &kv[1]); plisp_map(p, kv, 1, &a[2]); plisp_map(p, NULL, 0, &a[3]);
    pos[i][0] = i; pos[i][1] = 0; pos[i][2] = 200;
    chk(p, plisp_call(p, add, a, 4, &out), "add!");
    if (out != PLISP_NIL) { char b[512]; size_t l; plisp_print_edn(p, out, b, sizeof b, &l); printf("add! error: %s\n", b); return 1; }
    plisp_frame_pop(p, f);
  }
  struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
  int frames = 60;
  for (int k = 0; k < frames; k++) {
    plisp_frame f = plisp_frame_push(p); plisp_val dt, errs; size_t ne = 0;
    plisp_double(p, 1.0 / 60, &dt);
    chk(p, plisp_call(p, step, &dt, 1, &errs), "step");
    plisp_count(p, errs, &ne); if (ne) { char b[512]; size_t l; plisp_print_edn(p, errs, b, sizeof b, &l); printf("step errors: %s\n", b); return 1; }
    plisp_frame_pop(p, f);
  }
  clock_gettime(CLOCK_MONOTONIC, &t1);
  double ms = ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / frames;
  printf("batched step: %.3f ms/frame for %d actors\n", ms, N);
  printf("bench cube 1 z after 1 s: %.3f (expect 230)\n", pos[1][2]);
  printf("orbiter: [%.1f %.1f %.1f]\n", pos[N][0], pos[N][1], pos[N][2]);
  /* per-actor crossings */
  clock_gettime(CLOCK_MONOTONIC, &t0);
  for (int k = 0; k < 10; k++) for (int i = 1; i <= N; i++) {
    plisp_frame f = plisp_frame_push(p); plisp_val a[3], dt, out;
    plisp_int(p, i, &a[0]); plisp_string(p, "tick", 4, &a[1]); plisp_double(p, 1.0/60, &dt); plisp_vector(p, &dt, 1, &a[2]);
    chk(p, plisp_call(p, run, a, 3, &out), "run"); plisp_frame_pop(p, f);
  }
  clock_gettime(CLOCK_MONOTONIC, &t1);
  printf("per-actor crossings: %.3f ms/frame\n", ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 10);
  /* hot reload: redefine tick, then reloaded! */
  ev(p, "(ns tracer.bench (:require [plisp.unreal :as ue])) (defn tick [self state dt] (ue/set-location! self [0.0 0.0 999.0]) state)", "reload");
  ev(p, "(plisp.unreal.rt/reloaded! \"tracer.bench\")", "reloaded!");
  { plisp_val dt, e; plisp_double(p, 0.016, &dt); chk(p, plisp_call(p, step, &dt, 1, &e), "step2"); size_t ne=0; plisp_count(p,e,&ne); if(ne){plisp_val f0; plisp_nth(p,e,0,&f0); printf("step2 errors %zu: ",ne); flog(p,&f0,1,NULL,NULL);} }
  printf("after reload cube 1 z: %.1f (expect 999)\n", pos[1][2]);
  /* an error in one script */
  ev(p, "(ns tracer.bench) (defn tick [self state dt] (throw (ex-info \"boom\" {})))", "bad");
  ev(p, "(plisp.unreal.rt/reloaded! \"tracer.bench\")", "reloaded2");
  { plisp_val dt, e; size_t ne = 0; plisp_double(p, 0.016, &dt); chk(p, plisp_call(p, step, &dt, 1, &e), "step3"); plisp_count(p, e, &ne); printf("errors after a bad tick: %zu (expect %d); first: ", ne, N - 1); plisp_val f0; plisp_nth(p, e, 0, &f0); flog(p, &f0, 1, NULL, NULL); }
  { plisp_val dt, e; size_t ne = 0; plisp_double(p, 0.016, &dt); chk(p, plisp_call(p, step, &dt, 1, &e), "step4"); plisp_count(p, e, &ne); printf("errors next frame: %zu (expect 0: failed actors wait)\n", ne); }
  show(p, "(count @plisp.unreal.rt/objects)");
  /* events: which ones a namespace listens for, and an on-hit with its hit map */
  snprintf(path, sizeof path, "%s/Plisp/events.plisp", root); ev(p, slurp(path), "events.plisp");
  show(p, "(plisp.unreal.rt/handles \"demo.events\")");
  show(p, "(plisp.unreal.rt/handles \"demo.orbiter\")");
  show(p, "(plisp.unreal.rt/handles \"no.such.ns\")");
  {
    plisp_frame f = plisp_frame_push(p);
    plisp_val a[4], kv[2] = {KW, 0}, out;
    plisp_int(p, N + 1, &a[0]); plisp_string(p, "demo.events", 11, &a[1]);
    plisp_int(p, N + 1, &kv[1]); plisp_map(p, kv, 1, &a[2]);
    const char *edn = "{:label \"gate\"}"; chk(p, plisp_read_edn(p, edn, strlen(edn), &a[3]), "state edn");
    chk(p, plisp_call(p, add, a, 4, &out), "add! events");
    plisp_val hitkv[2], hit, items[2], r[3];
    plisp_keyword(p, "impulse", 7, &hitkv[0]); double imp[3] = {0, 0, 5}; plisp_doubles(p, imp, 3, &hitkv[1]);
    plisp_map(p, hitkv, 1, &hit);
    items[0] = a[2]; items[1] = hit; /* the "other" actor: itself, for the test */
    plisp_int(p, N + 1, &r[0]); plisp_string(p, "on-hit", 6, &r[1]); plisp_vector(p, items, 2, &r[2]);
    chk(p, plisp_call(p, run, r, 3, &out), "on-hit"); if (out != PLISP_NIL) { printf("on-hit error: "); flog(p, &out, 1, NULL, NULL); return 1; }
    plisp_int(p, N + 1, &r[0]); plisp_string(p, "on-begin-overlap", 16, &r[1]); plisp_vector(p, items, 1, &r[2]);
    chk(p, plisp_call(p, run, r, 3, &out), "on-begin-overlap"); if (out != PLISP_NIL) { printf("overlap error: "); flog(p, &out, 1, NULL, NULL); return 1; }
    plisp_frame_pop(p, f);
  }
  { char q[64]; snprintf(q, sizeof q, "(plisp.unreal.rt/state-of %d)", N + 1); show(p, q); }
  /* nREPL */
  plisp_nrepl *n; chk(p, plisp_nrepl_start(p, 0, &n), "nrepl"); uint16_t port; plisp_nrepl_port(n, &port);
  FILE *pf = fopen("port", "w"); fprintf(pf, "%d", port); fclose(pf);
  printf("nrepl port %d\n", port); fflush(stdout);
  for (int k = 0; k < 400; k++) { plisp_nrepl_poll(n, 10); }
  show(p, "demo.orbiter/radius"); show(p, "(do (in-ns (quote user)) nil)");
  plisp_nrepl_stop(n); plisp_free(p); printf("ok\n"); return 0;
}
