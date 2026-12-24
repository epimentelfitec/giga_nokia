// buf.cpp – ver buf.h
#include "buf.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

Buf::~Buf() { libera(); }
void Buf::limpa() { n = 0; falhou = false; if (p) p[0] = 0; }
void Buf::libera() { free(p); p = nullptr; n = cap = 0; falhou = false; }
bool Buf::reserva(size_t total) {
  if (falhou) return false;
  if (total + 1 <= cap) return true;
  size_t c = cap ? cap : 256;
  while (c < total + 1) c = c * 3 / 2 + 64;
  char* q = (char*)realloc(p, c);
  if (!q) { falhou = true; return false; }
  p = q; cap = c; return true;
}
void Buf::add(const char* s, size_t k) {
  if (!k || !reserva(n + k)) return;
  memcpy(p + n, s, k); n += k; p[n] = 0;
}
void Buf::add(const char* s) { if (s) add(s, strlen(s)); }
void Buf::addc(char c) { add(&c, 1); }
void Buf::vaddf(const char* fmt, va_list ap) {
  char tmp[256]; va_list a2; va_copy(a2, ap);
  int k = vsnprintf(tmp, sizeof(tmp), fmt, ap);
  if (k < 0) { va_end(a2); return; }
  if ((size_t)k < sizeof(tmp)) add(tmp, k);
  else if (reserva(n + k)) { vsnprintf(p + n, k + 1, fmt, a2); n += k; }
  va_end(a2);
}
void Buf::addf(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vaddf(fmt, ap); va_end(ap); }
void Buf::html(const char* s) {
  if (!s) return;
  const char* a = s;
  for (; *s; s++) {
    const char* e = nullptr;
    switch (*s) { case '&': e = "&amp;"; break; case '<': e = "&lt;"; break; case '>': e = "&gt;"; break; case '"': e = "&quot;"; break; default: break; }
    if (e) { add(a, s - a); add(e); a = s + 1; }
  }
  add(a, s - a);
}
void Buf::troca(Buf& o) {
  char* tp = p; size_t tn = n, tc = cap; bool tf = falhou;
  p = o.p; n = o.n; cap = o.cap; falhou = o.falhou;
  o.p = tp; o.n = tn; o.cap = tc; o.falhou = tf;
}

void num_txt(char* out, size_t n, double v, int casas, const char* se_nan) {
  if (isnan(v) || isinf(v)) { snprintf(out, n, "%s", se_nan); return; }
  snprintf(out, n, "%.*f", casas, v);
  char* d = strchr(out, '.');
  if (d) {
    char* e = out + strlen(out) - 1;
    while (e > d && *e == '0') *e-- = 0;
    if (e == d) *e = 0;
  }
  if (!strcmp(out, "-0")) strcpy(out, "0");
}
void num_br(char* out, size_t n, double v, int casas) {
  if (isnan(v)) { snprintf(out, n, "nan"); return; }
  if (isinf(v)) { snprintf(out, n, v > 0 ? "inf" : "-inf"); return; }
  snprintf(out, n, "%.*f", casas, v);
  for (char* c = out; *c; c++) if (*c == '.') *c = ',';
}
double pyround(double v, int casas) {
  if (isnan(v) || isinf(v)) return v;
  char t[64]; snprintf(t, sizeof(t), "%.*f", casas, v); return strtod(t, nullptr);
}
