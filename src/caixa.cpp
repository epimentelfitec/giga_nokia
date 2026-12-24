/*
  caixa.cpp – firmware da caixa de bancada automatizada (CEN-PS-FE_V1.0), FW2.0.
  Lógica e protocolo do FW1.4 (validado na montagem), reorganizados para uso local pela bancada na NUCLEO-H563ZI.
  Serial 115200 8N1, comandos terminados em '\n'. Resposta: "OK ...", valor ou "ERR <motivo>".
  Linhas que a placa manda sozinha (ex.: o IP) começam com '#'.

  SEGURANÇA (igual ao FW1.4):
   - Relés só mudam com a Q-SW aberta. K3+K4, K1+K6 e K1+K5 nunca juntos (K1…K8 = -QA1…-QA8).
   - Emergência (-SG1): corta +12V_SEG no hardware; o firmware solta tudo e trava até RESET.
   - Sem comando por 2 s (serial, página ou bancada local) → estado seguro. Watchdog de 1 s (no main).
  PROTOCOLO: *IDN? · PING · REL <hex> · REL? · SW <0|1> · SW? · PULSE <us> [n] [ms] · TRIG · TC? · IN? · STAT? ·
             SRC <F|0> · SRC? · ADC? · SAFE · RESET · IP? (novo no FW2.0: endereço de rede)
  Código gerado com apoio de IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.
*/
#include "caixa.h"
#include <SPI.h>
#if defined(ARDUINO_ARCH_STM32)
#include "rede/rede.h"
#endif

#define USE_MAX31855     1
#define RELAY_ACTIVE_LOW 1
#define COMM_TIMEOUT_MS  2000
#define USE_ADS1115      0
#if USE_ADS1115
#include <Wire.h>
const float ADC_DIV[8] = {11.0, 11.0, 11.0, 11.0, 2.0, 2.0, 2.0, 2.0};
static float adsRead(uint8_t addr, uint8_t ch) {
  uint16_t cfg = 0x8000 | ((0x4 + ch) << 12) | (0x1 << 9) | (0x1 << 8) | (0x4 << 5) | 0x3;
  Wire.beginTransmission(addr); Wire.write(1); Wire.write(cfg >> 8); Wire.write(cfg & 0xFF); if (Wire.endTransmission()) return NAN;
  delay(9);
  Wire.beginTransmission(addr); Wire.write(0); if (Wire.endTransmission()) return NAN;
  if (Wire.requestFrom(addr, (uint8_t)2) != 2) return NAN;
  int16_t v = (Wire.read() << 8) | Wire.read(); return v * 4.096f / 32768.0f;
}
#endif

static void sem_espera() {}
void (*cx_espera)() = sem_espera;

enum { K1 = 0, K2, K3, K4, K5, K6, K7, K8 };
static uint8_t relMask = 0; static bool swOn = false, estopLatch = false;
static unsigned long lastComm = 0; static char buf[64]; static uint8_t blen = 0;
static float tc[4] = {NAN, NAN, NAN, NAN}; static unsigned long lastTc = 0; static uint8_t tcIdx = 0;
static char idn[48];

static void writeRelay(uint8_t k, bool on) { digitalWrite(PIN_REL[k], (on ^ RELAY_ACTIVE_LOW) ? HIGH : LOW); }
static void applyRelays(uint8_t m) { for (uint8_t k = 0; k < 8; k++) writeRelay(k, m & (1 << k)); relMask = m; }
static void setSw(bool on) { if (on) SW_ON(); else SW_OFF(); swOn = on; }
static void safeState() { setSw(false); applyRelays(0); }
static bool estopActive() { return digitalRead(PIN_ESTOP) == HIGH; }
static bool s4Gen() { return false; }
static bool optoIn(pino_t p) { return digitalRead(p) == LOW; }
static const char* checkMask(uint8_t m) {
  if ((m & _BV(K3)) && (m & _BV(K4))) return "K3K4";
  if ((m & _BV(K1)) && (m & _BV(K6))) return "K1K6";
  if ((m & _BV(K1)) && (m & _BV(K5))) return "K1K5";
  return nullptr;
}
static float readTc(uint8_t i) {
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS[i], LOW); delayMicroseconds(2);
#if USE_MAX31855
  uint32_t v = 0; for (uint8_t b = 0; b < 4; b++) v = (v << 8) | SPI.transfer(0);
  digitalWrite(PIN_CS[i], HIGH); SPI.endTransaction();
  if (v & 0x7) return NAN;
  int16_t t = (v >> 18) & 0x3FFF; if (t & 0x2000) t |= 0xC000;
  return t * 0.25f;
