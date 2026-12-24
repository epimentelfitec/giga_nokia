// bench.cpp – ver bench.h. Porte fiel da classe Bench (app Python R13.27); comentários do original mantidos onde explicam uma escolha.
// Código gerado com apoio de IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.
#include "bench.h"
#include "osc.h"
#include "sim.h"
#include "../gerado/catalogo.h"
#include "../sistema.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "../rede/instr.h"
static Inst g_inst[3];

CalJiga CALJ;
CalCabos CAL;
bool CAL_PAUSA = false;
bool g_pontes = false;
const char* const ADP = "pontes entrada\xE2\x86\x94sa\xC3\xAD" "da no -XD6 colocadas: -QA1 (invers\xC3\xA3o) bloqueado pelo app";
Bench* g_bench = nullptr;

bool cal_ativa() { return CALJ.uso != 0 && !CAL_PAUSA && !isnan(CALJ.r_in) && !isnan(CALJ.r_out); }
bool cal_ajuste() { return cal_ativa() && CALJ.uso == 2; }

static const char* NOME[3] = {"Fonte DP2031", "Carga DL3031", "Oscilosc\xC3\xB3pio MSO22"};

void ErrList::add(const char* s) { if (n < 8) { snprintf(t[n], sizeof(t[n]), "%s", s); n++; } }
void ErrList::junta(Buf& b, const char* sep) const {
  for (int k = 0; k < n; k++) {
    bool rep = false; for (int j = 0; j < k; j++) if (!strcmp(t[j], t[k])) rep = true;     // dict.fromkeys: sem repetidos
    if (rep) continue;
    if (b.n && k) b.add(sep);
    b.add(t[k]);
  }
}

bool Bench::falha(const char* fmt, ...) {
  va_list ap; va_start(ap, fmt); vsnprintf(erro, sizeof(erro), fmt, ap); va_end(ap); return false;
}

