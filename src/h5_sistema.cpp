// h5_sistema.cpp – detalhes do STM32H563 (NUCLEO-H563ZI) que o núcleo Arduino não trata. Só compila no STM32H5.
//
//  1. ID único e área RO/OTP: o núcleo STM32duino liga o ICACHE no boot (hw_config.c) e, no H5, ler a área RO/OTP
//     (ID único em 0x08FFF800) pelo ICACHE dá HardFault – nota da ST "How to avoid a HardFault when ICACHE is enabled
//     on the STM32H5 series". Era o travamento do FW2.0 logo depois da 1ª linha do console (o MAC vem do ID único).
//     Aqui a leitura é feita com o ICACHE desligado por alguns microssegundos.
//  2. Setor da configuração (flash): lido do mesmo jeito e tolerando erro duplo de ECC (o H5 gera NMI quando lê uma
//     palavra com ECC inválido, por exemplo se a gravação foi interrompida por falta de energia).
//  3. Falhas (HardFault, NMI, …): o motivo sai no console por escrita direta na USART3 (funciona com as interrupções
//     paradas) e um resumo fica nos registradores de backup (TAMP) para o próximo boot mostrar no console e na página.
//     Depois do setup() o watchdog (1 s) reinicia a placa sozinho; durante o boot a placa fica parada com a mensagem.
//  4. Causa do último reinício (RCC_RSR) e etapa do boot.
//  5. Travamento sem falha (FW2.0.2+): o aviso antecipado do IWDG (EWI) dispara ~0,75 s depois da última recarga do
//     watchdog e escreve onde a CPU está parada (PC/LR), ~0,25 s antes de o watchdog reiniciar a placa.
//  7. Pilha (FW2.0.4): o startup da ST põe o limite da pilha (MSPLIM) em _estack − _Min_Stack_Size, e o ldscript do núcleo
//     usa só 1 KB. Qualquer função com mais de 1 KB de variáveis locais estourava o limite: UsageFault STKOF → HardFault
//     (o seq_tick, chamado em toda volta do laço, reserva 2 KB) – era o "travamento" depois de "[LOOP] 3" no FW2.0. Aqui a
//     pilha passa a ter 32 KB (limite novo no MSPLIM, antes do setup()), o heap (_sbrk) para antes dela e a parte livre é
//     pintada para medir o máximo usado (quadro "Bancada" da página e relatório de falha).
//  6. Interrupção ligada sem tratador (FW2.0.2+): a tabela de vetores é copiada para a RAM e as entradas que iam para o
//     Default_Handler (laço infinito mudo) passam a escrever no console qual IRQ disparou.
// Código gerado com apoio de IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.
#if defined(ARDUINO_ARCH_STM32) && defined(STM32H5xx)
#include <Arduino.h>
#include "sistema.h"
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include <errno.h>

static volatile uint8_t g_etapa = 0;
static const char* const ETAPA[] = {"in\xC3\xAD" "cio", "configura\xC3\xA7\xC3\xA3o salva", "Ethernet", "servidor da p\xC3\xA1gina", "opera\xC3\xA7\xC3\xA3o"};
static const char* const TIPO[] = {"HardFault", "MemManage", "BusFault", "UsageFault", "NMI", "TRAVOU (watchdog)", "IRQ sem tratador"};
#define N_ETAPA (sizeof(ETAPA) / sizeof(ETAPA[0]))
#define N_TIPO  (sizeof(TIPO) / sizeof(TIPO[0]))

static volatile uint8_t g_ecc_tolera = 0;          // 1 enquanto h5_flash_le lê: NMI de ECC duplo vira "dado inválido"
static volatile uint32_t g_ecc_n = 0;

// ------------------------------------------------------------------ registradores de backup (sobrevivem ao reinício)
#define FALHA_MAGIC 0xFA17B0C1u                     // BKP24R; BKP25R tipo|etapa<<8|extra<<16; 26 PC; 27 LR; 28 CFSR; 29 HFSR; 30 endereço; 31 ECC
static uint32_t g_rsr = 0;
static bool g_falha = false;
static uint32_t f_tipo, f_etapa, f_extra, f_pc, f_lr, f_cfsr, f_hfsr, f_end, f_ecc;
static char g_alerta[300] = "";

