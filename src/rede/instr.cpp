// instr.cpp – cliente SCPI pela rede para a fonte DP2031, a carga DL3031 e o osciloscópio MSO22.
// VXI-11 (ONC RPC sobre TCP, RFC 5531 + VXI-11 rev 1.0): portmapper (111) → canal "core" → create_link/device_write/
// device_read/device_clear/destroy_link, igual ao NI-VISA com "TCPIP0::<ip>::inst0::INSTR". Socket direto: "<ip>:<porta>".
// Código com apoio de IA: revisão de par obrigatória.
#include "instr.h"
#include "../sistema.h"
#ifndef BANCADA_HOST
extern "C" {
#include "lwip/tcp.h"
#include "lwip/ip_addr.h"
#include "lwip/ip4_addr.h"
}
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#endif

#ifndef BANCADA_HOST
// ------------------------------------------------------------------------------------------------ TCP cliente
static err_t cb_conn(void* arg, tcp_pcb*, err_t) { ((TcpCli*)arg)->conectado_ = true; return ERR_OK; }
static void cb_err(void* arg, err_t e) { TcpCli* c = (TcpCli*)arg; if (!c) return; c->pcb_ = nullptr; c->motivo_ = (int8_t)e; c->falhou_ = true; }
static err_t cb_recv(void* arg, tcp_pcb* pcb, pbuf* p, err_t) {
  TcpCli* c = (TcpCli*)arg;
  if (!c) { if (p) pbuf_free(p); return ERR_OK; }
  if (!p) { c->fechou_ = true; return ERR_OK; }
  size_t livre = sizeof(c->rx_) - c->fim_;
  if (p->tot_len > livre && c->ini_ > 0) {                    // compacta o buffer
    memmove(c->rx_, c->rx_ + c->ini_, c->fim_ - c->ini_); c->fim_ -= c->ini_; c->ini_ = 0; livre = sizeof(c->rx_) - c->fim_;
  }
  if (p->tot_len > livre) return ERR_MEM;                     // a LwIP guarda e entrega de novo quando houver espaço
  pbuf_copy_partial(p, c->rx_ + c->fim_, p->tot_len, 0); c->fim_ += p->tot_len;
  tcp_recved(pcb, p->tot_len); pbuf_free(p);
  // FW2.0.8: confirma (ACK) na hora. Com o ACK atrasado da LwIP (até 250 ms), um instrumento que manda a resposta em dois
  // pedaços (Nagle do lado dele) ficava esperando o ACK do primeiro antes de mandar o resto.
  tcp_set_flags(pcb, TF_ACK_NOW);                              // (o tcp_input da LwIP chama tcp_output logo depois)
  return ERR_OK;
}

