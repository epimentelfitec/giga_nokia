# Bancada FITec na NUCLEO-H563ZI – FW2.1.1, etapa 1 + roteiros da jiga (etapa 3)

A NUCLEO-H563ZI passa a fazer o papel do PC: ela serve a página da bancada pela porta Ethernet. A página é a mesma do app
web Python. A placa fala com a fonte DP2031 e a carga DL3031 pela rede (VXI-11, o mesmo `TCPIP0::<IP>::inst0::INSTR` do
NI-VISA). Também comanda a caixa nos próprios pinos (relés, Q-SW, TRIG, termopares, entradas e emergência), roda os ensaios e
gera o CSV e o relatório. Qualquer PC da rede interna abre `http://<IP da placa>/`.

> Código gerado com apoio de IA (Claude). **Revisão de par obrigatória antes do uso**, vincular ao item do Jira e versionar no
> repositório (requisito → tarefa → entrega). **Ligar a placa na rede interna só com o aval da Segurança da Informação**
> (ver "Segurança").

## Etapas do porte

| Etapa | O que entra | Situação |
|---|---|---|
| **1 (este pacote)** | Rede com DHCP, IP no console e no nmap · página igual à do app (R13.29) · conectar fonte e carga pela LAN · ensaios AUTO, MANUAL/registro e EXT · ARB passo a passo · BT_00 completo (direto e pela jiga) e CAL_00 com autoajuste · **todos os critérios da `metricas()`** (BT_04, BT_05/06, VSYS/eficiência, BT_11, BT_17, interrupções, temperaturas, sem placa) · CSV igual ao do Python · relatório · sequência com pausas · painel manual da jiga · histórico · diagnóstico SCPI · simulação | pronto para compilar e testar na bancada |
| 2 | **Osciloscópio MSO22 (capturas nos ensaios, BT_00 com osciloscópio, teste do AUX): pronto no FW2.1.0** · Arb da fonte (gravar o perfil e disparar por `*TRG`) · relatório .docx com o modelo FITec · arquivos guardados na flash | osciloscópio pronto; o resto a fazer |
| 3 | Roteiros guiados da aba Teste da jiga (1, 2 e 3) e a calibração da jiga (CALJ) feita na placa | **pronto no FW2.0.3** (ver "Teste da jiga") |

## Teste da jiga (FW2.0.3)

A aba é a mesma do app R13.29 e funciona igual: painel manual (relés, Q-SW, fonte, carga, CH3, pontes, emergência, TRIG)
e os três roteiros guiados, com o plano mostrado antes de iniciar, as perguntas ao operador com OK / Falhou / Pular, os
passos de multímetro com o valor digitado e conferido contra a faixa, a parada por curto, o Parar, o cancelamento na
preparação e, no roteiro 3, a calibração automática da queda (R total, divisão entrada/saída, uso automático nos ensaios).
A calibração fica na flash da placa, junto com a configuração.

- **Para os relés mexerem de verdade:** clicar Conectar **com "Simulação" desmarcada** (fonte e carga na rede, "Usar" na
  caixa). Como no app do PC, com "Simulação" marcada a caixa também é simulada e os relés não mexem. A caixa precisa do
  5 V da placa (se faltar, os relés não acionam, mesmo com a página mostrando "acionado").
- **Pinos:** os da imagem do chicote / PINOS.md (canais A–H no CN9 pinos 1–8, CS dos termopares no CN9 25–28, D7…D2 no
  CN10, D10/D9/D8 no CN7, SPI no D13/D12). Não mudaram no FW2.0.x.
- **Diferenças do app do PC:**
  - textos "O que é feito" que falavam do Arduino agora falam da NUCLEO: comunicação com a caixa, relés um a um
    (CN9-1…8 da NUCLEO, antigos D22…D29 do Mega), intertravamentos, watchdog e IGN_OUT;
  - passo do watchdog (roteiro 2): a bancada para de renovar o "sinal de vida" da caixa por 3 s (no PC, o app parava de
    mandar STAT? pela USB). O firmware tem que soltar tudo em 2 s, igual;
  - relatório do roteiro em HTML (Imprimir / salvar em PDF), com as mesmas seções do Word do app do PC, e o CSV igual.
    Só o do último roteiro fica na memória da placa: baixe pelos botões Relatório e CSV ou pela lista `/dl/`.
- Enquanto o roteiro roda, a página recusa o painel manual, ensaios, sequência, Conectar e Desconectar (mesmas mensagens
  do app do PC). "Sair" e Esc param o roteiro.