// ------------------------------------------------------------------ pilha (MSPLIM) e heap (_sbrk)
#define PILHA_KB 32
extern "C" char _estack, _end;
static char* g_heap = nullptr;                     // fim do heap (malloc → _sbrk)
static char* g_lim = nullptr;                      // limite da pilha (MSPLIM) depois do ajuste
static const uint32_t PINTA = 0xA5A5A5A5u;
__attribute__((constructor(101), used)) static void h5_pilha() {   // antes do main(): ainda usa pouca pilha
  const uintptr_t topo = (uintptr_t)&_estack;
  char* lim = (char*)(topo - PILHA_KB * 1024u);
  char* atual = (char*)(uintptr_t)__get_MSPLIM();  // um ldscript próprio (custom.ld) pode já ter dado mais pilha: não diminui
  if (atual && atual < lim) lim = atual;
  char* heap = g_heap ? g_heap : &_end;
  if (heap + 4096 >= lim) return;                  // RAM estática grande demais: fica o limite do ldscript (não deve acontecer)
  __set_MSPLIM((uint32_t)(uintptr_t)lim); g_lim = lim;
  for (uint32_t* p = (uint32_t*)lim; p < (uint32_t*)(__get_MSP() - 256); p++) *p = PINTA;
}
// heap do newlib: cresce a partir do fim da RAM estática e para antes da pilha (substitui o _sbrk fraco do núcleo)
extern "C" void* _sbrk(ptrdiff_t incr) {
  if (!g_heap) g_heap = &_end;
  char* lim = g_lim ? g_lim : (char*)(__get_MSP() - 1024);
  if (g_heap + incr > lim - 256 || g_heap + incr > (char*)__get_MSP()) { errno = ENOMEM; return (void*)-1; }
  char* prev = g_heap; g_heap += incr; return prev;
}
uint32_t h5_pilha_max() {                          // bytes de pilha já usados (marca d'água)
  if (!g_lim) return 0;
  const uint32_t* p = (const uint32_t*)g_lim;
  const uintptr_t topo = (uintptr_t)&_estack;
  while ((uintptr_t)p < topo && *p == PINTA) p++;
  return (uint32_t)(topo - (uintptr_t)p);
}
uint32_t h5_pilha_total() { return g_lim ? (uint32_t)((uintptr_t)&_estack - (uintptr_t)g_lim) : 1024u; }

// ------------------------------------------------------------------ console por consulta (USART3 = Serial da NUCLEO → ST-LINK)
static USART_TypeDef* const UCON = USART3;
static void c_put(char ch) {
  if ((UCON->CR1 & (USART_CR1_UE | USART_CR1_TE)) != (USART_CR1_UE | USART_CR1_TE)) return;   // Serial ainda não iniciada
  for (uint32_t n = 0; !(UCON->ISR & USART_ISR_TXE_TXFNF) && n < 400000u; n++) {}
  UCON->TDR = (uint8_t)ch;
}
static void c_txt(const char* s) { while (*s) c_put(*s++); }
static void c_hex(uint32_t v) { c_txt("0x"); for (int i = 7; i >= 0; i--) c_put("0123456789ABCDEF"[(v >> (i * 4)) & 15]); }
static void c_fim() { for (uint32_t n = 0; !(UCON->ISR & USART_ISR_TC) && n < 400000u; n++) {} }

// ------------------------------------------------------------------ ICACHE desligado enquanto o objeto existe
namespace {
struct SemIcache {
  bool liga;
  SemIcache() : liga((ICACHE->CR & ICACHE_CR_EN) != 0) {
    if (!liga) return;
    ICACHE->FCR = ICACHE_FCR_CBSYENDF;               // como o HAL_ICACHE_Disable()
    ICACHE->CR &= ~ICACHE_CR_EN;
    for (uint32_t n = 0; (ICACHE->CR & ICACHE_CR_EN) && n < 1000000u; n++) {}
  }
  ~SemIcache() { if (liga) ICACHE->CR |= ICACHE_CR_EN; }   // fica em bypass até terminar a invalidação automática
};
}