bool TcpCli::conecta(uint32_t ip, uint16_t porta, uint32_t prazo, uint16_t porta_local) {
  fecha();
  pcb_ = tcp_new(); if (!pcb_) return false;
  conectado_ = falhou_ = fechou_ = false; motivo_ = 0; ini_ = fim_ = 0; lport_ = 0;
  if (porta_local && tcp_bind(pcb_, IP4_ADDR_ANY, porta_local) == ERR_OK) lport_ = porta_local;   // ocupada: porta qualquer
  tcp_arg(pcb_, this); tcp_recv(pcb_, cb_recv); tcp_err(pcb_, cb_err);
  tcp_setprio(pcb_, TCP_PRIO_MAX);                             // a LwIP nunca derruba esta para abrir vaga a uma conexão da página
  tcp_nagle_disable(pcb_);                                     // FW2.0.8: cada pedido sai na hora (ver Inst::rpc)
  ip_addr_t a; ip_addr_set_ip4_u32(&a, ip);
  if (tcp_connect(pcb_, &a, porta, cb_conn) != ERR_OK) { fecha(); return false; }
  uint32_t t0 = millis();
  while (!conectado_ && !falhou_ && millis() - t0 < prazo) pump();
  if (!conectado_) { fecha(); return false; }
  return true;
}
bool TcpCli::envia(const uint8_t* d, size_t n, uint32_t prazo, bool fim) {
  uint32_t t0 = millis();
  while (n) {
    if (!pcb_ || falhou_ || fechou_) return false;
    size_t livre = tcp_sndbuf(pcb_);
    if (livre == 0) { if (millis() - t0 > prazo) return false; pump(); continue; }
    size_t k = n < livre ? n : livre; if (k > 2 * TCP_MSS) k = 2 * TCP_MSS;
    err_t e = tcp_write(pcb_, d, (u16_t)k, TCP_WRITE_FLAG_COPY);
    if (e == ERR_MEM) { tcp_output(pcb_); if (millis() - t0 > prazo) return false; pump(); continue; }
    if (e != ERR_OK) return false;
    d += k; n -= k;
  }
  if (pcb_ && fim) tcp_output(pcb_);                            // fim = false: o resto vem na próxima chamada (mesmo segmento)
  return pcb_ != nullptr;
}
bool TcpCli::recebe(uint8_t* d, size_t n, uint32_t prazo) {
  // FW2.1.0: copia aos poucos (n pode passar do tamanho de rx_); o prazo recomeça a cada pedaço que chega
  uint32_t t0 = millis();
  while (n) {
    size_t k = fim_ - ini_;
    if (k) {
      if (k > n) k = n;
      memcpy(d, (const void*)(rx_ + ini_), k); ini_ += k; d += k; n -= k;
      if (ini_ == fim_) ini_ = fim_ = 0;
      t0 = millis(); continue;
    }
    if (falhou_ || fechou_) return false;
    if (millis() - t0 > prazo) return false;
    pump();
  }
  return true;
}
int TcpCli::recebe_ate(char* d, size_t max, char fim, uint32_t prazo) {
  uint32_t t0 = millis(); size_t k = 0;
  for (;;) {
    while (ini_ < fim_ && k + 1 < max) { char ch = (char)rx_[ini_++]; if (ch == fim) { d[k] = 0; if (ini_ == fim_) ini_ = fim_ = 0; return (int)k; } d[k++] = ch; }
    if (k + 1 >= max) { d[k] = 0; return (int)k; }
    if (falhou_ || fechou_ || millis() - t0 > prazo) { d[k] = 0; return -1; }
    pump();
  }
}
void TcpCli::fecha() {
  if (pcb_) {
    tcp_arg(pcb_, nullptr); tcp_recv(pcb_, nullptr); tcp_err(pcb_, nullptr);
    if (lport_ || tcp_close(pcb_) != ERR_OK) tcp_abort(pcb_);   // porta fixa: RST, sem TIME_WAIT (ver conecta)
    pcb_ = nullptr;
  }
  conectado_ = false; ini_ = fim_ = 0; lport_ = 0;
}

