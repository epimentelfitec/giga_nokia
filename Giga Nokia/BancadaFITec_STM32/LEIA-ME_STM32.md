# Bancada FITec na NUCLEO-H563ZI – FW2.0, etapa 1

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
| 2 | Osciloscópio MSO22 (capturas, BT_00 com osciloscópio, teste do AUX) · Arb da fonte (gravar o perfil e disparar por `*TRG`) · relatório .docx com o modelo FITec · arquivos guardados na flash | a fazer |
| 3 | Roteiros guiados da aba Teste da jiga (1, 2 e 3) e a calibração da jiga (CALJ) feita na placa | a fazer |

Até a etapa 3, rode os roteiros e a calibração da jiga pelo app Python no PC. O painel manual da aba (relés, Q-SW, fonte,
carga, CH3, pontes, TRIG, estado seguro) já funciona na placa.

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
  Pela USB não dá. Use DHCP nos instrumentos (Utility → I/O → LAN) e anote os IPs. O osciloscópio, na etapa 1, só conecta
  e responde ao `*IDN?`.

## Compilar e gravar (PlatformIO)

1. Copie a pasta do projeto (`platformio.ini`, `src/`, `ferramentas/`) para o seu projeto PlatformIO.
2. `pio run -e nucleo_h563zi -t upload` (ambiente padrão). A biblioteca **STM32duino LwIP** é baixada sozinha (`lib_deps`).
   O `lwipopts.h` do projeto (`src/rede/`) é o que vale.
3. Se o app Python mudar (ensaios, textos, critérios ou página), gere as tabelas de novo:
   `python ferramentas/gerar_tabelas.py <pasta_do_app_python> .`
4. Para voltar para o Mega: `pio run -e megaatmega2560 -t upload` grava só a caixa, como no FW1.4.

**Atenção: este firmware ainda não foi compilado com o PlatformIO.** O ambiente aqui não tem o núcleo STM32duino nem o HAL do
H5. Espere algumas rodadas de erro de compilação e me mande a saída do `pio run`. O que já foi conferido está em "Testes
feitos".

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

## Testes feitos (no PC, sem a placa)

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
- **Sintaxe para o STM32** com os cabeçalhos reais da lwIP 2.2 e *stubs* do Arduino e do HAL: todos os arquivos, menos o
  `ethernetif_h5.c`, que depende do HAL ETH do H5 (ele vem do exemplo da ST e é o ponto de maior risco na compilação real).

## Primeiros passos na bancada (sugestão)

1. Gravar, abrir o console e conferir a linha `# IP …`. Abrir `http://<IP>/` num PC da rede.
2. Marcar **Simulação** e rodar o BT_00, só para ver a página funcionando com a placa.
3. Desmarcar Simulação, digitar os IPs da DP2031 e da DL3031, marcar "Usar" na caixa e Conectar. Depois: Ferramentas →
   Diagnóstico SCPI.
4. Aba Teste da jiga: marcar as pontes no -XD6 e rodar o BT_00 pela jiga. Comparar com o BT_00 feito pelo app do PC.

## Arquivos

```
platformio.ini            ambientes nucleo_h563zi (bancada) e megaatmega2560 (só a caixa)
PINOS.md                  ligações da caixa (iguais ao FW1.4)
src/main.cpp              laço cooperativo: rede, página, caixa, ensaio
src/caixa.*  src/pinos.h  caixa (FW1.4 reorganizado; FW2.0 com o comando IP?)
src/rede/                 Ethernet do H5 (ethernetif_h5.c, lan8742.*), DHCP (rede.*), servidor HTTP (http.*),
                          cliente VXI-11/SCPI (instr.*), lwipopts.h
src/bancada/              a bancada: api (rotas), bench (fonte/carga/caixa), runner (ensaios), relatorio (métricas,
                          critérios, relatório, histórico), passos (catálogo, onda, montagem), sim, flashcfg, json, buf
src/gerado/               página e catálogo gerados do app Python (não editar à mão)
ferramentas/gerar_tabelas.py
host/                     compilação da lógica no PC para teste (não vai para a placa)
testes/                   scripts de teste (simulação, instrumentos VXI-11 falsos, comparação com o Python, navegador)
```
