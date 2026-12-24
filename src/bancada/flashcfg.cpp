// flashcfg.cpp – ver flashcfg.h. Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
#include "flashcfg.h"
#include "bench.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#ifndef BANCADA_HOST
#include <Arduino.h>
#include "../sistema.h"
#endif

Cfg CFG;
static char g_erro[96] = "";
static const char* g_estado = "padr\xC3\xB5" "es (nada salvo)";
const char* cfg_erro() { return g_erro; }
const char* cfg_estado() { return g_estado; }

static void monta(Buf& b) {
  Js j(b); j.o();
  j.k("v").i(1);
  j.k("dp").s(CFG.dp).k("dl").s(CFG.dl).k("osc").s(CFG.osc).k("oper").s(CFG.oper).k("com").s(CFG.com);
  j.k("useosc").i(CFG.useosc).k("usebox").i(CFG.usebox).k("semplaca").i(CFG.semplaca);
  j.k("cal").o().k("r_cabo").n(CAL.r_cabo, 6).k("v_off12").n(CAL.v_off12, 6).k("v_off24").n(CAL.v_off24, 6).k("i_gain").n(CAL.i_gain, 6)
   .k("i_off").n(CAL.i_off, 6).k("data").s(CAL.data).k("ok").bo(CAL.ok).fo();
  j.k("calj").o().k("uso").i(CALJ.uso).k("r_in").n(CALJ.r_in, 6).k("r_out").n(CALJ.r_out, 6).k("r_tot").n(CALJ.r_tot, 6).k("r_tot_max").n(CALJ.r_tot_max, 6)
   .k("r_caixa").n(CALJ.r_caixa, 6).k("r_xd6").n(CALJ.r_xd6, 6).k("r_carga").n(CALJ.r_carga, 6).k("v").n(CALJ.v, 3).k("data").s(CALJ.data).k("modo").s(CALJ.modo).k("ok").bo(CALJ.ok).fo();
  j.fo();
}
static float nf(Jv v) { return v.nulo() ? NAN : (float)v.num(NAN); }
static void le(const char* txt) {
  Jv r = json_raiz(txt); if (!r.eh_obj()) return;
  r["dp"].txt(CFG.dp, sizeof(CFG.dp)); r["dl"].txt(CFG.dl, sizeof(CFG.dl));
  if (r["osc"].existe()) r["osc"].txt(CFG.osc, sizeof(CFG.osc));
  r["oper"].txt(CFG.oper, sizeof(CFG.oper));
  CFG.useosc = (int8_t)r["useosc"].inteiro(-1); CFG.usebox = (int8_t)r["usebox"].inteiro(-1); CFG.semplaca = (int8_t)r["semplaca"].inteiro(-1);
  Jv c = r["cal"];
  if (c.eh_obj()) { CAL.r_cabo = (float)c["r_cabo"].num(0); CAL.v_off12 = (float)c["v_off12"].num(0); CAL.v_off24 = (float)c["v_off24"].num(0);
    CAL.i_gain = (float)c["i_gain"].num(1); CAL.i_off = (float)c["i_off"].num(0); c["data"].txt(CAL.data, sizeof(CAL.data)); CAL.ok = c["ok"].verdade(); }
  Jv k = r["calj"];
  if (k.eh_obj()) { CALJ.uso = (uint8_t)k["uso"].inteiro(0); CALJ.r_in = nf(k["r_in"]); CALJ.r_out = nf(k["r_out"]); CALJ.r_tot = nf(k["r_tot"]);
    CALJ.r_tot_max = k["r_tot_max"].nulo() ? 0.45f : (float)k["r_tot_max"].num(0.45); CALJ.r_caixa = nf(k["r_caixa"]); CALJ.r_xd6 = nf(k["r_xd6"]);
    CALJ.r_carga = nf(k["r_carga"]); CALJ.v = nf(k["v"]);
    k["data"].txt(CALJ.data, sizeof(CALJ.data)); k["modo"].txt(CALJ.modo, sizeof(CALJ.modo)); CALJ.ok = k["ok"].verdade(); }
}

