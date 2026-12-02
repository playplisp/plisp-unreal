#include "plisp.h"
/* The sample scene (Plisp/scenes/demo.plisp) loads and builds 204 actors against stub host functions. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int spawns = 0;
static plisp_status stub(plisp *p, const plisp_val *a, size_t n, plisp_val *o, void *u) {
  const char *name = u; if (!strcmp(name, "spawn")) { spawns++; return plisp_map(p, NULL, 0, o); }
  if (!strcmp(name, "player")) return plisp_map(p, NULL, 0, o);
  if (!strcmp(name, "key-pressed?")) return plisp_bool(p, true, o);
  if (!strcmp(name, "print")) { char b[256]; size_t l; plisp_print_edn(p, a[0], b, sizeof b, &l); printf("print %s\n", b); }
  return PLISP_OK; }
static char *slurp(const char *p) { FILE *f = fopen(p, "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); char *b = malloc(n + 1); fread(b, 1, n, f); b[n] = 0; fclose(f); return b; }
static void ev(plisp *p, const char *s) { plisp_val o; if (plisp_eval(p, s, strlen(s), &o) != PLISP_OK) { printf("ERR %s\n", plisp_error(p)); exit(1); } char b[512]; size_t l; plisp_print_edn(p, o, b, sizeof b, &l); printf("=> %.200s\n", b); }
int main(int c, char **v) {
  plisp_config cfg = {50000000, 0}; plisp *p; plisp_open(&cfg, &p);
  const char *names[] = {"spawn","player","call","print","key-pressed?","location","set-location!","sin","cos","log"};
  for (int i = 0; i < 10; i++) plisp_register(p, "plisp.unreal", names[i], stub, (void*)names[i]);
  char path[512];
  snprintf(path, sizeof path, "%s/Plugins/PLisp/Resources/Prelude/plisp-exports.plisp", v[1]); ev(p, slurp(path));
  snprintf(path, sizeof path, "%s/Plugins/PLisp/Resources/Prelude/plisp-unreal.plisp", v[1]); ev(p, slurp(path));
  snprintf(path, sizeof path, "%s/Plisp/scenes/demo.plisp", v[1]); ev(p, slurp(path));
  ev(p, "(demo.scene/grid-position 0)"); ev(p, "(demo.scene/grid-position 199)");
  ev(p, "(demo.scene/begin-play {} {})");
  ev(p, "(demo.scene/tick {} {:drops 3} 0.016)");
  printf("spawns %d (expect 204)\n", spawns); return spawns == 204 ? 0 : 1; }