// ------------------------------------------------------------------ baixo nível
bool Bench::abre(int dev, const char* endereco, char* prog, size_t nprog) {
  char* idn = dev == DEV_DP ? idn_dp : dev == DEV_DL ? idn_dl : idn_osc;
  char* en = dev == DEV_DP ? end_dp : dev == DEV_DL ? end_dl : end_osc;
  snprintf(en, 64, "%s", endereco);
  if (sim) { char r[96]; sim_query(dev, "*IDN?", r, sizeof(r)); snprintf(idn, 96, "%s", r); if (prog) snprintf(prog, nprog, "OK"); return true; }
  // como o abre_e_identifica do Python: *IDN? com 3 s; sem resposta → limpa e 6 s; ainda sem → fecha, espera 1 s, reabre e 6 s
  Buf erros; String e;
  if (!strncasecmp(endereco, "USB", 3) || !strncasecmp(endereco, "ASRL", 4)) {
    if (prog) snprintf(prog, nprog, "sem resposta");
    return falha("%s: endere\xC3\xA7o %s n\xC3\xA3o serve na placa (s\xC3\xB3 rede): digite o IP do instrumento", NOME[dev], endereco);
  }
  auto fora = [&]() { return limite && (int32_t)(millis() - limite) > 0; };
  bool abriu = false;
  g_inst[dev].porta_local = (uint16_t)(50110 + dev);   // FW2.0.9: sempre a mesma porta por instrumento (ver TcpCli::conecta)
  for (int volta = 0; volta < 2 && !fora(); volta++) {
    if (!g_inst[dev].abre(endereco, NOME[dev], e)) {
      erros.addf("%sabrir: %s", erros.n ? " | " : "", e.c_str());
      if (strstr(e.c_str(), "sem recursos")) break;      // não adianta insistir: as vagas do instrumento estão ocupadas
      esperar_ms(1000); continue;
    }
    abriu = true;
    uint32_t prazos[2] = {3000, 6000}; int np = volta == 0 ? 2 : 1;
    for (int k = 0; k < np && !(k && fora()); k++) {
      g_inst[dev].timeout = volta == 0 ? prazos[k] : 6000;
      String r;
      if (g_inst[dev].query("*IDN?", r, e)) {
        r.trim();
        if (r.length()) { g_inst[dev].timeout = dev == DEV_OSC ? 10000 : 3000; /* osciloscópio: 10 s, como no Python */ snprintf(idn, 96, "%s", r.c_str()); if (prog) snprintf(prog, nprog, "OK"); return true; }
        erros.addf("%sresposta vazia", erros.n ? " | " : "");
      } else erros.addf("%s%g s: %s", erros.n ? " | " : "", g_inst[dev].timeout / 1000.0, e.c_str());
      if (volta == 0 && k == 0) { g_inst[dev].clear(); esperar_ms(300); }
    }
    g_inst[dev].fecha(); esperar_ms(1000);
  }
  if (prog) snprintf(prog, nprog, "sem resposta");
  if (!abriu) return falha("%s: n\xC3\xA3o abriu %s (%.300s)", NOME[dev], endereco, erros.c_str());
  return falha("%s: abriu %s mas n\xC3\xA3o respondeu ao *IDN? em 3 tentativas (%.300s)", NOME[dev], endereco, erros.c_str());
}
uint16_t Bench::quedas(int dev) const { return sim || dev < 0 || dev > 2 ? 0 : g_inst[dev].quedas; }
const char* Bench::ult_queda(int dev) const { return sim || dev < 0 || dev > 2 ? "" : g_inst[dev].ult_queda; }
void Bench::fecha() {
  if (!sim) for (auto& i : g_inst) i.fecha();
}
bool Bench::w(int dev, const char* cmd) {
  if (dev == DEV_DL && !tem_dl) return true;
  if (sim) return dev == DEV_OSC ? sim_osc_write(cmd) : sim_write(dev, cmd);
  String e;
  if (!g_inst[dev].write(cmd, e)) return falha("%s", e.c_str());
  return true;
}
bool Bench::wf(int dev, const char* fmt, ...) {
  char c[160]; va_list ap; va_start(ap, fmt); vsnprintf(c, sizeof(c), fmt, ap); va_end(ap); return w(dev, c);
}
bool Bench::q(int dev, const char* cmd, char* resp, size_t n) {
  if (sim && dev == DEV_OSC) { if (!sim_osc_query(cmd, resp, n)) return falha("%s: resposta inv\xC3\xA1lida a %s", NOME[dev], cmd); return true; }
  if (sim) { if (!sim_query(dev, cmd, resp, n)) return falha("%s: resposta inv\xC3\xA1lida a %s", NOME[dev], cmd); return true; }
  // consulta com 1 nova tentativa: tempo esgotado → limpa a interface e repete (a DL3031 às vezes perde uma resposta)
  String r, e;
  for (int k = 0; k < 2; k++) {
    if (g_inst[dev].query(cmd, r, e)) { r.trim(); snprintf(resp, n, "%s", r.c_str()); return true; }
    if (k == 0 && e.indexOf("prazo") >= 0 && g_inst[dev].aberto()) { g_inst[dev].clear(); esperar_ms(50); continue; }
    break;
  }
  return falha("%s", e.c_str());
}
bool Bench::qf(int dev, const char* cmd, float& v) {
  char r[64]; if (!q(dev, cmd, r, sizeof(r))) return false;
  char* e; v = strtof(r, &e);
  if (e == r) return falha("%s: resposta n\xC3\xA3o num\xC3\xA9rica a %s: '%s'", NOME[dev], cmd, r);
  return true;
}
bool Bench::limpa_interface(int dev) {
  if (sim) return true;
  return g_inst[dev].clear();
}
bool Bench::osc_bloco(void (*f)(void*, const uint8_t*, size_t), void* ctx, uint32_t& total, uint32_t prazo_ms) {
  String e;
  if (!g_inst[DEV_OSC].read_bloco(f, ctx, total, prazo_ms, e)) return falha("%s", e.c_str());
  return true;
}
void Bench::timeout(int dev, uint32_t ms) {
  g_inst[dev].timeout = ms;
}

