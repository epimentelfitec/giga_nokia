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
void rede_print(Print& p) { p.print("IP 127.0.0.1 (teste no PC)"); }
