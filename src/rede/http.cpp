// http.cpp – ver http.h. Código com apoio de IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.
#include "http.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "../sistema.h"
#include "rede.h"
#include "../bancada/relogio.h"

#ifndef BANCADA_HOST
extern "C" {
#include "lwip/tcp.h"
}
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#endif

#define N_CONN      8
#define RX_MAX      3072
#define T_OCIOSA    15000      // conexão sem pedido: fecha
#define T_PEDIDO    10000      // pedido incompleto: fecha
#define T_ENVIO     30000      // resposta parada (navegador não lê): aborta

enum { LIVRE = 0, LENDO, PRONTO, ENVIANDO };

struct Conn {
  uint8_t estado = LIVRE;
  bool atendendo = false, morta = false, fechar = false, remoto_fechou = false;
#ifndef BANCADA_HOST
  tcp_pcb* pcb = nullptr;
#else
  int fd = -1;
#endif
  char rx[RX_MAX + 1];
  char uri[512];                           // caminho + consulta do pedido em atendimento
  size_t nrx = 0, fim = 0;                 // fim = tamanho do pedido atual (cabeçalho + corpo)
  Resposta* rs = nullptr;
  char cab[420]; size_t ncab = 0, ecab = 0;
  size_t off = 0;                          // bytes do corpo já entregues à pilha
  char pend[1460]; size_t npend = 0, epend = 0;   // pedaço do produtor ainda não aceito pela pilha
  bool prod_fim = false;
  uint32_t t = 0;
};
static Conn C[N_CONN];
static Rota g_rota = nullptr;

// ------------------------------------------------------------------ utilidades
void http_decodifica(char* s) {
  char* o = s;
  for (; *s; s++) {
    if (*s == '+') *o++ = ' ';
    else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
      char h[3] = {s[1], s[2], 0}; *o++ = (char)strtol(h, nullptr, 16); s += 2;
    } else *o++ = *s;
  }
  *o = 0;
}
bool http_arg(const char* q, const char* nome, char* out, size_t n) {
  size_t k = strlen(nome);
  while (q && *q) {
    const char* e = strchr(q, '&'); size_t len = e ? (size_t)(e - q) : strlen(q);
    if (len > k && !strncmp(q, nome, k) && q[k] == '=') {
      size_t m = len - k - 1; if (m >= n) m = n - 1;
      memcpy(out, q + k + 1, m); out[m] = 0; http_decodifica(out); return true;
    }
    q = e ? e + 1 : nullptr;
  }
  if (n) out[0] = 0;
  return false;
}
static const char* cab_valor(const char* cab, const char* nome, char* out, size_t n) {    // nome sem ':'; procura no bloco de cabeçalhos
  size_t k = strlen(nome); const char* l = strstr(cab, "\r\n");
  while (l && l[2] && !(l[2] == '\r' && l[3] == '\n')) {
    l += 2;
    if (!strncasecmp(l, nome, k) && l[k] == ':') {
      const char* v = l + k + 1; while (*v == ' ' || *v == '\t') v++;
      const char* e = strstr(v, "\r\n"); size_t m = e ? (size_t)(e - v) : strlen(v); if (m >= n) m = n - 1;
      memcpy(out, v, m); out[m] = 0; return out;
    }
    l = strstr(l, "\r\n");
  }
  return nullptr;
}
static const char* motivo(int c) {
  switch (c) { case 200: return "OK"; case 400: return "Bad Request"; case 403: return "Forbidden"; case 404: return "Not Found";
    case 413: return "Payload Too Large"; case 503: return "Service Unavailable"; default: return "OK"; }
}
static bool host_ok(const char* h) {
  char x[64]; snprintf(x, sizeof(x), "%s", h);
  char* dp = strchr(x, ':'); if (dp) *dp = 0;                        // tira a porta
  for (char* c = x; *c; c++) *c = (char)tolower((unsigned char)*c);
  if (rede_ip()[0] && !strcmp(x, rede_ip())) return true;
  if (!strcmp(x, REDE_HOSTNAME) || !strcmp(x, REDE_HOSTNAME ".local")) return true;
#ifdef BANCADA_HOST
  if (!strcmp(x, "127.0.0.1") || !strcmp(x, "localhost")) return true;
#endif
  return false;
}

