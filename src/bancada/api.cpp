// api.cpp – rotas da página da bancada. Porte do servidor do app web Python R13.28 (bancada_fitec_web.py) e do painel
// manual da aba "Teste da jiga" (jiga_teste.py R13.27). Pedidos que mexem nos instrumentos só rodam no nível de cima do
// laço (topo = true); no meio de outra operação respondem "ocupado" (mesmas mensagens do Python) ou esperam a vez.
// SEGURANÇA: sem senha por enquanto (decisão do usuário). Mantidos: cabeçalho X-Bancada (outro site não consegue mandar
// comandos), conferência do Host (DNS rebinding) e o PARAR automático se a página some por 15 s durante o ensaio.
// Ligar a placa na rede interna: com o aval da Segurança da Informação. Código gerado com apoio de IA: revisão de par
// obrigatória antes do uso; vincular ao Jira e versionar.
#include "api.h"
#include "estado.h"
#include "flashcfg.h"
#include "relogio.h"
#include "sim.h"
#include "jiga.h"
#include "osc.h"
#include "../sistema.h"
#include "../rede/rede.h"
#include "../gerado/pagina.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

// cópia de texto entre campos diferentes do mesmo struct (o GCC acusava sobreposição que não existe: -Wrestrict)
__attribute__((noinline)) static void cp_txt(char* d, size_t n, const char* s) { snprintf(d, n, "%s", s); }
static const char* NOME_I[3] = {"Fonte DP2031", "Carga DL3031", "Oscilosc\xC3\xB3pio MSO22"};
static const char* DICA[3] = {
  "conferir o cabo de rede da fonte DP2031 e o IP (no painel da fonte: Utility \xE2\x86\x92 I/O \xE2\x86\x92 LAN); se travou, desligar e ligar a fonte",
  "conferir o cabo de rede da carga DL3031 e o IP (Utility \xE2\x86\x92 Interface \xE2\x86\x92 LAN, licen\xC3\xA7" "a LAN-DL3); se travou, desligar e ligar a carga e clicar Conectar de novo",
  "conferir o cabo de rede e o IP do oscilosc\xC3\xB3pio MSO22 (Utility \xE2\x86\x92 I/O \xE2\x86\x92 LAN); d\xC3\xA1 para conectar sem ele desmarcando \"Usar\""};
// FW2.0.9: create_link recusado por falta de vagas. Cada vez que a placa reinicia (gravação, RESET, watchdog) com a bancada
// conectada, o instrumento fica com o link antigo preso; versões até a FW2.0.8 não conseguiam liberar.
static const char* DICA_VAGAS = "o instrumento est\xC3\xA1 com todas as vagas de conex\xC3\xA3o ocupadas (links presos de quando a placa "
  "reiniciou, foi regravada ou desligada com a bancada conectada, ou outro programa conectado nele): desligar e ligar o instrumento e clicar Conectar. "
  "A partir do FW2.1.1 a placa libera sozinha o link que ela deixou preso num RESET ou grava\xC3\xA7\xC3\xA3o; antes de desligar a NUCLEO, clique Desconectar";
static const char* dica(int i, const char* e) { return strstr(e, "sem recursos") ? DICA_VAGAS : DICA[i]; }
static bool g_quit = false;
static uint32_t t_live = 0;

// ------------------------------------------------------------------ sequência (SEQ do Python)
struct SeqRes { char id[12]; char res[40]; char osc[16]; char status[128]; char csv[52]; char doc[52]; };
static struct {
  char state[12] = "parada"; char ids[48][12]; int nids = 0, idx = -1; char msg[900] = ""; SeqRes res[48]; int nres = 0; char doc[52] = "";
  bool go = false, stop = false;
  Buf a;                         // corpo do /api/seq/start (série, Jira, opções)
  int fase = 0;                  // 0 = próximo ensaio · 1 = pausa (montagem) · 2 = esperando o ensaio terminar
  char prev[24] = "\x01"; bool tem_prev = false;
  int64_t quando = 0;
} SEQ;
static bool seq_viva() { return !strcmp(SEQ.state, "rodando") || !strcmp(SEQ.state, "pausa"); }

// ------------------------------------------------------------------ respostas
static Atende erro(Resposta& rs, const char* msg, int cod = 400) { rs.codigo = cod; rs.corpo.limpa(); Js j(rs.corpo); j.o().k("erro").s(msg).fo(); return FEITO; }
static Atende ok_(Resposta& rs) { rs.corpo.add("{\"ok\":true}"); return FEITO; }
bool api_caixa_em_uso() { return g_bench && g_bench->box && !g_bench->sim && !jiga_hb_pausa(); }   // roteiro 2: passo do watchdog
bool api_seq_viva() { return seq_viva(); }
bool api_seq_pausa() { return !strcmp(SEQ.state, "pausa"); }
static void cal_json(Js& j) {
  j.o().k("r_cabo").n(CAL.r_cabo).k("v_off12").n(CAL.v_off12).k("v_off24").n(CAL.v_off24).k("i_gain").n(CAL.i_gain).k("i_off").n(CAL.i_off)
   .k("data").s(CAL.data).k("ok").bo(CAL.ok).fo();
}
static const char* nm(const char* s, char* o, size_t n) {     // 'RIGOL,DP2031,…' → 'DP2031'
  const char* c = strchr(s, ',');
  if (!c) { snprintf(o, n, "%s", s); return o; }
  const char* e = strchr(c + 1, ','); snprintf(o, n, "%.*s", (int)(e ? e - c - 1 : (long)strlen(c + 1)), c + 1); return o;
}
static void ip2visa(const char* x, char* o, size_t n) {
  // só o IP (ex.: 10.19.0.47, por DHCP) → endereço VISA de rede; o resto fica como está
  char t[96]; snprintf(t, sizeof(t), "%s", x ? x : ""); char* s = t; while (*s == ' ') s++;
  size_t l = strlen(s); while (l && s[l - 1] == ' ') s[--l] = 0;
  int d = 0, p = 0; bool so = l > 0;
  for (char* c = s; *c; c++) { if (*c == '.') { p++; d = 0; } else if (isdigit((unsigned char)*c)) { if (++d > 3) so = false; } else so = false; }
  if (so && p == 3) snprintf(o, n, "TCPIP0::%s::inst0::INSTR", s); else snprintf(o, n, "%s", s);
}

// ------------------------------------------------------------------ /api/init, /api/test, /api/wave
static Atende r_init(Resposta& rs) {
  Buf& b = rs.corpo; b.add("{"); b.add(INIT_FIXO);
  Js j(b); j.vazio[0] = false;
  char ver[160]; snprintf(ver, sizeof(ver), VER_FW " \xC2\xB7 porte do app %s", APP_PY_VER);
  j.k("ver").s(ver).k("cal"); cal_json(j);
  j.k("dp").s("").k("dl").s("").k("osc").s("TCPIP0::192.168.10.2::inst0::INSTR").k("logdir").s(S.logdir);
  j.k("cfg"); Buf c; cfg_json(c); j.raw(c.c_str());
  b.add("}");
  return FEITO;
}
static void params_qs(const Ensaio* t, const char* q, Params& p) {     // ?p={"pot":"25"} (inválidos ignorados, como no Python)
  params_padrao(t, p);
  static char tx[512]; http_arg(q, "p", tx, sizeof(tx));
  Jv o = json_raiz(tx); char k[16]; Jv v;
  for (int i = 0; o.membro(i, k, sizeof(k), v); i++) { double x; if (p.tem(k) && v.num_ok(x)) p.set(k, (float)x); }
}
static Atende r_test(const Pedido& pd, Resposta& rs, bool wave) {
  char id[24], sp[4]; http_arg(pd.consulta, "id", id, sizeof(id)); http_arg(pd.consulta, "sp", sp, sizeof(sp));
  const Ensaio* t = ensaio(id);
  if (!t) { char m[40]; snprintf(m, sizeof(m), "'%s'", id); return erro(rs, m); }
  if (!wave) {
    int k = (g_bench && g_bench->box ? 2 : 0) + (!strcmp(sp, "1") ? 1 : 0);
    rs.fixo = t->info_gz[k]; rs.nfixo = t->info_len[k]; rs.gzip = true; return FEITO;
  }
  Params p; params_qs(t, pd.consulta, p);
  Js j(rs.corpo); j.o(); wave_json(t, p, j); potf_json(t, p, j); j.fo();
  return FEITO;
}