#else
// ------------------------------------------------------------------------------------------------ TCP cliente (teste no PC: sockets)
bool TcpCli::conecta(uint32_t ip, uint16_t porta, uint32_t prazo, uint16_t porta_local) {
  fecha();
  fd_ = socket(AF_INET, SOCK_STREAM, 0); if (fd_ < 0) return false;
  fcntl(fd_, F_SETFL, O_NONBLOCK); int one = 1; setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  lport_ = 0;
  if (porta_local) {                                           // como na placa: porta local fixa, fechada com RST
    setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in l{}; l.sin_family = AF_INET; l.sin_port = htons(porta_local); l.sin_addr.s_addr = INADDR_ANY;
    if (bind(fd_, (sockaddr*)&l, sizeof(l)) == 0) lport_ = porta_local;
  }
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(porta); a.sin_addr.s_addr = ip;
  conectado_ = falhou_ = fechou_ = false; ini_ = fim_ = 0;
  int r = connect(fd_, (sockaddr*)&a, sizeof(a));
  if (r < 0 && errno != EINPROGRESS) { fecha(); return false; }
  uint32_t t0 = millis();
  while (millis() - t0 < prazo) {
    int e = 0; socklen_t l = sizeof(e);
    fd_set w; FD_ZERO(&w); FD_SET(fd_, &w); timeval tv{0, 1000};
    if (select(fd_ + 1, nullptr, &w, nullptr, &tv) > 0) { getsockopt(fd_, SOL_SOCKET, SO_ERROR, &e, &l); if (e) { fecha(); return false; } conectado_ = true; pcb_ = (tcp_pcb*)1; return true; }
    pump();
  }
  fecha(); return false;
}
static void puxa(TcpCli& c) {
  if (c.fd_ < 0) return;
  size_t livre = sizeof(c.rx_) - c.fim_;
  if (!livre && c.ini_) { memmove(c.rx_, c.rx_ + c.ini_, c.fim_ - c.ini_); c.fim_ -= c.ini_; c.ini_ = 0; livre = sizeof(c.rx_) - c.fim_; }
  if (!livre) return;
  ssize_t k = recv(c.fd_, c.rx_ + c.fim_, livre, 0);
  if (k > 0) c.fim_ += k; else if (k == 0) c.fechou_ = true; else if (errno != EAGAIN && errno != EWOULDBLOCK) c.falhou_ = true;
}
bool TcpCli::envia(const uint8_t* d, size_t n, uint32_t prazo, bool) {
  uint32_t t0 = millis();
  while (n) {
    if (fd_ < 0 || falhou_) return false;
    ssize_t k = send(fd_, d, n, MSG_NOSIGNAL);
    if (k > 0) { d += k; n -= k; continue; }
    if (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK) return false;
    if (millis() - t0 > prazo) return false;
    pump();
  }
  return true;
}
bool TcpCli::recebe(uint8_t* d, size_t n, uint32_t prazo) {
  uint32_t t0 = millis();
  while (n) {
    puxa(*this);
    size_t k = fim_ - ini_;
    if (k) {
      if (k > n) k = n;
      memcpy(d, (const void*)(rx_ + ini_), k); ini_ += k; d += k; n -= k;
      if (ini_ == fim_) ini_ = fim_ = 0;
      t0 = millis(); continue;
    }
    if (falhou_ || fechou_) return false;
    if (millis() - t0 > prazo) return false;
    pump();
  }
  return true;
}
int TcpCli::recebe_ate(char* d, size_t max, char fim, uint32_t prazo) {
  uint32_t t0 = millis(); size_t k = 0;
  for (;;) {
    while (ini_ < fim_ && k + 1 < max) { char ch = (char)rx_[ini_++]; if (ch == fim) { d[k] = 0; if (ini_ == fim_) ini_ = fim_ = 0; return (int)k; } d[k++] = ch; }
    if (k + 1 >= max) { d[k] = 0; return (int)k; }
    puxa(*this);
    if (ini_ < fim_) continue;
    if (falhou_ || fechou_ || millis() - t0 > prazo) { d[k] = 0; return -1; }
    pump();
  }
}
void TcpCli::fecha() {
  if (fd_ >= 0) {
    if (lport_) { struct linger lg = {1, 0}; setsockopt(fd_, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg)); }
    close(fd_);
  }
  fd_ = -1; pcb_ = nullptr; conectado_ = false; ini_ = fim_ = 0; lport_ = 0;
}
#endif