// ------------------------------------------------------------------ transporte
#ifndef BANCADA_HOST
static size_t t_espaco(Conn& c) { return c.pcb ? tcp_sndbuf(c.pcb) : 0; }
static bool t_envia(Conn& c, const void* d, size_t n, bool mais) {
  if (!c.pcb) return false;
  err_t e = tcp_write(c.pcb, d, (u16_t)n, TCP_WRITE_FLAG_COPY | (mais ? TCP_WRITE_FLAG_MORE : 0));   // COPY: o DMA do ETH pode não ler a flash
  return e == ERR_OK;
}
static void t_empurra(Conn& c) { if (c.pcb) tcp_output(c.pcb); }
static void t_fecha(Conn& c) {
  if (c.pcb) {
    tcp_arg(c.pcb, nullptr); tcp_recv(c.pcb, nullptr); tcp_err(c.pcb, nullptr); tcp_sent(c.pcb, nullptr);
    if (tcp_close(c.pcb) != ERR_OK) tcp_abort(c.pcb);
    c.pcb = nullptr;
  }
}
static void t_aborta(Conn& c) {
  if (c.pcb) { tcp_arg(c.pcb, nullptr); tcp_recv(c.pcb, nullptr); tcp_err(c.pcb, nullptr); tcp_sent(c.pcb, nullptr); tcp_abort(c.pcb); c.pcb = nullptr; }
}
static bool t_viva(Conn& c) { return c.pcb != nullptr; }
#else
static int g_lfd = -1;
static size_t t_espaco(Conn& c) { return c.fd >= 0 ? 8192 : 0; }
static bool t_envia(Conn& c, const void* d, size_t n, bool) {
  if (c.fd < 0) return false;
  ssize_t k = send(c.fd, d, n, MSG_NOSIGNAL);
  if (k == (ssize_t)n) return true;
  if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return false;
  if (k >= 0 && (size_t)k < n) {                  // parcial: espera até sair o resto (teste no PC)
    const char* p = (const char*)d + k; size_t r = n - k;
    while (r) { ssize_t z = send(c.fd, p, r, MSG_NOSIGNAL); if (z > 0) { p += z; r -= z; } else if (z < 0 && errno != EAGAIN) return false; else usleep(1000); }
    return true;
  }
  return false;
}
static void t_empurra(Conn&) {}
static void t_fecha(Conn& c) {
#ifdef DEPURA
  if (c.fd >= 0) fprintf(stderr, "fecha fd=%d estado=%d off=%zu prod_fim=%d npend=%zu epend=%zu\n", c.fd, c.estado, c.off, c.prod_fim, c.npend, c.epend);
#endif
  if (c.fd >= 0) { shutdown(c.fd, SHUT_WR); close(c.fd); c.fd = -1; } }
static void t_aborta(Conn& c) { t_fecha(c); }
static bool t_viva(Conn& c) { return c.fd >= 0; }
#endif

static void zera(Conn& c) {
  delete c.rs; c.rs = nullptr;
  c.estado = LIVRE; c.atendendo = c.morta = c.fechar = c.remoto_fechou = false;
  c.nrx = c.fim = c.ncab = c.ecab = c.off = c.npend = c.epend = 0; c.prod_fim = false;
}
[[maybe_unused]] static void recebeu(Conn& c, const char* d, size_t n) {         // bytes chegaram (callback): só guarda
  memcpy(c.rx + c.nrx, d, n); c.nrx += n; c.rx[c.nrx] = 0; c.t = millis();
  if (c.estado == LENDO || c.estado == LIVRE) c.estado = LENDO;
}

// pedido completo no começo de rx? devolve tamanho total (0 = ainda não; -1 = grande demais)
static long completo(Conn& c) {
  char* e = strstr(c.rx, "\r\n\r\n");
  if (!e) return c.nrx >= RX_MAX ? -1 : 0;
  size_t h = (size_t)(e - c.rx) + 4; char v[16]; long cl = 0;
  char sv = c.rx[h]; c.rx[h] = 0;
  if (cab_valor(c.rx, "Content-Length", v, sizeof(v))) cl = atol(v);
  c.rx[h] = sv;
  if (cl < 0 || h + (size_t)cl > RX_MAX) return -1;
  return c.nrx >= h + (size_t)cl ? (long)(h + cl) : 0;
}

