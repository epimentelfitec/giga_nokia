// json.cpp – ver json.h
#include "json.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <ctype.h>

// ------------------------------------------------------------------ escrita
void json_esc(Buf& b, const char* s, size_t n) {
  b.addc('"');
  const char* a = s;
  for (size_t k = 0; k < n; k++) {
    unsigned char c = (unsigned char)s[k];
    const char* e = nullptr; char u[8];
    if (c == '"') e = "\\\""; else if (c == '\\') e = "\\\\"; else if (c == '\n') e = "\\n"; else if (c == '\r') e = "\\r";
    else if (c == '\t') e = "\\t"; else if (c < 0x20) { snprintf(u, sizeof(u), "\\u%04x", c); e = u; }
    if (e) { b.add(a, s + k - a); b.add(e); a = s + k + 1; }
  }
  b.add(a, s + n - a);
  b.addc('"');
}
void Js::sep() {
  if (depois_chave) { depois_chave = false; return; }
  if (!vazio[nivel]) b.addc(',');
  vazio[nivel] = false;
}
Js& Js::o() { sep(); b.addc('{'); if (nivel < 23) nivel++; vazio[nivel] = true; return *this; }
Js& Js::fo() { b.addc('}'); if (nivel) nivel--; return *this; }
Js& Js::a() { sep(); b.addc('['); if (nivel < 23) nivel++; vazio[nivel] = true; return *this; }
Js& Js::fa() { b.addc(']'); if (nivel) nivel--; return *this; }
Js& Js::k(const char* c) { sep(); json_esc(b, c, strlen(c)); b.addc(':'); depois_chave = true; return *this; }
Js& Js::s(const char* t) { return sn(t ? t : "", t ? strlen(t) : 0); }
Js& Js::sn(const char* t, size_t n) { sep(); json_esc(b, t, n); return *this; }
Js& Js::n(double v, int casas) { sep(); char t[40]; num_txt(t, sizeof(t), v, casas); b.add(t); return *this; }
Js& Js::i(long v) { sep(); b.addf("%ld", v); return *this; }
Js& Js::bo(bool v) { sep(); b.add(v ? "true" : "false"); return *this; }
Js& Js::nul() { sep(); b.add("null"); return *this; }
Js& Js::raw(const char* j) { sep(); b.add(j); return *this; }