// ------------------------------------------------------------------ /api/poll
static void pts_json(Js& j, uint32_t since, uint32_t& nx) {
  int lo = 0, hi = am_n;                               // primeira amostra com g ≥ since
  while (lo < hi) { int m = (lo + hi) / 2; if (AM[m].g < since) lo = m + 1; else hi = m; }
  nx = since; j.k("pts").a();
  for (int i = lo, k = 0; i < am_n && k < 250; i++, k++) {          // FW2.1.0: 250 por resposta (RAM: a captura do osciloscópio ocupa ≈ 30 KB)
    const Amostra& a = AM[i]; const char* n = am_nota(a.nota);
    float v = (!strcmp(n, "registro") || !strcmp(n, "externo")) ? a.vin : a.vset;
    double pin = (double)a.vin * a.iin, ps = (double)a.vsys * a.isys, ef = pin > 0.5 ? ps / pin : NAN, tm = -INFINITY;
    for (int c = 0; c < 4; c++) { float x = tc_f(a.tc[c]); if (!isnan(x)) tm = fmax(tm, x); }
    if (tm == -INFINITY) tm = NAN;
    j.a().n(a.t).n(v).n(a.vin).n(a.iin).n(a.vsys).n(a.isys).n(ps).n(ef).n(tm).n(a.ign == 255 ? NAN : a.ign).fa();
    nx = a.g + 1;
  }
  j.fa();
}
static void seq_json(Js& j) {
  j.o().k("state").s(SEQ.state).k("ids").a(); for (int i = 0; i < SEQ.nids; i++) j.s(SEQ.ids[i]); j.fa();
  j.k("idx").i(SEQ.idx).k("msg").s(SEQ.msg).k("results").a();
  for (int i = 0; i < SEQ.nres; i++) {
    const SeqRes& r = SEQ.res[i]; const Ensaio* t = ensaio(r.id);
    j.o().k("id").s(r.id).k("nome").s(t ? t->nome : "?").k("res").s(r.res).k("osc").s(r.osc).k("status").s(r.status).k("csv").s(r.csv).k("doc").s(r.doc).fo();
  }
  j.fa().k("doc").s(SEQ.doc).fo();
}
static void end_json(Js& j, const Resultado* r) {
  if (!r) { j.nul(); return; }
  char csv[60], doc[60]; snprintf(csv, sizeof(csv), "%s.csv", r->i.base); if (r->tem_doc) snprintf(doc, sizeof(doc), "%s.html", r->i.base); else doc[0] = 0;
  j.o().k("status").s(r->status.c_str()).k("csv").s(csv).k("doc").s(doc).k("crit").a();
  for (const char* p = r->crit.c_str(); *p;) {
    const char* e = strchr(p, '\x1e'); if (!e) break;
    const char* f[4]; size_t n[4]; const char* q = p;
    for (int k = 0; k < 4; k++) { const char* s = (const char*)memchr(q, '\x1f', e - q); f[k] = q; n[k] = s ? (size_t)(s - q) : (size_t)(e - q); q = s ? s + 1 : e; }
    j.a().sn(f[0], n[0]).sn(f[1], n[1]).sn(f[2], n[2]); if (*f[3] == '-') j.nul(); else j.bo(*f[3] == '1'); j.fa();
    p = e + 1;
  }
  j.fa().k("osc").nul().fo();
}
struct ProdPoll : Produtor {                             // poll com a captura do osciloscópio no lugar do "null" de oscw
  Buf b; size_t corte, off = 0; int fase = 0, est = 0, idx = 0;
  ProdPoll(Buf& x, size_t c) : corte(c) { b.troca(x); }
  size_t gera(char* d, size_t max) override {
    if (fase == 0) { size_t k = corte - off; if (k > max) k = max; memcpy(d, b.p + off, k); off += k; if (off >= corte) { fase = 1; off = corte + 4; } if (k) return k; }
    if (fase == 1) { size_t k = osc_json_gera(d, max, est, idx, 2000); if (est >= 5) fase = 2; if (k) return k; }
    if (fase == 2) { size_t k = b.n > off ? b.n - off : 0; if (k > max) k = max; memcpy(d, b.p + off, k); off += k; return k; }
    return 0;
  }
};
struct ProdOscCsv : Produtor {                           // <base>_osc.csv (t_s;ch1_vin;ch2_vsys), como o osc_save do Python
  int idx = -1; uint16_t v; explicit ProdOscCsv(uint16_t x) : v(x) {}
  size_t gera(char* d, size_t max) override { if (OSCC.v != v || !OSCC.tem) return 0; return osc_csv_gera(d, max, idx); }
};
static Atende r_poll(const Pedido& pd, Resposta& rs) {
  S.last_poll = millis();
  char a[16]; uint32_t since = http_arg(pd.consulta, "since", a, sizeof(a)) ? (uint32_t)strtoul(a, nullptr, 10) : 0;
  int run = http_arg(pd.consulta, "run", a, sizeof(a)) ? atoi(a) : 0;
  if (run != S.run) since = 0;
  Bench* b = g_bench; Js j(rs.corpo); j.o();
  j.k("run").i(S.run).k("running").bo(S.rodando).k("test"); if (S.test) j.s(S.test->id); else j.nul();
  j.k("msg").s(S.msg).k("prog").n(S.prog).k("end"); end_json(j, S.rodando ? nullptr : S.fim);
  j.k("fase"); if (S.fase_n >= 0) j.a().i(S.fase_n).s(S.fase_txt).fa(); else j.nul();
  j.k("n").i((long)am_g);
  uint32_t nx; pts_json(j, since, nx); j.k("nx").i((long)nx);
  j.k("conn").s(S.conn).k("conn_ok").bo(S.conn_ok).k("box");
  if (b && b->box) { CxStat st; b->box_stat(st); j.s(st.estop ? "EMERG\xC3\x8ANCIA acionada na caixa" : "caixa OK"); } else j.nul();
  j.k("conn_prog");
  if (S.conectando) { j.o().k("dp").s(S.prog_dp).k("dl").s(S.prog_dl); if (S.prog_osc[0]) j.k("osc").s(S.prog_osc); j.fo(); } else j.nul();
  j.k("total").n(S.t_total).k("sim").bo(b && b->sim).k("oscprog");
  if (OSCP.ativo) j.a().n(OSCP.f).s(OSCP.txt).fa(); else j.nul();
  j.k("seq"); seq_json(j);
  // FW2.1.0: a captura só vai quando a página ainda não tem esta versão (oscv); como passa de 60 KB, sai em fluxo (ProdPoll)
  int oscv = http_arg(pd.consulta, "oscv", a, sizeof(a)) ? atoi(a) : 0;
  bool manda_osc = OSCC.tem && oscv != OSCC.v;
  j.k("oscv").i(OSCC.v).k("oscw"); size_t corte = rs.corpo.n; j.nul(); j.k("warns").a();
  for (const char* p = S.warns.c_str(); *p;) { const char* e = strchr(p, '\x1e'); size_t n = e ? (size_t)(e - p) : strlen(p); j.sn(p, n); p += n; if (*p) p++; }
  j.fa().k("cal"); cal_json(j);
  j.k("fast"); if (b) { j.a(); if (b->fast_dp < 0) j.nul(); else j.bo(b->fast_dp); if (b->fast_dl < 0) j.nul(); else j.bo(b->fast_dl); j.fa(); } else j.nul();
  j.k("live"); if (b && S.live_ok) { j.a(); for (float x : S.live) j.n(x); j.fa(); } else j.nul();
  j.k("live_err").s(b ? S.live_err : "");
  j.fo();
  if (manda_osc) { ProdPoll* pp = new ProdPoll(rs.corpo, corte); if (pp) { rs.prod = pp; } }
  return FEITO;
}

