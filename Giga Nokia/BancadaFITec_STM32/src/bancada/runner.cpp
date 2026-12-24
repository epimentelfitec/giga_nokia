// runner.cpp – execução dos ensaios na placa. Porte do Runner.run do app Python R13.27 (bancada_fitec_gui.py) e do
// start() do app web R13.28. O ensaio roda no laço principal e chama pump() nas esperas (rede, página e caixa seguem vivas).
// Etapa 1 do porte: sem osciloscópio (etapa 2) e sem o Arb da fonte (etapa 2: o perfil é aplicado passo a passo, como no
// "Arb recusado" do Python). Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
#include "estado.h"
#include "acc.h"
#include "relogio.h"
#include "sim.h"
#include "../sistema.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

Amostra AM[N_AMOSTRAS];
int am_n = 0;
uint32_t am_g = 0;
uint16_t am_passo = 1;
static uint32_t am_cont = 0;
static char notas_din[24][72]; static int n_din = 0;
Resultado RES[N_RESULT];
static int res_prox = 0;
Estado S;
Acc ACC;

static uint16_t nota_din(const char* s) {
  for (int k = 0; k < n_din; k++) if (!strcmp(notas_din[k], s)) return NOTA_DIN + k;
  if (n_din < 24) { snprintf(notas_din[n_din], sizeof(notas_din[0]), "%s", s); return NOTA_DIN + n_din++; }
  return NOTA_DIN + 23;
}
const char* am_nota(uint16_t n) { return n >= NOTA_DIN ? (n - NOTA_DIN < n_din ? notas_din[n - NOTA_DIN] : "") : nota_txt(n); }

Resultado* res_por_base(const char* base) {          // o mais novo com esse nome (dois ensaios no mesmo segundo: vale o último)
  Resultado* m = nullptr;
  for (auto& r : RES) if (r.usado && !strcmp(r.i.base, base) && (!m || r.i.run > m->i.run)) m = &r;
  return m;
}
Resultado* res_ultimo() { return S.fim; }

void aviso(const char* txt) {
  snprintf(S.msg, sizeof(S.msg), "%s", txt);
  if (!strncmp(txt, "ATEN\xC3\x87\xC3\x83O", 8)) { if (S.warns.n) S.warns.addc('\x1e'); S.warns.add(txt); }
}
void halt(const char* motivo) { S.parar = true; snprintf(S.msg, sizeof(S.msg), "%s", motivo); }

// ------------------------------------------------------------------ amostras
static bool seg_ini(int i) { return i == 0 || AM[i].vset != AM[i - 1].vset || AM[i].nota != AM[i - 1].nota; }
static void compacta() {
  int w = 0;
  for (int i = 0; i < am_n; i++) if (i % 2 == 0 || i == am_n - 1 || seg_ini(i)) AM[w++] = AM[i];
  if (w > N_AMOSTRAS * 9 / 10) { w = 0; for (int i = 0; i < am_n; i += 2) AM[w++] = AM[i]; }
  am_n = w; am_passo *= 2;
}
static void am_guarda(const Amostra& a) {
  am_cont++;
  bool ini = !am_n || a.vset != AM[am_n - 1].vset || a.nota != AM[am_n - 1].nota;
  if (am_passo > 1 && !ini && (am_cont % am_passo)) return;
  if (am_n >= N_AMOSTRAS) compacta();
  AM[am_n++] = a;
}
static int16_t tc_i(float v) { return isnan(v) ? INT16_MIN : (int16_t)lroundf(fmaxf(fminf(v, 1600.0f), -1600.0f) / 0.05f); }