static void monta_cab(Conn& c) {
  Resposta& r = *c.rs; size_t len = r.fixo ? r.nfixo : r.corpo.n;
  if (r.corpo.falhou) { r.codigo = 503; r.corpo.libera(); r.corpo.add("{\"erro\":\"sem memória na placa\"}"); len = r.corpo.n; r.fixo = nullptr; }
  if (r.prod) c.fechar = true;
  int k = snprintf(c.cab, sizeof(c.cab), "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n%s%s",
                   r.codigo, motivo(r.codigo), r.tipo, r.gzip ? "Content-Encoding: gzip\r\n" : "", r.extra);
  if (k < 0 || k >= (int)sizeof(c.cab) - 60) k = (int)sizeof(c.cab) - 60;
  if (!r.prod) k += snprintf(c.cab + k, sizeof(c.cab) - k, "Content-Length: %u\r\n", (unsigned)len);
  k += snprintf(c.cab + k, sizeof(c.cab) - k, "%s\r\n", c.fechar ? "Connection: close\r\n" : "Connection: keep-alive\r\n");
  c.ncab = (size_t)k; c.ecab = 0; c.off = 0; c.npend = c.epend = 0; c.prod_fim = false;
}

// envia o que couber; true = resposta inteira entregue à pilha
static bool envia(Conn& c) {
  Resposta& r = *c.rs; bool algo = false;
  for (int volta = 0; volta < 64; volta++) {
    size_t esp = t_espaco(c); if (!esp) break;
    if (c.ecab < c.ncab) {
      size_t k = c.ncab - c.ecab; if (k > esp) k = esp;
      if (!t_envia(c, c.cab + c.ecab, k, true)) break;
      c.ecab += k; algo = true; continue;
    }
    if (r.prod) {
      if (c.epend < c.npend) {
        size_t k = c.npend - c.epend; if (k > esp) k = esp;
        if (!t_envia(c, c.pend + c.epend, k, true)) break;
        c.epend += k; algo = true; continue;
      }
      if (c.prod_fim) { if (algo) t_empurra(c); return true; }
      c.npend = r.prod->gera(c.pend, sizeof(c.pend)); c.epend = 0;
      if (!c.npend) c.prod_fim = true;
      continue;
    }
    const char* base = r.fixo ? (const char*)r.fixo : r.corpo.c_str();
    size_t tot = r.fixo ? r.nfixo : r.corpo.n;
    if (c.off >= tot) { if (algo) t_empurra(c); return true; }
    size_t k = tot - c.off; if (k > esp) k = esp; if (k > 1460) k = 1460;
    if (!t_envia(c, base + c.off, k, c.off + k < tot)) break;
    c.off += k; algo = true;
  }
  if (algo) { t_empurra(c); c.t = millis(); }
  return false;
}

