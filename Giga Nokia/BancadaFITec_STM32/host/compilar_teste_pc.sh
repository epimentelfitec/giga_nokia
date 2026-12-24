#!/bin/sh
# Compila a lógica da bancada (página, ensaios, critérios, VXI-11) para rodar no PC (Linux/WSL), sem a placa.
# Uso: sh host/compilar_teste_pc.sh  →  PORTA=8780 ./bancada_pc  →  abrir http://127.0.0.1:8780/ (marcar Simulação)
# Só para teste/revisão: não vai para a placa. Código gerado com apoio de IA: revisão de par obrigatória.
cd "$(dirname "$0")/.." || exit 1
g++ -std=gnu++17 -O1 -g -Wall -Wno-unused-parameter -Wno-format-truncation -Wno-misleading-indentation -Wno-restrict \
  -DBANCADA_HOST -Ihost -Isrc src/bancada/*.cpp src/rede/http.cpp src/rede/instr.cpp host/host_stubs.cpp host/main_host.cpp \
  -o bancada_pc && echo "ok: ./bancada_pc (porta 8780; PORTA=… muda)"
