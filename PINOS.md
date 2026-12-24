# CaixaFITec FW2.0 (Bancada FITec na NUCLEO-H563ZI) – Arduino Mega 2560 ↔ NUCLEO-H563ZI

> FW2.0: a fiação da caixa é a mesma do FW1.4 (validada na montagem). Novidade: a Ethernet da Nucleo (ver o fim deste arquivo)
> e o comando `IP?` na serial. No Mega o FW2.0 continua só a caixa, igual ao FW1.4.

O mesmo `src/main.cpp` compila para as duas placas. O mapa de pinos e as poucas diferenças de placa
(watchdog, escrita rápida da Q-SW, SS do SPI) ficam em `src/pinos.h`, escolhidos automaticamente pelo compilador.
O protocolo serial é o do FW1.3. O app não precisa de mudança, exceto a busca automática da porta (app R13.28).

> Código gerado com apoio de IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.

## Como usar no PlatformIO

1. No projeto que você já criou, substitua `platformio.ini` e a pasta `src/` (troque o `main.cpp` gerado pelo `main.cpp` + `pinos.h` daqui).
2. Nucleo: `pio run -e nucleo_h563zi -t upload` (ambiente padrão). A gravação copia o firmware para o disco
   que o ST-LINK cria no PC (aparece como uma unidade USB).
3. Voltar para o Mega: `pio run -e megaatmega2560 -t upload`, refazer a fiação da coluna "Mega" e desfazer as mudanças
   da seção "Diferenças elétricas". Pela Arduino IDE: copie `main.cpp` como `CaixaFITec/CaixaFITec.ino`, com o `pinos.h` na mesma pasta.
4. Conferir: monitor serial 115200, `*IDN?` → `FITEC,CAIXA_AUTO,CX-001,FW2.1.1/H563ZI` (no Mega: `FW2.1.1/MEGA2560`).

## Equivalência de pinos

Os rótulos Zio (D2, D9…) estão impressos na Nucleo. Os conectores e pinos seguem o manual UM3115 (CN7 a CN10).
O pino 1 de cada conector fica no topo (lado do ST-LINK). No CN7 e no CN10 os pinos pares ficam na coluna de fora;
no CN8 e no CN9 os ímpares ficam na coluna de fora.

Os conjuntos já montados no chicote passam do Mega para a Nucleo sem refazer solda:

| Conjunto (Mega) | Vai na Nucleo | Como encaixar |
|---|---|---|
| 2×4 D22…D29 (canais A…H, IN1…IN8 do -KF1) | CN9 pinos 1…8 (A0…A3 / D51…D54) | canal A no pino 1 do CN9 (topo, coluna de fora); pares A\|B, C\|D, E\|F, G\|H nas fileiras 1 a 4 |
| 1×6 D7…D2 (POL_I, POL_N, OUT2, OUT1, —, emergência) | CN10 pinos 2…12, coluna de fora (D7…D2) | mesma ordem: D7 no topo, D2 embaixo; o D3 continua vazio |
| 1×2 D10/D9 (PH1 AUX, SW_CMD) | CN7 pinos 16 e 18, coluna de fora (D10, D9) | D10 em cima, D9 embaixo |
| 2×2 D30…D33 (CS dos termopares, se montados) | CN9 pinos 25…28 (D67/D62, D66/D63) | TC1 no pino 25; pares TC1\|TC2 e TC3\|TC4 |