#else
  uint16_t v = (SPI.transfer(0) << 8) | SPI.transfer(0);
  digitalWrite(PIN_CS[i], HIGH); SPI.endTransaction();
  if (v & 0x4) return NAN;
  return (v >> 3) * 0.25f;
#endif
}
static uint8_t inBits() {
  return (estopActive() << 0) | (s4Gen() << 1) | (optoIn(PIN_IGN) << 2) | (optoIn(PIN_PALERT) << 3) | (optoIn(PIN_POLN) << 4) | (optoIn(PIN_POLI) << 5);
}

// ----------------------------------------------------------------------- API local
void cx_touch() { lastComm = millis(); }
const char* cx_idn() { return idn; }
void cx_stat(CxStat& s) {
  s.rel = relMask; s.sw = swOn; s.estop = estopActive(); s.latch = estopLatch; s.in = inBits();
  for (uint8_t i = 0; i < 4; i++) s.tc[i] = tc[i];
}
const char* cx_rel(uint8_t m) {
  cx_touch();
  if (estopLatch || estopActive()) return "ESTOP";
  if (swOn) return "SW_ON";                                   // comutação sempre a seco
  const char* e = checkMask(m); if (e) return e;
  applyRelays(m); delay(60);                                  // piloto + Finder ≈ 2 × 15 ms + folga
  return "";
}
const char* cx_sw(bool on) {
  cx_touch();
  if (on && (estopLatch || estopActive())) return "ESTOP";
  setSw(on); return "";
}
const char* cx_pulse(uint32_t us, uint16_t n, uint32_t per) {
  cx_touch();
  if (us < 10 || us > 1000000UL || n < 1 || n > 1000) return "ARG";
  if (!swOn) return "SW_OFF";
  for (unsigned int i = 0; i < n; i++) {
    WDT_RESET();
    digitalWrite(PIN_TRIG, HIGH);                             // disparo do osciloscópio junto com a abertura
    if (us < 16000) { noInterrupts(); SW_OFF(); delayMicroseconds(us); SW_ON(); interrupts(); }
    else { SW_OFF(); unsigned long t0 = micros(); while (micros() - t0 < us) { WDT_RESET(); if (estopActive()) break; } if (!estopActive()) SW_ON(); }
    digitalWrite(PIN_TRIG, LOW);
    if (estopActive()) { safeState(); estopLatch = true; return "ESTOP"; }
    unsigned long t1 = millis(); while (millis() - t1 < per) { WDT_RESET(); cx_espera(); }
  }
  cx_touch(); return "";
}
void cx_trig() { cx_touch(); digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10); digitalWrite(PIN_TRIG, LOW); }
void cx_safe() { safeState(); }
const char* cx_reset() { cx_touch(); if (estopActive()) return "ESTOP"; estopLatch = false; return ""; }

// ----------------------------------------------------------------------- protocolo serial
static void reply(const char* s) { Serial.println(s); }
static void replyErr(const char* e) { if (!*e) return reply("OK"); Serial.print("ERR "); Serial.println(e); }
static void printTc() { for (uint8_t i = 0; i < 4; i++) { if (i) Serial.print(','); if (isnan(tc[i])) Serial.print("NaN"); else Serial.print(tc[i], 2); } }

