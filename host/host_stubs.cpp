// host_stubs.cpp – relógio, caixa e rede "de mentira" para testar a lógica da bancada no PC (sim + página).
#include <Arduino.h>
#include <time.h>
#include "../src/caixa.h"
#include "../src/rede/rede.h"
HostSerial Serial;
static uint64_t t0_us() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000ull + t.tv_nsec / 1000; }
static uint64_t T0 = t0_us();
uint32_t millis() { return (uint32_t)((t0_us() - T0) / 1000); }
uint32_t micros() { return (uint32_t)(t0_us() - T0); }
// caixa local (no PC: só estado em memória)
static uint8_t rel = 0; static bool sw = false;
void (*cx_espera)() = nullptr;
void cx_setup() {}
void cx_loop() {}
void cx_touch() {}
void cx_stat(CxStat& s) { s.rel = rel; s.sw = sw; s.estop = false; s.latch = false; s.in = 0; for (float& t : s.tc) t = NAN; }
const char* cx_idn() { return "FITEC,CAIXA_AUTO,CX-001,FW2.0/PC"; }
const char* cx_rel(uint8_t m) { if (sw) return "SW_ON"; rel = m; return ""; }
const char* cx_sw(bool on) { sw = on; return ""; }
const char* cx_pulse(uint32_t, uint16_t, uint32_t) { return sw ? "" : "SW_OFF"; }
void cx_trig() {}
void cx_safe() { rel = 0; sw = false; }
const char* cx_reset() { return ""; }
// rede
void rede_setup() {}
void rede_poll() {}
bool rede_ok() { return true; }
const char* rede_ip() { return "127.0.0.1"; }
const char* rede_mac() { return "02:46:00:00:00:00"; }
const char* rede_estado() { return "IP 127.0.0.1 (teste no PC)"; }
uint32_t rede_quedas_link() { return 0; }
void rede_print(Print& p) { p.print("IP 127.0.0.1 (teste no PC)"); }

// FW2.1.1: links VXI-11 guardados (na placa: registradores de backup, que sobrevivem ao RESET). No PC: arquivo em /tmp,
// para o teste de "reinício" (matar e subir o programa de novo) enxergar o link preso
#include <stdio.h>
static const char* ARQ_LINKS = "/tmp/bancada_pc_links";
static bool links_le(uint32_t ip[3], uint32_t lid[3], int ok[3]) {
  FILE* f = fopen(ARQ_LINKS, "r"); for (int k = 0; k < 3; k++) ok[k] = 0;
  if (!f) return false;
  for (int k = 0; k < 3; k++) if (fscanf(f, "%d %u %u", &ok[k], &ip[k], &lid[k]) != 3) ok[k] = 0;
  fclose(f); return true;
}
static void links_grava(const uint32_t ip[3], const uint32_t lid[3], const int ok[3]) {
  FILE* f = fopen(ARQ_LINKS, "w"); if (!f) return;
  for (int k = 0; k < 3; k++) fprintf(f, "%d %u %u\n", ok[k], ip[k], lid[k]);
  fclose(f);
}
bool h5_link_le(int slot, uint32_t& ip, uint32_t& lid) {
  uint32_t a[3] = {0}, b[3] = {0}; int o[3]; links_le(a, b, o);
  if (slot < 0 || slot > 2 || !o[slot]) return false;
  ip = a[slot]; lid = b[slot]; return true;
}
void h5_link_grava(int slot, uint32_t ip, uint32_t lid) {
  if (slot < 0 || slot > 2) return;
  uint32_t a[3] = {0}, b[3] = {0}; int o[3]; links_le(a, b, o); a[slot] = ip; b[slot] = lid; o[slot] = 1; links_grava(a, b, o);
}
void h5_link_apaga(int slot) {
  if (slot < 0 || slot > 2) return;
  uint32_t a[3] = {0}, b[3] = {0}; int o[3]; links_le(a, b, o); o[slot] = 0; links_grava(a, b, o);
}