// ------------------------------------------------------------------ start() do app web: validação
bool runner_prepara(Jv a, Buf& erro, InfoRun& I) {
  char id[24]; a["id"].txt(id, sizeof(id));
  const Ensaio* t = ensaio(id);
  Bench* b = g_bench;
  if (!t) { erro.add("Ensaio n\xC3\xA3o encontrado."); return false; }
  GerPassos g0; Params pd; params_padrao(t, pd); g0.inicia(t, pd);
  if (eh(t->kind, "ext") && !g0.conta()) { erro.addf("%s fica fora da bancada (laborat\xC3\xB3rio). Onde fazer: %s", t->id, t->instr_onde); return false; }
  if (!b) { erro.add("Clique em Conectar primeiro (ou marque Simula\xC3\xA7\xC3\xA3o)."); return false; }
  if (S.rodando || S.pendente) { erro.add("J\xC3\xA1 h\xC3\xA1 um ensaio em execu\xC3\xA7\xC3\xA3o."); return false; }
  Params p;
  if (!params_aplica(t, a["params"], p)) { erro.add("Par\xC3\xA2metro inv\xC3\xA1lido."); return false; }
  if (p.tem("pot") && !(p.get("pot", 0) >= 0 && p.get("pot", 0) <= POT_MAX)) { erro.addf("Pot\xC3\xAAncia da carga fora da faixa: 0 a %.0f W.", POT_MAX); return false; }
  bool sp = a["sem_placa"].verdade() && !eh(t->img, "autoteste") && !eh(t->id, "BT_00") && !eh(t->id, "CAL_00");   // mesma regra do runner
  Buf motivo; checa_montagem(t, b->box, sp, motivo);
  if (motivo.n) { erro.add(motivo.c_str()); return false; }
  I = InfoRun(); I.t = t; I.p = p;
  a["serie"].txt(I.serie, sizeof(I.serie));
  { char* s = I.serie; while (*s == ' ') s++; memmove(I.serie, s, strlen(s) + 1); size_t n = strlen(I.serie); while (n && I.serie[n - 1] == ' ') I.serie[--n] = 0; }
  if (sp && !I.serie[0]) snprintf(I.serie, sizeof(I.serie), "SEM-PLACA");     // validação da bancada não tem nº de série de placa
  if (!eh(t->mk, "setup") && !I.serie[0]) { erro.add("Informe o n\xC2\xBA de s\xC3\xA9rie da placa em \"Op\xC3\xA7\xC3\xB5" "es do ensaio\" (obrigat\xC3\xB3rio fora da aba Setup e da montagem sem placa)."); return false; }
  a["jira"].txt(I.jira, sizeof(I.jira)); a["operador"].txt(I.oper, sizeof(I.oper));
  auto nm = [](const char* s, char* o, size_t n) { const char* c = strchr(s, ','); if (c) { const char* e = strchr(c + 1, ','); snprintf(o, n, "%.*s", (int)(e ? e - c - 1 : (long)strlen(c + 1)), c + 1); } else snprintf(o, n, "%s", s); };
  (void)nm;
  snprintf(I.idn, sizeof(I.idn), "%s / %s", b->idn_dp[0] ? b->idn_dp : "Fonte DP2031", b->tem_dl ? (b->idn_dl[0] ? b->idn_dl : "carga DL3031") : "(sem carga)");
  snprintf(I.caixa, sizeof(I.caixa), "%s", b->box ? b->box_idn() : "\xE2\x80\x94");
  I.sem_placa = a["sem_placa"].verdade();
  if (CALJ.uso) snprintf(I.cal_jiga, sizeof(I.cal_jiga), "R entrada %.0f m\xCE\xA9 / sa\xC3\xAD" "da %.0f m\xCE\xA9 (%s)", CALJ.r_in * 1000, CALJ.r_out * 1000, CALJ.data);
  else snprintf(I.cal_jiga, sizeof(I.cal_jiga), "n\xC3\xA3o usada");
  I.comp = a["comp"].verdade();
  I.arb_auto = a["arb_auto"].existe() ? a["arb_auto"].verdade() : true;
  I.report = a["report"].existe() ? a["report"].verdade() : true;
  I.osc_on = a["osc"]["on"].verdade();
  return true;
}