## O que muda em relação ao app do PC

- **Arquivos.** O CSV e o relatório ficam na memória da placa. As leituras ficam até o próximo ensaio, e tudo se perde ao
  desligar. No fim de cada ensaio o navegador **baixa os dois sozinho** (caixa "baixar no fim", ao lado do 📁 Pasta). O
  navegador pode pedir uma vez para permitir vários downloads. Os botões "📄 Relatório" e "CSV" abrem os arquivos, e
  "📁 Pasta" lista o que ainda está na placa.
- **Relatório.** Sai em HTML com as mesmas seções do Word do app: identificação, montagem, métricas, critérios, gráficos,
  valores por degrau, ressalva e observações. Abre no navegador e tem o botão "Imprimir / salvar em PDF". O Word também
  abre o arquivo. O .docx com o modelo FITec fica para a etapa 2.
- **Memória.** Até 6000 leituras por ensaio na memória (≈ 5 min a 20 leituras/s; com os instrumentos reais, que respondem mais devagar, cabe mais tempo). Em ensaio mais longo, a placa guarda 1 a
  cada 2, depois 1 a cada 4, e assim por diante, mas sempre guarda o início de cada degrau. As **métricas e os critérios
  usam todas as leituras**. O relatório avisa quando o CSV foi reduzido.
- **Data e hora.** A placa não tem relógio acertado: a página manda a hora do PC em cada pedido.
- **Configuração.** Os endereços, o operador e o autoajuste dos cabos (CAL_00) ficam gravados na flash da placa, no último
  setor de 8 KB, e sobrevivem ao desligar. O histórico das placas fica só na memória, até desligar; baixe o
  `historico_placas.csv` em 📁 Pasta.
- **Sair.** Desliga a fonte, a carga e a caixa e desconecta. A placa continua na rede: recarregue a página para voltar.
- **Caixa.** É a própria placa: marque "Usar" na caixa (a porta aparece como LOCAL). Sem "Usar", a bancada roda sem a caixa,
  com a fonte direto na carga, como o CAL_00 pede. Na **simulação** a caixa de verdade não é comandada.
- **Fora do Python, e também corrigido no app R13.29:** na pausa da sequência dá para marcar e desmarcar "Pontes no -XD6"
  na aba Teste da jiga. Antes o painel recusava e a pausa "NÃO PODE RODAR ASSIM" ficava sem saída.

## Ligações

- **Caixa:** os mesmos pinos do FW1.4, validados na montagem (ver `PINOS.md`), incluindo os 2 × 330 Ω em paralelo no
  TLP250.
- **Ethernet:** conector RJ45 da Nucleo (PHY LAN8742, RMII). Os pinos do RMII (PA1, PA2, PA7, PB15, PC1, PC4, PC5, PG11,
  PG13) não cruzam com os da caixa. O jumper **JP6 precisa estar fechado (ON)**: o manual UM3115 pede isso para a Ethernet, porque o TXD1 do RMII passa pelo PB15.
- **Alimentação:** 12 V no VIN com o **JP2 em [3-4]**, como no FW1.4. O USB do ST-LINK (CN1) serve para gravar e para o
  console.
- **Instrumentos na rede:** a fonte DP2031 e a carga DL3031 **precisam estar na LAN**. A carga precisa da licença LAN-DL3.
  Pela USB não dá. Use DHCP nos instrumentos (Utility → I/O → LAN) e anote os IPs. O osciloscópio MSO22 também vai pela
  LAN (FW2.1.0: captura nos ensaios; ver "Osciloscópio MSO22").

## Compilar e gravar (PlatformIO)

1. Copie a pasta do projeto (`platformio.ini`, `src/`, `ferramentas/`) para o seu projeto PlatformIO.
2. `pio run -e nucleo_h563zi -t upload` (ambiente padrão). A biblioteca **STM32duino LwIP** é baixada sozinha (`lib_deps`).
   O `lwipopts.h` do projeto (`src/rede/`) é o que vale.
3. Se o app Python mudar (ensaios, textos, critérios ou página), gere as tabelas de novo:
   `python ferramentas/gerar_tabelas.py <pasta_do_app_python> .`
4. Para voltar para o Mega: `pio run -e megaatmega2560 -t upload` grava só a caixa, como no FW1.4.