// ------------------------------------------------------------------ Bench (Python)
bool Bench::idn() {
  // *IDN? da fonte e da carga; se não responder, limpa a interface (viClear) e tenta mais 2 vezes com prazo maior
  for (int dev = 0; dev < 2; dev++) {
    if (dev == DEV_DL && !tem_dl) { snprintf(idn_dl, sizeof(idn_dl), "(sem carga)"); continue; }
    char r[96] = ""; bool ok = false;
    for (int k = 0; k < 3 && !ok; k++) {
      if (q(dev, "*IDN?", r, sizeof(r))) {
        if (!strchr(r, ',')) q(dev, "*IDN?", r, sizeof(r));        // resposta atrasada de outra consulta: lê de novo
        if (strchr(r, ',')) { ok = true; break; }
        falha("%s: resposta inesperada ao *IDN?: '%s'", NOME[dev], r);
      }
      if (k == 2) return false;
      limpa_interface(dev); esperar_ms(500); timeout(dev, 6000);
    }
    timeout(dev, 3000);
    snprintf(dev == DEV_DP ? idn_dp : idn_dl, 96, "%s", r);
  }
  return true;
}
int Bench::errs(ErrList* out) {
  // fila de erros SCPI da fonte e da carga (até 8 de cada)
  int n = 0;
  if (sim) return 0;
  for (int dev = 0; dev < 2; dev++) {
    if (dev == DEV_DL && !tem_dl) continue;
    for (int k = 0; k < 8; k++) {
      char e[120];
      if (!q(dev, ":SYSTem:ERRor?", e, sizeof(e))) break;
      if (!e[0] || e[0] == '0' || !strncmp(e, "+0", 2)) break;
      n++;
      if (out) { char t[150]; snprintf(t, sizeof(t), "%s: %s", NOME[dev], e); out->add(t); }
    }
  }
  erro[0] = 0;
  return n;
}
bool Bench::setup(float vmax, float imax) {
  return wf(DEV_DP, ":OUTPut:OVP:VALue CH1,%.2f", vmax) && w(DEV_DP, ":OUTPut:OVP:STATe CH1,ON") &&
         wf(DEV_DP, ":OUTPut:OCP:VALue CH1,%.2f", imax) && w(DEV_DP, ":OUTPut:OCP:STATe CH1,ON");
}
bool Bench::setv(float v, float i) { return wf(DEV_DP, ":APPLy CH1,%.3f,%.3f", v, !isnan(i_lim) && i_lim > 0 ? fminf(i, i_lim) : i); }
void Bench::clear() {
  // *CLS na fonte e na carga: limpa a fila de erros antiga (evita 'Queue overflow')
  dlf = 0; dlin = -1;                    // estado da carga desconhecido: reenviar no próximo comando
  if (sim) return;
  w(DEV_DP, "*CLS"); if (tem_dl) w(DEV_DL, "*CLS");
  erro[0] = 0;
}
static void ordena_desc(float* v, int n) { for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) if (v[b] > v[a]) { float t = v[a]; v[a] = v[b]; v[b] = t; } }
static int unicos(float* v, int n) { int m = 0; for (int k = 0; k < n; k++) { bool rep = false; for (int j = 0; j < m; j++) if (fabsf(v[j] - v[k]) < 1e-6f) rep = true; if (!rep) v[m++] = v[k]; } return m; }

