// acc.h – acumuladores das métricas, atualizados a cada leitura do ensaio (todas, mesmo quando a memória reduz o CSV).
// Reproduzem as contas de metricas() do app Python sobre as linhas do CSV.
#pragma once
#include <math.h>
#include <stdint.h>
#include "passos.h"

struct Acc {
  long n = 0; double t0 = NAN, t1 = NAN;
  double vin_min = INFINITY, vin_max = -INFINITY, iin_max = -INFINITY; long nvin = 0, niin = 0;
  double vs_min = INFINITY, vs_max = -INFINITY, vs_sum = 0; long nvs = 0;
  double ps_sum = 0; long nps = 0;
  double ef_min = INFINITY, ef_sum = 0; long nef = 0;
  double off_t = 0; bool tem_prev = false; double prev_t = 0; bool prev_off = false; float prev_vsys = NAN, prev_ign = NAN;
  float vsys_on = 10, vmin_sel = 9, vs_lo = 17.95f, vs_hi = 23.6f;
  double bt04_voff = NAN, bt04_von = NAN; bool bt04_tem_voff = false, bt04_tem_von = false;
  long bad_sel = 0, bad_all = 0; double voff_any = NAN; bool tem_voff_any = false;
  bool any_pulse = false;
  bool any_ign = false; double ign_on = NAN, ign_off = NAN; bool tem_ign_on = false, tem_ign_off = false;
  bool any_neg = false; double imax_inv = -INFINITY;
  struct { uint32_t us; double vm, pa; } pul[16]; int npul = 0;
  bool any_arb = false; double dv_max = -INFINITY; long ndv = 0;
  double tc_max[4] = {-INFINITY, -INFINITY, -INFINITY, -INFINITY}; bool tc_tem[4] = {false, false, false, false};
  void inicia(const Ensaio* t);
  // valores iguais aos do CSV (t e v_set com 3 casas, o resto com 4): as métricas batem com as do app Python sobre o mesmo CSV
  void add(double t, double vset, double vin, double iin, double vsys, double isys, double pin, double ps, double ef, const double tc[4], double ign, double palert, const char* nota);
};
extern Acc ACC;