// ------------------------------------------------------------------ conectar / desconectar
static Atende r_connect(Jv a, Resposta& rs) {
  if (S.rodando || S.pendente) return erro(rs, "Aguarde o fim do ensaio.");
  S.live_ok = false; S.conn_ok = false;
  Bench* old = g_bench; g_bench = nullptr;
  if (old) { old->safe_off(); old->fecha(); delete old; }
  cfg_atualiza(a);                                  // guarda o que foi digitado, mesmo que a conexão falhe
  char dp[96], dl[96], osc[96], t[96];
  a["dp"].txt(t, sizeof(t)); ip2visa(t, dp, sizeof(dp));
  a["dl"].txt(t, sizeof(t)); ip2visa(t, dl, sizeof(dl));
  a["osc"].txt(t, sizeof(t)); ip2visa(t[0] ? t : "TCPIP0::192.168.10.2::inst0::INSTR", osc, sizeof(osc));
  bool sim = a["sim"].verdade(), usebox = a["usebox"].verdade(), useosc = a["useosc"].verdade();
  Bench* b = new Bench(); b->sim = sim; b->box = usebox;
  char m1[40], m2[40], m3[40];
  if (sim) {
    sim_reset(usebox);
    b->abre(DEV_DP, dp, nullptr, 0); b->abre(DEV_DL, dl, nullptr, 0); b->idn();
    if (useosc) { b->tem_osc = true; snprintf(b->idn_osc, sizeof(b->idn_osc), "SIMULADO,MSO22,0,0"); snprintf(b->end_osc, sizeof(b->end_osc), "%s", osc); }
    g_bench = b; S.conn_ok = true; S.warns.limpa();
    snprintf(S.conn, sizeof(S.conn), "SIMULA\xC3\x87\xC3\x83O \xC2\xB7 fonte %s / carga %s%s%s%s%s", nm(b->idn_dp, m1, 40), nm(b->idn_dl, m2, 40), usebox ? " \xC2\xB7 caixa OK" : "",
             useosc ? " \xC2\xB7 oscilosc\xC3\xB3pio " : "", useosc ? nm(b->idn_osc, m3, 40) : "", useosc ? " OK" : "");
    Js j(rs.corpo); j.o().k("dp").s(dp).k("dl").s(dl).k("osc").s(osc).k("conn").s(S.conn).fo(); return FEITO;
  }
  // fonte e carga uma depois da outra; osciloscópio por último (no Python em paralelo); tudo em até 20 s
  S.conectando = true; snprintf(S.prog_dp, sizeof(S.prog_dp), "conectando\xE2\x80\xA6"); snprintf(S.prog_dl, sizeof(S.prog_dl), "conectando\xE2\x80\xA6");
  snprintf(S.prog_osc, sizeof(S.prog_osc), "%s", useosc ? "conectando\xE2\x80\xA6" : "");
  b->limite = millis() + 20000;
  char e_dp[300] = "", e_dl[300] = "";
  bool okdp = b->abre(DEV_DP, dp, S.prog_dp, sizeof(S.prog_dp)); if (!okdp) snprintf(e_dp, sizeof(e_dp), "%s", b->erro);
  bool okdl = okdp && b->abre(DEV_DL, dl, S.prog_dl, sizeof(S.prog_dl)); if (okdp && !okdl) snprintf(e_dl, sizeof(e_dl), "%s", b->erro);
  if (!okdp) snprintf(S.prog_dl, sizeof(S.prog_dl), "sem resposta");
  bool okosc = false; char e_osc[300] = "";
  if (useosc && okdp && okdl) { b->limite = millis() + 8000; okosc = b->abre(DEV_OSC, osc, S.prog_osc, sizeof(S.prog_osc)); if (!okosc) snprintf(e_osc, sizeof(e_osc), "%s", b->erro); }
  b->limite = 0;
  if (!okdp || !okdl) {
    b->fecha(); delete b; S.conectando = false;
    snprintf(S.conn, sizeof(S.conn), "falha na conex\xC3\xA3o: %s%s%s", !okdp ? "Fonte DP2031 sem resposta" : "", !okdp && !okdl ? " / " : "", !okdl ? "Carga DL3031 sem resposta" : "");
    Buf m;
    if (!okdp) m.addf("%s (%s): %.420s \xE2\x86\x92 %s", NOME_I[0], dp, e_dp, dica(0, e_dp));
    if (!okdl) m.addf("%s%s (%s): %.420s \xE2\x86\x92 %s", m.n ? " || " : "", NOME_I[1], dl, okdp ? e_dl : "n\xC3\xA3o testada (a fonte falhou antes)", okdp ? dica(1, e_dl) : DICA[1]);
    return erro(rs, m.c_str());
  }
  b->clear(); b->errs();                              // limpa erros antigos da fonte e da carga
  g_bench = b; S.conn_ok = true; S.warns.limpa(); S.conectando = false;
  char oscm[120] = "";
  if (useosc) {
    if (okosc) { b->tem_osc = true; snprintf(oscm, sizeof(oscm), " \xC2\xB7 oscilosc\xC3\xB3pio %s OK", nm(b->idn_osc, m3, 40)); }
    else {
      snprintf(oscm, sizeof(oscm), " \xC2\xB7 oscilosc\xC3\xB3pio N\xC3\x83O conectado");
      char w[600]; snprintf(w, sizeof(w), "ATEN\xC3\x87\xC3\x83O \xE2\x80\x93 oscilosc\xC3\xB3pio MSO22 (%s): %.120s \xE2\x86\x92 %s", osc, e_osc, dica(2, e_osc));
      if (S.warns.n) S.warns.addc('\x1e');
      S.warns.add(w);
    }
  }
  snprintf(S.conn, sizeof(S.conn), "conectado \xC2\xB7 fonte %s / carga %s%s%s", nm(b->idn_dp, m1, 40), nm(b->idn_dl, m2, 40), b->box ? " \xC2\xB7 caixa OK" : "", oscm);
  Js j(rs.corpo); j.o().k("dp").s(dp).k("dl").s(dl).k("osc").s(osc).k("conn").s(S.conn).k("warns").a();
  for (const char* p = S.warns.c_str(); *p;) { const char* e = strchr(p, '\x1e'); size_t n = e ? (size_t)(e - p) : strlen(p); j.sn(p, n); p += n; if (*p) p++; }
  j.fa().fo();
  return FEITO;
}
static Atende r_disconnect(Resposta& rs) {
  if (S.rodando || S.pendente) return erro(rs, "Pare o ensaio antes de desconectar.");
  Bench* b = g_bench; g_bench = nullptr;
  if (b) { b->safe_off(); b->fecha(); delete b; }
  snprintf(S.conn, sizeof(S.conn), "desconectado"); S.conn_ok = false; S.live_ok = false;
  Js j(rs.corpo); j.o().k("conn").s(S.conn).fo(); return FEITO;
}

// ------------------------------------------------------------------ diagnóstico SCPI (saída desligada)
static Atende r_diag(Resposta& rs) {
  Bench* b = g_bench;
  if (!b) return erro(rs, "Conecte primeiro.");
  if (S.rodando || S.pendente) return erro(rs, "Aguarde o fim do ensaio.");
  S.busy = true; esperar_ms(600);
  Js j(rs.corpo); j.o().k("rows").a(); int nok = 0, n = 0;
  auto teste = [&](const char* nome, int dev, const char* cmd, bool query) {
    b->errs(); char resp[160] = ""; bool ok;
    if (query) ok = b->q(dev, cmd, resp, sizeof(resp)); else ok = b->w(dev, cmd);
    ErrList e; Buf eb;
    if (ok) { esperar_ms(50); b->errs(&e); e.junta(eb); } else eb.addf("sem resposta: %s", b->erro);
    bool bom = ok && !e.n; n++; if (bom) nok++;
    j.a().bo(bom).s(nome).s(cmd).s(resp).s(eb.c_str()).s(NOME_I[dev]).fa();
  };
  teste("Identifica\xC3\xA7\xC3\xA3o", DEV_DP, "*IDN?", true); teste("Modo dos canais (s\xC3\xA9rie/paralelo)", DEV_DP, ":OUTPut:PAIR?", true);
  teste("Desliga sa\xC3\xAD" "da CH1", DEV_DP, ":OUTPut:STATe CH1,OFF", false);
  teste("Tens\xC3\xA3o/corrente 5 V / 1 A", DEV_DP, ":APPLy CH1,5.000,1.000", false);
  teste("Corrente 6 A (precisa de Parallel)", DEV_DP, ":APPLy CH1,5.000,6.000", false);
  teste("OVP 35 V", DEV_DP, ":OUTPut:OVP:VALue CH1,35.00", false); teste("Liga OVP", DEV_DP, ":OUTPut:OVP:STATe CH1,ON", false);
  teste("OCP 3,0 A", DEV_DP, ":OUTPut:OCP:VALue CH1,3.00", false); teste("OCP 6,5 A (precisa de Parallel)", DEV_DP, ":OUTPut:OCP:VALue CH1,6.50", false);
  teste("Liga OCP", DEV_DP, ":OUTPut:OCP:STATe CH1,ON", false);
  teste("Mede tens\xC3\xA3o CH1", DEV_DP, ":MEASure:VOLTage? CH1", true); teste("Mede corrente CH1", DEV_DP, ":MEASure:CURRent? CH1", true);
  teste("Mede corrente CH2 (Parallel: soma com o CH1)", DEV_DP, ":MEASure:CURRent? CH2", true);
  teste("Consulta \xC3\xBAnica CH1 (V, I, P)", DEV_DP, ":MEASure:ALL? CH1", true); teste("Consulta \xC3\xBAnica CH2 (V, I, P)", DEV_DP, ":MEASure:ALL? CH2", true);
  teste("Identifica\xC3\xA7\xC3\xA3o", DEV_DL, "*IDN?", true);
  teste("Carga: entrada OFF", DEV_DL, ":SOURce:INPut:STATe OFF", false);
  teste("Carga: modo CC", DEV_DL, ":SOURce:FUNCtion CURRent", false); teste("Carga: 0,1 A", DEV_DL, ":SOURce:CURRent:LEVel:IMMediate 0.100", false);
  teste("Carga: modo CP", DEV_DL, ":SOURce:FUNCtion POWer", false); teste("Carga: 10 W", DEV_DL, ":SOURce:POWer:LEVel:IMMediate 10.00", false);
  teste("Carga: limite de corrente em CP 6 A", DEV_DL, ":SOURce:POWer:ILIM 6.00", false);
  teste("Carga: mede tens\xC3\xA3o", DEV_DL, ":MEASure:VOLTage?", true); teste("Carga: mede corrente", DEV_DL, ":MEASure:CURRent?", true);
  teste("Carga: consulta \xC3\xBAnica (V;I)", DEV_DL, ":MEASure:VOLTage?;:MEASure:CURRent?", true);
  if (b->tem_osc) teste("Oscilosc\xC3\xB3pio MSO22: Identifica\xC3\xA7\xC3\xA3o", DEV_OSC, "*IDN?", true);
  j.fa().k("sim").bo(b->sim).fo();
  b->dlf = 0; b->dlin = -1; b->out(false); b->load_off(); b->setup(33, 3.0f);
  S.busy = false;
  snprintf(S.msg, sizeof(S.msg), "Diagn\xC3\xB3stico SCPI: %d/%d comandos aceitos.", nok, n);
  return FEITO;
}