[[maybe_unused]] static uint32_t crc32(const uint8_t* d, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) { c ^= d[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
  return ~c;
}

#ifndef BANCADA_HOST
// ------------------------------------------------------------------ STM32H5: último setor do banco 2
#define CFG_END   0x081FE000u
#define CFG_SETOR 127
#define CFG_TAM   8192u
extern "C" uint32_t _sidata, _sdata, _edata;
static bool imagem_livre() {        // a configuração não pode cair em cima do programa
  uint32_t fim = (uint32_t)(uintptr_t)&_sidata + ((uint32_t)(uintptr_t)&_edata - (uint32_t)(uintptr_t)&_sdata);
  return fim < CFG_END;
}
void cfg_carrega() {
  // Leitura protegida (h5_flash_le): ICACHE desligado e erro duplo de ECC tolerado (gravação interrompida, por exemplo).
  uint32_t cab[4];
  if (!h5_flash_le(CFG_END, cab, sizeof(cab))) { g_estado = "setor com erro de ECC (grava\xC3\xA7\xC3\xA3o interrompida?): usando os padr\xC3\xB5" "es"; return; }
  uint32_t mg = cab[0], n = cab[1], c = cab[2];
  if (mg == 0xFFFFFFFFu) return;                                                     // setor apagado: nunca salvo
  if (mg != 0x31434642u || n == 0 || n > CFG_TAM - 32) { g_estado = "setor com outro conte\xC3\xBA" "do: usando os padr\xC3\xB5" "es"; return; }   // "BFC1"
  char* t = (char*)malloc(n + 1); if (!t) { g_estado = "sem mem\xC3\xB3ria para ler"; return; }
  if (!h5_flash_le(CFG_END + 16, t, n) || crc32((const uint8_t*)t, n) != c) { free(t); g_estado = "CRC/ECC inv\xC3\xA1lido: usando os padr\xC3\xB5" "es"; return; }
  t[n] = 0; le(t); free(t);
  g_estado = "carregada da flash (endere\xC3\xA7os e autoajuste salvos)";
}
bool cfg_salva() {
  if (!imagem_livre()) { snprintf(g_erro, sizeof(g_erro), "programa grande demais: setor da configura\xC3\xA7\xC3\xA3o ocupado"); return false; }
  Buf b; monta(b); if (b.falhou || b.n > CFG_TAM - 32) return false;
  size_t tot = 16 + b.n; tot = (tot + 15) & ~15u;
  uint8_t* img = (uint8_t*)calloc(1, tot); if (!img) return false;
  uint32_t mg = 0x31434642u, n = (uint32_t)b.n, c = crc32((const uint8_t*)b.p, b.n);
  memcpy(img, &mg, 4); memcpy(img + 4, &n, 4); memcpy(img + 8, &c, 4); memcpy(img + 16, b.p, b.n);
  bool ok = true;
  HAL_FLASH_Unlock();
  FLASH_EraseInitTypeDef e = {}; uint32_t err = 0;
  e.TypeErase = FLASH_TYPEERASE_SECTORS; e.Banks = FLASH_BANK_2; e.Sector = CFG_SETOR; e.NbSectors = 1;
  if (HAL_FLASHEx_Erase(&e, &err) != HAL_OK) ok = false;
  for (size_t off = 0; ok && off < tot; off += 16) {
    uint32_t q[4]; memcpy(q, img + off, 16);
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, CFG_END + off, (uint32_t)(uintptr_t)q) != HAL_OK) ok = false;
  }
  HAL_FLASH_Lock();
#ifdef HAL_ICACHE_MODULE_ENABLED
  HAL_ICACHE_Invalidate();
#endif
  free(img);
  if (!ok) snprintf(g_erro, sizeof(g_erro), "falha ao gravar a flash");
  return ok;
}
#else
void cfg_carrega() {
  FILE* f = fopen("bancada_cfg.json", "rb"); if (!f) return;
  static char t[8192]; size_t n = fread(t, 1, sizeof(t) - 1, f); fclose(f); t[n] = 0; le(t);
  g_estado = "carregada de bancada_cfg.json";
}
bool cfg_salva() {
  Buf b; monta(b); FILE* f = fopen("bancada_cfg.json", "wb"); if (!f) return false;
  fwrite(b.p, 1, b.n, f); fclose(f); return true;
}
#endif

void cfg_atualiza(Jv a) {
  bool mud = false; char t[80];
  auto txt = [&](const char* k, char* dst, size_t n) { Jv v = a[k]; if (v.existe() && !v.nulo()) { v.txt(t, sizeof(t)); if (strcmp(t, dst)) { snprintf(dst, n, "%s", t); mud = true; } } };
  auto bo = [&](const char* k, int8_t& dst) { Jv v = a[k]; if (v.existe() && !v.nulo()) { int8_t x = v.verdade() ? 1 : 0; if (x != dst) { dst = x; mud = true; } } };
  txt("dp", CFG.dp, sizeof(CFG.dp)); txt("dl", CFG.dl, sizeof(CFG.dl)); txt("osc", CFG.osc, sizeof(CFG.osc)); txt("oper", CFG.oper, sizeof(CFG.oper));
  bo("useosc", CFG.useosc); bo("usebox", CFG.usebox); bo("semplaca", CFG.semplaca);
  if (mud) cfg_salva();                // só grava se mudou (a flash aguenta ≈ 10 mil gravações por setor)
}
void cfg_json(Buf& b) {
  Js j(b); j.o();
  if (CFG.dp[0]) j.k("dp").s(CFG.dp);
  if (CFG.dl[0]) j.k("dl").s(CFG.dl);
  if (CFG.osc[0]) j.k("osc").s(CFG.osc);
  j.k("oper").s(CFG.oper).k("com").s(CFG.com);
  if (CFG.useosc >= 0) j.k("useosc").bo(CFG.useosc);
  if (CFG.usebox >= 0) j.k("usebox").bo(CFG.usebox);
  if (CFG.semplaca >= 0) j.k("semplaca").bo(CFG.semplaca);
  j.fo();
}
