// http.h – servidor HTTP/1.1 mínimo da bancada (porta 80), sobre a API "raw" da LwIP (sem RTOS).
// Os callbacks da LwIP só guardam bytes; os pedidos são atendidos em http_atende(), fora dos callbacks:
//   - pump() chama http_atende(false): só pedidos que a rota aceita atender "no meio" de outra operação;
//   - o laço principal chama http_atende(true): todos (conectar, iniciar, painel…).
// Compilado com -DBANCADA_HOST, usa sockets do PC no lugar da LwIP (teste da lógica no PC).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../bancada/buf.h"

struct Produtor {                       // corpo gerado aos pedaços (CSV grande): devolve 0 no fim
  virtual ~Produtor() {}
  virtual size_t gera(char* dst, size_t max) = 0;
};

struct Pedido {
  bool post = false;
  char caminho[96] = "";                // sem a consulta, ainda codificado (%xx)
  const char* consulta = "";            // depois do '?', codificada
  const char* corpo = "";               // terminado em '\0'
  size_t ncorpo = 0;
  bool xbancada = false;                // cabeçalho X-Bancada: 1 (a página manda; outro site não consegue)
  bool host_ok = false;                 // cabeçalho Host = IP da placa ou nome bancada-fitec (proteção contra DNS rebinding)
};

struct Resposta {
  int codigo = 200;
  const char* tipo = "application/json; charset=utf-8";
  const uint8_t* fixo = nullptr; size_t nfixo = 0;     // corpo pronto (flash), enviado sem cópia extra
  bool gzip = false;                                    // corpo fixo já em gzip
  Buf corpo;                                            // corpo montado na hora
  Produtor* prod = nullptr;                             // corpo em fluxo (fecha a conexão no fim)
  char extra[200] = "";                                 // cabeçalhos a mais, cada um terminado em "\r\n"
  ~Resposta() { delete prod; }
};

enum Atende { FEITO, ADIAR };
typedef Atende (*Rota)(const Pedido& pd, Resposta& rs, bool topo);

void http_setup(uint16_t porta, Rota rota);
void http_atende(bool topo);
int  http_conexoes();
// argumento da consulta (?a=1&b=x), decodificado; false se não existir
bool http_arg(const char* consulta, const char* nome, char* out, size_t n);
void http_decodifica(char* s);          // %xx e '+' (no próprio texto)