// ------------------------------------------------------------------ quadro da bancada
static Atende r_bancada(Resposta& rs, bool pode_io) {
  Bench* b = g_bench; Js j(rs.corpo); j.o().k("rows").a();
  if (b) {
    char r[120];
    auto idn = [&](int dev, const char* cache) -> const char* {
      if (b->sim) return "SIMULA\xC3\x87\xC3\x83O";
      if (!pode_io) return cache;                       // ensaio rodando: usa o *IDN? da conexão
      if (b->q(dev, "*IDN?", r, sizeof(r))) return r;
      snprintf(r, sizeof(r), "sem resposta: %.80s", b->erro); return r;
    };
    auto com_quedas = [&](int dev, const char* t) -> const char* {   // FW2.0.6: conexão reaberta sozinha (como o n_reopen do Python)
      static char q[220];
      if (!b->quedas(dev)) return t;
      snprintf(q, sizeof(q), "%.120s \xC2\xB7 conex\xC3\xA3o reaberta %u\xC3\x97 (\xC3\xBAltima: %.60s)", t, (unsigned)b->quedas(dev), b->ult_queda(dev));
      return q;
    };
    j.a().s("Fonte DP2031").bo(true).s(b->end_dp).s(com_quedas(DEV_DP, idn(DEV_DP, b->idn_dp))).fa();
    j.a().s("Carga DL3031").bo(true).s(b->end_dl).s(com_quedas(DEV_DL, idn(DEV_DL, b->idn_dl))).fa();
    j.a().s("Oscilosc\xC3\xB3pio MSO22").bo(b->tem_osc).s(b->tem_osc ? b->end_osc : "\xE2\x80\x94").s(b->tem_osc ? (b->sim ? b->idn_osc : idn(DEV_OSC, b->idn_osc)) : "n\xC3\xA3o conectado (marcar \"Usar\")").fa();
    j.a().s("Caixa automatizada").bo(b->box).s(b->box ? "local (pinos da NUCLEO)" : "\xE2\x80\x94").s(b->box ? b->box_idn() : "n\xC3\xA3o conectada (marcar \"Usar\")").fa();
  } else j.a().s("Bancada").bo(false).s("\xE2\x80\x94").s("desconectada \xE2\x80\x93 clique Conectar").fa();
  char ip[200]; snprintf(ip, sizeof(ip), "%.150s", rede_ok() ? rede_ip() : rede_estado());
  if (rede_quedas_link()) {                                   // FW2.0.7: o link caiu desde o boot
    size_t k = strlen(ip); snprintf(ip + k, sizeof(ip) - k, " \xC2\xB7 o link caiu %lu\xC3\x97 desde o boot", (unsigned long)rede_quedas_link());
  }
  char fw[200]; snprintf(fw, sizeof(fw), "%s \xC2\xB7 MAC %s \xC2\xB7 nome " REDE_HOSTNAME " \xC2\xB7 %d conex\xC3\xB5" "es \xC2\xB7 pilha m\xC3\xA1x. %.1f de %lu KB", cx_idn(), rede_mac(), http_conexoes(),
                        h5_pilha_max() / 1024.0, (unsigned long)(h5_pilha_total() / 1024));
  j.a().s("Placa NUCLEO-H563ZI (rede e caixa)").bo(rede_ok()).s(ip).s(fw).fa();
  j.fa();
  char cal[200];
  if (CAL.r_cabo) snprintf(cal, sizeof(cal), "CAL_00 %s: cabos %.0f m\xCE\xA9 \xC2\xB7 \xCE\x94V sem corrente %.0f mV", CAL.data[0] ? CAL.data : "?", CAL.r_cabo * 1000, CAL.v_off12 * 1000);
  else snprintf(cal, sizeof(cal), "sem autoajuste (rodar o CAL_00)");
  char app[200]; snprintf(app, sizeof(app), "%s \xC2\xB7 %s \xC2\xB7 " VER_FW, APP_NOME, APP_PY_VER);
  j.k("cal").s(cal).k("app").s(app).k("logdir").s(S.logdir).k("sim").bo(b && b->sim).k("crit").s(CRIT_ROTULO).fo();
  return FEITO;
}

// ------------------------------------------------------------------ fonte do CN1 (botão "Desligar a placa")
static Atende r_src(Resposta& rs) {
  Bench* b = g_bench;
  if (!b || !b->box) return erro(rs, "Conecte a caixa automatizada primeiro.");
  if (S.rodando || S.pendente) return erro(rs, "Aguarde o fim do ensaio.");
  b->out(false); b->load_off(); b->box_sw(false); b->box_rel(0); b->box_src('0');
  jiga_painel_zera();
  const char* m = "Placa desligada: fonte e carga desligadas, Q-SW aberta, rel\xC3\xA9s soltos. J\xC3\xA1 pode soltar os fios dos bornes -XD6/-XD7. Gerador ISO: ligar direto no CN1 da placa.";
  snprintf(S.msg, sizeof(S.msg), "%s", m);
  Js j(rs.corpo); j.o().k("msg").s(m).fo(); return FEITO;
}

