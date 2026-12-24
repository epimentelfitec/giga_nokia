// relogio.cpp – ver relogio.h
#include "relogio.h"
#include "../sistema.h"
#include <stdio.h>

static int64_t base_ms = 1767225600000LL;   // 01/01/2026 00:00 (sem hora do PC)
static uint32_t base_mil = 0;
static int fuso = 0;
static bool ok = false;

void relogio_acerta(int64_t epoch_ms, int fuso_min) {
  if (epoch_ms < 1600000000000LL || epoch_ms > 4102444800000LL) return;     // fora de 2020…2100: ignora
  base_ms = epoch_ms; base_mil = millis(); fuso = fuso_min; ok = true;
}
bool relogio_ok() { return ok; }
int64_t relogio_ms() { return base_ms + (int64_t)(uint32_t)(millis() - base_mil) + (int64_t)fuso * 60000; }

// dias desde 1970 → data (algoritmo de Howard Hinnant, sem tabelas)
static void civil(int64_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468;
  int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = (unsigned)(z - era * 146097);
  unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t yy = (int64_t)yoe + era * 400;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = (int)(yy + (m <= 2));
}
void relogio_txt(char* out, size_t n, int64_t ms, bool arq) {
  int64_t s = ms / 1000, dias = s / 86400; int r = (int)(s % 86400);
  if (r < 0) { r += 86400; dias--; }
  int y; unsigned m, d; civil(dias, y, m, d);
  int hh = r / 3600, mm = (r / 60) % 60, ss = r % 60;
  if (arq) snprintf(out, n, "%04d%02u%02u_%02d%02d%02d", y, m, d, hh, mm, ss);
  else snprintf(out, n, "%02u/%02u/%04d %02d:%02d", d, m, y, hh, mm);
}
void relogio_agora(char* out, size_t n, bool arq) { relogio_txt(out, n, relogio_ms(), arq); }