| Sinal | Liga em (caixa) | Mega | Nucleo Zio | Conector | STM32 | Sentido |
|---|---|---|---|---|---|---|
| ESTOP | -SG1 NF2 (o outro lado no 0V_L) | D2 | D2 | CN10-12 | PG14 | entrada, pull-up interno |
| IGN_OUT | -TF1 OUT1 | D4 | D4 | CN10-8 | PE14 | entrada, pull-up interno |
| OUT2 (PALERT no firmware) | -TF1 OUT2 | D5 | D5 | CN10-6 | PE11 | entrada, pull-up interno |
| POL_N | -BA1 saída 3 | D6 | D6 | CN10-4 | PE9 | entrada, pull-up interno |
| POL_I | -BA1 saída 4 | D7 | D7 | CN10-2 | PG12 | entrada, pull-up interno |
| SW_CMD (Q-SW) | resistor → TLP250 pino 2 | D9 | D9 | CN7-18 | PD15 | saída |
| TRIG (PH1 AUX) | 100 Ω → BNC -XG1 | D10 | D10 | CN7-16 | PD14 | saída |
| LED de estado | 470 Ω → LED do painel | D13 | **D8** | CN7-20 | PF3 | saída (o LD1 verde da Nucleo pisca junto) |
| K1 → -QA1 | -KF1 IN1 (canal A) | D22 | A0 | CN9-1 | PA6 | saída, ativa em LOW |
| K2 → -QA2 | -KF1 IN2 (canal B) | D23 | D51 | CN9-2 | PD7 | saída, ativa em LOW |
| K3 → -QA3 | -KF1 IN3 (canal C) | D24 | A1 | CN9-3 | PC0 | saída, ativa em LOW |
| K4 → -QA4 | -KF1 IN4 (canal D) | D25 | D52 | CN9-4 | PD6 | saída, ativa em LOW |
| K5 → -QA5 | -KF1 IN5 (canal E) | D26 | A2 | CN9-5 | PC3 | saída, ativa em LOW |
| K6 → -QA6 | -KF1 IN6 (canal F) | D27 | D53 | CN9-6 | PD5 | saída, ativa em LOW |
| K7 → -QA7 | -KF1 IN7 (canal G) | D28 | A3 | CN9-7 | PB1 | saída, ativa em LOW |
| K8 → -QA8 | -KF1 IN8 (canal H) | D29 | D54 | CN9-8 | PD4 | saída, ativa em LOW |
| CS TC1 | -TF3 módulo 1 CS | D30 | D67 | CN9-25 | PD0 | saída |
| CS TC2 | -TF3 módulo 2 CS | D31 | D62 | CN9-26 | PF7 | saída |
| CS TC3 | -TF3 módulo 3 CS | D32 | D66 | CN9-27 | PD1 | saída |
| CS TC4 | -TF3 módulo 4 CS | D33 | D63 | CN9-28 | PF9 | saída |
| SCK | -TF3 CLK (em cadeia) | D52 | D13 | CN7-10 | PA5 | saída (SPI1) |
| MISO | -TF3 DO (em cadeia) | D50 | D12 | CN7-12 | PG9 | entrada (SPI1) |
| MOSI | sem ligação | D51 | D11 | CN7-14 | PB5 | (SPI1) |
| SDA (expansão ADS1115) | só com `USE_ADS1115 = 1` | D20 | D14 | CN7-4 | PB9 | I2C1 |
| SCL (expansão ADS1115) | só com `USE_ADS1115 = 1` | D21 | D15 | CN7-2 | PB8 | I2C1 |
| Serial com o PC | -KF2 (isolador USB) | USB-B | USB-C **CN1** (ST-LINK) | — | USART3 PD8/PD9 | VCP "STLink Virtual COM Port" |
| 12 V (+12V_F, Wago W1) | alimentação | Vin | VIN | CN8-15 | — | **JP2 em [3-4]** |
| 0V_L | GND (ponto único -XD2:4) | GND | GND | CN8-11 / CN8-13 | — | |
| 5 V | -KF1 VCC (lógica) e -TF3 VIN | 5V | 5V | CN8-9 | — | saída da Nucleo |
| 3,3 V | -TF1 e -BA1 VCC (ver item 3) | — | 3V3 | CN8-7 | — | saída da Nucleo |

O CN9-15 (PE9 de novo, já usado no D6) fica livre de propósito. O D3 (PE13) continua de reserva, como no Mega.
Os fios avulsos (5V e GND da lógica do -KF1, alimentação, LED, SCK/MISO) vão um a um nos pinos da tabela.

## Diferenças elétricas (3,3 V na Nucleo × 5 V no Mega) – resolver antes de ligar na caixa

1. **SW_CMD → TLP250 (Q-SW).** Com 330 Ω e 3,3 V, o LED do TLP250 recebe ≈ 4,5 mA. O limiar garantido do TLP250 é 5 mA e a
   faixa recomendada é 7 a 10 mA: a Q-SW pode não fechar ou chavear devagar (pulsos de 10 µs do BT_19). Escolher uma opção:
   - soldar um **segundo 330 Ω em paralelo** com o que já está na placa (fica ≈ 165 Ω): ≈ 8 mA no típico e ≈ 6,7 mA no pior caso,
     acima do limiar garantido de 5 mA. Três em paralelo (110 Ω) passariam de 10 mA, acima da faixa recomendada.
     **Ao voltar para o Mega, tirar o resistor extra**: com 165 Ω em 5 V a corrente chega a ≈ 19 mA, colada no máximo absoluto
     de 20 mA do LED do TLP250;
   - ou um buffer 74AHCT1G125 alimentado em 5 V entre o pino e o 330 Ω (serve às duas placas sem trocar resistor), com 10 kΩ
     para o GND na entrada do buffer, para a Q-SW ficar aberta enquanto a placa liga.
