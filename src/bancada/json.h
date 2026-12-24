// json.h – escrita de JSON (respostas da página) e leitura simples dos corpos dos pedidos (POST da página).
#pragma once
#include "buf.h"

// ------------------------------------------------------------------ escrita
// Js j(b); j.o().k("a").n(1).k("b").a().s("x").s("y").fa().fo();   vírgulas automáticas
struct Js {
  Buf& b;
  uint8_t nivel = 0;
  bool vazio[24];
  bool depois_chave = false;
  explicit Js(Buf& out) : b(out) { vazio[0] = true; }
  Js& o();                       // {
  Js& fo();                      // }
  Js& a();                       // [
  Js& fa();                      // ]
  Js& k(const char* chave);      // "chave":
  Js& s(const char* txt);        // "texto" (UTF-8, escapado)
  Js& sn(const char* txt, size_t n);
  Js& n(double v, int casas = 5);   // número (round 5, como o clean() do Python); NaN/inf → null
  Js& i(long v);
  Js& bo(bool v);
  Js& nul();
  Js& raw(const char* json);     // trecho JSON pronto (ex.: INIT_FIXO, params_json)
 private:
  void sep();
};
void json_esc(Buf& b, const char* s, size_t n);

// ------------------------------------------------------------------ leitura
// Valores apontam para dentro do texto original (sem cópia). O texto tem que terminar em '\0'.
struct Jv {
  const char* p = nullptr;       // início do valor (nullptr = não existe)
  bool existe() const { return p != nullptr; }
  bool nulo() const;
  bool eh_obj() const;
  bool eh_arr() const;
  bool eh_txt() const;
  Jv operator[](const char* chave) const;       // membro de objeto
  Jv item(int k) const;                         // item de lista
  int tam() const;                              // nº de itens (lista) ou membros (objeto)
  bool verdade() const;                         // bool() do Python: true, número ≠ 0, texto não vazio, lista/objeto não vazio
  double num(double def = 0) const;             // número, ou texto "12,5"/"12.5" (float(str(v).replace(',', '.'))); senão def
  bool num_ok(double& v) const;                 // false se não for número válido (texto inválido)
  long inteiro(long def = 0) const;
  size_t txt(char* out, size_t n) const;        // texto (sem aspas, escapes resolvidos); número/bool viram texto
  bool igual(const char* s) const;
  // percorre membros de objeto: chave (copiada) e valor
  bool membro(int k, char* chave, size_t nk, Jv& v) const;
};
Jv json_raiz(const char* texto);
const char* json_pula(const char* p);           // fim do valor que começa em p (ou nullptr se inválido)