O FW2.0.5 foi compilado e ligado (link) aqui com o núcleo **STM32duino 3.1.0** (o que o PlatformIO usa hoje:
framework-arduinoststm32 4.30100) e a **STM32duino LwIP 2.2.1**, com as mesmas opções do `platform.txt` do núcleo: sem erros
nem avisos nos nossos arquivos. Flash usada ≈ 778 KB de 2 MB; RAM estática ≈ 530 KB de 640 KB (sobram ≈ 110 KB para pilha e
`malloc`; a maior pilha de uma função é ≈ 6 KB). Ainda falta rodar na placa: me mande o console se algo der errado.

## Pilha de 32 KB (FW2.0.4+)

O startup da ST para o STM32H563 põe o limite da pilha (registrador MSPLIM do Cortex-M33) em 1 KB abaixo do fim da RAM,
porque o ldscript do núcleo STM32duino reserva só 1 KB. Qualquer função com mais de 1 KB de variáveis locais estoura esse
limite: UsageFault "STKOF" → HardFault (`CFSR=0x00100000` no console). O `seq_tick`, chamado em toda volta do laço,
reserva 2 KB, então a placa caía na primeira volta – era o "travamento" depois de `[LOOP] 3` no FW2.0 e a falha do FW2.0.3
sem o `custom.ld`. Medido num emulador com o firmware do zip `Giga Nokia`: a pilha desce 2,4 KB na primeira volta.

O FW2.0.4 resolve no próprio firmware (`src/h5_sistema.cpp`), sem depender do ldscript: antes do `setup()` o limite passa
a 32 KB, o `malloc` (`_sbrk`) para antes da pilha e a pilha livre é pintada para medir o máximo usado. O console mostra
`# pilha: 32 KB` no boot e o quadro "Bancada" da página mostra "pilha máx. X de 32 KB". Pela análise do grafo de chamadas,
o caminho mais fundo (ensaio + página respondendo no meio) fica em torno de 14 KB. Se aparecer
`!! ESTOURO DA PILHA (STKOF)` no console, me mande as linhas.

### E o `custom.ld`?

Com o FW2.0.4 ou mais novo ele não é mais necessário: pode tirar a linha `board_build.ldscript = custom.ld` do `platformio.ini`.
Se preferir manter, também funciona: o firmware só aumenta a pilha, nunca diminui um limite maior que o ldscript já
tenha dado. O `platformio.ini` do pacote deixa essa linha comentada.

## Rede: a placa não pega IP (FW2.0.4 e FW2.0.5)

O FW2.0.4 refaz o pedido de DHCP a cada 6 s enquanto nenhum servidor responde (a LwIP, sozinha, espaça as tentativas até
60 s). O FW2.0.5 também pede ao servidor que responda por broadcast enquanto a placa não tem IP (bit B das flags, RFC 2131)
e, a cada 10 s sem IP, escreve três linhas no console:

```
# rede: pedindo IP (DHCP) há 20 s · <dica>
#   cabo 100 Mbit/s full-duplex · enviados 11 (saíram no cabo 11, colisões 0) · recebidos 328 (unicast para a placa 0, erro de CRC 0)
#   DHCP: respostas para a placa 0, para outros aparelhos 0 · pedidos de outros aparelhos vistos 3
```

- **recebidos 0**: nada chega à placa (cabo, porta do switch, LEDs do RJ45).
- **half-duplex, "switch sem autonegociação", colisões > 0 ou "saíram no cabo" menor que "enviados"**: os pedidos não
  saem direito no cabo. Deixar a porta do switch em autonegociação.
- **respostas para outros aparelhos > 0 e para a placa 0**: o servidor DHCP funciona nesta rede, mas não atende o MAC da
  placa (cadastro/liberação de MAC na TI).
- **tudo 0 em DHCP e pedidos de outros aparelhos > 0**: a placa está no mesmo segmento dos outros aparelhos, mas o
  servidor não responde a ela. Confirmar com o Wireshark num PC ligado ao mesmo switch, filtro
  `eth.addr == 02:46:ca:b5:aa:3d || udp.port == 67`: aparece o DHCP Discover da placa? Ele vem marcado com erro de
  checksum? Aparece algum Offer?
- **respostas para a placa > 0** e ainda sem IP: o servidor respondeu e o endereço não foi aceito – mandar as linhas.

Quando o IP chega, aparece `# rede: IP recebido em N s depois do cabo ligado`. O mesmo texto vai para o quadro da placa
na página. Não há IP fixo de reserva, para não ocupar endereço na rede da empresa sem combinar com a TI/SI.

## Osciloscópio MSO22 (FW2.1.0, etapa 2)

