/*
  CaixaFITec – mapa de pinos e diferenças entre placas (FW1.4)
  O mesmo main.cpp compila para as duas placas; a escolha é automática pelo compilador:
    - Arduino Mega 2560 R3 ......... __AVR_ATmega2560__      (ambiente "megaatmega2560" do PlatformIO ou Arduino IDE)
    - NUCLEO-H563ZI (STM32H563ZIT6U)  ARDUINO_ARCH_STM32 + STM32H563xx (ambiente "nucleo_h563zi", núcleo STM32duino)
  Para trocar de placa não se mexe no main.cpp: só no ambiente do PlatformIO (pio run -e ...) e na fiação (PINOS.md).

  Pinos da Nucleo: nomes do STM32 (PG14, PD15…), que valem em qualquer versão do núcleo STM32duino.
  Ao lado: o rótulo Zio impresso na placa (D2, D9…) e o conector/pino (UM3115, tabelas dos conectores CN7 a CN10).

  ATENÇÃO – a Nucleo trabalha em 3,3 V (o Mega em 5 V). Antes de ligar na caixa, ver "Diferenças elétricas" no PINOS.md:
  o LED do TLP250 (SW_CMD) precisa de um segundo 330 Ω em paralelo (≈ 165 Ω; tirar ao voltar para o Mega)
  e o -TF1/-BA1 devem ser alimentados em 3V3.

  Apoio do Claude (FITec Labs). Código gerado por IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.
*/
#pragma once
#include <Arduino.h>

#ifndef _BV
#define _BV(b) (1UL << (b))
#endif

// =====================================================================================================  ARDUINO MEGA 2560
#if defined(__AVR_ATmega2560__)
#include <avr/wdt.h>
#define PLACA_NOME "MEGA2560"
typedef uint8_t pino_t;

const pino_t PIN_ESTOP  = 2;    // -SG1 NF2 → 0V_L (pull-up interno)
const pino_t PIN_IGN    = 4;    // -TF1 OUT1 (IGN_OUT)
const pino_t PIN_PALERT = 5;    // -TF1 OUT2 (antes: reserva POWER_ALERT_N)
const pino_t PIN_POLN   = 6;    // -BA1 saída 3 (POL_N)
const pino_t PIN_POLI   = 7;    // -BA1 saída 4 (POL_I)
const pino_t PIN_SW     = 9;    // 330 Ω → TLP250 pino 2 (SW_CMD, Q-SW)
const pino_t PIN_TRIG   = 10;   // 100 Ω → BNC -XG1 (TRIG)
const pino_t PIN_LED    = 13;   // 470 Ω → LED de estado (e o LED "L" da placa)
const pino_t PIN_REL[8] = {22, 23, 24, 25, 26, 27, 28, 29};   // -KF1 IN1…IN8 → -QA1…-QA8 (ativo em LOW)
const pino_t PIN_CS[4]  = {30, 31, 32, 33};                   // -TF3 módulos 1…4 (CS dos MAX31855)
// SPI fixo do Mega: SCK D52, MISO D50 (MOSI D51 sem ligação, SS D53 só como saída) · I2C (expansão): SDA D20, SCL D21

// D9 = PH6 no ATmega2560: escrita direta no registrador para os pulsos rápidos da Q-SW
#define SW_ON()          (PORTH |= _BV(PH6))
#define SW_OFF()         (PORTH &= ~_BV(PH6))
#define PLACA_SETUP()    pinMode(53, OUTPUT)          // SS do Mega como saída (senão o SPI pode cair para escravo)
#define LED_PLACA(v)     ((void)0)                    // o LED "L" já é o D13
#define WDT_PREPARA()    wdt_disable()                // depois de um reset por watchdog o AVR volta com ele ligado
#define WDT_INICIA()     wdt_enable(WDTO_1S)
#define WDT_RESET()      wdt_reset()

// =====================================================================================================  NUCLEO-H563ZI
#elif defined(ARDUINO_ARCH_STM32) && defined(STM32H563xx)
#include <IWatchdog.h>
#define PLACA_NOME "H563ZI"
typedef uint32_t pino_t;