// ------------------------------------------------------------------------------------------------ endereço
bool ip_de_texto(const char* s, uint32_t& ip, uint16_t& porta, bool& raw) {
  char b[64]; strncpy(b, s ? s : "", sizeof(b) - 1); b[sizeof(b) - 1] = 0;
  char* x = b; while (*x == ' ') x++;
  raw = false; porta = 0;
  if (!strncasecmp(x, "TCPIP", 5)) {                                   // TCPIP0::<ip>::inst0::INSTR ou TCPIP0::<ip>::<porta>::SOCKET
    char* p = strstr(x, "::"); if (!p) return false; x = p + 2;
    char* q = strstr(x, "::"); if (q) *q = 0;
    if (q && strstr(q + 2, "SOCKET")) { raw = true; porta = (uint16_t)atoi(q + 2); }
  } else {
    char* c = strchr(x, ':'); if (c) { *c = 0; raw = true; porta = (uint16_t)atoi(c + 1); }
  }
#ifndef BANCADA_HOST
  ip4_addr_t a; if (!ip4addr_aton(x, &a)) return false;
  ip = ip4_addr_get_u32(&a);
#else
  in_addr a; if (!inet_aton(x, &a)) return false;
  ip = a.s_addr;
#endif
  return true;
}

// ------------------------------------------------------------------------------------------------ XDR
static inline void p32(uint8_t*& w, uint32_t v) { w[0] = v >> 24; w[1] = v >> 16; w[2] = v >> 8; w[3] = v; w += 4; }
static inline uint32_t g32(const uint8_t*& r) { uint32_t v = ((uint32_t)r[0] << 24) | ((uint32_t)r[1] << 16) | ((uint32_t)r[2] << 8) | r[3]; r += 4; return v; }
static const char* vxi_err(uint32_t e) {
  switch (e) { case 1: return "erro de sintaxe"; case 3: return "instrumento inacessível"; case 4: return "link inválido";
    case 5: return "parâmetro"; case 6: return "canal não estabelecido"; case 8: return "operação não suportada";
    case 9: return "sem recursos (todas as vagas de conex\xC3\xA3o do instrumento ocupadas)"; case 11: return "travado por outra conexão"; case 15: return "tempo esgotado (sem resposta)";
    case 17: return "erro de E/S"; case 21: return "endereço inválido"; case 23: return "abortado"; default: return "erro"; }
}
static uint8_t g_rpc[4096 + 128];                    // maior resposta: device_read de 3,5 KB + cabeçalhos
static const uint32_t PROG_CORE = 0x0607AF, PROG_PMAP = 100000;

bool Inst::rpc(uint32_t prog, uint32_t vers, uint32_t proc, const uint8_t* arg, size_t narg, uint8_t* res, size_t& nres, uint32_t prazo, String& erro) {
  uint8_t h[44]; uint8_t* w = h; uint32_t x = xid_++;
  p32(w, 0x80000000u | (uint32_t)(40 + narg)); p32(w, x); p32(w, 0); p32(w, 2); p32(w, prog); p32(w, vers); p32(w, proc);
  p32(w, 0); p32(w, 0); p32(w, 0); p32(w, 0);                     // credencial e verificador AUTH_NULL
  // FW2.0.8: cabeçalho e argumentos no mesmo segmento TCP. Antes iam em dois, e o segundo esperava o ACK do primeiro
  // (Nagle) enquanto o instrumento esperava o resto do pedido para responder: uns 200 ms perdidos em cada chamada, 4
  // chamadas por leitura (fonte e carga) → só 0,7 leitura/s no BT_00 e gráficos em "rampas".
  if (!c_.envia(h, sizeof(h), prazo, narg == 0) || (narg && !c_.envia(arg, narg, prazo, true))) { erro = "falha ao enviar (conexão caiu)"; return false; }
  for (;;) {                                                       // lê registros até achar a resposta deste xid
    size_t n = 0; bool ultimo = false;
    while (!ultimo) {
      uint8_t fh[4]; const uint8_t* r = fh;
      if (!c_.recebe(fh, 4, prazo)) { erro = "sem resposta (prazo esgotado)"; return false; }
      uint32_t f = g32(r); ultimo = f & 0x80000000u; uint32_t len = f & 0x7FFFFFFFu;
      if (n + len > sizeof(g_rpc)) { erro = "resposta grande demais"; return false; }
      if (!c_.recebe(g_rpc + n, len, prazo)) { erro = "resposta incompleta"; return false; }
      n += len;
    }
    const uint8_t* r = g_rpc; if (n < 24) { erro = "resposta curta"; return false; }
    uint32_t rx = g32(r), mt = g32(r), st = g32(r);
    if (rx != x) continue;                                         // resposta atrasada de uma chamada anterior: descarta
    if (mt != 1 || st != 0) { erro = "chamada recusada pelo instrumento"; return false; }
    g32(r); uint32_t vl = g32(r); r += (vl + 3) & ~3u;            // verificador
    if (g32(r) != 0) { erro = "procedimento não aceito"; return false; }
    size_t k = n - (size_t)(r - g_rpc); if (k > nres) k = nres;
    memcpy(res, r, k); nres = k; return true;
  }
}