static void handle(char* c) {
  cx_touch();
  char* cmd = strtok(c, " "); char* a1 = strtok(NULL, " "); char* a2 = strtok(NULL, " "); char* a3 = strtok(NULL, " ");
  if (!cmd) return;
  for (char* p = cmd; *p; p++) *p = toupper(*p);
  if (!strcmp(cmd, "*IDN?")) Serial.println(idn);
  else if (!strcmp(cmd, "PING")) reply("OK");
  else if (!strcmp(cmd, "REL?")) Serial.println(relMask, HEX);
  else if (!strcmp(cmd, "REL")) {
    if (!a1) return reply("ERR ARG");
    const char* e = cx_rel((uint8_t)strtoul(a1, NULL, 16));
    if (*e) { Serial.print("ERR "); Serial.println(e); return; }
    Serial.print("OK "); Serial.println(relMask, HEX);
  }
  else if (!strcmp(cmd, "SW?")) Serial.println(swOn ? 1 : 0);
  else if (!strcmp(cmd, "SW")) { if (!a1) return reply("ERR ARG"); replyErr(cx_sw(atoi(a1) == 1)); }
  else if (!strcmp(cmd, "PULSE")) {
    if (!a1) return reply("ERR ARG");
    unsigned int n = a2 ? atoi(a2) : 1;
    const char* e = cx_pulse(strtoul(a1, NULL, 10), n, a3 ? strtoul(a3, NULL, 10) : 1000);
    if (*e) { Serial.print("ERR "); Serial.println(e); return; }
    Serial.print("OK "); Serial.println(n);
  }
  else if (!strcmp(cmd, "TRIG")) { cx_trig(); reply("OK"); }
  else if (!strcmp(cmd, "TC?")) { printTc(); Serial.println(); }
  else if (!strcmp(cmd, "IN?")) { uint8_t b = inBits(); for (uint8_t i = 0; i < 6; i++) { if (i) Serial.print(','); Serial.print((b >> i) & 1); } Serial.println(); }
  else if (!strcmp(cmd, "STAT?")) {
    Serial.print("REL="); Serial.print(relMask, HEX); Serial.print(";SW="); Serial.print(swOn ? 1 : 0);
    Serial.print(";ESTOP="); Serial.print(estopActive() ? 1 : 0); Serial.print(";LATCH="); Serial.print(estopLatch ? 1 : 0);
    Serial.print(";S4GEN=0;SRC=F;KF=1;IN="); Serial.print(inBits()); Serial.print(";TC="); printTc(); Serial.println();
  }
  else if (!strcmp(cmd, "SRC?")) Serial.println('F');
  else if (!strcmp(cmd, "SRC")) {
    if (!a1) return reply("ERR ARG");
    char ch = (char)toupper(a1[0]);
    if (ch == 'G') return reply("ERR GEN_CN1");
    if (ch != 'F' && ch != '0') return reply("ERR ARG");
    if (ch == '0') setSw(false);
    Serial.print("OK "); Serial.println(ch);
  }
  else if (!strcmp(cmd, "ADC?")) {
#if USE_ADS1115
    for (uint8_t i = 0; i < 8; i++) { WDT_RESET(); if (i) Serial.print(','); float v = adsRead(i < 4 ? 0x48 : 0x49, i & 3) * ADC_DIV[i]; if (isnan(v)) Serial.print("NaN"); else Serial.print(v, 3); }
    Serial.println();
#else
    reply("ERR NO_ADC");
#endif
  }
  else if (!strcmp(cmd, "SAFE")) { safeState(); reply("OK"); }
  else if (!strcmp(cmd, "RESET")) replyErr(cx_reset());
#if defined(ARDUINO_ARCH_STM32)
  else if (!strcmp(cmd, "IP?")) { rede_print(Serial); Serial.println(); }
#endif
  else reply("ERR CMD");
}

// ----------------------------------------------------------------------- setup / loop
void cx_setup() {
  PLACA_SETUP();                 // macros SW_ON/SW_OFF da Nucleo usam porta/máscara guardadas nesta unidade (pinos.h)
  snprintf(idn, sizeof(idn), "FITEC,CAIXA_AUTO,%s,%s/%s", SERIE, FW_VER, PLACA_NOME);
  // Nível seguro escrito antes e depois de virar saída (no STM32 a primeira escrita pode se perder: µs em LOW, curto demais p/ o relé)
  for (uint8_t k = 0; k < 8; k++) { writeRelay(k, false); pinMode(PIN_REL[k], OUTPUT); writeRelay(k, false); }
  digitalWrite(PIN_SW, LOW); pinMode(PIN_SW, OUTPUT); digitalWrite(PIN_SW, LOW); swOn = false;
  pinMode(PIN_TRIG, OUTPUT); digitalWrite(PIN_TRIG, LOW); pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_ESTOP, INPUT_PULLUP);
  pinMode(PIN_IGN, INPUT_PULLUP); pinMode(PIN_PALERT, INPUT_PULLUP); pinMode(PIN_POLN, INPUT_PULLUP); pinMode(PIN_POLI, INPUT_PULLUP);
  for (uint8_t i = 0; i < 4; i++) { pinMode(PIN_CS[i], OUTPUT); digitalWrite(PIN_CS[i], HIGH); }
  SPI.begin();
#if USE_ADS1115
  Wire.begin();
#endif
  lastComm = millis();
}

void cx_loop() {
  WDT_RESET();
  if (estopActive() && (swOn || relMask || !estopLatch)) { safeState(); estopLatch = true; }
  if ((swOn || relMask) && millis() - lastComm > COMM_TIMEOUT_MS) safeState();
  if (millis() - lastTc > 250) { lastTc = millis(); tc[tcIdx] = readTc(tcIdx); tcIdx = (tcIdx + 1) & 3; }
  bool led = (millis() >> (estopLatch ? 7 : 9)) & 1;
  digitalWrite(PIN_LED, led); LED_PLACA(led);
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { if (blen) { buf[blen] = 0; handle(buf); blen = 0; } }
    else if (blen < sizeof(buf) - 1) buf[blen++] = ch;
  }
}
