// host/Arduino.h – o mínimo do Arduino para compilar a lógica da bancada no PC (teste). Não vai para a placa.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <strings.h>
uint32_t millis();
uint32_t micros();
#define F(x) (x)
class Print {
 public:
  virtual ~Print() {}
  void print(const char* s) { fputs(s, stdout); }
  void print(long v) { printf("%ld", v); }
  void println(const char* s = "") { puts(s); }
};
class HostSerial : public Print { public: void begin(long) {} int available() { return 0; } int read() { return -1; } };
extern HostSerial Serial;
// String do Arduino (o suficiente para o cliente VXI-11 rodar no PC)
#include <string>
class String {
  std::string s_;
 public:
  String(const char* s = "") : s_(s ? s : "") {}
  String(const std::string& s) : s_(s) {}
  String(int v) : s_(std::to_string(v)) {}
  String(unsigned int v) : s_(std::to_string(v)) {}
  String(long v) : s_(std::to_string(v)) {}
  String(unsigned long v) : s_(std::to_string(v)) {}
  String& operator=(const char* s) { s_ = s ? s : ""; return *this; }
  String& operator+=(const String& o) { s_ += o.s_; return *this; }
  String& operator+=(const char* o) { s_ += o; return *this; }
  String& operator+=(char c) { s_ += c; return *this; }
  friend String operator+(const String& a, const String& b) { return String(a.s_ + b.s_); }
  friend String operator+(const String& a, const char* b) { return String(a.s_ + b); }
  friend String operator+(const char* a, const String& b) { return String(std::string(a) + b.s_); }
  const char* c_str() const { return s_.c_str(); }
  unsigned int length() const { return (unsigned)s_.size(); }
  void trim() { size_t a = s_.find_first_not_of(" \t\r\n"); size_t b = s_.find_last_not_of(" \t\r\n"); s_ = a == std::string::npos ? "" : s_.substr(a, b - a + 1); }
  int indexOf(const char* t) const { size_t k = s_.find(t); return k == std::string::npos ? -1 : (int)k; }
  int indexOf(char c) const { size_t k = s_.find(c); return k == std::string::npos ? -1 : (int)k; }
  void remove(unsigned int i) { if (i < s_.size()) s_.erase(i); }
  char operator[](unsigned int i) const { return i < s_.size() ? s_[i] : 0; }
  bool concat(const char* t) { s_ += t; return true; }
};
inline long random(long a, long b) { return a + rand() % (b - a); }
