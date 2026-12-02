/* Exports and signals in the prelude, against the real C library with stub host functions (tools/test-prelude.sh). */
#include "plisp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int signals = 0, fails = 0;
static char last_signal[256];
static plisp_status stub(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) {
  if (!strcmp(u, "signal!")) { signals++; char b[200], c[200]; size_t l, m; plisp_print_edn(p, a[1], b, sizeof b, &l);
    plisp_print_edn(p, a[2], c, sizeof c, &m); snprintf(last_signal, sizeof last_signal, "%.*s %.*s", (int)l, b, (int)m, c); }
  return PLISP_OK; }
static char *slurp(const char *p) { FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(1); } fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); char *b = malloc(n + 1); if (fread(b, 1, n, f) != (size_t)n) exit(1); b[n] = 0; fclose(f); return b; }
static void ev(plisp *p, const char *s) { plisp_val o; if (plisp_eval(p, s, strlen(s), &o) != PLISP_OK) { printf("ERR %s\n", plisp_error(p)); exit(1); } }
static void expect(plisp *p, const char *src, const char *want) {
  plisp_val o; char b[2048]; size_t l = 0;
  if (plisp_eval(p, src, strlen(src), &o) != PLISP_OK) { printf("FAIL %s: %s\n", src, plisp_error(p)); fails++; return; }
  plisp_print_edn(p, o, b, sizeof b, &l); b[l] = 0;
  if (strcmp(b, want)) { printf("FAIL %s\n  got  %s\n  want %s\n", src, b, want); fails++; } else printf("ok   %s\n", src); }
int main(int c, char **v) {
  plisp_config cfg = {50000000, 0}; plisp *p; plisp_open(&cfg, &p);
  const char *names[] = {"signal!", "log", "print", "get"}; /* get shadows core get in plisp.unreal, as in Unreal */
  for (int i = 0; i < 4; i++) plisp_register(p, "plisp.unreal", names[i], stub, (void*)names[i]);
  char path[512];
  snprintf(path, sizeof path, "%s/Plugins/PLisp/Resources/Prelude/plisp-exports.plisp", v[1]); ev(p, slurp(path));
  snprintf(path, sizeof path, "%s/Plugins/PLisp/Resources/Prelude/plisp-unreal.plisp", v[1]); ev(p, slurp(path));
  snprintf(path, sizeof path, "%s/Plisp/test/exporter.plisp", v[1]); char *src = slurp(path); ev(p, src);
  /* The Details panel's view, read without running anything. */
  plisp_val s; plisp_string(p, src, strlen(src), &s);
  { plisp_val fn, out; plisp_eval(p, "plisp.unreal.exports/describe", 29, &fn); plisp_call(p, fn, &s, 1, &out);
    char b[2048]; size_t l; plisp_print_edn(p, out, b, sizeof b, &l); b[l] = 0;
    const char *want = "[[\"radius\" \"double\" 0 30 nil nil nil 10.0 \"Orbit radius\" nil] [\"lives\" \"int\" nil nil nil nil nil 3 nil nil] [\"team\" \"enum\" nil nil nil [\"red\" \"blue\"] nil :red nil nil] [\"offset\" \"engine/vector3\" nil nil nil nil nil [0 0 100] nil nil] [\"target\" \"engine/node\" nil nil nil nil \"Actor\" nil nil nil] [\"armed\" \"boolean\" nil nil nil nil nil false nil nil]]";
    if (strcmp(b, want)) { printf("FAIL describe\n  got  %s\n  want %s\n", b, want); fails++; } else printf("ok   describe\n");
    plisp_val set, a[2], errs; plisp_eval(p, "plisp.unreal.rt/set-exports!", 28, &set);
    plisp_string(p, "test.exporter", 13, &a[0]); a[1] = s; plisp_call(p, set, a, 2, &errs);
    plisp_print_edn(p, errs, b, sizeof b, &l); b[l] = 0; if (strcmp(b, "[]")) { printf("FAIL set-exports! %s\n", b); fails++; } }
  /* An actor with no overrides starts from the defaults; one with overrides (as the Details panel sends them:
     strings for enums, integers for doubles) gets them coerced; State wins over both. */
  ev(p, "(plisp.unreal.rt/add! 1 \"test.exporter\" {:ue/id 1} {})");
  ev(p, "(plisp.unreal.rt/add! 2 \"test.exporter\" {:ue/id 2} {:label \"b\"} {:radius 25 :team \"blue\" :lives 5})");
  expect(p, "(select-keys (plisp.unreal.rt/state-of 1) [:radius :lives :team :offset :armed :seen-radius])",
         "{:radius 10.0, :lives 3, :team :red, :offset [0 0 100], :armed false, :seen-radius 10.0}");
  expect(p, "(select-keys (plisp.unreal.rt/state-of 2) [:radius :lives :team :label :seen-radius])",
         "{:radius 25.0, :lives 5, :team :blue, :label \"b\", :seen-radius 25.0}");
  printf("%s signals %d (expect 2), last: %s\n", signals == 2 ? "ok  " : "FAIL", signals, last_signal); if (signals != 2) fails++;
  /* A live edit from the Details panel during Play. */
  ev(p, "(plisp.unreal.rt/set-export! 2 :radius 7)");
  ev(p, "(plisp.unreal.rt/step 0.016)");
  expect(p, "(:seen-radius (plisp.unreal.rt/state-of 2))", "7.0");
  /* A hot reload that adds an export gives live actors its default and keeps their values. */
  const char *v2 = "(ns test.exporter) (def ^{:export [:double {:min 0 :max 30}]} radius 10) (def ^:export speed 2.5)";
  plisp_val s2, a2[2], e2, set2; plisp_string(p, v2, strlen(v2), &s2);
  plisp_eval(p, "plisp.unreal.rt/set-exports!", 28, &set2); plisp_string(p, "test.exporter", 13, &a2[0]); a2[1] = s2; plisp_call(p, set2, a2, 2, &e2);
  expect(p, "(select-keys (plisp.unreal.rt/state-of 2) [:radius :speed])", "{:radius 7.0, :speed 2.5}");
  /* Errors: computed and unshowable schemas, emit of an unknown signal or with the wrong arity. */
  expect(p, "(mapv :error (plisp.unreal.exports/read-exports \"(def ^{:export :int} n (+ 1 2)) (def ^{:export [:or :int :string]} m 1)\"))",
         "[\"n: an exported schema must be written out in the file, not computed.\" \"m: Unreal's Details panel can't show [:or :int :string]. Exportable schemas: docs/design/data-schemas.md §5.3.\"]");
  expect(p, "(try (plisp.unreal/emit {} :nope) (catch :default e (ex-message e)))", "\"emit: no signal :nope; declare it with (ue/defsignal :nope [...])\"");
  expect(p, "(try (plisp.unreal/emit {} :fired 1) (catch :default e (ex-message e)))", "\"emit :fired: takes 2 argument(s) [radius team], got 1\"");
  printf(fails ? "FAILED %d\n" : "all ok\n", fails); return fails ? 1 : 0; }