bool Inst::abre(const char* endereco, const char* nm, String& erro) {
  fecha(); strncpy(nome, nm, sizeof(nome) - 1); strncpy(end_, endereco, sizeof(end_) - 1);
  if (!ip_de_texto(endereco, ip_, porta_, raw_)) { erro = String("endereço inválido: ") + endereco; return false; }
  if (raw_) {
    if (!porta_) porta_ = 5555;
    if (!c_.conecta(ip_, porta_, 6000, porta_local) && !c_.conecta(ip_, porta_, 4000)) { erro = "sem conexão TCP na porta " + String(porta_); return false; }
    ok_ = true; foi_aberto_ = true; return true;
  }
  // portmapper: qual porta o canal core (0x0607AF v1, TCP) usa
  if (!c_.conecta(ip_, 111, 4000)) { erro = "sem resposta na rede (portmapper 111)"; return false; }
  uint8_t a[16]; uint8_t* w = a; p32(w, PROG_CORE); p32(w, 1); p32(w, 6); p32(w, 0);
  uint8_t r[16]; size_t nr = sizeof(r);
  if (!rpc(PROG_PMAP, 2, 3, a, 16, r, nr, 4000, erro) || nr < 4) { c_.fecha(); erro = "portmapper: " + erro; return false; }
  const uint8_t* q = r; uint32_t porta = g32(q); c_.fecha();
  if (!porta) { erro = "o instrumento não oferece VXI-11"; return false; }
  // canal core pela porta local fixa (libera o link preso de antes de um reinício da placa: até ~3 s a mais); se não der,
  // por uma porta qualquer
  if (!c_.conecta(ip_, (uint16_t)porta, 6000, porta_local) && !c_.conecta(ip_, (uint16_t)porta, 4000)) { erro = "canal VXI-11 não abriu"; return false; }
  {                                                // FW2.1.1: libera o link que a placa deixou preso antes de reiniciar
    uint32_t ipv, lv;
    if (h5_link_le(slot(), ipv, lv) && ipv == ip_) {
      bool ok = destroy(lv, 2000);
      Serial.print("# instrumento: "); Serial.print(nm); Serial.print(": link VXI-11 "); Serial.print((unsigned long)lv);
      Serial.println(ok ? " preso de antes (rein\xC3\xAD" "cio da placa) liberado" : " preso de antes: o instrumento n\xC3\xA3o aceitou liberar (j\xC3\xA1 tinha sa\xC3\xAD" "do?)");
      h5_link_apaga(slot());
    }
  }
  uint8_t cl[32]; w = cl; p32(w, (uint32_t)random(1, 0x7FFFFFFF)); p32(w, 0); p32(w, 0); p32(w, 5); memcpy(w, "inst0\0\0\0", 8); w += 8;
  uint8_t cr[16]; size_t nc = sizeof(cr);
  if (!rpc(PROG_CORE, 1, 10, cl, (size_t)(w - cl), cr, nc, 4000, erro) || nc < 16) { c_.fecha(); erro = "create_link: " + erro; return false; }
  q = cr; uint32_t e = g32(q); lid_ = g32(q); g32(q); maxrecv_ = g32(q);
  if (e) { c_.fecha(); erro = String("create_link: ") + vxi_err(e); return false; }
  if (maxrecv_ < 64) maxrecv_ = 64;
  h5_link_grava(slot(), ip_, lid_);                // até o destroy_link: se a placa reiniciar antes, o próximo abre libera
  Serial.print("# instrumento: "); Serial.print(nm); Serial.print(": link VXI-11 "); Serial.print((unsigned long)lid_); Serial.println(" aberto");
  ok_ = true; foi_aberto_ = true; return true;
}