Até o FW2.0.9 a placa só conectava no MSO22 e lia o `*IDN?`: o 3º gráfico da aba Ensaios ficava em "aguardando o ensaio".
O FW2.1.0 porta a classe `Osc` e a captura do app Python R13.29:

- **Ensaios AUTO, ARB (passo a passo), EXT e de registro:** com "Usar" marcado no osciloscópio + Conectar e "Capturar no
  osciloscópio" marcado, a placa configura o MSO22 (CH1 = VIN, CH2 = VSYS, 20 MHz, alta resolução), arma uma captura única e
  lê CH1 e CH2 no fim. Disparo como no Python: AUX pelo TRIG -XG1 da caixa (o pulso sai junto com o 1º corte, queda ou
  inversão), senão CH1 descendo a 80 % de V0; perfil sem queda rápida → registro do ensaio inteiro (janela do tamanho do
  ensaio). Critérios do `osc_metricas`: VIN mín/máx, VSYS mínima com média móvel de 20 µs, tempo abaixo do mínimo e até
  recuperar (OK/NOK nos ensaios de classe A).
- **BT_00:** comunicação, CH1 × fonte e CH2 × carga a 12 V e a 24 V (tolerância 2 % + 50 mV), degrau 0 → 4 A com o CH2 em AC
  (disparo AUX pelo -XG1 com a caixa; se não disparar, repete pela queda do CH2), atraso, degrau em mV e mΩ e borda 10–90 %.
- **Aba Teste da jiga → "Testar disparo AUX":** arma no Aux In, manda o TRIG 3 vezes e confere (antes, espera sem pulso).
  O resultado vale para os ensaios seguintes (AUX reprovado → disparo pelo CH1/CH2), como o `AUX_OK` do Python.
- **Página:** barra roxa do osciloscópio, o 3º gráfico com CH1 e CH2 (até 2000 pontos por canal) e os critérios do
  osciloscópio no resultado ("Resultado do osciloscópio (separado)": não muda o resultado do ensaio).
- **Arquivos:** `<ensaio>_osc.csv` (t_s;ch1_vin;ch2_vsys, até 5000 pontos) em `/dl/`, figura no relatório e coluna
  "osciloscopio" no histórico e na sequência.

Diferenças em relação ao Python, por causa da memória da placa (640 KB de RAM):
- a captura inteira (até 200 mil pontos por canal) **não é guardada**: CH1 e CH2 chegam em pedaços de 3,5 KB pela rede, as
  métricas usam todos os pontos e só 5000 pontos por canal ficam para o gráfico, o CSV e o relatório;
- só **a última captura** fica na memória: o `_osc.csv` e a figura de um ensaio anterior somem quando roda outro ensaio
  (os critérios ficam no resultado);
- no BT_00, as médias por janela (degrau, atraso, borda 10–90 %) saem desses 5000 pontos (passo de 10–40 µs);
- a cópia da tela do osciloscópio (`_osc.png`) não é feita (o PNG não cabe na RAM): fica só no app do PC.

Na simulação, o osciloscópio simulado dispara no histórico da bancada simulada (como o `SimOsc` do Python). Teste no PC com o
MSO22 falso por VXI-11 (curva binária de 20 mil pontos, ou `VXI_REC=200000`): `testes/teste_osc.py real BT_00 BT_07`.

## Fonte/carga "não conectado" no meio do uso (FW2.0.6)

Sintoma: a fonte responde ao ping, a página funciona, mas o roteiro (ou o ensaio) falha com
`erro: Fonte DP2031: não conectado`. Causa: a conexão VXI-11 com o instrumento caiu depois do Conectar e o firmware
não reabria. O caso mais provável era o cabo de rede cair e voltar (ou o PHY renegociar): ao cair, a placa parava o DHCP,
apagava o IP e a LwIP encerrava todas as conexões TCP. O navegador reconecta sozinho, por isso a página voltava, mas a
fonte e a carga ficavam mortas até um novo Conectar.

O FW2.0.6 corrige as duas pontas:
- **o IP fica guardado quando o cabo cai**; com o cabo de volta, a placa confirma o mesmo IP com o servidor DHCP. As
  conexões abertas continuam valendo;
- **se a conexão com a fonte ou a carga cair por qualquer motivo, o próximo comando reabre o link sozinho** (o estado da
  saída fica no próprio instrumento). O console mostra
  `# instrumento: Fonte DP2031: <motivo> — reabrindo…` e `reaberto`. O quadro "Bancada" passa a mostrar
  "conexão reaberta N× (última: motivo)". Se o instrumento não responder, a placa espera 5 s antes de tentar de novo;
