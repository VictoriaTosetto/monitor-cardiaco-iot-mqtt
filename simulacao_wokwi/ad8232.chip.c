// Chip personalizado para o Wokwi que simula o módulo AD8232.
// Gera na saída OUTPUT um sinal de ECG sintético (ondas P, QRS e T) com a
// frequência escolhida no controle "Frequência (BPM)". Quando o controle
// "Eletrodo solto" vale 1, os pinos LO+ (LOP) e LO- (LON) vão para nível alto
// e a saída satura, como acontece no módulo real.
// Autora: Victoria Brizolla de Carvalho Tosetto

#include "wokwi-api.h"
#include <math.h>
#include <stdlib.h>

typedef struct {
  pin_t pin_out;
  pin_t pin_lop;
  pin_t pin_lon;
  uint32_t attr_bpm;
  uint32_t attr_solto;
  uint32_t attr_ruido;
  double fase_s;   // tempo desde o último pico R, em segundos
} chip_state_t;

static const double PASSO_S = 0.002;   // atualiza a saída a cada 2 ms (500 Hz)

// Componente gaussiana centrada em "centro" (s), com amplitude e largura (s)
static double onda(double t, double centro, double amp, double largura) {
  double d = (t - centro) / largura;
  return amp * exp(-0.5 * d * d);
}

static void atualizar(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;

  bool solto = attr_read(chip->attr_solto) != 0;
  pin_write(chip->pin_lop, solto ? HIGH : LOW);
  pin_write(chip->pin_lon, solto ? HIGH : LOW);
  if (solto) {
    pin_dac_write(chip->pin_out, 3.3f);   // saída satura sem contato
    return;
  }

  double bpm = (double)attr_read(chip->attr_bpm);
  if (bpm < 20) bpm = 20;
  double rr = 60.0 / bpm;

  chip->fase_s += PASSO_S;
  if (chip->fase_s >= rr) chip->fase_s -= rr;

  // Posição relativa ao pico R (o pico R ocorre em t = 0.25 s do ciclo)
  double t = chip->fase_s;
  double r = 0.25;
  double ecg = onda(t, r - 0.16, 0.12, 0.025)    // onda P
             + onda(t, r - 0.03, -0.10, 0.010)   // Q
             + onda(t, r, 1.00, 0.012)           // R
             + onda(t, r + 0.03, -0.22, 0.010)   // S
             + onda(t, r + 0.25, 0.28, 0.045);   // onda T

  double ruido = attr_read(chip->attr_ruido) / 1000.0;   // em volts
  ecg += ruido * ((rand() % 2001) / 1000.0 - 1.0);

  double tensao = 1.5 + 1.0 * ecg;   // linha de base em 1,5 V
  if (tensao < 0) tensao = 0;
  if (tensao > 3.3) tensao = 3.3;
  pin_dac_write(chip->pin_out, (float)tensao);
}

void chip_init(void) {
  chip_state_t *chip = malloc(sizeof(chip_state_t));
  chip->pin_out = pin_init("OUTPUT", ANALOG);
  chip->pin_lop = pin_init("LOP", OUTPUT_LOW);
  chip->pin_lon = pin_init("LON", OUTPUT_LOW);
  chip->attr_bpm = attr_init("bpm", 75);
  chip->attr_solto = attr_init("solto", 0);
  chip->attr_ruido = attr_init("ruido", 20);
  chip->fase_s = 0;

  const timer_config_t cfg = { .callback = atualizar, .user_data = chip };
  timer_t timer = timer_init(&cfg);
  timer_start(timer, 2000, true);   // a cada 2000 us
}