// ------------------------------------------------------------------------------------------------ queda e reconexão (FW2.0.6)
static const char* motivo_txt(const TcpCli& c) {
#ifndef BANCADA_HOST
  switch (c.motivo_) {
    case ERR_RST:  return "o instrumento encerrou a conex\xC3\xA3o (RST)";
    case ERR_ABRT: return "a placa encerrou a conex\xC3\xA3o (cabo desligado, IP trocado ou sem resposta do instrumento)";
    case ERR_CLSD: return "conex\xC3\xA3o fechada";
    default: break;
  }
#endif
  if (c.fechou_) return "o instrumento fechou a conex\xC3\xA3o";
  return "conex\xC3\xA3o perdida";
}
bool Inst::reabre(String& erro) {
  if (ok_ && c_.aberto() && !c_.fechou_) return true;
  if (!foi_aberto_) { erro = String(nome) + ": não conectado"; return false; }
  if (ok_) {                                                       // caiu agora: registra o motivo
    ok_ = false;
    snprintf(ult_queda, sizeof(ult_queda), "%s", motivo_txt(c_));
  }
  if (t_falha_reabre_ && millis() - t_falha_reabre_ < 5000) {    // não insiste a cada comando se o instrumento sumiu
    erro = String(nome) + ": conexão caiu (" + ult_queda + ") e não reabriu"; return false;
  }
  char e_[64], n_[24]; snprintf(e_, sizeof(e_), "%s", end_); snprintf(n_, sizeof(n_), "%s", nome);
  Serial.print("# instrumento: "); Serial.print(n_); Serial.print(": "); Serial.print(ult_queda); Serial.println(" \xE2\x80\x94 reabrindo\xE2\x80\xA6");
  uint32_t to = timeout; String e;
  c_.fecha();
  if (!abre(e_, n_, e)) {
    t_falha_reabre_ = millis(); foi_aberto_ = true;
    erro = String(n_) + ": conexão caiu (" + ult_queda + ") e não reabriu: " + e;
    Serial.print("# instrumento: "); Serial.print(n_); Serial.print(": n\xC3\xA3o reabriu: "); Serial.println(e.c_str());
    return false;
  }
  timeout = to; t_falha_reabre_ = 0; quedas++;
  Serial.print("# instrumento: "); Serial.print(n_); Serial.print(": reaberto (quedas at\xC3\xA9 agora: "); Serial.print(quedas); Serial.println(")");
  return true;
}

// slot do link guardado nos registradores de backup (fonte 0, carga 1, osciloscópio 2: a porta local fixa diz qual é)
int Inst::slot() const { return porta_local >= 50110 && porta_local <= 50112 ? porta_local - 50110 : -1; }
bool Inst::destroy(uint32_t lid, uint32_t prazo) {
  uint8_t a[4]; uint8_t* w = a; p32(w, lid); uint8_t r[8]; size_t nr = sizeof(r); String e;
  if (!rpc(PROG_CORE, 1, 23, a, 4, r, nr, prazo, e) || nr < 4) return false;
  const uint8_t* q = r; return g32(q) == 0;
}
void Inst::fecha() {
  if (ok_ && !raw_ && c_.aberto()) {
    if (destroy(lid_, 1000)) h5_link_apaga(slot());              // destroy_link aceito: nada preso na fonte
  }
  c_.fecha(); ok_ = false; foi_aberto_ = false; t_falha_reabre_ = 0;
}