- as conexões com os instrumentos têm prioridade máxima na LwIP (nunca são derrubadas para abrir vaga a uma conexão da
  página).

Teste no PC: `testes/teste_queda.py` (derruba as conexões do `vxi11_falso.py` com RST e confere a reconexão).

### A fonte continua dando "sem recursos" (FW2.1.1)

Com o FW2.1.0 a fonte voltou a recusar. A DP2031 não libera o link VXI-11 quando a conexão TCP morre (ela só libera com o
`destroy_link`), então o truque da porta fixa do FW2.0.9 não bastava: cada RESET, gravação ou queda pelo watchdog com a
bancada conectada deixava mais um link preso, e com poucas vagas o Conectar logo falhava. O app Python não passava por
isso porque o PC não reinicia no meio da sessão e o PyVISA fecha o link ao sair.

O FW2.1.1 guarda o número do link aberto de cada instrumento nos registradores de backup do STM32 (BKP16–22, que
sobrevivem ao RESET e à gravação) e, no próximo Conectar, manda primeiro o `destroy_link` desse link antigo. O console
mostra `# instrumento: Fonte DP2031: link VXI-11 N aberto` e, depois de um reinício,
`… link VXI-11 N preso de antes (reinício da placa) liberado`. Limites: os links presos antes do FW2.1.1 só saem
desligando e ligando a fonte (uma vez); e desligar a NUCLEO apaga os registradores de backup – antes de desligar,
clique Desconectar.

Teste no PC: `testes/teste_reinicio.py` (fonte falsa que só libera com `destroy_link` e tem 2 vagas; o programa do PC é
morto 5 vezes com a bancada conectada; sem a correção, o 3º Conectar já dá "sem recursos").

### Link "caindo" sem ninguém mexer no cabo (FW2.0.7)

O teste do link (a cada 100 ms) tratava qualquer erro de leitura do PHY pela MDIO como cabo desligado. Um único erro de
leitura bastava para o firmware derrubar a interface, apagar o IP e encerrar as conexões com a fonte e a carga. O
FW2.0.7 ignora (e conta) os erros de leitura e só considera o cabo desligado depois de duas leituras seguidas sem link.
Quando o link cai de verdade, o console mostra `# rede: o link caiu N× desde o boot (t = … s; leituras do PHY com erro,
ignoradas: …)`, e o quadro da placa na aba Bancada mostra o mesmo contador. Se ele subir sem ninguém mexer no cabo, veja
se coincide com o acionamento dos relés (interferência no cabo de rede ou na NUCLEO): cabo blindado, afastar o cabo de
rede da fiação da caixa, conferir o aterramento.

## Poucas leituras por segundo e gráficos em "rampas" (FW2.0.8)

No BT_00 do FW2.0.5 a "Comunicação" deu 0,7 leitura/s (o mínimo é 2/s). Com tão poucos pontos, os degraus de tensão e
corrente apareciam como rampas e triângulos e o medido parecia atrasado em relação ao planejado. Causa: cada chamada
VXI-11 saía em dois segmentos TCP (cabeçalho e argumentos). Pelo algoritmo de Nagle, ativo por padrão na LwIP, o segundo
segmento esperava o ACK do primeiro, e o instrumento só confirmava com atraso (ACK atrasado) porque ainda esperava o
resto do pedido. Eram uns 200 ms perdidos por chamada, e cada leitura faz 4 a 6 chamadas (fonte e carga). No PC isso não
aparecia porque o teste usa sockets com `TCP_NODELAY`.

O FW2.0.8 manda o pedido inteiro num segmento, desliga o Nagle nas conexões com os instrumentos e confirma na hora o que
recebe deles. Conferir no BT_00: "Comunicação" deve passar de 2 leituras/s.

## "create_link: sem recursos" ao conectar (FW2.0.9)

A fonte (e a carga) aceitam poucas conexões VXI-11 ao mesmo tempo. Cada vez que a placa reinicia com a bancada conectada
(gravação, RESET, watchdog), o instrumento fica com a conexão antiga e o link dela presos, porque a placa não teve como
fechar. Depois de algumas gravações as vagas acabam e o Conectar falha com `create_link: sem recursos`.

**Para sair disso agora: desligar e ligar a fonte (e a carga, se ela der o mesmo erro).** Confira também se nenhum outro
programa (o app Python no PC, o navegador na página do instrumento) está conectado nele.

