// instr.h – instrumento SCPI pela rede: VXI-11 (o mesmo "TCPIP0::<ip>::inst0::INSTR" do NI-VISA) ou socket direto ("<ip>:5555").
#pragma once
#include <Arduino.h>

struct tcp_pcb;
struct pbuf;

class TcpCli {
 public:
  bool conecta(uint32_t ip, uint16_t porta, uint32_t prazo_ms);
  bool envia(const uint8_t* d, size_t n, uint32_t prazo_ms);
  bool recebe(uint8_t* d, size_t n, uint32_t prazo_ms);         // exatamente n bytes
  int  recebe_ate(char* d, size_t max, char fim, uint32_t prazo_ms);   // até o caractere fim (socket SCPI); -1 = prazo
  void fecha();
  bool aberto() const { return pcb_ != nullptr && !falhou_; }
  void descarta() { ini_ = fim_ = 0; }
  // usados pelos callbacks da LwIP
  tcp_pcb* pcb_ = nullptr; volatile bool conectado_ = false, falhou_ = false, fechou_ = false;
  uint8_t rx_[4096]; volatile size_t ini_ = 0, fim_ = 0;
#ifdef BANCADA_HOST
  int fd_ = -1;                     // teste no PC: socket no lugar do pcb da LwIP
#endif
};

class Inst {
 public:
  // endereço: "10.0.0.5", "TCPIP0::10.0.0.5::inst0::INSTR" (VXI-11) ou "10.0.0.5:5555" (socket SCPI)
  bool abre(const char* endereco, const char* nome, String& erro);
  void fecha();
  bool aberto() const { return ok_; }
  bool write(const char* cmd, String& erro);
  bool query(const char* cmd, String& resposta, String& erro);      // resposta sem \r\n no fim
  bool read(String& resposta, String& erro);
  bool clear();                                                     // viClear (device_clear no VXI-11)
  uint32_t timeout = 3000;                                          // ms por operação
  char nome[24] = "";
  char end_[64] = "";
 private:
  bool rpc(uint32_t prog, uint32_t vers, uint32_t proc, const uint8_t* arg, size_t narg, uint8_t* res, size_t& nres, uint32_t prazo, String& erro);
  bool vxi_write(const char* d, size_t n, String& erro);
  TcpCli c_;
  bool ok_ = false, raw_ = false;
  uint32_t ip_ = 0, lid_ = 0, xid_ = 1, maxrecv_ = 1024;
  uint16_t porta_ = 0;
};

bool ip_de_texto(const char* s, uint32_t& ip, uint16_t& porta, bool& raw);   // aceita as três formas de endereço
