// buf.h – texto que cresce (corpo das respostas, relatório, JSON). Sem String do Arduino: o mesmo código roda no PC (teste).
// Se faltar memória, marca "falhou" e para de crescer (a página recebe 503 em vez de um JSON cortado).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

struct Buf {
  char* p = nullptr;
  size_t n = 0, cap = 0;
  bool falhou = false;
  Buf() {}
  ~Buf();
  Buf(const Buf&) = delete;
  Buf& operator=(const Buf&) = delete;
  void limpa();                                   // n = 0 (mantém a memória)
  void libera();                                  // devolve a memória
  bool reserva(size_t total);
  void add(const char* s, size_t k);
  void add(const char* s);
  void addc(char c);
  void addf(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
  void vaddf(const char* fmt, va_list ap);
  void html(const char* s);                       // com &, <, >, " escapados
  const char* c_str() const { return p ? p : ""; }
  void troca(Buf& o);
};

// número no formato curto do Python (round(x, 5) e sem zeros à direita); NaN/inf → "null" (JSON) ou o texto pedido
void num_txt(char* out, size_t n, double v, int casas = 5, const char* se_nan = "null");
// round(x, casas) do Python (arredonda o valor binário exato, como o printf)
double pyround(double v, int casas);
// número com casas fixas e vírgula decimal (CSV pt-BR, igual ao app Python); NaN → "nan"
void num_br(char* out, size_t n, double v, int casas);