O FW2.0.9 evita que aconteça de novo: o canal VXI-11 de cada instrumento sai sempre da mesma porta local da placa
(fonte 50110, carga 50111, osciloscópio 50112). Depois de um reinício, o pedido de conexão novo chega pela mesma porta da
conexão presa. O instrumento responde a essa conexão antiga, a placa (LwIP) responde com RST e o instrumento libera o
link. Isso só funciona com o mesmo IP da placa (o DHCP costuma manter) e para os links presos a partir do FW2.0.9; os
anteriores só saem desligando o instrumento. Quando a porta fixa não serve, a placa usa uma porta qualquer, como antes.
A mensagem de erro agora diz quando faltam vagas.

Teste no PC: `testes/teste_vagas.py` (o `vxi11_falso.py` agora aceita só 4 links por instrumento).

### Mudanças de rede do usuário incorporadas

O FW2.0.6 parte do `src/rede` enviado pelo usuário em 23/12: pinos RMII em `GPIO_SPEED_FREQ_VERY_HIGH` com a célula de
compensação de I/O (com `LOW`, os quadros enviados chegavam corrompidos ao switch e o DHCP nunca respondia – era essa a
causa do "não pega IP"), checksums em software, flag de broadcast alternada no DHCP, autoteste RMII em loopback no boot e
anéis de DMA reiniciados quando o cabo cai.

## Console no boot (FW2.0.2+)

Um boot normal, no `pio device monitor` (115200):

```
# Bancada FITec – NUCLEO-H563ZI – FW2.0.5 etapa 1 (porta 80, IP por DHCP)
# último reinício: por software (ST-LINK depois de gravar, ou reinício pedido)
# pilha: 32 KB (limite no MSPLIM; o ldscript do núcleo deixava 1 KB)
# boot: configuração salva
# configuração: padrões (nada salvo)
# boot: Ethernet
# rede: cabo ligado, pedindo IP (DHCP) · MAC 02:46:… · nome bancada-fitec
# boot: servidor da página
# boot: pronto
# IP 10.19.0.80 · http://10.19.0.80/ · MAC 02:46:… · nome bancada-fitec
```

- **FW2.0 travava depois da 1ª linha** (parava em `…(porta 80, I`): o MAC vem do ID único do chip, e no STM32H5 ler a área
  RO/OTP (ID único em `0x08FFF800`) com o ICACHE ligado dá HardFault. O núcleo STM32duino liga o ICACHE no boot. Nota da
  ST: "How to avoid a HardFault when ICACHE is enabled on the STM32H5 series". Desde o FW2.0.1 o ID é lido com o ICACHE desligado por
  alguns microssegundos (`src/h5_sistema.cpp`). O setor da configuração é lido do mesmo jeito, tolerando erro de ECC.
- **Se aparecer `!! FALHA …`:** a placa caiu numa exceção (HardFault, BusFault, NMI…). As linhas mostram a etapa do boot, o
  PC, o LR e os registradores de falha. Para achar a linha do código:
  `arm-none-eabi-addr2line -f -C -e .pio/build/nucleo_h563zi/firmware.elf <PC> <LR>` (o `arm-none-eabi-addr2line` está em
  `~/.platformio/packages/toolchain-gccarmnoneeabi/bin/`). Durante o boot a placa fica parada nessa mensagem. Depois do boot
  o watchdog reinicia a placa em ≈ 1 s. No boot seguinte o console mostra `# FALHA anterior: …` e a página mostra um aviso.
- **Travamento sem falha (FW2.0.2):** se o laço ficar ~0,75 s sem recarregar o watchdog, o aviso antecipado do IWDG
  escreve `!! FALHA TRAVOU (watchdog) …` com o PC e o LR de onde a CPU está parada (e a exceção, se estava dentro de uma
  interrupção). Se o programa voltar ao laço a tempo, ele segue normalmente; senão o watchdog reinicia a placa ~0,25 s depois.
- **Interrupção sem tratador (FW2.0.2):** a tabela de vetores vai para a RAM e as IRQs que iam para o `Default_Handler`
  (laço infinito mudo) escrevem `!! FALHA IRQ sem tratador … IRQn …`.
- **Reinício pelo watchdog** (o programa ficou mais de 1 s sem voltar ao laço) também aparece no console e na página.
  Depois de qualquer reinício no meio de um ensaio, **confira a fonte e a carga**: elas podem ter ficado ligadas. Conecte e
  use PARAR ou Sair.