//                       STM32     Zio   conector  (Mega)
const pino_t PIN_ESTOP  = PG14;  // D2    CN10-12   (D2)
const pino_t PIN_IGN    = PE14;  // D4    CN10-8    (D4)   -TF1 OUT1
const pino_t PIN_PALERT = PE11;  // D5    CN10-6    (D5)   -TF1 OUT2
const pino_t PIN_POLN   = PE9;   // D6    CN10-4    (D6)   – PE9 também aparece no CN9-15: deixar o CN9-15 livre
const pino_t PIN_POLI   = PG12;  // D7    CN10-2    (D7)
const pino_t PIN_SW     = PD15;  // D9    CN7-18    (D9)
const pino_t PIN_TRIG   = PD14;  // D10   CN7-16    (D10)  conjuntos do Mega D2…D7 e D9/D10 encaixam iguais: mesma ordem e passo
const pino_t PIN_LED    = PF3;   // D8    CN7-20    (D13)  – na Nucleo o D13 é o SCK do SPI
// Relés: o conector 2×4 que estava no Mega D22…D29 encaixa inteiro no CN9 pinos 1…8 (mesma geometria: pares A|B, C|D, E|F, G|H)
const pino_t PIN_REL[8] = {PA6,  //  K1 -QA1  canal A  A0   CN9-1   (D22)
                           PD7,  //  K2 -QA2  canal B  D51  CN9-2   (D23)
                           PC0,  //  K3 -QA3  canal C  A1   CN9-3   (D24)
                           PD6,  //  K4 -QA4  canal D  D52  CN9-4   (D25)
                           PC3,  //  K5 -QA5  canal E  A2   CN9-5   (D26)
                           PD5,  //  K6 -QA6  canal F  D53  CN9-6   (D27)
                           PB1,  //  K7 -QA7  canal G  A3   CN9-7   (D28)
                           PD4}; //  K8 -QA8  canal H  D54  CN9-8   (D29)
// Termopares (se montados): o bloco 2×2 do Mega D30…D33 vai no CN9 pinos 25…28 (mesma geometria: 30|31, 32|33)
const pino_t PIN_CS[4]  = {PD0,  //  TC1      D67  CN9-25   (D30)
                           PF7,  //  TC2      D62  CN9-26   (D31)
                           PD1,  //  TC3      D66  CN9-27   (D32)
                           PF9}; //  TC4      D63  CN9-28   (D33)
// SPI1 (padrão do núcleo STM32duino): SCK D13 PA5 CN7-10 (Mega D52) · MISO D12 PG9 CN7-12 (Mega D50) · MOSI D11 PB5 CN7-14 (sem ligação)
// I2C1 (expansão ADS1115): SDA D14 PB9 CN7-4 (Mega D20) · SCL D15 PB8 CN7-2 (Mega D21)
// Serial = VCP do ST-LINK (USART3, PD8/PD9) pelo USB-C CN1 – não ocupa pino do Zio

// Q-SW: escrita direta no BSRR (atômica, alguns ns) – porta e máscara tiradas do próprio PIN_SW no setup
[[maybe_unused]] static GPIO_TypeDef* g_swPort = nullptr;
[[maybe_unused]] static uint32_t g_swMask = 0;
#define SW_ON()          (g_swPort->BSRR = g_swMask)
#define SW_OFF()         (g_swPort->BSRR = (g_swMask << 16))
#define PLACA_SETUP()    do { g_swPort = digitalPinToPort(PIN_SW); g_swMask = digitalPinToBitMask(PIN_SW); \
                              pinMode(LED_BUILTIN, OUTPUT); } while (0)
#define LED_PLACA(v)     digitalWrite(LED_BUILTIN, (v))   // LD1 verde da Nucleo repete o LED de estado
#define WDT_PREPARA()    ((void)0)                       // o IWDG só liga por software e só desliga no reset
#define WDT_INICIA()     IWatchdog.begin(1000000UL)      // 1 s, igual ao Mega
#define WDT_RESET()      IWatchdog.reload()

#elif defined(BANCADA_HOST)
// =====================================================================================================  TESTE NO PC (sem pinos)
#define PLACA_NOME "PC"
typedef uint8_t pino_t;
#define WDT_PREPARA()    ((void)0)
#define WDT_INICIA()     ((void)0)
#define WDT_RESET()      ((void)0)

#else
#error "Placa sem mapa de pinos: use o Arduino Mega 2560 ou a NUCLEO-H563ZI (ver pinos.h)"
#endif