void runner_inicia(const InfoRun& info) {
  for (auto& r : RES) r.tem_amostras = false;
  am_n = 0; am_g = 0; am_passo = 1; am_cont = 0; n_din = 0;
  S.prox = info;
  S.run++; S.prox.run = S.run;
  char ts[24]; relogio_agora(ts, sizeof(ts), true);
  snprintf(S.prox.base, sizeof(S.prox.base), "%s_%s", info.t->id, ts);
  S.prox.quando = relogio_ms();
  S.warns.limpa(); S.prog = 0; S.fase_n = 0; snprintf(S.fase_txt, sizeof(S.fase_txt), "gravando o perfil no Arb");
  S.fim = nullptr; S.test = info.t; snprintf(S.msg, sizeof(S.msg), "Em execu\xC3\xA7\xC3\xA3o\xE2\x80\xA6");
  GerPassos g; g.inicia(info.t, info.p);
  S.t_total = g.total() + (eh(info.t->kind, "arb") && info.arb_auto ? 2.0 + 2 : 0);    // ARB_LEAD + 2
  S.last_poll = millis(); S.parar = false;
  S.pendente = true; S.rodando = true;          // "running" já na resposta do start (o Python inicia o thread antes de responder)
  if (info.osc_on) aviso("ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 captura no oscilosc\xC3\xB3pio MSO22: etapa 2 do porte para o STM32 \xE2\x80\x93 o ensaio segue sem captura.");
}

// ------------------------------------------------------------------ execução
struct Ctx {
  Bench* b; InfoRun* I; const Ensaio* t; bool box; bool trava = false; int ntrava = 0; double t0 = 0;
};
static Ctx X;

// leitura + registro (log do Python): instante = meio da leitura; devolve false se a leitura falhou
static bool log_(double t0, float v, const char* nota, double& tt, Leitura& r) {
  double ta = agora_s();
  if (!X.b->read(r)) return false;
  tt = (ta + agora_s()) / 2 - t0;
  Amostra a; a.t = (float)tt; a.vset = isnan(v) ? 0.0f : v; a.vin = r.vin; a.iin = r.iin; a.vsys = r.vsys; a.isys = r.isys;
  for (int k = 0; k < 4; k++) a.tc[k] = tc_i(r.tc[k]);
  a.ign = isnan(r.ign_out) ? 255 : (uint8_t)r.ign_out; a.palert = isnan(r.palert) ? 255 : (uint8_t)r.palert;
  int ni = nota_idx(nota); a.nota = ni >= 0 ? (uint16_t)ni : nota_din(nota); a.g = am_g++;
  am_guarda(a);
  // métricas com os mesmos números do CSV (t e v_set com 3 casas, o resto com 4; termopares em 0,05 °C)
  double tq[4]; for (int k = 0; k < 4; k++) tq[k] = tc_f(a.tc[k]);
  double pin = (double)a.vin * a.iin, ps = (double)a.vsys * a.isys, ef = pin > 0.5 ? ps / pin : NAN;
  ACC.add(pyround(a.t, 3), pyround(a.vset, 3), pyround(a.vin, 4), pyround(a.iin, 4), pyround(a.vsys, 4), pyround(a.isys, 4),
          pyround(pin, 4), pyround(ps, 4), pyround(ef, 4), tq, a.ign == 255 ? NAN : a.ign, a.palert == 255 ? NAN : a.palert, nota);
  return true;
}
static void dado(float prog, const char* nota) {           // ('data', …) do Python: progresso e nota na página
  S.prog = prog; snprintf(S.msg, sizeof(S.msg), "%s", nota && *nota ? nota : "em execu\xC3\xA7\xC3\xA3o");
}
static void ve_trava(float v, const Leitura& r, float imax) {
  // fonte no limite de corrente com a carga em CP: duas leituras com VIN < 50 % e IIN ≥ 65 % do limite → desliga a carga
  if (!X.t->cp || isnan(v) || v <= 0 || X.trava) return;
  float itot = imax * (!strcmp(X.b->mode, "PAR") && !X.b->sim ? 2 : 1);       // imax é por canal em Parallel
  if (!isnan(r.vin) && !isnan(r.iin) && r.vin < 0.5f * fabsf(v) && r.iin >= 0.65f * itot) {
    if (++X.ntrava >= 2) {
      X.trava = true; X.ntrava = 0; X.b->load_off();
      char m[300]; snprintf(m, sizeof(m), "ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 a fonte DP2031 ficou no limite de corrente (%.2f A) com VIN em %.2f V: carga DL3031 desligada para liberar a fonte. Ensaio inv\xC3\xA1lido (limite da bancada).", r.iin, r.vin);
      aviso(m);
    }
  } else X.ntrava = 0;
}
static bool carga_on(float v_nom_primeiro) {
  // com placa: carga em CP; sem placa: CC com a corrente da potência na tensão nominal (a CP direto na fonte trava na queda rápida)
  Bench& b = *X.b; InfoRun& I = *X.I; float pw = I.p.get("pot", 30);
  if (!I.SEM_PLACA) return b.load_cp(pw);
  float vn = fabsf(v_nom_primeiro); float ifo = !strcmp(b.mode, "PAR") ? 6.0f : 3.0f;
  float i = (float)pyround(fminf(pw / vn, FONTE_FRAC * ifo), 2);
  if (!b.load_cc(i)) return false;
  snprintf(I.carga_sem_placa, sizeof(I.carga_sem_placa), "CC %.2f A (%.0f W em %.1f V)", i, pw, vn);
  return true;
}
static bool espera(double ate_s) { while (agora_s() < ate_s && !S.parar) pump(); return !S.parar; }
static void dorme(double s) { esperar_ms((uint32_t)(s * 1000)); }