- `# rede: ETH não iniciou: sem o clock de 50 MHz…` ou `PHY LAN8742 sem resposta…`: conferir o JP6 e as pontes SB do RMII
  (ver PINOS.md). A caixa continua funcionando pela serial.

## Achar o IP da placa

- **Console (115200):** `pio device monitor` (ou qualquer terminal na porta do ST-LINK). Ao receber o endereço, a placa
  escreve uma linha como `# IP 10.19.0.80 · http://10.19.0.80/ · MAC 02:46:… · nome bancada-fitec`. Ela escreve de novo
  sempre que o cabo ou o DHCP mudam.
- **Comando `IP?`** no console: responde a mesma linha.
- **nmap:** `nmap -p 80 --open 10.19.0.0/24` mostra os IPs com a porta 80 aberta. A placa usa um MAC que começa com
  `02:46:` (localmente administrado, fixo para cada placa), e o `nmap -sn` como administrador mostra o MAC.
- **Servidor DHCP / roteador:** o nome enviado é `bancada-fitec`. Se a TI registrar o nome no DNS, `http://bancada-fitec/`
  também abre.
- As linhas que começam com `#` são avisos da placa. O app Python R13.29 já ignora essas linhas se alguém usar a caixa pela
  serial. Use a página da placa **ou** o app do PC, não os dois juntos.

## Segurança

- **Sem senha por enquanto** (decisão do usuário): qualquer pessoa que abrir o IP opera a bancada. Por isso:
  - **Peça o aval da Segurança da Informação antes de ligar a placa na rede da empresa.** De preferência, use uma VLAN ou um
    switch só da bancada. Não exponha a placa fora da rede interna.
  - A página só aceita comandos com o cabeçalho `X-Bancada: 1`, que outro site não consegue mandar. O cabeçalho `Host`
    precisa ser o IP da placa ou `bancada-fitec`, o que protege contra DNS rebinding.
  - Se a página ficar 15 s sem responder durante um ensaio, a placa PARA e desliga as saídas (como no app do PC). Os
    intertravamentos da caixa (relés a seco, K3+K4, K1+K6, K1+K5, emergência, watchdog de 1 s e estado seguro sem
    comando por 2 s) continuam no firmware.
  - O tráfego é HTTP sem criptografia. Não há dados pessoais nem segredos, mas os relatórios são "Restrito".
- Suspeita de uso indevido ou de exposição: reporte à Segurança da Informação.

## Testes feitos

- **Roteiros da jiga (FW2.0.3) × app Python R13.29**, em simulação, com as mesmas respostas do operador
  (`testes/teste_jiga.py`): planos dos 3 roteiros com 8 combinações de parâmetros (inclusive tensão e limite inválidos);
  7 roteiros completos (1, 2, 3 com e sem ignição e calibração, 3 repetido para a variação da calibração, cancelado na
  preparação, parado no meio). Iguais ao Python: perguntas feitas, medida e resultado de cada passo, mensagem final,
  pontes, valores da calibração e o CSV. Só diferem os 5 textos adaptados para a NUCLEO.
- **Roteiro 3 com instrumentos falsos pela rede** (VXI-11, modo real): roda inteiro em ≈ 37 s; a calibração mediu os
  150 mΩ do modelo.
- **Página real no Chrome sem janela** (`testes/navegador_jiga.py`): roteiro 2 respondido pelos botões da página, resultado
  e relatório HTML aberto pelo botão "Relatório"; nenhum erro de JavaScript.
- **Compilação real** do FW2.0.5 para a NUCLEO-H563ZI (núcleo 3.1.0): sem erros; RAM estática ≈ 530 KB de 640 KB.

A lógica da bancada (`src/bancada/`, o servidor HTTP e o cliente VXI-11) compila também no PC: veja
`host/compilar_teste_pc.sh` (Linux ou WSL) e os scripts em `testes/`.

- **Página real no Chrome (headless)** contra a lógica da placa: conectar (simulação), marcar as pontes, BT_00 pela jiga,
  gráficos ao vivo, resultado, downloads automáticos do CSV e do relatório, lista 📁 Pasta e relatório. Sem erro de
  JavaScript.
- **Forma de onda e faixas de potência** de todos os 47 ensaios, com os parâmetros padrão e alterados (UA, US_min, V,
  duração, potência, "13,5" com vírgula): **iguais às do Python** (160 comparações).