// ------------------------------------------------------------------ leitura
static const char* ws(const char* p) { while (p && *p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; return p; }
static const char* pula_txt(const char* p) {          // p em '"'
  p++;
  while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
  return *p == '"' ? p + 1 : nullptr;
}
const char* json_pula(const char* p) {
  p = ws(p);
  if (!p || !*p) return nullptr;
  if (*p == '"') return pula_txt(p);
  if (*p == '{' || *p == '[') {
    char fim = *p == '{' ? '}' : ']'; p = ws(p + 1);
    if (*p == fim) return p + 1;
    for (;;) {
      if (fim == '}') { if (*p != '"') return nullptr; p = ws(pula_txt(p)); if (!p || *p != ':') return nullptr; p++; }
      p = ws(json_pula(p)); if (!p) return nullptr;
      if (*p == ',') { p = ws(p + 1); continue; }
      if (*p == fim) return p + 1;
      return nullptr;
    }
  }
  while (*p && !strchr(",}] \t\r\n", *p)) p++;       // número, true, false, null
  return p;
}
Jv json_raiz(const char* t) { Jv v; v.p = t ? ws(t) : nullptr; if (v.p && !*v.p) v.p = nullptr; return v; }
bool Jv::nulo() const { return !p || !strncmp(p, "null", 4); }
bool Jv::eh_obj() const { return p && *p == '{'; }
bool Jv::eh_arr() const { return p && *p == '['; }
bool Jv::eh_txt() const { return p && *p == '"'; }

static unsigned hex4(const char* q) { char h[5] = {0}; for (int j = 0; j < 4 && q[j]; j++) h[j] = q[j]; return (unsigned)strtoul(h, nullptr, 16); }
static bool chave_igual(const char* q, const char* chave) {     // q em '"'
  q++; size_t n = strlen(chave);
  if (strncmp(q, chave, n)) return false;
  return q[n] == '"';
}
Jv Jv::operator[](const char* chave) const {
  Jv r; if (!eh_obj()) return r;
  const char* q = ws(p + 1);
  while (q && *q == '"') {
    bool ok = chave_igual(q, chave);
    q = ws(pula_txt(q)); if (!q || *q != ':') return r;
    q = ws(q + 1);
    if (ok) { r.p = q; return r; }
    q = ws(json_pula(q));
    if (q && *q == ',') q = ws(q + 1); else break;
  }
  return r;
}
bool Jv::membro(int k, char* chave, size_t nk, Jv& v) const {
  if (!eh_obj()) return false;
  const char* q = ws(p + 1); int i = 0;
  while (q && *q == '"') {
    const char* c0 = q + 1; const char* c1 = pula_txt(q);
    if (!c1) return false;
    q = ws(c1); if (*q != ':') return false; q = ws(q + 1);
    if (i == k) {
      Jv t; t.p = c0 - 1; t.txt(chave, nk);
      v.p = q; return true;
    }
    q = ws(json_pula(q)); i++;
    if (q && *q == ',') q = ws(q + 1); else break;
  }
  return false;
}
Jv Jv::item(int k) const {
  Jv r; if (!eh_arr()) return r;
  const char* q = ws(p + 1); int i = 0;
  if (*q == ']') return r;
  while (q && *q) {
    if (i == k) { r.p = q; return r; }
    q = ws(json_pula(q)); i++;
    if (q && *q == ',') q = ws(q + 1); else break;
  }
  return r;
}
int Jv::tam() const {
  if (eh_arr()) { int n = 0; while (item(n).existe()) n++; return n; }
  if (eh_obj()) { int n = 0; char c[2]; Jv v; while (membro(n, c, sizeof(c), v)) n++; return n; }
  return 0;
}
size_t Jv::txt(char* out, size_t n) const {
  if (!n) return 0;
  out[0] = 0;
  if (!p || nulo()) return 0;
  size_t k = 0;
  if (*p != '"') {                                            // número / bool: texto como está
    const char* e = json_pula(p); if (!e) return 0;
    while (p + k < e && k + 1 < n) { out[k] = p[k]; k++; }
    out[k] = 0; return k;
  }
  const char* q = p + 1;
  while (*q && *q != '"' && k + 1 < n) {
    char c = *q++;
    if (c == '\\') {
      char e = *q++;
      switch (e) {
        case 'n': c = '\n'; break; case 'r': c = '\r'; break; case 't': c = '\t'; break; case 'b': c = '\b'; break; case 'f': c = '\f'; break;
        case 'u': {
          unsigned cp = hex4(q); q += 4;
          if (cp >= 0xD800 && cp <= 0xDBFF && q[0] == '\\' && q[1] == 'u') {         // par substituto
            unsigned lo = hex4(q + 2); q += 6;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          char u[4]; int m = 0;
          if (cp < 0x80) u[m++] = (char)cp;
          else if (cp < 0x800) { u[m++] = (char)(0xC0 | (cp >> 6)); u[m++] = (char)(0x80 | (cp & 0x3F)); }
          else if (cp < 0x10000) { u[m++] = (char)(0xE0 | (cp >> 12)); u[m++] = (char)(0x80 | ((cp >> 6) & 0x3F)); u[m++] = (char)(0x80 | (cp & 0x3F)); }
          else { u[m++] = (char)(0xF0 | (cp >> 18)); u[m++] = (char)(0x80 | ((cp >> 12) & 0x3F)); u[m++] = (char)(0x80 | ((cp >> 6) & 0x3F)); u[m++] = (char)(0x80 | (cp & 0x3F)); }
          for (int j = 0; j < m && k + 1 < n; j++) out[k++] = u[j];
          continue;
        }
        default: c = e; break;
      }
    }
    out[k++] = c;
  }
  out[k] = 0; return k;
}
bool Jv::igual(const char* s) const { char t[96]; txt(t, sizeof(t)); return !strcmp(t, s); }
bool Jv::num_ok(double& v) const {
  if (!p || nulo()) return false;
  char t[48]; txt(t, sizeof(t));
  if (!strcmp(t, "true")) { v = 1; return true; }
  if (!strcmp(t, "false")) { v = 0; return true; }
  for (char* c = t; *c; c++) if (*c == ',') *c = '.';
  char* e; const char* s = t; while (*s == ' ') s++;
  if (!*s) return false;
  v = strtod(s, &e);
  while (*e == ' ') e++;
  return *e == 0;
}
double Jv::num(double def) const { double v; return num_ok(v) ? v : def; }
long Jv::inteiro(long def) const { double v; return num_ok(v) ? (long)v : def; }
bool Jv::verdade() const {
  if (!p || nulo()) return false;
  if (*p == '"') return p[1] != '"';
  if (*p == '[') return p[1 + (ws(p + 1) - (p + 1))] != ']';
  if (*p == '{') return *ws(p + 1) != '}';
  if (!strncmp(p, "true", 4)) return true;
  if (!strncmp(p, "false", 5)) return false;
  return strtod(p, nullptr) != 0;
}
