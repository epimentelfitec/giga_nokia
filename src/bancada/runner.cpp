// runner.cpp – execução dos ensaios na placa. Porte do Runner.run do app Python R13.27 (bancada_fitec_gui.py) e do
// start() do app web R13.28. O ensaio roda no laço principal e chama pump() nas esperas (rede, página e caixa seguem vivas).
// FW2.1.0 (etapa 2): captura no osciloscópio MSO22 (osc_arm / osc_fetch / osc_bt00 do Python). Ainda sem o Arb da fonte: o
// perfil é aplicado passo a passo, como no "Arb recusado" do Python. Código gerado com apoio de IA: revisão de par
// obrigatória; vincular ao Jira e versionar.
#include "estado.h"
#include "acc.h"
#include "relogio.h"
#include "sim.h"
#include "osc.h"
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
  {                                                   // osc_cfg do Python: src AUTO|CH1|CH2|AUX|REG, nível (V ou vazio), tempo/div
    char x[24]; a["osc"]["src"].txt(x, sizeof(x)); snprintf(I.osc_src, sizeof(I.osc_src), "%s", x[0] ? x : "AUTO");
    a["osc"]["level"].txt(x, sizeof(x)); for (char* c = x; *c; c++) if (*c == ',') *c = '.';
    char* e; float lv = strtof(x, &e); I.osc_level = (x[0] && e != x) ? lv : NAN;
    a["osc"]["hdiv"].txt(x, sizeof(x)); float hd = (float)atof(x); I.osc_hdiv = hd > 0 ? hd : 0.02f;
  }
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
  // página: captura do osciloscópio zerada (o Python põe oscwave = None e oscprog = [0, "aguardando …"] se marcado)
  OSCC.tem = false; OSCC.v = 0; OSCC.n = 0;
  OSCP.ativo = info.osc_on; OSCP.f = 0;
  snprintf(OSCP.txt, sizeof(OSCP.txt), "%s", eh(info.t->id, "BT_00") ? "aguardando o fim dos degraus" : "aguardando o ensaio");
}