bool h5_flash_le(uint32_t end, void* dst, size_t n) {
  SemIcache sem;
  FLASH->ECCDETR = FLASH_ECCR_ECCD;                   // a ST manda limpar os flags antes de uma leitura nova
  FLASH->ECCCORR = FLASH_ECCR_ECCC;
  uint32_t n0 = g_ecc_n;
  g_ecc_tolera = 1; __DSB();
  uint8_t* d = (uint8_t*)dst;
  uint32_t a = end & ~3u; size_t off = end & 3u;
  while (n) {                                        // só acessos de 32 bits alinhados
    uint32_t w = *(const volatile uint32_t*)a; __DSB();
    size_t k = 4 - off; if (k > n) k = n;
    memcpy(d, (const uint8_t*)&w + off, k);
    d += k; n -= k; a += 4; off = 0;
  }
  __DSB(); __ISB(); __NOP(); __NOP(); __NOP(); __NOP();   // NMI pendente entra aqui, ainda com a tolerância ligada
  g_ecc_tolera = 0;
  return g_ecc_n == n0;
}

void h5_le_uid(uint32_t u[3]) {
  if (!h5_flash_le(UID_BASE, u, 12)) { u[0] ^= 0x5A5A5A5Au; }    // não deve acontecer (o ID vem gravado de fábrica)
}

// ------------------------------------------------------------------ boot
static const char* causa(uint32_t r) {
  if (r & RCC_RSR_IWDGRSTF) return "watchdog (o programa ficou mais de 1 s sem voltar ao la\xC3\xA7o)";
  if (r & RCC_RSR_WWDGRSTF) return "watchdog de janela";
  if (r & RCC_RSR_LPWRRSTF) return "baixo consumo";
  if (r & RCC_RSR_SFTRSTF)  return "por software (ST-LINK depois de gravar, ou rein\xC3\xAD" "cio pedido)";
  if (r & RCC_RSR_BORRSTF)  return "alimenta\xC3\xA7\xC3\xA3o ligada";
  if (r & RCC_RSR_PINRSTF)  return "bot\xC3\xA3o RESET (ou ST-LINK)";
  return "desconhecida";
}

// ------------------------------------------------------------------ tabela de vetores na RAM (IRQ sem tratador, aviso do IWDG)
extern "C" void Default_Handler(void);
extern "C" void h5_irq_orfa(void);
extern "C" void h5_iwdg_aviso(void);
#define N_VET (16 + 131)                             // STM32H563: 16 exceções + 131 IRQs (.isr_vector = 588 bytes)
alignas(1024) static uint32_t g_vet[N_VET];
static void vetores_na_ram() {
  const uint32_t* v = (const uint32_t*)SCB->VTOR;
  uint32_t def = (uint32_t)(uintptr_t)&Default_Handler | 1u;
  uint32_t pm = __get_PRIMASK(); __disable_irq();
  for (int i = 0; i < N_VET; i++) {
    uint32_t x = v[i];
    if (i >= 16 && (x | 1u) == def) x = (uint32_t)(uintptr_t)&h5_irq_orfa | 1u;
    g_vet[i] = x;
  }
  g_vet[16 + IWDG_IRQn] = (uint32_t)(uintptr_t)&h5_iwdg_aviso | 1u;
  __DSB(); SCB->VTOR = (uint32_t)(uintptr_t)g_vet; __DSB(); __ISB();
  __set_PRIMASK(pm);
}

// Aviso antecipado do watchdog: chamar logo depois do IWatchdog.begin(). Com 1 s de watchdog, o aviso sai ~0,75 s depois
// da última recarga, se o programa não recarregar antes.
void h5_watchdog_aviso() {
  if (!(IWDG->SR & IWDG_SR_ONF)) return;              // IWDG ainda não ligado
  uint32_t rlr = IWDG->RLR & 0xFFFu;
  uint32_t ewit = rlr / 4u; if (!ewit) ewit = 1;
  IWDG->KR = 0x5555u;                                // libera a escrita dos registradores do IWDG
  IWDG->EWCR = IWDG_EWCR_EWIE | IWDG_EWCR_EWIC | (ewit & IWDG_EWCR_EWIT);
  for (uint32_t n = 0; (IWDG->SR & IWDG_SR_EWU) && n < 2000000u; n++) {}
  IWDG->KR = 0xAAAAu;                                // recarrega e volta a proteger
  NVIC_SetPriority(IWDG_IRQn, 0); NVIC_ClearPendingIRQ(IWDG_IRQn); NVIC_EnableIRQ(IWDG_IRQn);
}