// ------------------------------------------------------------------ sequência
static Atende r_seq_start(Jv a, const char* corpo, Resposta& rs) {
  if (seq_viva()) return erro(rs, "J\xC3\xA1 h\xC3\xA1 uma sequ\xC3\xAAncia em andamento.");
  if (!g_bench) return erro(rs, "Clique em Conectar primeiro (ou marque Simula\xC3\xA7\xC3\xA3o).");
  SEQ.nids = 0; bool fora_setup = false;
  for (int i = 0; a["ids"].item(i).existe() && SEQ.nids < 48; i++) {
    char id[12]; a["ids"].item(i).txt(id, sizeof(id)); const Ensaio* t = ensaio(id);
    if (!t) continue;
    snprintf(SEQ.ids[SEQ.nids++], 12, "%s", id); if (!eh(t->mk, "setup")) fora_setup = true;
  }
  if (!SEQ.nids) return erro(rs, "A sequ\xC3\xAAncia est\xC3\xA1 vazia.");
  char sr[48]; a["serie"].txt(sr, sizeof(sr)); bool tem_sr = false; for (char* c = sr; *c; c++) if (*c != ' ') tem_sr = true;
  if (fora_setup && !tem_sr) return erro(rs, "Informe o n\xC2\xBA de s\xC3\xA9rie da placa em \"Op\xC3\xA7\xC3\xB5" "es do ensaio\".");
  SEQ.stop = SEQ.go = false; SEQ.a.limpa(); SEQ.a.add(corpo);
  snprintf(SEQ.state, sizeof(SEQ.state), "rodando"); SEQ.idx = -1; SEQ.nres = 0; SEQ.doc[0] = 0; SEQ.msg[0] = 0; SEQ.fase = 0; SEQ.tem_prev = false;
  SEQ.quando = relogio_ms();
  return ok_(rs);
}
static void seq_fim() {
  char ts[24]; relogio_agora(ts, sizeof(ts), true); snprintf(SEQ.doc, sizeof(SEQ.doc), "SEQ_%s.html", ts);
  if (SEQ.stop) { snprintf(SEQ.state, sizeof(SEQ.state), "parada"); snprintf(SEQ.msg, sizeof(SEQ.msg), "Sequ\xC3\xAAncia interrompida."); }
  else { snprintf(SEQ.state, sizeof(SEQ.state), "conclu\xC3\xAD" "da"); snprintf(SEQ.msg, sizeof(SEQ.msg), "Sequ\xC3\xAAncia conclu\xC3\xAD" "da."); }
}
// um passo da sequência (laço principal, fora de ensaio)
static void seq_tick() {
  if (!seq_viva()) return;
  Jv a = json_raiz(SEQ.a.c_str());
  if (SEQ.fase == 2) {                                 // esperando o ensaio terminar
    if (S.rodando || S.pendente) return;
    Resultado* r = S.fim; SeqRes& x = SEQ.res[SEQ.nres < 48 ? SEQ.nres++ : 47];
    cp_txt(x.id, sizeof(x.id), SEQ.ids[SEQ.idx]);
    x.osc[0] = 0;
    if (r) { snprintf(x.res, sizeof(x.res), "%s", res_de(r->status.c_str())); snprintf(x.status, sizeof(x.status), "%s", r->status.c_str()); snprintf(x.osc, sizeof(x.osc), "%s", r->osc_res);
             snprintf(x.csv, sizeof(x.csv), "%s.csv", r->i.base); if (r->tem_doc) snprintf(x.doc, sizeof(x.doc), "%s.html", r->i.base); else x.doc[0] = 0; }
    else { snprintf(x.res, sizeof(x.res), "sem resultado"); x.status[0] = x.csv[0] = x.doc[0] = 0; }
    if (S.parar) SEQ.stop = true;
    SEQ.fase = 0;
  }
  if (SEQ.fase == 1) {                                 // pausa: montagem
    if (SEQ.stop) { seq_fim(); return; }
    if (!SEQ.go) return;
    SEQ.go = false;
    const Ensaio* t = ensaio(SEQ.ids[SEQ.idx]);
    bool sp = a["sem_placa"].verdade() && !eh(t->img, "autoteste") && !eh(t->id, "BT_00") && !eh(t->id, "CAL_00");
    Buf mo; checa_montagem(t, g_bench && g_bench->box, sp, mo);
    if (mo.n) {
      Buf m; m.addf("N\xC3\x83O PODE RODAR ASSIM: %s ", mo.c_str());
      const char* p = strstr(SEQ.msg, "Montagem para "); m.add(p ? p : SEQ.msg);
      snprintf(SEQ.msg, sizeof(SEQ.msg), "%s", m.c_str()); return;
    }
    snprintf(SEQ.state, sizeof(SEQ.state), "rodando"); SEQ.msg[0] = 0; SEQ.fase = 3;     // 3 = monta conferida: rodar
  }
  if (SEQ.fase == 0) {                                 // próximo ensaio
    for (;;) {
      if (SEQ.stop || SEQ.idx + 1 >= SEQ.nids) { seq_fim(); return; }
      SEQ.idx++;
      const Ensaio* t = ensaio(SEQ.ids[SEQ.idx]); Bench* b = g_bench; bool cx = b && b->box;
      bool sp = a["sem_placa"].verdade() && t && !eh(t->img, "autoteste") && !eh(t->id, "BT_00") && !eh(t->id, "CAL_00");
      bool arb_auto = a["arb_auto"].existe() ? a["arb_auto"].verdade() : true;
      const char* pula = nullptr;
      if (!t || eh(t->kind, "ext") || eh(t->kind, "manual") || (eh(t->kind, "arb") && !arb_auto)) pula = "n\xC3\xA3o \xC3\xA9 AUTO (fazer \xC3\xA0 parte)";
      else if ((t->flags & BX_SO_SEM_CAIXA) && cx) pula = "com a caixa a calibra\xC3\xA7\xC3\xA3o \xC3\xA9 a do roteiro 3 (aba Teste da jiga)";
      else if (cx && sp && (t->flags & BX_INV)) pula = "invers\xC3\xA3o pelo -QA1 s\xC3\xB3 com a placa (as pontes no -XD6 bloqueiam o -QA1)";
      else if (cx && sp && (t->flags & BX_CH3)) pula = "igni\xC3\xA7\xC3\xA3o pendente (validar depois)";
      if (pula) {
        SeqRes& x = SEQ.res[SEQ.nres < 48 ? SEQ.nres++ : 47];
        cp_txt(x.id, sizeof(x.id), SEQ.ids[SEQ.idx]); snprintf(x.res, sizeof(x.res), "PULADO"); snprintf(x.status, sizeof(x.status), "%s", pula); x.csv[0] = x.doc[0] = x.osc[0] = 0;
        continue;
      }
      const char* mont = t->img; Buf mo; checa_montagem(t, cx, sp, mo);
      if (!SEQ.tem_prev || strcmp(mont, SEQ.prev) || mo.n) {
        bool cxm = cx && !(t->flags & BX_SKIP); const Mont& M = montagem(mont);
        Buf m;
        if (mo.n) m.addf("N\xC3\x83O PODE RODAR ASSIM: %s ", mo.c_str());
        m.addf("Montagem para %s \xE2\x80\x93 %s: %s", t->id, t->nome, M.txt[cxm][sp || eh(mont, "autoteste")]);
        if (a["osc"]["on"].verdade()) m.addf(" Com o oscilosc\xC3\xB3pio: %s", M.osc[cxm]);
        snprintf(SEQ.msg, sizeof(SEQ.msg), "%s", m.c_str()); snprintf(SEQ.state, sizeof(SEQ.state), "pausa");
        snprintf(SEQ.prev, sizeof(SEQ.prev), "%s", mont); SEQ.tem_prev = true;
        SEQ.go = false; SEQ.fase = 1; return;
      }
      SEQ.fase = 3; break;
    }
  }
  if (SEQ.fase == 3) {                                 // inicia o ensaio (start(dict(a, id=tid, params={})))
    const Ensaio* t = ensaio(SEQ.ids[SEQ.idx]);
    snprintf(SEQ.prev, sizeof(SEQ.prev), "%s", t->img); SEQ.tem_prev = true;
    Buf c; c.add("{\"id\":"); Js j(c); j.vazio[0] = false; j.depois_chave = true; j.s(t->id); c.add(",\"params\":{}");
    Jv o = json_raiz(SEQ.a.c_str()); char k[24]; Jv v;
    for (int i = 0; o.membro(i, k, sizeof(k), v); i++) {
      if (!strcmp(k, "id") || !strcmp(k, "params") || !strcmp(k, "ids")) continue;
      const char* e = json_pula(v.p); if (!e) continue;
      c.add(",\""); c.add(k); c.add("\":"); c.add(v.p, e - v.p);
    }
    c.add("}");
    Buf err; InfoRun info;
    if (!runner_prepara(json_raiz(c.c_str()), err, info)) {
      snprintf(SEQ.state, sizeof(SEQ.state), "erro"); snprintf(SEQ.msg, sizeof(SEQ.msg), "Sequ\xC3\xAAncia: %s", err.c_str()); return;
    }
    { Buf sp; sp.addf("{\"semplaca\":%s}", a["sem_placa"].verdade() ? "true" : "false"); cfg_atualiza(json_raiz(sp.c_str())); }
    runner_inicia(info); SEQ.fase = 2;
  }
}
void seq_relatorio_html(Buf& o) {
  Jv a = json_raiz(SEQ.a.c_str()); char sr[48], ji[48], op[64]; a["serie"].txt(sr, sizeof(sr)); a["jira"].txt(ji, sizeof(ji)); a["operador"].txt(op, sizeof(op));
  int na = 0, nr = 0; for (int i = 0; i < SEQ.nres; i++) { if (!strcmp(SEQ.res[i].res, "APROVADO")) na++; else if (!strcmp(SEQ.res[i].res, "REPROVADO")) nr++; }
  const char* geral = !(na + nr) ? "INFORMATIVO" : (nr ? "REPROVADO" : "APROVADO");
  const char* cor = !strcmp(geral, "APROVADO") ? "1F9D55" : !strcmp(geral, "REPROVADO") ? "E5484D" : "7C8CA3";
  char dh[24]; relogio_txt(dh, sizeof(dh), SEQ.quando, false);
  o.add("<!DOCTYPE html><html lang=\"pt-BR\"><head><meta charset=\"utf-8\"><title>Sequ\xC3\xAAncia</title><style>body{font-family:Calibri,Arial,sans-serif;max-width:900px;margin:24px auto;color:#1B2836;font-size:11pt}"
        "h1{font-size:16pt;color:#1F3A5F;text-align:center;margin:0}h2{font-size:12.5pt;color:#1F3A5F;border-bottom:1px solid #C9D3DF}.c{text-align:center}.i{font-style:italic;font-size:8.5pt}"
        "table{border-collapse:collapse;width:100%;font-size:9.5pt}th,td{border:1px solid #C9D3DF;padding:3px 6px;text-align:left}th{background:#1F3A5F;color:#fff}"
        ".ban{color:#fff;text-align:center;font-weight:bold;font-size:13pt;padding:8px;margin:10px 0}@media print{button{display:none}}</style></head><body>"
        "<button onclick=\"print()\">Imprimir / salvar em PDF</button><h1>RELAT\xC3\x93RIO CONSOLIDADO DE ENSAIOS DE BANCADA</h1><p class=\"c\">CEN-PS-FE_V1.0 \xC2\xB7 sequ\xC3\xAAncia autom\xC3\xA1tica</p>"
        "<p class=\"c i\">Confidencialidade: Restrito \xC2\xB7 c\xC3\xB3pia n\xC3\xA3o controlada quando impressa</p>");
  o.addf("<div class=\"ban\" style=\"background:#%s\">RESULTADO PRELIMINAR DA SEQU\xC3\x8ANCIA: %s</div>", cor, geral);
  o.add("<p class=\"c i\">Resultado calculado pelo aplicativo; a aprova\xC3\xA7\xC3\xA3o \xC3\xA9 do respons\xC3\xA1vel t\xC3\xA9" "cnico.</p><h2>1. Identifica\xC3\xA7\xC3\xA3o</h2><table><tr><th>Campo</th><th>Valor</th></tr>");
  auto kv = [&](const char* k, const char* v) { o.add("<tr><td>"); o.html(k); o.add("</td><td>"); o.html(v); o.add("</td></tr>"); };
  kv("Placa / n\xC3\xBAmero de s\xC3\xA9rie", sr); kv("Item do Jira", ji); kv("Executado por", op); kv("Revisado / aprovado por", ""); kv("Data e hora", dh);
  char app[200]; snprintf(app, sizeof(app), "%s \xC2\xB7 " VER_FW, APP_NOME); kv("Aplicativo", app); kv("Crit\xC3\xA9rios", CRIT_ROTULO);
  o.add("</table><h2>2. Ensaios</h2><table><tr><th>#</th><th>Ensaio</th><th>Resultado</th><th>Oscilosc\xC3\xB3pio</th><th>Relat\xC3\xB3rio</th></tr>");
  for (int i = 0; i < SEQ.nres; i++) {
    const SeqRes& r = SEQ.res[i]; const Ensaio* t = ensaio(r.id);
    const char* f = !strcmp(r.res, "APROVADO") ? "D3F4E0" : !strcmp(r.res, "REPROVADO") ? "FBD5D6" : "E7EBF0";
    o.addf("<tr><td>%d</td><td>", i + 1); o.html(r.id); o.add(" \xE2\x80\x93 "); o.html(t ? t->nome : "?");
    o.addf("</td><td style=\"background:#%s\">", f); o.html(r.res); o.add("</td><td>"); o.html(r.osc[0] ? r.osc : "\xE2\x80\x94"); o.add("</td><td>");
    if (r.doc[0]) { o.add("<a href=\"/dl/"); o.html(r.doc); o.add("\">"); o.html(r.doc); o.add("</a>"); } else { char st[64]; snprintf(st, sizeof(st), "%.60s", r.status); o.html(st); }
    o.add("</td></tr>");
  }
  o.add("</table><p>Os detalhes, gr\xC3\xA1" "ficos e crit\xC3\xA9rios de cada ensaio est\xC3\xA3o nos relat\xC3\xB3rios individuais.</p>"
        "<p>Documento gerado com apoio de IA (Claude) \xE2\x80\x93 revis\xC3\xA3o e aprova\xC3\xA7\xC3\xA3o do respons\xC3\xA1vel t\xC3\xA9" "cnico; vincular ao Jira e versionar.</p></body></html>");
}