static void atende_um(Conn& c, bool topo) {
  long tot = completo(c);
  if (tot == 0) return;
  c.rs = new Resposta();
  if (!c.rs) { t_aborta(c); zera(c); return; }
  if (tot < 0) { c.rs->codigo = 413; c.rs->corpo.add("{\"erro\":\"pedido grande demais\"}"); c.fechar = true; c.fim = c.nrx; monta_cab(c); c.estado = ENVIANDO; return; }
  c.fim = (size_t)tot;
  // linha do pedido e cabeçalhos (texto em rx, terminado em \0 no fim do corpo)
  char* e = strstr(c.rx, "\r\n\r\n"); size_t h = (size_t)(e - c.rx) + 4;
  char salva = c.rx[c.fim]; c.rx[c.fim] = 0;          // o corpo termina em \0 (o próximo pedido, se veio junto, é restaurado depois)
  Pedido pd; char v[64];
  pd.post = !strncmp(c.rx, "POST ", 5);
  const char* u = strchr(c.rx, ' '); u = u ? u + 1 : c.rx;
  const char* ue = strchr(u, ' '); size_t un = ue ? (size_t)(ue - u) : 0;
  if (un >= sizeof(c.uri)) un = sizeof(c.uri) - 1;
  memcpy(c.uri, u, un); c.uri[un] = 0;
  char* qm = strchr(c.uri, '?');
  if (qm) { *qm = 0; pd.consulta = qm + 1; } else pd.consulta = "";
  snprintf(pd.caminho, sizeof(pd.caminho), "%s", c.uri);
  bool http10 = ue && !strncmp(ue + 1, "HTTP/1.0", 8);
  c.rx[h - 2] = 0;                                     // bloco de cabeçalhos termina aqui para a busca
  pd.xbancada = cab_valor(c.rx, "X-Bancada", v, sizeof(v)) && !strcmp(v, "1");
  pd.host_ok = cab_valor(c.rx, "Host", v, sizeof(v)) && host_ok(v);
  if (cab_valor(c.rx, "X-Hora", v, sizeof(v))) {
    char f[16]; int fz = cab_valor(c.rx, "X-Fuso", f, sizeof(f)) ? atoi(f) : 0;
    relogio_acerta(strtoll(v, nullptr, 10), fz);
  }
  bool fecha = http10;
  if (cab_valor(c.rx, "Connection", v, sizeof(v))) { if (!strcasecmp(v, "close")) fecha = true; else if (!strcasecmp(v, "keep-alive")) fecha = false; }
  c.rx[h - 2] = '\r';
  pd.corpo = c.rx + h; pd.ncorpo = c.fim - h;
  c.atendendo = true;
  Atende a = g_rota(pd, *c.rs, topo);                 // pode chamar pump() → http_atende(false) por dentro
  c.atendendo = false;
  c.rx[c.fim] = salva;
  if (c.morta || !t_viva(c)) { zera(c); return; }
  if (a == ADIAR) { delete c.rs; c.rs = nullptr; c.t = millis(); return; }
  c.fechar = c.fechar || fecha;
  monta_cab(c); c.estado = ENVIANDO; c.t = millis();
}

static void fim_resposta(Conn& c) {
  delete c.rs; c.rs = nullptr;
  if (c.fechar || c.remoto_fechou) { t_fecha(c); zera(c); return; }
  size_t sobra = c.nrx > c.fim ? c.nrx - c.fim : 0;     // pedido seguinte que já chegou (pipelining)
  memmove(c.rx, c.rx + c.fim, sobra); c.nrx = sobra; c.rx[c.nrx] = 0; c.fim = 0;
  c.estado = LENDO; c.t = millis();
}

void http_atende(bool topo) {
#ifdef BANCADA_HOST
  // aceita e lê (sockets sem bloqueio)
  for (;;) {
    int fd = accept(g_lfd, nullptr, nullptr); if (fd < 0) break;
    fcntl(fd, F_SETFL, O_NONBLOCK); int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    Conn* l = nullptr; for (auto& c : C) if (c.estado == LIVRE && !c.atendendo && c.fd < 0) { l = &c; break; }
    if (!l) { close(fd); break; }
    zera(*l); l->fd = fd; l->estado = LENDO; l->t = millis();
  }
  for (auto& c : C) {
    if (c.fd < 0 || c.atendendo) continue;
    if (c.nrx < RX_MAX) {
      ssize_t k = recv(c.fd, c.rx + c.nrx, RX_MAX - c.nrx, 0);
      if (k > 0) { c.nrx += k; c.rx[c.nrx] = 0; c.t = millis(); }
      else if (k == 0) { c.remoto_fechou = true; if (c.estado == LENDO && !c.nrx) { t_fecha(c); zera(c); } }
    }
  }
#endif
  for (auto& c : C) {
    if (c.atendendo || c.estado == LIVRE) continue;
    if (!t_viva(c)) { if (!c.atendendo) zera(c); continue; }
    if (c.estado == LENDO || c.estado == PRONTO) {
      if (!c.rs) atende_um(c, topo);
      if (c.estado == LIVRE) continue;
    }
    if (c.estado == ENVIANDO && c.rs) {
      if (envia(c)) fim_resposta(c);
      else if ((int32_t)(millis() - c.t) > (int32_t)T_ENVIO) { t_aborta(c); zera(c); }
      continue;
    }
    if (c.estado == LENDO && !c.atendendo) {
      int32_t parada = (int32_t)(millis() - c.t);       // c.t pode ser mais novo que o início desta volta
      if ((c.nrx == 0 && parada > (int32_t)T_OCIOSA) || (c.nrx > 0 && parada > (int32_t)T_PEDIDO)) { t_fecha(c); zera(c); }
      else if (c.remoto_fechou && c.nrx == 0) { t_fecha(c); zera(c); }
    }
  }
}