bool Bench::limites(float ovp, float ocp, float v0, float& ocp_ok, float& i_ok, Buf& av) {
  // Grava OVP/OCP e o limite de corrente testando o que a fonte aceita (ex.: canais independentes só vão até 3,3 A)
  clear(); errs(); ovp_atual = ovp;
  if (!wf(DEV_DP, ":OUTPut:OVP:VALue CH1,%.2f", ovp) || !w(DEV_DP, ":OUTPut:OVP:STATe CH1,ON")) return false;
  ErrList e; errs(&e);
  if (e.n) av.addf("%sOVP %g V recusado (%s)", av.n ? " \xC2\xB7 " : "", ovp, e.t[0]);
  ocp_ok = NAN;
  float oc[5] = {ocp, 6.2f, 6.0f, 3.3f, 3.2f}; int no = unicos(oc, 5); ordena_desc(oc, no);
  for (int k = 0; k < no; k++) {
    if (oc[k] > ocp) continue;
    if (!wf(DEV_DP, ":OUTPut:OCP:VALue CH1,%.2f", oc[k])) return false;
    if (!errs()) { ocp_ok = oc[k]; break; }
  }
  if (!w(DEV_DP, ":OUTPut:OCP:STATe CH1,ON")) return false;
  errs();
  if (isnan(ocp_ok) || fabsf(ocp_ok - ocp) > 1e-6f) {
    if (!isnan(ocp_ok)) av.addf("%sOCP %g A recusado \xE2\x86\x92 usando %g A", av.n ? " \xC2\xB7 " : "", ocp, ocp_ok);
    else av.addf("%sOCP recusado em todos os valores", av.n ? " \xC2\xB7 " : "");
  }
  float i_want = (isnan(ocp_ok) ? ocp : ocp_ok) - 0.5f; i_lim = NAN; i_ok = NAN;
  if (!strcmp(mode, "PAR") && !sim) i_want = fminf(i_want / 2, 3.0f);   // em Parallel o APPLy CH1 é por canal (3 A → 6 A no total)
  float ii[6] = {i_want, 6.0f, 5.5f, 3.2f, 3.0f, 2.8f}; int ni = unicos(ii, 6); ordena_desc(ii, ni);
  for (int k = 0; k < ni; k++) {
    if (ii[k] > i_want) continue;
    if (!wf(DEV_DP, ":APPLy CH1,%.3f,%.3f", v0, ii[k])) return false;
    if (!errs()) { i_ok = ii[k]; break; }
  }
  i_lim = i_ok;
  if (isnan(i_ok)) av.addf("%slimite de corrente recusado em todos os valores", av.n ? " \xC2\xB7 " : "");
  else if (i_ok < i_want - 1e-6f) av.addf("%scorrente %.1f A recusada \xE2\x86\x92 limite %.1f A%s", av.n ? " \xC2\xB7 " : "", i_want, i_ok, !strcmp(mode, "PAR") ? " por canal" : "");
  if (isnan(i_ok)) i_ok = i_want;
  if (isnan(ocp_ok)) ocp_ok = NAN;
  return true;
}
bool Bench::set3(float v, float i) { return wf(DEV_DP, ":APPLy CH3,%.3f,%.3f", v, i) && w(DEV_DP, ":OUTPut:STATe CH3,ON"); }
// ---- caixa automatizada: comutação sempre a seco (fonte e carga desligadas, Q-SW aberta)
bool Bench::box_config(uint8_t mask) {
  if (!out(false) || !load_off()) return false;
  esperar_ms(200);
  return box_sw(false) && box_rel(mask) && box_src('F') && box_sw(true);
}
void Bench::box_end() {
  out(false); load_off(); w(DEV_DP, ":OUTPut:STATe CH3,OFF"); box_sw(false); box_rel(0); box_src('0');
}
bool Bench::out(bool on) { return wf(DEV_DP, ":OUTPut:STATe CH1,%s", on ? "ON" : "OFF"); }
// A carga DL3031 demora ≈ 0,5–0,7 s para aplicar quando recebe :FUNCtion de novo: só manda o que mudou.
bool Bench::dl_func(int f) {
  if (dlf != f) { if (!wf(DEV_DL, ":SOURce:FUNCtion %s", f == 1 ? "POWer" : "CURRent")) return false; dlf = (int8_t)f; }
  return true;
}
bool Bench::dl_in(bool on) {
  if (dlin != (on ? 1 : 0)) { if (!wf(DEV_DL, ":SOURce:INPut:STATe %s", on ? "ON" : "OFF")) return false; dlin = on ? 1 : 0; }
  return true;
}
bool Bench::load_cp(float p) {
  if (!tem_dl) return true;
  float il = fminf(CARGA_IMAX, !strcmp(mode, "PAR") ? 6.0f : 3.0f);   // fonte DP2031: Parallel 6 A, Series 3 A
  if (!isnan(dl_ilim_ens) && dl_ilim_ens > 0) il = fminf(il, dl_ilim_ens);  // limite do ensaio (ver Runner.run)
  if (dlf != 1 || isnan(dlil) || fabsf(dlil - il) > 1e-6f) {
    if (!dl_func(1)) return false;
    if (wf(DEV_DL, ":SOURce:POWer:ILIM %.2f", il)) dlil = il;          // em CP a carga nunca pede mais que a fonte entrega
  }
  return wf(DEV_DL, ":SOURce:POWer:LEVel:IMMediate %.2f", fminf(p, POT_MAX)) && dl_in(true);
}
bool Bench::load_off() {
  if (!tem_dl) return true;
  bool ok = w(DEV_DL, ":SOURce:INPut:STATe OFF"); dlin = 0; return ok;
}
bool Bench::load_cc(float i) {
  // depois de ligada, a entrada fica LIGADA com 0 A nos degraus sem corrente e só desliga no fim do ensaio
  if (!tem_dl) return true;
  if (!dl_func(2) || !wf(DEV_DL, ":SOURce:CURRent:LEVel:IMMediate %.3f", fmaxf(i, 0.0f))) return false;
  if (i > 0) return dl_in(true);
  return true;
}
bool Bench::load_cc_prep() {
  if (!tem_dl) return true;
  return dl_func(2) && w(DEV_DL, ":SOURce:CURRent:LEVel:IMMediate 0.000") && dl_in(true);
}
float Bench::iin_par(float i1) {
  // corrente total em Parallel: CH1 + CH2 (se a fonte responder ao CH2) ou 2 × CH1
  if (sim || strcmp(mode, "PAR")) return i1;
  if (par_fix == 0) {
    errs(); float i2;
    if (qf(DEV_DP, ":MEASure:CURRent? CH2", i2)) par_fix = errs() ? 2 : 1;
    else { par_fix = 2; errs(); }
  }
  if (par_fix == 1) { float i2; if (qf(DEV_DP, ":MEASure:CURRent? CH2", i2)) return i1 + i2; par_fix = 2; }
  return 2 * i1;
}
bool Bench::nums(int dev, const char* cmd, float* v, int n, int& lidos) {
  char r[160]; if (!q(dev, cmd, r, sizeof(r))) return false;
  lidos = 0; char* p = r;
  while (*p && lidos < 8) {
    while (*p == ' ' || *p == ',' || *p == ';') p++;
    if (!*p) break;
    char* e; float x = strtof(p, &e);
    if (e == p) return falha("resposta inv\xC3\xA1lida: '%s'", r);
    v[lidos++] = x; p = e;
  }
  if (lidos < n) return falha("resposta curta: '%s'", r);
  return true;
}
void Bench::probe() {
  // testa uma vez as consultas únicas (:MEAS:ALL? na fonte; V?;I? na carga). Recusou → consultas separadas
  if (sim) { fast_dp = fast_dl = 0; return; }
  errs(); float v[8]; int n; ErrList e;
  if (nums(DEV_DP, ":MEASure:ALL? CH1", v, 2, n)) { errs(&e); fast_dp = 1; for (int k = 0; k < e.n; k++) if (!strncmp(e.t[k], "Fonte", 5)) fast_dp = 0; }
  else { fast_dp = 0; errs(); }
  if (tem_dl) {
    e.limpa();
    if (nums(DEV_DL, ":MEASure:VOLTage?;:MEASure:CURRent?", v, 2, n)) { errs(&e); fast_dl = 1; for (int k = 0; k < e.n; k++) if (!strncmp(e.t[k], "Carga", 5)) fast_dl = 0; }
    else { fast_dl = 0; errs(); }
  }
}
bool Bench::all_ok(const char* cmd, float& v, float& i) {
  // leitura :MEAS:ALL? conferida: 3 números e P ≈ V × I (resposta trocada/corrompida → relê até 2 vezes)
  for (int k = 0; k < 3; k++) {
    float x[8]; int n;
    if (!nums(DEV_DP, cmd, x, 2, n)) return false;
    if (n < 3 || fabsf(x[2] - x[0] * x[1]) <= 0.05f + 0.03f * fabsf(x[2])) { v = x[0]; i = x[1]; return true; }
    n_rej++;
  }
  return falha("leitura incoerente (P \xE2\x89\xA0 V \xC3\x97 I)");
}
bool Bench::dp_vi(float& v, float& i) {
  if (fast_dp == 1) {
    if (all_ok(":MEASure:ALL? CH1", v, i)) {
      bool ok = true;
      if (!strcmp(mode, "PAR") && !sim) {
        if (par_fix == 0) iin_par(i);
        if (par_fix == 1) { float v2, i2; if (all_ok(":MEASure:ALL? CH2", v2, i2)) i += i2; else ok = false; }
        else i *= 2;
      }
      if (ok) return true;
    }
    fast_dp = 0;
  }
  float i1;
  if (!qf(DEV_DP, ":MEASure:VOLTage? CH1", v) || !qf(DEV_DP, ":MEASure:CURRent? CH1", i1)) return false;
  i = iin_par(i1); return true;
}
bool Bench::dl_vi(float& v, float& i) {
  if (fast_dl == 1) {
    float x[8]; int n;
    if (nums(DEV_DL, ":MEASure:VOLTage?;:MEASure:CURRent?", x, 2, n)) { v = x[0]; i = x[1]; return true; }
    fast_dl = 0;
  }
  return qf(DEV_DL, ":MEASure:VOLTage?", v) && qf(DEV_DL, ":MEASure:CURRent?", i);
}
bool Bench::read(Leitura& r) {
  // fonte e carga (no Python em paralelo; aqui uma depois da outra pela rede) e, se aceitas, com consulta única em cada uma
  if (fast_dp < 0) probe();
  float vin, iin, vs = NAN, is = NAN;
  if (!dp_vi(vin, iin)) return false;
  if (tem_dl && !dl_vi(vs, is)) return false;
  i_last = isnan(iin) ? 0.0f : iin;
  float vin_b = vin, vs_b = vs;
  if (cal_ativa()) { vin = vin - iin * CALJ.r_in; vs = vs + is * CALJ.r_out; }   // leituras referidas à placa (descontada a queda da jiga)
  float pin = vin * iin, ps = vs * is;
  r.vin = vin; r.iin = iin; r.pin = pin; r.vsys = vs; r.isys = is; r.psys = ps; r.eff = pin > 0.5f ? ps / pin : NAN;
  r.vin_b = vin_b; r.vsys_b = vs_b;
  if (box) {
    CxStat st; box_stat(st);
    for (int k = 0; k < 4; k++) r.tc[k] = st.tc[k];
    r.ign_out = (st.in >> 2) & 1; r.palert = (st.in >> 3) & 1;
  } else { for (float& t : r.tc) t = NAN; r.ign_out = r.palert = NAN; }
  return true;
}
void Bench::safe_off() {
  if (box) box_end();
  if (arb_used) w(DEV_DP, ":TIMEr:STATe OFF");    // só manda comando de Arb se o Arb foi usado
  out(false); load_off();
}

