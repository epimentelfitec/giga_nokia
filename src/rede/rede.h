// rede.h – Ethernet da NUCLEO-H563ZI com DHCP (LwIP sem RTOS). Ver rede.cpp.
#pragma once
#include <Arduino.h>

#define REDE_HOSTNAME "bancada-fitec"      // nome enviado ao DHCP (aparece na lista do roteador e no nmap -sn, se o DNS registrar)

void rede_setup();                         // chama uma vez no setup()
void rede_poll();                          // chama sempre: recebe quadros, timers da LwIP, link e DHCP
bool rede_ok();                            // cabo ligado e IP recebido
const char* rede_ip();                     // "10.0.0.15" ou "" sem IP
const char* rede_mac();                    // "02:xx:xx:xx:xx:xx"
const char* rede_estado();
uint32_t rede_quedas_link();                // FW2.0.7: vezes que o link caiu desde o boot (0 no PC)                 // texto curto para o console e a página
void rede_print(Print& p);                 // "# IP 10.0.0.15 · http://10.0.0.15/ · MAC ... · bancada-fitec"