// ------------------------------------------------------------------ execução
struct Ctx {
  Bench* b; InfoRun* I; const Ensaio* t; bool box; bool trava = false; int ntrava = 0; double t0 = 0;
  Resultado* R = nullptr;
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

// ------------------------------------------------------------------ osciloscópio MSO22 (FW2.1.0: osc_arm, osc_fetch, osc_bt00)
struct OscCapt { bool ok = false; char src[8] = ""; float lvl = NAN; double janela = 0, t0 = 0; };
static void op(float f, const char* txt) { OSCP.ativo = true; OSCP.f = f; snprintf(OSCP.txt, sizeof(OSCP.txt), "%s", txt); }
static void conta_ok(const char* c, int& nok, int& nt) {
  nok = nt = 0;
  for (const char* p = c; *p; p++) if (*p == '\x1e' && p > c) { char o = p[-1]; if (o != '-') { nt++; if (o == '1') nok++; } }
}
static void op_fim() {                                   // _op_fim do Python: barra própria com o veredito do osciloscópio
  int nok, nt; conta_ok(X.R->osc.c_str(), nok, nt);
  char t[96]; snprintf(t, sizeof(t), "%s \xC2\xB7 %d/%d crit\xC3\xA9rios OK", nt ? (nok == nt ? "APROVADO" : "REPROVADO") : "INFORMATIVO", nok, nt);
  op(1.0f, t);
}
static void oscwave(const char* rot) {                   // a captura vai para o gráfico da página assim que é lida
  OSCC.tem = true; OSCC.v++; snprintf(OSCC.src, sizeof(OSCC.src), "%s", rot); snprintf(OSCC.base, sizeof(OSCC.base), "%s", X.I->base);
}
static void ccrit(const char* nome, const char* val, const char* lim, int ok) {
  Buf& b = X.R->osc; b.add(nome); b.addc('\x1f'); b.add(val); b.addc('\x1f'); b.add(lim); b.addc('\x1f'); b.addc(ok < 0 ? '-' : ok ? '1' : '0'); b.addc('\x1e');
}
static bool osc_arm(float v0, bool used_box, OscCapt& cap) {
  // captura única para o ensaio: CH1 = VIN, CH2 = VSYS, 0 V a 1 div do fundo. Disparo: AUX (-XG1) com a caixa, senão CH1
  // descendo a 80 % de V0. Sem queda rápida no perfil (rampas, registro): grava o ensaio inteiro em vez de esperar um disparo.
  Bench& b = *X.b; InfoRun& I = *X.I; const Ensaio* t = X.t; Osc o(b); char src[8]; snprintf(src, sizeof(src), "%s", I.osc_src);
  bool aux_ok = used_box && AUX_OK != 0;               // R13.27: com o AUX reprovado (cabo -XG1 fora), dispara pelo CH1 como sem a caixa
  GerPassos G; G.inicia(t, I.p);
  if (!strcmp(src, "AUTO") && !aux_ok) {
    double v, d, ant = NAN; int nt; bool queda = false;
    while (G.prox(v, d, nt)) {
      double vv = isnan(v) ? 0.0 : fabs(v);
      if (!strncmp(nota_txt(nt), "PULSE", 5) || (!isnan(ant) && vv < 0.8 * ant)) queda = true;
      ant = vv;
    }
    if (!queda) snprintf(src, sizeof(src), "REG");
  }
  char m[200];
  if (!strcmp(src, "REG")) {                             // registro do ensaio inteiro: uma janela do tamanho do ensaio
    G.inicia(t, I.p); double tot = G.total(); float hdiv = (float)osc_nice(tot * 1.1 / 10), vdiv = (float)osc_nice(fmax(t->ovp, fabs(v0) * 1.2) / 8);
    if (!o.setup(0, 0, vdiv, hdiv, "CH1", 0.5f, "RISe", 0, "AUTO", -4)) goto erro;
    op(0.1f, "configurando"); o.arm();
    snprintf(m, sizeof(m), "registrando o ensaio inteiro (%g s/div)", hdiv); op(0.25f, m);
    snprintf(m, sizeof(m), "Oscilosc\xC3\xB3pio: registro do ensaio inteiro, %g s/div", hdiv); aviso(m);
    cap.ok = true; snprintf(cap.src, sizeof(cap.src), "REG"); cap.janela = hdiv * 10.0; cap.t0 = agora_s(); return true;
  }
  {
    if (!strcmp(src, "AUTO")) snprintf(src, sizeof(src), "%s", aux_ok ? "AUX" : "CH1");
    float vdiv = (float)osc_nice(fmax(t->ovp, fabs(v0) * 1.2) / 8), lvl = I.osc_level, hdiv = I.osc_hdiv;
    bool aux = !strcmp(src, "AUX");
    if (isnan(lvl) && !aux) lvl = (float)pyround(0.8 * fabs(v0), 2);
    if (!o.setup(0, 0, vdiv, hdiv, src, aux ? NAN : lvl, "FALL", 20, "NORMal", -4)) goto erro;
    op(0.1f, "configurando"); bool pronto = o.arm(); op(0.25f, "armado \xE2\x80\x93 aguardando o disparo durante o ensaio");
    char nv[32] = ""; if (!isnan(lvl) && !aux) snprintf(nv, sizeof(nv), " %g V", lvl);
    snprintf(m, sizeof(m), "Oscilosc\xC3\xB3pio armado: disparo %s%s, %g ms/div%s", src, nv, hdiv * 1000, pronto ? "" : " (sem confirma\xC3\xA7\xC3\xA3o de \"pronto\")");
    aviso(m);
    cap.ok = true; snprintf(cap.src, sizeof(cap.src), "%s", src); cap.lvl = aux ? NAN : lvl; return true;
  }
erro:
  snprintf(m, sizeof(m), "ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 oscilosc\xC3\xB3pio n\xC3\xA3o armado: %.140s", o.erro); aviso(m);
  return false;
}
static bool osc_arm_ext(float ua, float pk, double tot, OscCapt& cap) {
  // pulso de gerador externo: disparo único no CH1 na borda do pulso (meio caminho entre UA e o pico)
  Osc o(*X.b); InfoRun& I = *X.I; bool rise = pk > ua; float lvl = I.osc_level;
  if (isnan(lvl)) lvl = (float)pyround(ua + 0.5 * (pk - ua), 1);
  float vdiv = (float)osc_nice(fmax(fabs(pk), fabs(ua)) * 1.25 / 4), hdiv = I.osc_hdiv > 0 ? I.osc_hdiv : (float)osc_nice(fmax(tot, 1e-5) * 1.3 / 8);
  char m[200];
  if (!o.setup(0, 0, vdiv, hdiv, "CH1", lvl, rise ? "RISe" : "FALL", 15, "NORMal", 0)) {
    snprintf(m, sizeof(m), "ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 oscilosc\xC3\xB3pio n\xC3\xA3o armado: %.140s", o.erro); aviso(m); return false;
  }
  op(0.1f, "configurando"); o.arm(); op(0.25f, "armado \xE2\x80\x93 aguardando o pulso do gerador");
  snprintf(m, sizeof(m), "Oscilosc\xC3\xB3pio armado: CH1 %s em %g V, %g s/div", rise ? "subindo" : "descendo", lvl, hdiv); aviso(m);
  cap.ok = true; snprintf(cap.src, sizeof(cap.src), "CH1"); cap.lvl = lvl; cap.janela = hdiv * 10.0; return true;
}
static void osc_fetch(const OscCapt& cap) {
  Osc o(*X.b); bool reg = !strcmp(cap.src, "REG");
  op(0.5f, reg ? "terminando o registro" : "verificando o disparo");
  bool ok_;
  if (reg) {                                             // registro: espera a janela terminar (≈ 10 % maior que o ensaio)
    double rest = cap.janela - (agora_s() - cap.t0);
    if (rest > 1) { char m[64]; snprintf(m, sizeof(m), "terminando o registro (\xE2\x89\x88 %.0f s)", rest); op(0.5f, m); }
    ok_ = o.wait((float)fmax(1.0, rest + 5));
  } else ok_ = o.wait((float)fmax(1.0, 0.25 * cap.janela));
  if (!ok_) {
    o.stop(); char l[120]; snprintf(l, sizeof(l), "fonte %s \xE2\x80\x93 ajustar n\xC3\xADvel / tempo por divis\xC3\xA3o", cap.src);
    ccrit("Oscilosc\xC3\xB3pio: disparo", "n\xC3\xA3o disparou", l, -1);
  } else {
    op(0.6f, "lendo CH1 e CH2");
    OscStat s1, s2; s2.ma = true; s2.lim = crit("vsys_min");
    if (o.wave(1, s1, true) && o.wave(2, s2, true)) {
      char rot[64]; if (reg) snprintf(rot, sizeof(rot), "registro do ensaio inteiro"); else snprintf(rot, sizeof(rot), "disparo %s", cap.src);
      oscwave(rot);
      osc_metricas(X.t->id, X.I->SEM_PLACA, s1, s2, X.R->osc);
    } else {
      char v[220]; snprintf(v, sizeof(v), "erro: %.200s", o.erro);
      ccrit("Oscilosc\xC3\xB3pio", v, "conferir o cabo de rede e o Diagn\xC3\xB3stico SCPI", -1);
    }
  }
  op_fim();
}
static void rd5(Leitura& o) {                            // _rd do Python: 5 leituras, mediana de cada grandeza
  float v[4][5]; int n[4] = {0, 0, 0, 0};
  for (int k = 0; k < 5; k++) {
    Leitura r; if (!X.b->read(r)) continue;
    float x[4] = {r.vin, r.iin, r.vsys, r.isys};
    for (int j = 0; j < 4; j++) if (!isnan(x[j])) v[j][n[j]++] = x[j];
  }
  float* d[4] = {&o.vin, &o.iin, &o.vsys, &o.isys};
  for (int j = 0; j < 4; j++) {
    int m = n[j]; if (!m) { *d[j] = NAN; continue; }
    for (int a = 1; a < m; a++) { float x = v[j][a]; int b = a - 1; while (b >= 0 && v[j][b] > x) { v[j][b + 1] = v[j][b]; b--; } v[j][b + 1] = x; }
    *d[j] = m % 2 ? v[j][m / 2] : (v[j][m / 2 - 1] + v[j][m / 2]) / 2;
  }
}
static void osc_bt00(float imax) {
  // BT_00 + osciloscópio (CH1 no + da fonte, CH2 no + da carga, terra das pontas no − da carga; pela jiga: CH1 no -XD11,
  // CH2 no -XD19, terra no -XD20). 1) DC a 12 V, 0 A · 2) degrau 0 → 4 A com o CH2 em AC · 3) DC a 24 V, 0 A.
  Bench& b = *X.b; Osc o(b); InfoRun& I = *X.I; const float i_step = 4.0f; bool trig = false; char v[260], l[260], e[200] = "";
  const float pct = crit("osc_tol_pct"), tolv = crit("osc_tol_v");
  auto tol = [&](float x) { return pct * fabsf(x) + tolv; };
  auto tol_txt = [&](float x) { snprintf(l, sizeof(l), "\xE2\x89\xA4 %.0f mV (%g %% + %g mV)", tol(x) * 1000, pct * 100, tolv * 1000); return l; };
  aviso("Oscilosc\xC3\xB3pio: comunica\xC3\xA7\xC3\xA3o, tens\xC3\xA3o nos dois canais e degrau de carga\xE2\x80\xA6"); op(0.05f, "comunica\xC3\xA7\xC3\xA3o");
  bool falhou = false;
  do {
    char idn[96];
    if (!o.q("*IDN?", idn, sizeof(idn))) { snprintf(e, sizeof(e), "%s", o.erro); falhou = true; break; }
    { const char* c = strchr(idn, ','); char mo[48]; if (c) { const char* d = strchr(c + 1, ','); snprintf(mo, sizeof(mo), "%.*s", (int)(d ? d - c - 1 : (long)strlen(c + 1)), c + 1); } else snprintf(mo, sizeof(mo), "%.47s", idn);
      if (b.quedas(DEV_OSC)) snprintf(v, sizeof(v), "%s \xC2\xB7 conex\xC3\xA3o reaberta %u\xC3\x97", mo, (unsigned)b.quedas(DEV_OSC)); else snprintf(v, sizeof(v), "%s", mo);
      char up[96]; size_t k = 0; for (; idn[k] && k < sizeof(up) - 1; k++) up[k] = (char)toupper((unsigned char)idn[k]); up[k] = 0;
      ccrit("Oscilosc\xC3\xB3pio: comunica\xC3\xA7\xC3\xA3o", v, "responde *IDN?", strstr(up, "MSO2") != nullptr); }
    // 1) DC a 12 V
    if (!b.setv(12.0f, imax) || !b.out(true) || !b.load_cc(0.0f)) { snprintf(e, sizeof(e), "%s", b.erro); falhou = true; break; }
    dorme(1.5); Leitura r0; rd5(r0);
    op(0.12f, "tens\xC3\xA3o DC a 12 V");
    if (isnan(r0.vin)) { snprintf(e, sizeof(e), "leitura da fonte falhou (%s)", b.erro); falhou = true; break; }
    float v12 = (float)pyround(r0.vin, 1);
    if (!o.setup(v12, v12, 0.1f, 0.02f, "CH1", v12, "RISe", 50, "AUTO", 0)) { snprintf(e, sizeof(e), "%s", o.erro); falhou = true; break; }
    o.arm();
    if (!(o.wait(4.0f) || o.force())) { snprintf(e, sizeof(e), "captura DC a 12 V n\xC3\xA3o conclu\xC3\xAD" "da"); falhou = true; break; }
    OscStat d1, d2;
    if (!o.wave(1, d1, false) || !o.wave(2, d2, false)) { snprintf(e, sizeof(e), "%s", o.erro); falhou = true; break; }
    float c1a = d1.media(), c2a = d2.media();
    snprintf(v, sizeof(v), "%.3f \xC3\x97 %.3f V", c1a, r0.vin); ccrit("Oscilosc\xC3\xB3pio CH1 \xC3\x97 fonte (12 V, 0 A)", v, tol_txt(r0.vin), fabsf(c1a - r0.vin) <= tol(r0.vin));
    snprintf(v, sizeof(v), "%.3f \xC3\x97 %.3f V", c2a, r0.vsys); ccrit("Oscilosc\xC3\xB3pio CH2 \xC3\x97 carga (12 V, 0 A)", v, tol_txt(r0.vsys), fabsf(c2a - r0.vsys) <= tol(r0.vsys));
    // 2) degrau 0 → 4 A com o CH2 em AC (com 12 V de offset o MSO22 só aceita ≥ 1 V/div: a borda de 0,19 V ficava abaixo da
    //    histerese do disparo, bancada 02/12/2026). Com a caixa: tenta primeiro o disparo pelo TRIG -XG1 (AUX).
    bool aux = b.box;
    if (aux && AUX_OK == 0) {
      aux = false;
      ccrit("Oscilosc\xC3\xB3pio: disparo AUX pelo TRIG -XG1", "n\xC3\xA3o usado \xE2\x80\x93 reprovado antes", "ligar o cabo -XG1 \xE2\x86\x92 Aux In e usar \"Testar disparo AUX\" na aba Teste da jiga", -1);
    }
    float rj0 = I.jiga00 ? I.r_cal : NAN, esc2 = 0.02f, lvl2 = -0.06f;
    if (!isnan(rj0) && rj0 > 0) {                       // pela jiga o degrau é ≈ I × R do roteiro 3 (≈ 1,4 V): escala e nível proporcionais
      float dv_exp = rj0 * i_step; esc2 = 1.0f;
      for (float x : {0.02f, 0.05f, 0.1f, 0.2f, 0.5f, 1.0f}) if (x * 4 >= dv_exp) { esc2 = x; break; }
      lvl2 = -(float)pyround(fmax(0.06, 0.3 * dv_exp), 3);
    }
    bool pronto = false; char st_fim[32] = "";
    auto degrau = [&](bool aux_) -> bool {
      char t[120]; if (aux_) snprintf(t, sizeof(t), "armado \xE2\x80\x93 degrau 0 \xE2\x86\x92 4 A (disparo AUX pelo -XG1)");
      else snprintf(t, sizeof(t), "armado \xE2\x80\x93 degrau 0 \xE2\x86\x92 4 A (CH2 em AC, %g mV/div)", esc2 * 1000);
      op(aux_ ? 0.25f : 0.32f, t);
      bool okc = o.w("CH2:COUPling AC") && o.wf("CH2:SCAle %g", esc2) && o.w("CH2:OFFSet 0") && o.w("CH2:POSition 2") && o.wf("HORizontal:SCAle %s", aux_ ? "0.02" : "0.005") &&
                 o.w("HORizontal:POSition 20") && o.w("TRIGger:A:TYPe EDGE") && o.w("TRIGger:A:EDGE:COUPling DC");
      if (okc) okc = aux_ ? (o.w("TRIGger:A:EDGE:SOUrce AUXiliary") && o.w("TRIGger:A:EDGE:SLOpe RISe") && o.w("TRIGger:AUXLevel 1.5"))
                          : (o.w("TRIGger:A:EDGE:SOUrce CH2") && o.w("TRIGger:A:EDGE:SLOpe FALL") && o.wf("TRIGger:A:LEVel:CH2 %g", lvl2));
      if (okc) okc = o.w("TRIGger:A:MODe NORMal");
      char r[16]; if (!okc || !o.q("*OPC?", r, sizeof(r))) { snprintf(e, sizeof(e), "%s", o.erro); return false; }
      dorme(1.0);                                         // acoplamento AC acomodar (constante de tempo < 0,1 s)
      pronto = o.arm(); dorme(0.3);
      if (aux_) b.box_trig();                             // pulso de 10 µs no -XG1 → Aux In; o degrau vem logo depois
      if (!b.load_cc(i_step)) { snprintf(e, sizeof(e), "%s", b.erro); return false; }
      bool tg = o.wait(6.0f); snprintf(st_fim, sizeof(st_fim), "disparado");
      if (!tg && !o.q("TRIGger:STATE?", st_fim, sizeof(st_fim))) snprintf(st_fim, sizeof(st_fim), "?");
      trig = tg; return true;
    };
    if (!degrau(aux)) { falhou = true; break; }
    if (aux && !trig) {                                   // o pulso do -XG1 não disparou: registra e repete pela queda do CH2 (AC)
      char ev[160]; int ne = o.errs(ev, sizeof(ev));
      snprintf(v, sizeof(v), "n\xC3\xA3o disparou \xC2\xB7 estado %s%s%.90s", st_fim, ne ? " \xC2\xB7 recusado: " : "", ne ? ev : "");
      ccrit("Oscilosc\xC3\xB3pio: disparo AUX pelo TRIG -XG1", v, "dispara no pulso da caixa \xE2\x80\x93 conferir o cabo BNC -XG1 \xE2\x86\x92 Aux In (painel da FRENTE do MSO22) e usar \"Testar disparo AUX\" na aba Teste da jiga", 0);
      aviso("ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 o oscilosc\xC3\xB3pio n\xC3\xA3o disparou pelo AUX (-XG1): repetindo o degrau com o disparo pela queda do CH2 (AC).");
      o.stop(); b.load_cc(0.0f); dorme(2.0); AUX_OK = 0;      // os próximos ensaios disparam pelo CH1 até o AUX passar no teste
      aux = false; if (!degrau(false)) { falhou = true; break; }
    } else if (aux) { ccrit("Oscilosc\xC3\xB3pio: disparo AUX pelo TRIG -XG1", "disparou", "dispara no pulso da caixa", 1); AUX_OK = 1; }
    if (!trig && !o.force()) { snprintf(e, sizeof(e), "captura do degrau n\xC3\xA3o conclu\xC3\xAD" "da (nem for\xC3\xA7" "ada)"); falhou = true; break; }
    dorme(1.0); Leitura r1; rd5(r1);
    snprintf(v, sizeof(v), "%.3f A \xC2\xB7 tens\xC3\xA3o na carga %.3f V", r1.isys, r1.vsys); snprintf(l, sizeof(l), "\xE2\x89\x88 %.1f A (confere se a carga aplicou o degrau)", i_step);
    ccrit("Degrau na carga DL3031", v, l, isnan(r1.isys) ? -1 : fabsf(r1.isys - i_step) < 0.2f);
    snprintf(v, sizeof(v), "%s%s", trig ? "disparou" : "n\xC3\xA3o disparou (for\xC3\xA7" "ado)", aux ? " \xC2\xB7 AUX (-XG1)" : " \xC2\xB7 CH2 em AC");
    ccrit("Oscilosc\xC3\xB3pio: disparo no degrau 0 \xE2\x86\x92 4 A", v, "dispara sozinho (AUX pelo TRIG -XG1 da caixa ou queda do CH2)", trig);
    if (!trig) { snprintf(v, sizeof(v), "pronto=%s \xC2\xB7 estado=%s", pronto ? "True" : "False", st_fim); ccrit("Diagn\xC3\xB3stico do disparo", v, "informativo", -1); }
    op(0.45f, trig ? "disparou \xE2\x80\x93 lendo CH1 e CH2" : "n\xC3\xA3o disparou \xE2\x80\x93 lendo CH1 e CH2");
    OscStat s1, s2;
    if (!o.wave(1, s1, true) || !o.wave(2, s2, true)) { snprintf(e, sizeof(e), "%s", o.erro); falhou = true; break; }
    // o CH2 foi capturado em AC: soma o nível DC medido antes (só para o gráfico e o CSV)
    float off2 = c2a - OSCC.media_t(1, OSCC.t(0), -0.001); if (!isnan(off2)) OSCC.soma[1] = off2;
    snprintf(v, sizeof(v), "degrau 0 \xE2\x86\x92 4 A a 12 V (CH2 em AC + n\xC3\xADvel DC)%s", trig ? "" : " (for\xC3\xA7" "ado)"); oscwave(v); op(0.6f, "calculando");
    double te = 0.0;
    if (aux && trig) {                                    // pelo -XG1 o disparo vem um pouco antes do degrau: borda no CH2 (60 mV abaixo da base)
      float b0 = OSCC.media_t(1, OSCC.t(0), -0.001);
      for (int q = 0; q < OSCC.n; q++) if (OSCC.t(q) > 0 && OSCC.y(1, q) < b0 - 0.06f) { te = OSCC.t(q); break; }
      snprintf(v, sizeof(v), "%.1f ms", te * 1000); ccrit("Atraso do degrau ap\xC3\xB3s o TRIG", v, "informativo (comando USB da carga DL3031 + resposta)", -1);
    }
    float dv2 = OSCC.media_t(1, te - 0.009, te - 0.001) - OSCC.media_t(1, te + 0.0005, te + 0.0025);   // logo após a borda (AC: antes de decair)
    bool jg = I.jiga00 && !isnan(I.r_cal) && I.r_cal > 0;
    float di = (isnan(r1.isys) ? i_step : r1.isys) - (isnan(r0.isys) ? 0.0f : r0.isys), dv_cal = (jg ? I.r_cal : CAL.r_cabo) * di;
    if (trig) snprintf(v, sizeof(v), "%.0f mV (%.0f m\xCE\xA9)", dv2 * 1000, di ? dv2 / di * 1000 : NAN); else snprintf(v, sizeof(v), "sem disparo \xE2\x80\x93 n\xC3\xA3o vale");
    if (jg) snprintf(l, sizeof(l), "\xE2\x89\x88 roteiro 3: %.0f mV (jiga inteira) \xE2\x80\x93 informativo", dv_cal * 1000);
    else snprintf(l, sizeof(l), "\xE2\x89\x88 CAL_00: %.0f mV (cabos + e \xE2\x88\x92) \xE2\x80\x93 informativo", dv_cal * 1000);
    ccrit("Degrau na carga pelo CH2 (0 \xE2\x86\x92 4 A)", v, l, -1);
    if (trig) {
      int k = 0; for (int q = 1; q < OSCC.n; q++) if (OSCC.t(q) >= te - 0.001) { k = q; break; }
      float lo = OSCC.media_t(1, te + 0.0005, te + 0.0025), hi = OSCC.media_t(1, te - 0.009, te - 0.001);
      if (k && hi - lo > 0.02f) {
        double t10 = NAN, t90 = NAN;
        for (int q = k; q < OSCC.n; q++) if (OSCC.y(1, q) <= hi - 0.1f * (hi - lo)) { t10 = OSCC.t(q); break; }
        for (int q = k; q < OSCC.n; q++) if (OSCC.y(1, q) <= hi - 0.9f * (hi - lo)) { t90 = OSCC.t(q); break; }
        snprintf(v, sizeof(v), "%.0f \xC2\xB5s", (t90 - t10) * 1e6); ccrit("Borda do degrau no CH2 (10\xE2\x80\x93" "90 %)", v, "informativo (resposta da carga DL3031)", -1);
      }
    }
    o.w("CH2:COUPling DC"); b.load_cc(0.0f);
    // 3) DC a 24 V
    aviso("Oscilosc\xC3\xB3pio: confer\xC3\xAAncia a 24 V\xE2\x80\xA6"); op(0.75f, "confer\xC3\xAAncia a 24 V");
    if (!b.setv(24.0f, imax)) { snprintf(e, sizeof(e), "%s", b.erro); falhou = true; break; }
    dorme(1.5); Leitura r2; rd5(r2);
    if (isnan(r2.vin)) { snprintf(e, sizeof(e), "leitura da fonte falhou (%s)", b.erro); falhou = true; break; }
    float v24 = (float)pyround(r2.vin, 1);
    if (!o.setup(v24, v24, 0.2f, 0.02f, "CH1", v24, "RISe", 50, "AUTO", 0)) { snprintf(e, sizeof(e), "%s", o.erro); falhou = true; break; }
    o.arm();
    if (!(o.wait(4.0f) || o.force())) { snprintf(e, sizeof(e), "captura a 24 V n\xC3\xA3o conclu\xC3\xAD" "da"); falhou = true; break; }
    op(0.88f, "lendo CH1 e CH2 a 24 V");
    OscStat z1, z2;
    if (!o.wave(1, z1, false) || !o.wave(2, z2, false)) { snprintf(e, sizeof(e), "%s", o.erro); falhou = true; break; }
    float a1 = z1.media(), a2 = z2.media();
    snprintf(v, sizeof(v), "%.3f \xC3\x97 %.3f V", a1, r2.vin); ccrit("Oscilosc\xC3\xB3pio CH1 \xC3\x97 fonte (24 V, 0 A)", v, tol_txt(r2.vin), fabsf(a1 - r2.vin) <= tol(r2.vin));
    snprintf(v, sizeof(v), "%.3f \xC3\x97 %.3f V", a2, r2.vsys); ccrit("Oscilosc\xC3\xB3pio CH2 \xC3\x97 carga (24 V, 0 A)", v, tol_txt(r2.vsys), fabsf(a2 - r2.vsys) <= tol(r2.vsys));
    if (b.quedas(DEV_OSC)) { snprintf(v, sizeof(v), "%u", (unsigned)b.quedas(DEV_OSC)); ccrit("Oscilosc\xC3\xB3pio: quedas da conex\xC3\xA3o", v, "0 (cada queda = sess\xC3\xA3o reaberta; conferir o cabo)", 0); }
    { char ev[160]; if (o.errs(ev, sizeof(ev))) ccrit("Oscilosc\xC3\xB3pio: comandos recusados", ev, "conferir no Diagn\xC3\xB3stico SCPI", 0); }
  } while (false);
  if (falhou) { snprintf(v, sizeof(v), "erro: %.200s", e); ccrit("Oscilosc\xC3\xB3pio", v, "conferir o cabo de rede, as pontas e o Diagn\xC3\xB3stico SCPI", 0); }
  b.load_cc(0.0f); b.setv(12.0f, imax);                  // finally do Python: devolve o osciloscópio em DC e RUN
  for (const char* c : {"CH2:COUPling DC", "TRIGger:A:MODe AUTO", "ACQuire:STOPAfter RUNSTop", "ACQuire:STATE RUN"}) o.w(c);
  op_fim();
}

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
    OscCapt ocap; bool tem_cap = false;                 // FW2.1.0: osciloscópio armado antes do perfil
    if (I.osc_on && b.tem_osc && !eh(t->id, "BT_00") && !eh(t->id, "CAL_00")) tem_cap = osc_arm(v0, used_box, ocap);
    X.t0 = agora_s(); bool inv = false, cut = false, trig_sent = false; double v_ant = v0;
    G.inicia(t, I.p); double v, dur; int nt;
    while (G.prox(v, dur, nt)) {
      if (S.parar) break;
      char nota[72]; snprintf(nota, sizeof(nota), "%s", nota_txt(nt));
      bool evento = isnan(v) || (v_ant != 0 && fabs(v) < 0.8 * fabs(v_ant)) || (v < 0 && 0 <= v_ant);
      if (tem_cap && !strcmp(ocap.src, "AUX") && box && evento && !trig_sent && strncmp(nota, "PULSE:", 6)) {
        b.box_trig(); trig_sent = true;                     // pulso no -XG1 junto com o primeiro evento (corte, queda, inversão)
      }
      if (!isnan(v)) v_ant = v;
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
    if (tem_cap) osc_fetch(ocap);
    if (eh(t->id, "BT_00") && !S.parar) {
      if (I.osc_on && b.tem_osc) osc_bt00(imax);
      else ccrit("Oscilosc\xC3\xB3pio", "n\xC3\xA3o usado neste BT_00", !I.osc_on ? "para validar o oscilosc\xC3\xB3pio MSO22: marcar \"Usar\" no topo + Conectar e \"Capturar no oscilosc\xC3\xB3pio\""
                                                                      : "marcado, mas o oscilosc\xC3\xB3pio MSO22 n\xC3\xA3o est\xC3\xA1 conectado (Usar + Conectar)", -1);
    }
  } else if (eh(kind, "ext")) {          // gerador / equipamento externo direto no CN1 da placa: fonte desligada, carga registra
    if (!b.out(false) || !b.load_cp(I.p.get("pot", 30))) return E_ERRO;
    aviso("Equipamento externo no CN1 da placa (fonte DP2031 desligada; fios da placa SOLTOS dos bornes -XD6 da caixa). Carga DL3031 e oscilosc\xC3\xB3pio MSO22 registram; aplique o pulso no gerador e clique PARAR depois.");
    OscCapt ocap; bool tem_cap = false;
    if (I.osc_on && b.tem_osc) {
      float ua = NAN, pk = NAN; G.inicia(t, I.p); double v, d; int nt;
      while (G.prox(v, d, nt)) if (!isnan(v)) { if (isnan(ua)) ua = pk = (float)v; else if (fabs(v - ua) > fabs(pk - ua)) pk = (float)v; }
      if (!isnan(ua)) tem_cap = osc_arm_ext(ua, pk, total, ocap);
    }
    X.t0 = agora_s(); double t_fim = NAN;
    while (!S.parar) {
      if (!log_(X.t0, NAN, "externo", tt, r)) return E_ERRO;
      dado((float)fmin(1, tt / fmax(total + 6, 1)), "externo");
      if (isnan(t_fim) && ((b.sim && tt > total + 4) || (tem_cap && Osc(b).done()))) t_fim = tt + 1.5;
      if (!isnan(t_fim) && tt >= t_fim) break;
      dorme(0.1);
    }
    if (tem_cap) osc_fetch(ocap);
  } else {                                // registro (manual, ou Arb sem o automático): até PARAR
    if (box && t->vreg > 0) { if (!b.setup(t->ovp, t->ocp) || !b.setv(t->vreg, t->ocp - 0.5f) || !b.out(true)) return E_ERRO; dorme(1); }
    if (t->cp && eh(kind, "arb")) { G.inicia(t, I.p); double v, d; int nt; float vn = 12; while (G.prox(v, d, nt)) if (!isnan(v) && v != 0) { vn = v; break; } if (!carga_on(vn)) return E_ERRO; }
    OscCapt ocap; bool tem_cap = false;
    if (I.osc_on && b.tem_osc) {
      float v0r = t->vreg > 0 ? t->vreg : 12.0f;
      if (!(t->vreg > 0)) { G.inicia(t, I.p); double v, d; int nt; while (G.prox(v, d, nt)) if (!isnan(v) && v != 0) { v0r = (float)fabs(v); break; } }
      tem_cap = osc_arm(v0r, used_box, ocap);
    }
    X.t0 = agora_s();
    while (!S.parar) {
      if (!log_(X.t0, NAN, "registro", tt, r)) return E_ERRO;
      dado((float)fmin(1, tt / fmax(total + 5, 1)), "registro");
      dorme(0.1);
    }
    if (tem_cap) osc_fetch(ocap);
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
  X.b = &b; X.I = &I; X.t = t; X.box = box; X.R = &R;
  R.osc.limpa(); R.osc_res[0] = 0;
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
  { int nok, nt; conta_ok(R.osc.c_str(), nok, nt);        // coluna "osciloscopio" do histórico (Python: historico_add)
    snprintf(R.osc_res, sizeof(R.osc_res), "%s", !nt ? "" : (nok == nt ? "APROVADO" : "REPROVADO")); }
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