bool Inst::vxi_write(const char* d, size_t n, String& erro) {
  static uint8_t a[1024 + 32];
  size_t lim = maxrecv_ < 1024 ? maxrecv_ : 1024;
  do {
    size_t k = n < lim ? n : lim; bool ult = (k == n);
    uint8_t* w = a; p32(w, lid_); p32(w, timeout); p32(w, 0); p32(w, ult ? 8 : 0); p32(w, (uint32_t)k);
    memcpy(w, d, k); w += k; while ((w - a) & 3) *w++ = 0;
    uint8_t r[8]; size_t nr = sizeof(r);
    if (!rpc(PROG_CORE, 1, 11, a, (size_t)(w - a), r, nr, timeout + 1000, erro) || nr < 8) return false;
    const uint8_t* q = r; uint32_t e = g32(q);
    if (e) { erro = vxi_err(e); return false; }
    d += k; n -= k;
  } while (n);
  return true;
}

bool Inst::write(const char* cmd, String& erro) {
  if (!reabre(erro)) return false;
  size_t n = strlen(cmd); bool r;
  if (raw_) { r = c_.envia((const uint8_t*)cmd, n, timeout) && c_.envia((const uint8_t*)"\n", 1, timeout); if (!r) erro = "falha ao enviar"; }
  else {
    char tmp[300]; if (n + 1 < sizeof(tmp) && (n == 0 || cmd[n - 1] != '\n')) { memcpy(tmp, cmd, n); tmp[n] = '\n'; r = vxi_write(tmp, n + 1, erro); }
    else r = vxi_write(cmd, n, erro);
  }
  if (!r) { erro = String(nome) + ": " + erro; if (!c_.aberto() || c_.fechou_) { ok_ = false; snprintf(ult_queda, sizeof(ult_queda), "%s", motivo_txt(c_)); } }
  return r;
}

bool Inst::read(String& out, String& erro) {
  out = "";
  if (!ok_) { erro = String(nome) + ": não conectado"; return false; }
  if (raw_) {
    static char b[2048]; int k = c_.recebe_ate(b, sizeof(b), '\n', timeout);
    if (k < 0) { erro = String(nome) + ": sem resposta"; return false; }
    out = b;
  } else {
    for (int volta = 0; volta < 64; volta++) {
      uint8_t a[24]; uint8_t* w = a; p32(w, lid_); p32(w, 3584); p32(w, timeout); p32(w, 0); p32(w, 0); p32(w, 0);   // cabe no buffer de 4 KB
      static uint8_t r[3584 + 64]; size_t nr = sizeof(r);
      if (!rpc(PROG_CORE, 1, 12, a, 24, r, nr, timeout + 1000, erro) || nr < 12) {
        erro = String(nome) + ": " + erro;
        if (!c_.aberto() || c_.fechou_) { ok_ = false; snprintf(ult_queda, sizeof(ult_queda), "%s", motivo_txt(c_)); }
        return false;
      }
      const uint8_t* q = r; uint32_t e = g32(q), razao = g32(q), len = g32(q);
      if (e) { erro = String(nome) + ": " + vxi_err(e); return false; }
      if (len > nr - 12) len = nr - 12;
      static char tx[3584 + 1]; memcpy(tx, q, len); tx[len] = 0; out += tx;     // resposta SCPI em texto (etapa 1)
      if (razao & 0x6) break;                                      // END (4) ou caractere final (2)
    }
  }
  while (out.length() && (out[out.length() - 1] == '\n' || out[out.length() - 1] == '\r')) out.remove(out.length() - 1);
  return true;
}

bool Inst::query(const char* cmd, String& out, String& erro) { return write(cmd, erro) && read(out, erro); }