enum { E_OK = 0, E_ERRO, E_CAIXA };
static int corpo(const char*& kind, bool& used_box, bool& armed) {
  Bench& b = *X.b; InfoRun& I = *X.I; const Ensaio* t = X.t; bool box = X.box;
  GerPassos G; G.inicia(t, I.p);
  double total = G.total(), done = 0;
  Buf motivo; checa_montagem(t, b.box, I.SEM_PLACA, motivo);
  if (motivo.n) { snprintf(b.erro, sizeof(b.erro), "%s", motivo.c_str()); return E_CAIXA; }
  if (box) {
    CxStat st; b.box_stat(st);
    if (st.estop) { snprintf(b.erro, sizeof(b.erro), "emerg\xC3\xAAncia acionada na caixa (destravar o bot\xC3\xA3o e clicar Conectar)"); return E_CAIXA; }
    char m[80]; snprintf(m, sizeof(m), "Caixa: rel\xC3\xAAs %02Xh, Q-SW fechada.", t->rel); aviso(m);
    if (!b.box_config(t->rel)) return strncmp(b.erro, "caixa", 5) && strncmp(b.erro, "app", 3) ? E_ERRO : E_CAIXA;
    used_box = true;
  } else if (tem_nota_pulse(t, I.p)) {
    aviso("Sem a caixa: interrup\xC3\xA7\xC3\xB5" "es de 50 e 100 ms desligando a sa\xC3\xAD" "da da fonte DP2031; as menores (s\xC3\xB3 com a Q-SW da caixa) s\xC3\xA3o puladas.");
  }
  X.trava = false; X.ntrava = 0;
  if (I.SEM_PLACA) aviso("Montagem SEM PLACA (valida\xC3\xA7\xC3\xA3o da bancada): carga DL3031 em corrente constante; os crit\xC3\xA9rios da placa ficam informativos.");
  if (t->cp && (eh(kind, "auto") || eh(kind, "arb")) && !I.SEM_PLACA) {
    float vmn = INFINITY; G.inicia(t, I.p); double v, d; int nt;
    while (G.prox(v, d, nt)) if (!isnan(v) && v > 0 && strncmp(nota_txt(nt), "PULSE:", 6)) vmn = fminf(vmn, (float)fabs(v));
    if (vmn < INFINITY) {
      float ocp_ok, imx; Buf av;
      if (!b.limites(t->ovp, t->ocp, vmn, ocp_ok, imx, av)) return E_ERRO;
      float pw = I.p.get("pot", 30);
      if (!strcmp(b.mode, "PAR") && !b.sim) imx *= 2;          // em Parallel o limite gravado é por canal (2 × 3 A = 6 A)
      // Na queda rápida a DL3031 em CP passa da potência programada e a fonte desaba: o limite de corrente da carga no ensaio
      // fica em 1,25 × a corrente da potência na menor tensão, e nunca acima de 60 % do que a fonte entrega.
      b.dl_ilim_ens = (float)pyround(fmax(0.5, fmin(fmin(CARGA_IMAX, FONTE_FRAC * (double)imx), 1.25 * pw / (vmn * 0.9))), 2);
      snprintf(I.ilim_carga, sizeof(I.ilim_carga), "%.2f A (1,25 \xC3\x97 %.0f W / (%.1f V \xC3\x97 0,9), m\xC3\xA1x. 60 %% da fonte)", b.dl_ilim_ens, pw, vmn);
      char m[420]; snprintf(m, sizeof(m), "Carga DL3031 em CP limitada a %.2f A neste ensaio (evita o pico de corrente da carga na queda).", b.dl_ilim_ens); aviso(m);
      float ineed = pw / (vmn * 0.9f);
      if (ineed > b.dl_ilim_ens) {
        int pmax = (int)(vmn * b.dl_ilim_ens * 0.8f);
        snprintf(I.aviso_pot, sizeof(I.aviso_pot), "carga de %.0f W em %.1f V pede \xE2\x89\x88 %.1f A; fonte DP2031 at\xC3\xA9 %.1f A e carga DL3031 limitada a %.2f A em CP: no ponto mais baixo a carga n\xC3\xA3o chega \xC3\xA0 pot\xC3\xAAncia programada (use \xE2\x89\xA4 %d W para a pot\xC3\xAAncia valer o ensaio todo)",
                 pw, vmn, ineed, imx, b.dl_ilim_ens, pmax);
        snprintf(m, sizeof(m), "ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 em %.1f V a carga de %.0f W pediria \xE2\x89\x88 %.1f A. A carga DL3031 fica limitada a %.2f A em CP (fonte DP2031 at\xC3\xA9 %.1f A): nesse trecho a pot\xC3\xAAncia fica abaixo de %.0f W. Para manter a pot\xC3\xAAncia o ensaio todo, use \xE2\x89\xA4 %d W.",
                 vmn, pw, ineed, b.dl_ilim_ens, imx, pw, pmax);
        aviso(m);
      }
    }
  }
  if (eh(kind, "arb") && I.arb_auto) {        // etapa 1: o Arb da fonte ainda não foi portado → passo a passo (como o "Arb recusado")
    kind = "auto";
    snprintf(I.arb_recusado, sizeof(I.arb_recusado), "Arb da fonte DP2031 ainda n\xC3\xA3o portado para o STM32 (etapa 2)");
    aviso("ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 Arb da fonte DP2031: etapa 2 do porte para o STM32. O ensaio segue com a placa aplicando o perfil passo a passo pela fonte (degraus curtos com \xE2\x89\x88 20\xE2\x80\x93" "50 ms de atraso; o tempo real sai no oscilosc\xC3\xB3pio MSO22).");
  }
  Leitura r; double tt;
  if (eh(kind, "auto")) {
    float v0 = 12.0f;
    G.inicia(t, I.p); { double v, d; int nt; while (G.prox(v, d, nt)) if (!isnan(v)) { v0 = (float)fabs(v); break; } }
    if ((t->flags & BX_CH3) && box) v0 = 12.0f;
    float ocp_ok, imax; Buf av;
    if (!b.limites(t->ovp, t->ocp, v0, ocp_ok, imax, av)) return E_ERRO;
    if (av.n) { Buf m; m.add("ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 "); m.add(av.c_str()); aviso(m.c_str()); }
    if (!b.setv(v0, imax) || !b.out(true)) return E_ERRO;
    dorme(2);
    if (t->cp) { G.inicia(t, I.p); double v, d; int nt; float vn = 12; while (G.prox(v, d, nt)) if (!isnan(v) && v != 0) { vn = v; break; } if (!carga_on(vn)) return E_ERRO; }
    { G.inicia(t, I.p); double v, d; int nt; bool cc = false; while (G.prox(v, d, nt)) if (!strncmp(nota_txt(nt), "CC:", 3)) { cc = true; break; }
      if (cc) { if (!b.load_cc_prep()) return E_ERRO; dorme(0.8); } }
    { ErrList e; b.errs(&e); if (e.n) { Buf m; m.add("ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 comando recusado: "); e.junta(m); aviso(m.c_str()); } }
    X.t0 = agora_s(); bool inv = false, cut = false;
    G.inicia(t, I.p); double v, dur; int nt;
    while (G.prox(v, dur, nt)) {
      if (S.parar) break;
      char nota[72]; snprintf(nota, sizeof(nota), "%s", nota_txt(nt));
      if ((t->flags & BX_CH3) && box) { if (!b.set3(fmaxf(isnan(v) ? 0 : v, 0), 1.0f)) return E_ERRO; }   // BT_17: varre o CH3 no IGN_IN (K4)
      else if (isnan(v)) {
        if (box && (t->flags & BX_SWCUT)) { if (!b.box_sw(false)) return E_CAIXA; cut = true; }          // corte rápido pela Q-SW
        else if (!b.out(false)) return E_ERRO;
      } else {
        bool want_inv = v < 0 && box && (t->flags & BX_INV);
        if (want_inv != inv) {                                                     // inversão pelo K1, sempre a seco
          if (!b.setv(fabsf(v), imax) || !b.box_config(t->rel | (want_inv ? K1 : 0))) return strncmp(b.erro, "caixa", 5) && strncmp(b.erro, "app", 3) ? E_ERRO : E_CAIXA;
          inv = want_inv; if (!b.out(true)) return E_ERRO;
        }
        if (cut) { if (!b.box_sw(true)) return E_CAIXA; cut = false; }
        if (!b.setv(fabsf(v), imax) || !b.out(true)) return E_ERRO;
      }
      if (!strncmp(nota, "CC:", 3)) { if (!b.load_cc((float)atof(nota + 3))) return E_ERRO; }
      if (!strncmp(nota, "PULSE:", 6) && box) {
        if (!b.box_pulse((uint32_t)atol(strchr(nota, ':') + 1))) return E_CAIXA;   // no Python, em paralelo (thread); aqui ≤ 1 s
      } else if (!strncmp(nota, "PULSE:", 6)) {                                     // sem a caixa: só ≥ 50 ms, pela saída da fonte
        long us = atol(strchr(nota, ':') + 1);
        if (us >= 50000) { if (!b.out(false)) return E_ERRO; esperar_ms((uint32_t)(us / 1000)); if (!b.out(true)) return E_ERRO; }
        else snprintf(nota, sizeof(nota), "pulado sem a caixa (%ld \xC2\xB5s)", us);
      }
      double t_end = X.t0 + done + dur; float vprog = isnan(v) ? 0.0f : fabsf(v);
      float r_comp = cal_ajuste() ? CALJ.r_in : CAL.r_cabo;            // com a calibração da jiga, usa a R da entrada (fonte → placa)
      bool comp = (I.comp || cal_ajuste()) && r_comp > 0 && !eh(t->id, "BT_00") && !eh(t->id, "CAL_00") && !isnan(v) && v > 0 && !((t->flags & BX_CH3) && box);
      if (dur < 0.5f) espera(t_end);                                    // degrau curto (passo a passo): sem leitura no meio
      while (agora_s() < t_end && !S.parar) {
        if (!log_(X.t0, v, nota, tt, r)) return E_ERRO;
        ve_trava(v, r, imax);
        if (comp && !isnan(r.iin)) {                                    // queda no cabo: V_fonte = V_prog + R × I (máx. +3 V e abaixo do OVP)
          float vt = fminf(fminf(v + r_comp * fmaxf(r.iin, 0.0f), v + 3.0f), t->ovp - 0.5f);
          if (fabsf(vt - vprog) > 0.005f) { if (!b.setv(vt, imax)) return E_ERRO; vprog = vt; }
        }
        dado((float)((done + dur - (t_end - agora_s())) / total), nota);
        dorme(fmin(0.2, fmax(0.02, dur / 60.0)));
      }
      done += dur;
    }
    if (eh(t->id, "BT_00") && !S.parar) {
      // captura do osciloscópio no BT_00: etapa 2 (no Python, osc_bt00 ou a linha "Osciloscópio – não usado")
    }
  } else if (eh(kind, "ext")) {          // gerador / equipamento externo direto no CN1 da placa: fonte desligada, carga registra
    if (!b.out(false) || !b.load_cp(I.p.get("pot", 30))) return E_ERRO;
    aviso("Equipamento externo no CN1 da placa (fonte DP2031 desligada; fios da placa SOLTOS dos bornes -XD6 da caixa). Carga DL3031 e oscilosc\xC3\xB3pio MSO22 registram; aplique o pulso no gerador e clique PARAR depois.");
    X.t0 = agora_s(); double t_fim = NAN;
    while (!S.parar) {
      if (!log_(X.t0, NAN, "externo", tt, r)) return E_ERRO;
      dado((float)fmin(1, tt / fmax(total + 6, 1)), "externo");
      if (isnan(t_fim) && b.sim && tt > total + 4) t_fim = tt + 1.5;
      if (!isnan(t_fim) && tt >= t_fim) break;
      dorme(0.1);
    }
  } else {                                // registro (manual, ou Arb sem o automático): até PARAR
    if (box && t->vreg > 0) { if (!b.setup(t->ovp, t->ocp) || !b.setv(t->vreg, t->ocp - 0.5f) || !b.out(true)) return E_ERRO; dorme(1); }
    if (t->cp && eh(kind, "arb")) { G.inicia(t, I.p); double v, d; int nt; float vn = 12; while (G.prox(v, d, nt)) if (!isnan(v) && v != 0) { vn = v; break; } if (!carga_on(vn)) return E_ERRO; }
    X.t0 = agora_s();
    while (!S.parar) {
      if (!log_(X.t0, NAN, "registro", tt, r)) return E_ERRO;
      dado((float)fmin(1, tt / fmax(total + 5, 1)), "registro");
      dorme(0.1);
    }
  }
  (void)armed;
  return E_OK;
}