// ------------------------------------------------------------------ histórico
static Atende r_hist(Jv a, Resposta& rs) {
  char sr[48]; a["serie"].txt(sr, sizeof(sr));
  auto norm = [](const char* s, char* o, size_t n) { while (*s == ' ') s++; size_t k = 0; for (; *s && k + 1 < n; s++) o[k++] = (char)toupper((unsigned char)*s); while (k && o[k - 1] == ' ') k--; o[k] = 0; };
  char ns[48]; norm(sr, ns, sizeof(ns));
  Js j(rs.corpo); j.o().k("rows").a();
  for (int k = 0; k < hist_n(); k++) {
    const HistLinha& h = hist_item(k); char hs[48]; norm(h.serie, hs, sizeof(hs));
    if (ns[0] && strcmp(ns, hs)) continue;
    j.o().k("data").s(h.data).k("serie").s(h.serie).k("ensaio").s(h.ensaio).k("nome").s(h.nome).k("resultado").s(h.res).k("osciloscopio").s(h.osc)
     .k("operador").s(h.oper).k("jira").s(h.jira).k("csv").s(h.csv).k("relatorio").s(h.doc).k("app").s(VER_FW).fo();
  }
  j.fa().k("serie").s(sr).fo(); return FEITO;
}

// ------------------------------------------------------------------ arquivos (/dl/…)
struct ProdCsv : Produtor {
  int run, i = -1; ProdCsv(int r) : run(r) {}
  size_t gera(char* d, size_t max) override {
    if (run != S.run && S.rodando) return 0;              // outro ensaio começou: para
    Buf b;
    if (i < 0) { csv_cabecalho(b); i = 0; }
    while (i < am_n && b.n + 260 < max) {
      const Amostra& a = AM[i++]; char f[16][24];
      double pin = (double)a.vin * a.iin, ps = (double)a.vsys * a.isys, ef = pin > 0.5 ? ps / pin : NAN;
      num_br(f[0], 24, a.t, 3); num_br(f[1], 24, a.vset, 3); num_br(f[2], 24, a.vin, 4); num_br(f[3], 24, a.iin, 4); num_br(f[4], 24, pin, 4);
      num_br(f[5], 24, a.vsys, 4); num_br(f[6], 24, a.isys, 4); num_br(f[7], 24, ps, 4); num_br(f[8], 24, ef, 4);
      for (int c = 0; c < 4; c++) num_br(f[9 + c], 24, tc_f(a.tc[c]), 4);
      num_br(f[13], 24, a.ign == 255 ? NAN : a.ign, 4); num_br(f[14], 24, a.palert == 255 ? NAN : a.palert, 4);
      for (int c = 0; c < 15; c++) { b.add(f[c]); b.addc(';'); }
      const char* n = am_nota(a.nota);
      if (strpbrk(n, ";\"\r\n")) { b.addc('"'); for (const char* c = n; *c; c++) { if (*c == '"') b.addc('"'); b.addc(*c); } b.addc('"'); } else b.add(n);
      b.add("\r\n");
    }
    size_t k = b.n < max ? b.n : max; memcpy(d, b.c_str(), k);
#ifdef DEPURA
    fprintf(stderr, "csv i=%d am_n=%d k=%zu\n", i, am_n, k);
#endif
    return k;
  }
};
struct ProdRel : Produtor {                              // relatório em partes (uma figura por vez: economiza memória)
  const Resultado* r; Buf b; size_t off = 0; int parte = 0; bool fim = false; int run;
  explicit ProdRel(const Resultado* x) : r(x), run(x->i.run) { proxima(); }
  void proxima() {
    b.libera(); off = 0;
    while (!fim && !b.n) { if (!relatorio_parte(*r, parte++, b)) fim = true; if (b.falhou) { fim = true; b.libera(); } }
  }
  size_t gera(char* d, size_t max) override {
    if (r->i.run != run) return 0;                       // a vaga foi reaproveitada por outro ensaio
    if (off >= b.n) { if (fim) return 0; proxima(); if (off >= b.n) return 0; }
    size_t k = b.n - off; if (k > max) k = max; memcpy(d, b.p + off, k); off += k; return k;
  }
};
static Atende r_dl(const Pedido& pd, Resposta& rs) {
  char n[96]; snprintf(n, sizeof(n), "%s", pd.caminho + 4); http_decodifica(n);
  if (!n[0]) {                                           // lista dos arquivos
    rs.tipo = "text/html; charset=utf-8"; Buf& o = rs.corpo;
    o.add("<!DOCTYPE html><html lang=\"pt-BR\"><head><meta charset=\"utf-8\"><title>Arquivos da bancada</title><style>body{font-family:Arial,sans-serif;max-width:860px;margin:24px auto;color:#1B2836}"
          "td,th{padding:4px 10px;border-bottom:1px solid #DDE2E8;text-align:left}a{color:#0566A8}</style></head><body><h2>Arquivos na mem\xC3\xB3ria da placa</h2>"
          "<p>Os arquivos ficam na mem\xC3\xB3ria da NUCLEO-H563ZI: as leituras (CSV) s\xC3\xB3 at\xC3\xA9 o pr\xC3\xB3ximo ensaio e tudo se perde ao desligar a placa. "
          "Baixe e guarde na pasta do projeto (e vincule ao Jira).</p><table><tr><th>Arquivo</th><th>Ensaio</th><th>Resultado</th></tr>");
    // do mais novo para o mais antigo
    int ordem[N_RESULT]; int no = 0; for (int k = 0; k < N_RESULT; k++) if (RES[k].usado) ordem[no++] = k;
    for (int a = 1; a < no; a++) { int x = ordem[a], b = a - 1; while (b >= 0 && RES[ordem[b]].i.run < RES[x].i.run) { ordem[b + 1] = ordem[b]; b--; } ordem[b + 1] = x; }
    for (int k = 0; k < no; k++) {
      const Resultado& r = RES[ordem[k]];
      if (r.tem_doc) { o.add("<tr><td><a href=\"/dl/"); o.html(r.i.base); o.add(".html\">"); o.html(r.i.base); o.add(".html</a></td><td>"); o.html(r.i.t->id); o.add("</td><td>"); o.html(r.res); o.add("</td></tr>"); }
      if (r.tem_amostras) { o.add("<tr><td><a href=\"/dl/"); o.html(r.i.base); o.add(".csv\">"); o.html(r.i.base); o.add(".csv</a></td><td>"); o.html(r.i.t->id); o.add("</td><td>leituras</td></tr>"); }
      if (OSCC.tem && !strcmp(OSCC.base, r.i.base)) { o.add("<tr><td><a href=\"/dl/"); o.html(r.i.base); o.add("_osc.csv\">"); o.html(r.i.base); o.add("_osc.csv</a></td><td>"); o.html(r.i.t->id); o.add("</td><td>oscilosc\xC3\xB3pio (CH1 e CH2)</td></tr>"); }
    }
    if (SEQ.doc[0]) { o.add("<tr><td><a href=\"/dl/"); o.html(SEQ.doc); o.add("\">"); o.html(SEQ.doc); o.add("</a></td><td>sequ\xC3\xAAncia</td><td>"); o.html(SEQ.state); o.add("</td></tr>"); }
    jiga_dl_lista(o);
    o.add("<tr><td><a href=\"/dl/historico_placas.csv\">historico_placas.csv</a></td><td>todas</td><td>hist\xC3\xB3rico desde que a placa ligou</td></tr></table></body></html>");
    return FEITO;
  }
  if (strpbrk(n, "/\\") || strstr(n, "..")) return erro(rs, "Arquivo fora da pasta dos registros ou inexistente.", 404);
  size_t l = strlen(n);
  if (!strcmp(n, "historico_placas.csv")) {
    rs.tipo = "text/csv; charset=utf-8"; snprintf(rs.extra, sizeof(rs.extra), "Content-Disposition: attachment; filename=\"historico_placas.csv\"\r\n");
    Buf& o = rs.corpo; o.add("\xEF\xBB\xBF" "data;serie;ensaio;nome;resultado;osciloscopio;operador;jira;csv;relatorio;app\r\n");
    for (int k = 0; k < hist_n(); k++) { const HistLinha& h = hist_item(k); o.addf("%s;%s;%s;%s;%s;%s;%s;%s;%s;%s;%s\r\n", h.data, h.serie, h.ensaio, h.nome, h.res, h.osc, h.oper, h.jira, h.csv, h.doc, VER_FW); }
    return FEITO;
  }
  if (SEQ.doc[0] && !strcmp(n, SEQ.doc)) { rs.tipo = "text/html; charset=utf-8"; seq_relatorio_html(rs.corpo); return FEITO; }
  if (!strncmp(n, "JIGA_", 5) && jiga_dl(n, rs)) return FEITO;
  if (l > 8 && !strcmp(n + l - 8, "_osc.csv")) {          // FW2.1.0: captura do osciloscópio (só a última fica na memória)
    if (OSCC.tem && strlen(OSCC.base) == l - 8 && !strncmp(n, OSCC.base, l - 8)) {
      rs.tipo = "text/csv; charset=utf-8"; snprintf(rs.extra, sizeof(rs.extra), "Content-Disposition: attachment; filename=\"%s\"\r\n", n);
      rs.prod = new ProdOscCsv(OSCC.v); return FEITO;
    }
    return erro(rs, "A captura do oscilosc\xC3\xB3pio deste ensaio n\xC3\xA3o est\xC3\xA1 mais na mem\xC3\xB3ria da placa (s\xC3\xB3 a \xC3\xBAltima fica).", 404);
  }
  if (l > 5 && (!strcmp(n + l - 4, ".csv") || !strcmp(n + l - 5, ".html"))) {
    char base[64]; snprintf(base, sizeof(base), "%.*s", (int)(l - (n[l - 1] == 'v' ? 4 : 5)), n);
    Resultado* r = res_por_base(base);
    if (r && n[l - 1] == 'v' && r->tem_amostras) {
      rs.tipo = "text/csv; charset=utf-8"; snprintf(rs.extra, sizeof(rs.extra), "Content-Disposition: attachment; filename=\"%s\"\r\n", n);
      rs.prod = new ProdCsv(r->i.run); return FEITO;
    }
    if (r && n[l - 1] == 'l' && r->tem_doc) {
      ProdRel* pr = new ProdRel(r);
      if (!pr || !pr->b.n) { delete pr; return erro(rs, "sem mem\xC3\xB3ria na placa para montar o relat\xC3\xB3rio agora: tente de novo", 503); }
      rs.tipo = "text/html; charset=utf-8"; rs.prod = pr; return FEITO;
    }
    if (r && n[l - 1] == 'v') return erro(rs, "As leituras deste ensaio n\xC3\xA3o est\xC3\xA3o mais na mem\xC3\xB3ria da placa (j\xC3\xA1 rodou outro ensaio).", 404);
  }
  return erro(rs, "Arquivo fora da pasta dos registros ou inexistente.", 404);
}