void h5_prepara() {
  g_rsr = RCC->RSR;
  RCC->RSR |= RCC_RSR_RMVF;                          // limpa para o próximo boot
  RCC->APB3ENR |= RCC_APB3ENR_RTCAPBEN; (void)RCC->APB3ENR;   // acesso aos registradores do TAMP
  PWR->DBPCR |= PWR_DBPCR_DBP; (void)PWR->DBPCR;     // libera a escrita no domínio de backup (o RTC não é usado)
  if (TAMP->BKP24R == FALHA_MAGIC) {
    g_falha = true;
    f_tipo = TAMP->BKP25R & 0xFF; f_etapa = (TAMP->BKP25R >> 8) & 0xFF; f_extra = (TAMP->BKP25R >> 16) & 0x1FF;
    f_pc = TAMP->BKP26R; f_lr = TAMP->BKP27R; f_cfsr = TAMP->BKP28R; f_hfsr = TAMP->BKP29R; f_end = TAMP->BKP30R; f_ecc = TAMP->BKP31R;
    TAMP->BKP24R = 0;
    if (f_tipo >= N_TIPO) f_tipo = 0;
    if (f_tipo == 5 && !(g_rsr & RCC_RSR_IWDGRSTF)) g_falha = false;   // houve aviso, mas o programa se recuperou
    if (f_etapa >= N_ETAPA) f_etapa = 0;
  }
  vetores_na_ram();
  if (g_falha)
    snprintf(g_alerta, sizeof(g_alerta), "Aten\xC3\xA7\xC3\xA3o: a placa reiniciou depois de uma falha (%s na etapa %s, PC=0x%08lX). "
             "Confira a fonte e a carga (podem ter ficado ligadas) e use PARAR/Sair; anote o PC para o suporte.",
             TIPO[f_tipo], ETAPA[f_etapa], (unsigned long)f_pc);
  else if (g_rsr & RCC_RSR_IWDGRSTF)
    snprintf(g_alerta, sizeof(g_alerta), "Aten\xC3\xA7\xC3\xA3o: a placa reiniciou pelo watchdog (o programa ficou mais de 1 s sem voltar ao la\xC3\xA7o). "
             "Confira a fonte e a carga (podem ter ficado ligadas) e use PARAR/Sair.");
}

void h5_anuncia() {
  Serial.print(F("# \xC3\xBAltimo rein\xC3\xAD" "cio: ")); Serial.println(causa(g_rsr));
  Serial.print(F("# pilha: ")); Serial.print(h5_pilha_total() / 1024); Serial.println(F(" KB (limite no MSPLIM; o ldscript do n\xC3\xBA" "cleo deixava 1 KB)"));
  if (g_falha) {
    char t[220];
    snprintf(t, sizeof(t), "# FALHA anterior: %s na etapa \"%s\" PC=0x%08lX LR=0x%08lX CFSR=0x%08lX HFSR=0x%08lX end=0x%08lX ECC=0x%08lX exc=%lu",
             TIPO[f_tipo], ETAPA[f_etapa], (unsigned long)f_pc, (unsigned long)f_lr, (unsigned long)f_cfsr, (unsigned long)f_hfsr,
             (unsigned long)f_end, (unsigned long)f_ecc, (unsigned long)f_extra);
    Serial.println(t);
  }
  Serial.flush();
}

const char* h5_alerta() { return g_alerta; }

void boot_etapa(uint8_t e) {
  if (e >= N_ETAPA) e = N_ETAPA - 1;
  g_etapa = e;
  Serial.print(F("# boot: "));
  Serial.println(e == N_ETAPA - 1 ? "pronto" : ETAPA[e]);
  Serial.flush();                                    // a linha sai inteira antes da etapa seguinte
}