- **Texto de preparação** (com e sem caixa, com e sem placa): igual ao do Python.
- **Critérios iguais aos da `metricas()` do Python sobre o mesmo CSV** em BT_00 (direto, pela jiga, sem placa), CAL_00 (e o
  autoajuste), BT_01, BT_06 com US_min alterado, BT_07 (ARB passo a passo), BT_11 (inversão pelo K1), BT_12b (com e sem
  placa), BT_14, BT_15 (corte pela Q-SW) e BT_19 (interrupções).
- **VXI-11 com instrumentos falsos** (fonte e carga em Python, `testes/vxi11_falso.py`): conexão, `*IDN?`, OCP recusado
  (fila de erros), `:MEAS:ALL?`, soma CH1 + CH2 em Parallel, consulta única V;I da carga, BT_00 e CAL_00 completos,
  diagnóstico SCPI, instrumento fora do ar.
- **API:** erros antes de conectar, 403 sem X-Bancada e com Host estranho, combinações proibidas de relés, pontes bloqueando
  o -QA1, conectar e painel recusados durante o ensaio, PARAR (Interrompido · PARCIAL), PARADO depois de 15 s sem a página,
  sequência com pausa de montagem e ensaios pulados, relatório da sequência, histórico, redução das leituras com pouca
  memória.
- **Compilação e link reais para a NUCLEO-H563ZI** (FW2.0.2): núcleo STM32duino 3.1.0 + HAL do H5 + STM32duino LwIP 2.2.1,
  com `arm-none-eabi-gcc` 13.2 e as opções do `platform.txt`. Sem erros, e sem avisos nos nossos arquivos. Os tratadores de
  falha do `h5_sistema.cpp` substituem os do núcleo na tabela de vetores (conferido no `.elf`).
- **Na placa (relato do usuário, FW2.0):** gravou e o console parou na 1ª linha. A causa foi a leitura do ID único com o
  ICACHE ligado, corrigida no FW2.0.1 (ver "Console no boot"). Numa versão com prints de depuração, o laço parou depois de
  `[LOOP] 3` (antes de `http_atende(true)` + `api_tick()`) e o watchdog reiniciou a placa. A mesma lógica roda sem travar
  num emulador de Cortex-M33 (Unicorn) com o firmware real, então a causa depende do hardware: o FW2.0.2 tem o aviso do
  watchdog para mostrar onde a CPU parou.

## Primeiros passos na bancada (sugestão)

1. Gravar, abrir o console e conferir a linha `# IP …`. Abrir `http://<IP>/` num PC da rede.
2. Marcar **Simulação** e rodar o BT_00, só para ver a página funcionando com a placa.
3. Desmarcar Simulação, digitar os IPs da DP2031 e da DL3031, marcar "Usar" na caixa e Conectar. Depois: Ferramentas →
   Diagnóstico SCPI.
4. Aba Teste da jiga: roteiro 1 (só relés) e roteiro 2 (sem fonte); depois o roteiro 3 com a calibração. Comparar a
   calibração com a feita pelo app do PC.
5. Com as pontes no -XD6, rodar o BT_00 pela jiga e comparar com o BT_00 feito pelo app do PC.

## Arquivos

```
platformio.ini            ambientes nucleo_h563zi (bancada) e megaatmega2560 (só a caixa)
PINOS.md                  ligações da caixa (iguais ao FW1.4)
src/main.cpp              laço cooperativo: rede, página, caixa, ensaio
src/caixa.*  src/pinos.h  caixa (FW1.4 reorganizado; FW2.0 com o comando IP?)
src/h5_sistema.cpp        STM32H5: ID único e flash sem ICACHE, ECC, falhas no console, causa do reinício
src/rede/                 Ethernet do H5 (ethernetif_h5.c, lan8742.*), DHCP (rede.*), servidor HTTP (http.*),
                          cliente VXI-11/SCPI (instr.*), lwipopts.h
src/bancada/              a bancada: api (rotas), bench (fonte/carga/caixa), runner (ensaios), relatorio (métricas,
                          critérios, relatório, histórico), passos (catálogo, onda, montagem), jiga (aba Teste da jiga:
                          painel e roteiros 1–3), sim, flashcfg, json, buf
src/gerado/               página e catálogo gerados do app Python (não editar à mão)
ferramentas/gerar_tabelas.py
host/                     compilação da lógica no PC para teste (não vai para a placa)
testes/                   scripts de teste (simulação, instrumentos VXI-11 falsos, comparação com o Python, navegador)
```