// ------------------------------------------------------------------ roteador
static bool eh_pesada(const char* p) {
  return !strcmp(p, "/api/connect") || !strcmp(p, "/api/disconnect") || !strcmp(p, "/api/diag") || !strcmp(p, "/api/bancada") ||
         !strcmp(p, "/api/src") || !strcmp(p, "/api/jiga/painel");
}
static Atende ocupada(const char* p, Resposta& rs) {     // pesada pedida no meio de outra operação
  if (jiga_rodando()) {                                  // roteiro guiado da jiga (roda no nível de cima, com pump())
    if (!strcmp(p, "/api/jiga/painel")) return erro(rs, "O roteiro guiado est\xC3\xA1 rodando: use os bot\xC3\xB5" "es do roteiro ou Parar.");
    if (!strcmp(p, "/api/bancada")) return r_bancada(rs, false);
    return erro(rs, "O roteiro do Teste da jiga est\xC3\xA1 rodando: termine ou pare antes.");
  }
  if (S.rodando || S.pendente) {
    if (!strcmp(p, "/api/connect") || !strcmp(p, "/api/diag") || !strcmp(p, "/api/src")) return erro(rs, "Aguarde o fim do ensaio.");
    if (!strcmp(p, "/api/disconnect")) return erro(rs, "Pare o ensaio antes de desconectar.");
    if (!strcmp(p, "/api/jiga/painel")) return erro(rs, "H\xC3\xA1 um ensaio em execu\xC3\xA7\xC3\xA3o.");
    if (!strcmp(p, "/api/bancada")) return r_bancada(rs, false);
  }
  if (S.conectando) {
    if (!strcmp(p, "/api/bancada")) return r_bancada(rs, false);
    return erro(rs, "Aguarde: conectando aos instrumentos.");
  }
  return ADIAR;                                          // operação curta (leitura ao vivo): espera a vez
}