2. **Relés (-KF1, ativo em LOW, lógica em 5 V).** Em HIGH a Nucleo dá 3,3 V. Na maioria dos módulos isso solta o relé (LED do opto e
   LED indicador em série, ≈ 3 V), mas confira: com o firmware rodando e `REL 0`, nenhum LED do -KF1 pode acender, nem fraco.
   Se acender: buffer 74AHCT541 em 5 V com 10 kΩ para o 3V3 em cada entrada (solto na partida = relé solto).
3. **-TF1 e -BA1 (optos das entradas).** Alimentar o lado de saída pelo **3V3 da Nucleo (CN8-7)** em vez do 5 V, para as entradas
   nunca passarem de 3,3 V (a ST avisa que os pinos do Zio não são 5 V tolerantes). No Mega volta para o 5 V.
4. **Termopares (MAX31855, Adafruit 269).** O VIN pode continuar em 5 V: a placa tem regulador de 3,3 V e aceita CLK/CS em 3,3 V; o DO já sai em 3,3 V.
5. **TRIG.** O pulso passa a ter 3,3 V (antes 5 V). O Aux In do MSO22 com nível de 1,5 V continua disparando: confirmar com
   "Testar disparo AUX" (aba Teste da jiga).
6. **LED de estado.** Com 470 Ω em 3,3 V fica mais fraco (≈ 2,5 mA); trocar por 220 Ω se precisar.
7. **Alimentação.** 12 V no VIN (CN8-15) com o JP2 em [3-4]. Entre 9 e 12 V a Nucleo fornece no máximo 250 mA ao todo: somar o
   consumo dela com o 5 V da lógica do -KF1 e dos 4 MAX31855.
8. **Serial.** Abrir a porta não reinicia a Nucleo (o Mega reiniciava). O app funciona igual: espera 2,2 s, pergunta `*IDN?` e manda `SAFE`.
   A placa fica no estado seguro sozinha se ficar 2 s sem comando.

## O que mudou no código (FW1.3 → FW1.4)

| Ponto | Mega (igual ao FW1.3) | Nucleo |
|---|---|---|
| Watchdog de 1 s | `avr/wdt.h` (`wdt_enable(WDTO_1S)`) | `IWatchdog.begin(1000000)` (IWDG) |
| Pulso rápido da Q-SW | `PORTH` bit PH6 (D9) | registrador `BSRR` da porta do `PIN_SW` (porta e máscara tiradas do próprio pino) |
| SPI | D50/D52 fixos + SS D53 como saída | SPI1 padrão do núcleo (D11/D12/D13) |
| LED | D13 | D8 externo + LD1 verde |
| `*IDN?` | `FW1.4/MEGA2560` | `FW1.4/H563ZI` |

O protocolo, os intertravamentos (K3+K4, K1+K6, K1+K5), o tempo de 2 s sem comando, a trava da emergência e os pulsos
(`PULSE`, `TRIG`) são os mesmos. Pulsos menores que 16 ms continuam com as interrupções desligadas; na Nucleo,
o `delayMicroseconds` usa o contador de ciclos (250 MHz), então a duração fica mais precisa que no Mega.

## Antes do primeiro ensaio

Primeiro sem a placa e com a fonte e a carga desligadas:

1. Grave o firmware, confira o `*IDN?` e o `STAT?` com a emergência destravada (`ESTOP=0`).
2. Faça os testes elétricos dos itens 1 e 2: medir o LED do TLP250 com `SW 1` e conferir os LEDs do -KF1 com `REL 0`.
3. Rode os roteiros 1 e 2 da aba Teste da jiga (relés um a um, Q-SW, entradas, watchdog).
4. Depois rode o "Testar disparo AUX".


## Ethernet (FW2.0)

O conector RJ45 da Nucleo usa o PHY LAN8742 em RMII. Os pinos ficam fixos na placa e não cruzam com os da caixa:

| Sinal RMII | Pino | Ponte na Nucleo |
|---|---|---|
| REF_CLK | PA1 | SB58 |
| MDIO | PA2 | SB69 |
| MDC | PC1 | SB62 |
| CRS_DV | PA7 | SB38 |
| RXD0 / RXD1 | PC4 / PC5 | SB42 / SB36 |
| TX_EN | PG11 | SB34 |
| TXD0 | PG13 | SB37 |
| TXD1 | PB15 | **JP6 ON** (o manual UM3115 pede JP6 fechado para usar a Ethernet) |

Endereço por DHCP. A placa escreve o IP no console (`# IP …`) e responde ao comando `IP?`. O nome enviado ao DHCP é
`bancada-fitec`, e o MAC começa com `02:46:`.