void runner_executa() {
  if (!S.pendente) return;
  S.pendente = false;
  Bench* bp = g_bench;
  Resultado& R = RES[res_prox]; res_prox = (res_prox + 1) % N_RESULT;
  R.status.limpa(); R.metr.limpa(); R.crit.limpa(); R.res[0] = 0; R.usado = true; R.tem_doc = false;
  R.i = S.prox; R.tem_amostras = true;
  InfoRun& I = R.i; const Ensaio* t = I.t;
  if (!bp) { R.status.add("ERRO: bancada desconectada"); S.fim = &R; S.rodando = false; snprintf(S.msg, sizeof(S.msg), "%s", R.status.c_str()); return; }
  Bench& b = *bp;
  I.SEM_PLACA = I.sem_placa && !eh(t->mont, "autoteste") && !eh(t->id, "BT_00") && !eh(t->id, "CAL_00");
  b.dl_ilim_ens = NAN;
  bool box = b.box && !(t->flags & BX_SKIP);
  I.jiga00 = (t->flags & BX_JIGA) && box;                // BT_00 pela jiga (caixa + pontes no -XD6, sem placa)
  if (I.jiga00) { I.r_cal = CALJ.r_tot; I.r_max = CALJ.r_tot_max; snprintf(I.jdata, sizeof(I.jdata), "%s", CALJ.data); I.jok = CALJ.ok; }
  bool pausa0 = CAL_PAUSA;
  if (I.jiga00) { CAL_PAUSA = true; snprintf(I.montagem_bt00, sizeof(I.montagem_bt00), "pela jiga: caixa + pontes no -XD6, sem placa (leituras cruas)"); }
  if (b.sim) sim_direct = (t->flags & BX_DIRECT) || I.SEM_PLACA;
  const char* kind = effective_kind(t, b.box); bool used_box = false, armed = false;
  if (b.sim && (eh(kind, "manual") || (eh(kind, "arb") && !I.arb_auto))) { kind = "auto"; aviso("Simula\xC3\xA7\xC3\xA3o: o app faz o papel do operador e aplica os passos do ensaio na fonte."); }
  snprintf(b.mode, sizeof(b.mode), "%s", !strncmp(t->mode, "Parallel", 8) ? "PAR" : "SER");
  X.b = &b; X.I = &I; X.t = t; X.box = box;
  ACC = Acc(); ACC.inicia(t);
  int e = corpo(kind, used_box, armed);
  snprintf(I.kind_ef, sizeof(I.kind_ef), "%s", kind);
  if (e == E_ERRO) R.status.addf("ERRO: %s", b.erro);
  else if (e == E_CAIXA) R.status.addf("Caixa: %s", b.erro);
  else R.status.add(S.parar && (eh(kind, "auto") || armed) ? "Interrompido" : "Conclu\xC3\xAD" "do");
  // finally do Python: desliga com segurança
  if (eh(kind, "auto") || eh(kind, "ext") || armed || used_box) { if (used_box) b.safe_off(); else { b.load_off(); b.out(false); } }
  else b.load_off();
  if (b.sim) sim_direct = false;
  CAL_PAUSA = pausa0;
  { ErrList el; b.errs(&el); if (el.n) { R.status.add(" \xC2\xB7 comandos recusados: "); Buf j; el.junta(j); R.status.add(j.c_str()); } }
  if (X.trava) R.status.add(" \xC2\xB7 INV\xC3\x81LIDO: a fonte travou no limite de corrente com a carga em CP (limite da bancada, n\xC3\xA3o da placa)");
  if (I.arb_recusado[0]) R.status.add(" \xC2\xB7 Arb da fonte: etapa 2 do porte \xE2\x80\x93 perfil aplicado passo a passo pela placa");
  if (b.par_fix == 2 && eh(kind, "auto")) R.status.add(" \xC2\xB7 ATEN\xC3\x87\xC3\x83O: a fonte n\xC3\xA3o informa a corrente do CH2 em Parallel; IIN = 2 \xC3\x97 CH1 (estimado, os canais n\xC3\xA3o dividem igual)");
  R.passo = am_passo;
  metricas_fim(R);                                        // critérios (página e relatório) e, no CAL_00, o autoajuste
  if (eh(t->id, "CAL_00") && !strncmp(R.status.c_str(), "Conclu\xC3\xAD" "do", 10)) {
    extern bool cal_de_leituras(Buf& txt); Buf tx;
    if (cal_de_leituras(tx)) R.status.addf(" \xC2\xB7 AUTOAJUSTE: %s \xC2\xB7 gravado na mem\xC3\xB3ria flash da placa", tx.c_str());
    else R.status.addf(" \xC2\xB7 autoajuste n\xC3\xA3o gravado (%s)", tx.c_str());
  }
  if (I.report && am_g > 0) {
    R.tem_doc = true;
    if (I.SEM_PLACA) R.status.add(" \xC2\xB7 SEM PLACA");
    if (!strncmp(R.status.c_str(), "Interrompido", 12)) R.status.addf(" \xC2\xB7 %s PARCIAL (ensaio interrompido \xE2\x80\x93 n\xC3\xA3o vale como resultado)", R.res);
    else R.status.addf(" \xC2\xB7 %s", R.res);
  } else if (I.report) R.status.add(" \xC2\xB7 relat\xC3\xB3rio n\xC3\xA3o gerado (CSV vazio)");
  hist_add(R);
  S.fim = &R; S.rodando = false;
  snprintf(S.msg, sizeof(S.msg), "%s", R.status.c_str());
  if (!strncmp(R.status.c_str(), "Conclu\xC3\xAD" "do", 10)) S.prog = 1.0f;
}