// ------------------------------------------------------------------ tratadores de falha
extern "C" void h5_falha_c(uint32_t* sp, uint32_t exc_return, uint32_t tipo) {
  (void)exc_return;
  if (tipo == 4) {                                    // NMI: no H5 é quase sempre erro duplo de ECC da flash
    uint32_t e = FLASH->ECCDETR;
    if (e & FLASH_ECCR_ECCD) {
      FLASH->ECCDETR = FLASH_ECCR_ECCD;               // limpa (escrevendo 1)
      g_ecc_n++;
      if (g_ecc_tolera) return;                       // leitura protegida (h5_flash_le): o chamador trata o dado como inválido
    }
  }
  uint32_t pc = 0, lr = 0, psr = 0, s = (uint32_t)(uintptr_t)sp;
  if (s >= 0x20000000u && s <= 0x200A0000u - 32u && !(s & 3u)) { lr = sp[5]; pc = sp[6]; psr = sp[7]; }
  uint32_t cfsr = SCB->CFSR, hfsr = SCB->HFSR, ecc = FLASH->ECCDETR, ics = ICACHE->SR;
  uint32_t end = (cfsr & SCB_CFSR_BFARVALID_Msk) ? SCB->BFAR : (cfsr & SCB_CFSR_MMARVALID_Msk) ? SCB->MMFAR : 0;
  if (tipo >= N_TIPO) tipo = 0;
  uint32_t extra = 0;
  if (tipo == 5) extra = psr & 0x1FFu;                 // exceção que estava rodando quando travou (0 = laço principal)
  if (tipo == 6) extra = __get_IPSR() & 0x1FFu;        // exceção sem tratador (IRQ n = extra - 16)
  TAMP->BKP25R = tipo | ((uint32_t)g_etapa << 8) | (extra << 16); TAMP->BKP26R = pc; TAMP->BKP27R = lr; TAMP->BKP28R = cfsr;
  TAMP->BKP29R = hfsr; TAMP->BKP30R = end; TAMP->BKP31R = ecc; TAMP->BKP24R = FALHA_MAGIC;
  c_txt("\r\n!! FALHA "); c_txt(TIPO[tipo]); c_txt(" na etapa \""); c_txt(ETAPA[g_etapa < N_ETAPA ? g_etapa : 0]); c_txt("\"");
  if (tipo == 5) {
    c_txt("\r\n!! o programa ficou ~0,75 s sem recarregar o watchdog; abaixo, onde a CPU estava");
    if (extra) { c_txt(" (dentro da exce\xC3\xA7\xC3\xA3o "); c_hex(extra); c_txt(")"); }
  }
  if (tipo == 6) { c_txt("\r\n!! interrup\xC3\xA7\xC3\xA3o ligada sem tratador: exce\xC3\xA7\xC3\xA3o "); c_hex(extra); c_txt(" = IRQn "); c_hex(extra - 16); }
  c_txt("\r\n!! PC="); c_hex(pc); c_txt(" LR="); c_hex(lr); c_txt(" xPSR="); c_hex(psr);
  if (cfsr & (1u << 20)) { c_txt("\r\n!! ESTOURO DA PILHA (STKOF): limite "); c_hex(__get_MSPLIM()); c_txt(", pilha de "); c_hex(h5_pilha_total()); c_txt(" bytes"); }
  c_txt("\r\n!! CFSR="); c_hex(cfsr); c_txt(" HFSR="); c_hex(hfsr); c_txt(" end="); c_hex(end);
  c_txt(" FLASH_ECCDETR="); c_hex(ecc); c_txt(" ICACHE_SR="); c_hex(ics);
  c_txt("\r\n!! linha do codigo: arm-none-eabi-addr2line -f -C -e .pio/build/nucleo_h563zi/firmware.elf "); c_hex(pc); c_txt(" "); c_hex(lr);
  if (tipo == 5) {                                    // só aviso: se o programa ainda recarregar o watchdog, ele segue
    c_txt("\r\n!! se o programa n\xC3\xA3o voltar ao la\xC3\xA7o, o watchdog reinicia a placa em ~0,25 s\r\n");
    c_fim();
    IWDG->KR = 0x5555u;                               // reconhece o aviso (EWIC) sem recarregar o contador
    IWDG->EWCR = (IWDG->EWCR & (IWDG_EWCR_EWIE | IWDG_EWCR_EWIT)) | IWDG_EWCR_EWIC;
    for (uint32_t n = 0; (IWDG->SR & IWDG_SR_EWU) && n < 2000000u; n++) {}
    IWDG->KR = 0x0000u;                               // volta a proteger (0xAAAA recarregaria e esconderia o travamento)
    if (IWDG->SR & IWDG_SR_EWIF) NVIC_DisableIRQ(IWDG_IRQn);   // não reconheceu: desliga o aviso (sem repetição)
    NVIC_ClearPendingIRQ(IWDG_IRQn);
    return;
  }
  c_txt("\r\n!! depois do boot o watchdog reinicia a placa em ~1 s; durante o boot ela fica parada aqui.\r\n");
  c_fim();
  for (;;) { __NOP(); }
}