// ------------------------------------------------------------------------------------------------ bloco binário (FW2.1.0)
#define REQ_BLOCO 3584
namespace {
struct Bloco {                                   // "#" · n dígitos · tamanho com n dígitos · dados · ("\n")
  int st = 0, nd = 0, kd = 0; uint32_t falta = 0, total = 0;
  Inst::Coleta f; void* ctx;
  void entra(const uint8_t* d, size_t n) {
    size_t i = 0;
    while (i < n && st != 4) {
      if (st == 0) { if (d[i++] == '#') st = 1; }
      else if (st == 1) { nd = d[i++] - '0'; if (nd < 1 || nd > 9) { st = 5; return; } kd = 0; falta = 0; st = 2; }
      else if (st == 2) { uint8_t c = d[i++]; if (c < '0' || c > '9') { st = 5; return; } falta = falta * 10 + (c - '0'); if (++kd == nd) { total = falta; st = falta ? 3 : 4; } }
      else if (st == 3) { size_t k = n - i; if (k > falta) k = falta; f(ctx, d + i, k); i += k; falta -= (uint32_t)k; if (!falta) st = 4; }
    }
  }
};
}

bool Inst::read_bloco(Coleta f, void* ctx, uint32_t& total, uint32_t prazo_ms, String& erro) {
  total = 0;
  if (!ok_) { erro = String(nome) + ": não conectado"; return false; }
  Bloco B; B.f = f; B.ctx = ctx;
  if (raw_) {                                                  // socket SCPI: lê do TCP direto
    static uint8_t b[1024];
    while (B.st < 4) {                                         // cabeçalho byte a byte; dados em pedaços de até 1 KB
      size_t q = B.st == 3 ? (B.falta < sizeof(b) ? B.falta : sizeof(b)) : 1;
      if (!c_.recebe(b, q, prazo_ms)) { erro = String(nome) + ": bloco incompleto (sem resposta)"; return false; }
      B.entra(b, q);
      if (B.st == 5) { erro = String(nome) + ": resposta binária inválida"; return false; }
    }
    uint8_t nl; c_.recebe(&nl, 1, 200);                        // "\n" do fim (se vier)
    total = B.total; return true;
  }
  // pedaços de 3,5 KB: cada resposta (com os cabeçalhos RPC) cabe inteira no buffer de recepção de 4 KB, e a LwIP nunca
  // precisa segurar dados recusados (ela só os entrega de novo no próximo tique de 250 ms: a curva levaria minutos)
  static uint8_t r[REQ_BLOCO + 64];
  for (int volta = 0; volta < 100000; volta++) {
    uint8_t a[24]; uint8_t* w = a; p32(w, lid_); p32(w, REQ_BLOCO); p32(w, prazo_ms); p32(w, 0); p32(w, 0); p32(w, 0);
    size_t nr = sizeof(r);
    if (!rpc(PROG_CORE, 1, 12, a, 24, r, nr, prazo_ms + 2000, erro) || nr < 12) {
      erro = String(nome) + ": " + erro;
      if (!c_.aberto() || c_.fechou_) { ok_ = false; snprintf(ult_queda, sizeof(ult_queda), "%s", motivo_txt(c_)); }
      return false;
    }
    const uint8_t* q = r; uint32_t e = g32(q), razao = g32(q), len = g32(q);
    if (e) { erro = String(nome) + ": " + vxi_err(e); return false; }
    if (len > nr - 12) len = nr - 12;
    B.entra(q, len);
    if (B.st == 5) { erro = String(nome) + ": resposta binária inválida"; return false; }
    if (razao & 0x4) break;                                      // END: fim da mensagem
  }
  if (B.st != 4) { erro = String(nome) + ": bloco incompleto (" + String(B.total - B.falta) + " de " + String(B.total) + " bytes)"; return false; }
  total = B.total; return true;
}

bool Inst::clear() {
  if (!ok_) return false;
  if (raw_) { c_.descarta(); return true; }
  uint8_t a[16]; uint8_t* w = a; p32(w, lid_); p32(w, 0); p32(w, 0); p32(w, timeout);
  uint8_t r[8]; size_t nr = sizeof(r); String e;
  return rpc(PROG_CORE, 1, 15, a, 16, r, nr, timeout + 1000, e);
}
