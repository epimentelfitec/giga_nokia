# Testes da bancada no PC (sem a placa)

Servem para a revisão de par e para conferir mudanças antes de gravar a placa. Linux ou WSL, Python 3.10+.

1. `sh host/compilar_teste_pc.sh` e depois `PORTA=8780 ./bancada_pc`: a lógica da placa responde em
   `http://127.0.0.1:8780/`.
2. `APP_PY=<pasta do app Python R13.29>` (padrão `../../app`): os scripts que comparam com o Python usam essa pasta.

| Script | O que confere |
|---|---|
| `compara_wave.py` | forma de onda e faixas de potência dos 47 ensaios × parâmetros, contra o `test_info` do Python |
| `roda.py` | roda o BT_00 em simulação, do jeito que a página faz (`/api/start` + `/api/poll` com `nx`) |
| `bateria.py` + `compara_crit.py` | vários ensaios em simulação; critérios contra a `metricas()` do Python sobre o mesmo CSV |
| `testes_api.py` | erros, 403 (X-Bancada, Host), painel da jiga, PARAR, PARADO depois de 15 s sem a página, histórico |
| `teste_seq.py` | sequência com pausa de montagem, ensaios pulados e relatório da sequência |
| `teste_reducao.py` | redução das leituras com pouca memória (compilar com `-DN_AMOSTRAS=300`, porta 8781) |
| `vxi11_falso.py` | fonte e carga falsas por VXI-11 em 127.0.0.2 / 127.0.0.3 (porta 111: rodar como administrador) |
| `navegador.py` | a página real no Chrome sem janela (Playwright): conectar, BT_00 pela jiga, downloads e relatório |

Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