// ------------------------------------------------------------------ caixa
bool Bench::box_rel(uint8_t mask) {
  if (g_pontes && (mask & K1)) return falha("app recusou \"REL %X\": %s", mask, ADP);
  const char* e = sim ? sim_cx_rel(mask) : cx_rel(mask);
  if (*e) return falha("caixa recusou \"REL %X\": %s", mask, e);
  return true;
}
bool Bench::box_rel_direto(uint8_t mask) {
  const char* e = sim ? sim_cx_rel(mask) : cx_rel(mask);
  if (*e) return falha("caixa recusou \"REL %X\": %s", mask, e);
  return true;
}
void Bench::box_safe() { if (sim) sim_cx_safe(); else cx_safe(); }
bool Bench::box_sw(bool on) {
  const char* e = sim ? sim_cx_sw(on) : cx_sw(on);
  if (*e) return falha("caixa recusou \"SW %d\": %s", on ? 1 : 0, e);
  return true;
}
bool Bench::box_src(char c) {        // FW1.3+: F = fonte pela Q-SW · 0 = abre a Q-SW
  if (c == '0') { if (sim) sim_cx_sw(false); else cx_sw(false); }
  if (!sim) cx_touch();
  return true;
}
bool Bench::box_pulse(uint32_t us) {
  const char* e = sim ? sim_cx_pulse(us, 1) : cx_pulse(us, 1, 0);
  if (*e) return falha("caixa recusou \"PULSE %lu 1 1000\": %s", (unsigned long)us, e);
  return true;
}
bool Bench::box_trig() { if (sim) sim_cx_trig(); else cx_trig(); return true; }
bool Bench::box_reset() {
  if (sim) return true;
  const char* e = cx_reset(); if (*e) return falha("caixa recusou \"RESET\": %s", e);
  return true;
}
void Bench::box_stat(CxStat& s) { if (sim) sim_cx_stat(s); else { cx_stat(s); s.estop = s.estop || s.latch; } }
const char* Bench::box_idn() { return sim ? "FITEC,CAIXA_AUTO,SIMULADA,FW1.3" : cx_idn(); }