Atende api_rota(const Pedido& pd, Resposta& rs, bool topo) {
  const char* p = pd.caminho;
  if (!pd.host_ok) return erro(rs, "host", 403);
  if (!pd.post) {
    if (!strcmp(p, "/") || !strcmp(p, "/index.html")) { rs.tipo = "text/html; charset=utf-8"; rs.fixo = PAGINA_GZ; rs.nfixo = sizeof(PAGINA_GZ); rs.gzip = true; return FEITO; }
    if (!strncmp(p, "/dl/", 4)) return r_dl(pd, rs);
    if (!strcmp(p, "/favicon.ico")) { rs.codigo = 404; rs.tipo = "text/plain"; return FEITO; }
    if (!pd.xbancada) return erro(rs, "origem", 403);
    if (!strcmp(p, "/api/init")) return r_init(rs);
    if (!strcmp(p, "/api/test")) return r_test(pd, rs, false);
    if (!strcmp(p, "/api/wave")) return r_test(pd, rs, true);
    if (!strcmp(p, "/api/jiga")) return jiga_estado(rs);
    if (!strcmp(p, "/api/poll")) return r_poll(pd, rs);
    return erro(rs, "n\xC3\xA3o encontrado", 404);
  }
  if (!pd.xbancada) return erro(rs, "origem", 403);
  Jv a = json_raiz(pd.ncorpo ? pd.corpo : "{}");
  if (pd.ncorpo && !json_pula(pd.corpo)) return erro(rs, "JSON inv\xC3\xA1lido");
  if (!a.existe()) a = json_raiz("{}");
  if (eh_pesada(p) && !topo) return ocupada(p, rs);
  if (!strcmp(p, "/api/ports")) {
    Js j(rs.corpo); j.o().k("ports").a().o().k("p").s("LOCAL").k("desc").s("caixa na pr\xC3\xB3pria placa (NUCLEO-H563ZI)").k("usb").bo(false).k("caixa").s(cx_idn()).fo().fa()
     .k("new").a().fa().k("probing").a().fa().k("box_port").s(g_bench && g_bench->box ? "LOCAL" : "").k("box_ok").bo(g_bench && g_bench->box)
     .k("attached").s("").k("conn").s(S.conn).k("sim").bo(g_bench && g_bench->sim).fo();
    return FEITO;
  }
  if (!strcmp(p, "/api/scan")) {
    char t[96], dp[96], dl[96], osc[96];
    a["dp"].txt(t, sizeof(t)); ip2visa(t, dp, sizeof(dp)); a["dl"].txt(t, sizeof(t)); ip2visa(t, dl, sizeof(dl)); a["osc"].txt(t, sizeof(t)); ip2visa(t, osc, sizeof(osc));
    Js j(rs.corpo); j.o().k("visa").a().fa().k("com").a().s("LOCAL").fa().k("dp").s(dp).k("dl").s(dl).k("osc").s(osc).fo(); return FEITO;
  }
  if (!strcmp(p, "/api/connect")) return r_connect(a, rs);
  if (!strcmp(p, "/api/cfg")) { cfg_atualiza(a); return ok_(rs); }
  if (!strcmp(p, "/api/disconnect")) return r_disconnect(rs);
  if (!strcmp(p, "/api/diag")) return r_diag(rs);
  if (!strcmp(p, "/api/start")) {
    if (jiga_rodando()) return erro(rs, "O roteiro do Teste da jiga est\xC3\xA1 rodando: termine ou pare antes do ensaio.");
    Buf e; InfoRun info;
    if (!runner_prepara(a, e, info)) return erro(rs, e.c_str());
    { Buf c; c.addf("{\"semplaca\":%s}", a["sem_placa"].verdade() ? "true" : "false"); cfg_atualiza(json_raiz(c.c_str())); }
    runner_inicia(info);
    Js j(rs.corpo); char csv[60]; snprintf(csv, sizeof(csv), "%s.csv", S.prox.base); j.o().k("run").i(S.run).k("csv").s(csv).fo(); return FEITO;
  }
  if (!strcmp(p, "/api/stop")) { halt("Parando\xE2\x80\xA6"); SEQ.stop = true; return ok_(rs); }
  if (!strcmp(p, "/api/bancada")) return r_bancada(rs, true);
  if (!strcmp(p, "/api/hist")) return r_hist(a, rs);
  if (!strcmp(p, "/api/seq/start")) { if (jiga_rodando() && strcmp(SEQ.state, "rodando") && strcmp(SEQ.state, "pausa")) return erro(rs, "O roteiro do Teste da jiga est\xC3\xA1 rodando."); return r_seq_start(a, pd.corpo, rs); }
  if (!strcmp(p, "/api/seq/go")) { SEQ.go = true; return ok_(rs); }
  if (!strcmp(p, "/api/seq/stop")) { SEQ.stop = true; halt("Sequ\xC3\xAAncia interrompida."); return ok_(rs); }
  if (!strcmp(p, "/api/src")) return r_src(rs);
  if (!strcmp(p, "/api/jiga/painel")) return jiga_painel(a, rs);
  if (!strcmp(p, "/api/jiga/caluso")) return jiga_caluso(a, rs);
  if (!strcmp(p, "/api/jiga/plano")) return jiga_plano(a, rs);
  if (!strcmp(p, "/api/jiga/start")) return jiga_start(a, rs);
  if (!strcmp(p, "/api/jiga/resp")) return jiga_resp(a, rs);
  if (!strcmp(p, "/api/jiga/stop")) return jiga_stop(rs);
  if (!strcmp(p, "/api/open") || !strcmp(p, "/api/folder")) return ok_(rs);       // a página abre /dl/ (ajuste do gerador)
  if (!strcmp(p, "/api/quit")) { halt("Parando\xE2\x80\xA6"); SEQ.stop = true; jiga_parar(); g_quit = true; return ok_(rs); }
  return erro(rs, "n\xC3\xA3o encontrado", 404);
}

// ------------------------------------------------------------------ laço
void api_setup() {
  cfg_carrega();
  if (h5_alerta()[0]) snprintf(S.msg, sizeof(S.msg), "%s", h5_alerta());   // reinício por falha/watchdog: avisa na página
}
void api_vigia() {
  if (S.rodando && !S.pendente && !S.parar && (uint32_t)(millis() - S.last_poll) > 15000)
    halt("PARADO: a p\xC3\xA1gina ficou sem responder por 15 s (aba fechada?). Sa\xC3\xAD" "das desligadas.");
}
void api_tick() {
  if (S.pendente) { runner_executa(); return; }
  if (jiga_rodando()) { jiga_tick(); return; }          // roteiro guiado da jiga (bloqueante, chama pump())
  if (g_quit && !S.rodando) {                            // "Sair": desliga tudo (a placa continua servindo a página)
    g_quit = false;
    if (g_bench) { g_bench->safe_off(); g_bench->fecha(); delete g_bench; g_bench = nullptr; }
    snprintf(S.conn, sizeof(S.conn), "desconectado"); S.conn_ok = false; S.live_ok = false;
    snprintf(S.msg, sizeof(S.msg), "Sa\xC3\xAD" "das desligadas e bancada desconectada (a placa continua na rede: recarregue a p\xC3\xA1gina para voltar).");
    return;
  }
  seq_tick();
  if (S.pendente) return;
  Bench* b = g_bench;                                     // leitura contínua (2×/s) sem ensaio: valores ao vivo na tela
  if (b && !S.busy && !S.rodando && (uint32_t)(millis() - t_live) >= 500) {
    t_live = millis();
    Leitura r;
    if (b->read(r)) { S.live[0] = r.vin; S.live[1] = r.iin; S.live[2] = r.vsys; S.live[3] = r.isys; S.live[4] = r.psys; S.live[5] = r.eff; S.live_ok = true; S.live_err[0] = 0; }
    else { S.live_ok = false; snprintf(S.live_err, sizeof(S.live_err), "leitura falhou: %.120s", b->erro); }
  }
}