// Entrada em assembly: pega a pilha certa (MSP/PSP) e passa para h5_falha_c, que pode voltar (NMI de ECC tolerado).
#define H5_TRAMPOLIM(nome, tipo)                                                          \
  extern "C" __attribute__((naked, used)) void nome(void) {                               \
    __asm volatile("tst lr, #4      \n"                                                   \
                   "ite eq          \n"                                                   \
                   "mrseq r0, msp   \n"                                                   \
                   "mrsne r0, psp   \n"                                                   \
                   "mov r1, lr      \n"                                                   \
                   "movs r2, #" #tipo "\n"                                                \
                   "b h5_falha_c    \n");                                                 \
  }
H5_TRAMPOLIM(HardFault_Handler, 0)
H5_TRAMPOLIM(MemManage_Handler, 1)
H5_TRAMPOLIM(BusFault_Handler, 2)
H5_TRAMPOLIM(UsageFault_Handler, 3)
H5_TRAMPOLIM(NMI_Handler, 4)
H5_TRAMPOLIM(h5_iwdg_aviso, 5)                       // só pela tabela na RAM (IWDG_IRQn)
H5_TRAMPOLIM(h5_irq_orfa, 6)                         // só pela tabela na RAM (entradas que iam para o Default_Handler)

// ------------------------------------------------------------------ links VXI-11 presos (FW2.1.0 → FW2.1.1)
// A fonte DP2031 não libera o link VXI-11 quando a conexão TCP morre sem destroy_link (a placa reiniciou, foi regravada ou
// apertaram o RESET com a bancada conectada): depois de poucos reinícios ela recusa com "create_link: sem recursos" e só
// volta desligando. Guardamos aqui o link aberto de cada instrumento; no próximo Conectar o destroy_link vai primeiro.
#define LINK_MAGIC 0x4C1D0000u                      // BKP16R: magic | máscara dos slots válidos (bits 0–2)
static volatile uint32_t* bkp_link(int k) { return &TAMP->BKP16R + k; }
bool h5_link_le(int slot, uint32_t& ip, uint32_t& lid) {
  if (slot < 0 || slot > 2) return false;
  uint32_t m = *bkp_link(0);
  if ((m & 0xFFFF0000u) != LINK_MAGIC || !(m & (1u << slot))) return false;
  ip = *bkp_link(1 + 2 * slot); lid = *bkp_link(2 + 2 * slot); return true;
}
void h5_link_grava(int slot, uint32_t ip, uint32_t lid) {
  if (slot < 0 || slot > 2) return;
  uint32_t m = *bkp_link(0); if ((m & 0xFFFF0000u) != LINK_MAGIC) m = LINK_MAGIC;
  *bkp_link(1 + 2 * slot) = ip; *bkp_link(2 + 2 * slot) = lid; *bkp_link(0) = m | (1u << slot);
}
void h5_link_apaga(int slot) {
  if (slot < 0 || slot > 2) return;
  uint32_t m = *bkp_link(0); if ((m & 0xFFFF0000u) == LINK_MAGIC) *bkp_link(0) = m & ~(1u << slot);
}

#endif