int http_conexoes() { int n = 0; for (auto& c : C) if (c.estado != LIVRE) n++; return n; }

// ------------------------------------------------------------------ LwIP: callbacks (só guardam dados / estado)
#ifndef BANCADA_HOST
static err_t cb_recv(void* arg, tcp_pcb* pcb, pbuf* p, err_t err) {
  Conn* c = (Conn*)arg;
  if (!c) { if (p) pbuf_free(p); return ERR_OK; }
  if (!p) { c->remoto_fechou = true; return ERR_OK; }           // o navegador fechou o lado dele
  if (err != ERR_OK) { pbuf_free(p); return err; }
  if (c->atendendo) return ERR_MEM;                               // pedido em atendimento: a LwIP guarda e entrega depois
  if (c->nrx + p->tot_len > RX_MAX) {
    if (c->estado == ENVIANDO) return ERR_MEM;                    // ainda respondendo: a LwIP guarda e entrega depois
    c->nrx = RX_MAX;                                              // grande demais → 413
    tcp_recved(pcb, p->tot_len); pbuf_free(p); return ERR_OK;
  }
  for (pbuf* q = p; q; q = q->next) recebeu(*c, (const char*)q->payload, q->len);
  tcp_recved(pcb, p->tot_len); pbuf_free(p);
  return ERR_OK;
}
static void cb_err(void* arg, err_t) {
  Conn* c = (Conn*)arg; if (!c) return;
  c->pcb = nullptr;                                               // a LwIP já liberou o pcb
  if (c->atendendo) c->morta = true; else zera(*c);
}
static err_t cb_sent(void* arg, tcp_pcb*, u16_t) { Conn* c = (Conn*)arg; if (c) c->t = millis(); return ERR_OK; }
static err_t cb_accept(void*, tcp_pcb* pcb, err_t err) {
  if (err != ERR_OK || !pcb) return ERR_VAL;
  Conn* l = nullptr;
  for (auto& c : C) if (c.estado == LIVRE && !c.atendendo && !c.pcb) { l = &c; break; }
  if (!l) {                                                       // sem vaga: fecha a conexão ociosa mais antiga
    Conn* v = nullptr;
    for (auto& c : C) if (c.estado == LENDO && c.nrx == 0 && !c.atendendo && (!v || (int32_t)(c.t - v->t) < 0)) v = &c;
    if (!v) return ERR_MEM;                                       // a LwIP aborta esta nova
    t_fecha(*v); zera(*v); l = v;
  }
  zera(*l); l->pcb = pcb; l->estado = LENDO; l->t = millis();
  tcp_arg(pcb, l); tcp_recv(pcb, cb_recv); tcp_err(pcb, cb_err); tcp_sent(pcb, cb_sent);
  tcp_nagle_disable(pcb);
  return ERR_OK;
}
void http_setup(uint16_t porta, Rota rota) {
  g_rota = rota;
  tcp_pcb* p = tcp_new_ip_type(IPADDR_TYPE_V4);
  if (!p) return;
  ip_set_option(p, SOF_REUSEADDR);
  if (tcp_bind(p, IP4_ADDR_ANY, porta) != ERR_OK) { tcp_close(p); return; }
  p = tcp_listen_with_backlog(p, 4);
  tcp_accept(p, cb_accept);
}
#else
void http_setup(uint16_t porta, Rota rota) {
  g_rota = rota;
  g_lfd = socket(AF_INET, SOCK_STREAM, 0);
  int one = 1; setsockopt(g_lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(porta); a.sin_addr.s_addr = htonl(0x7F000001);
  if (bind(g_lfd, (sockaddr*)&a, sizeof(a)) < 0) { perror("bind"); exit(1); }
  listen(g_lfd, 8); fcntl(g_lfd, F_SETFL, O_NONBLOCK);
}
#endif
