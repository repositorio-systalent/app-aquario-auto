#pragma once
#include <Arduino.h>

// --- FUNÇÕES GLOBAIS DE LOG (USB + TELNET) ---
void logPrint(const String &msg);
void logPrintln(const String &msg);
void logPrintf(const char *format, ...);

// --- PINAGEM ---
#define PIN_NTC_ADC         34
#define PIN_XSHUT_AQUARIO   16
#define PIN_XSHUT_RESERV    17
#define PIN_SD_CS           4

#define PIN_RELE_DRENAGEM   25
#define PIN_RELE_ENCHIMENTO 26
#define PIN_RELE_RESERVA1   27
#define PIN_RELE_RESERVA2   14

// --- LEDS INDICADORES DO RESERVATORIO ---
#define PIN_LED_VERMELHO    13 // Reservatorio Vazio (Bloqueia TPA/Reposicao)
#define PIN_LED_AMARELO     32 // Nivel Critico (Alerta)
#define PIN_LED_VERDE       33 // Nivel OK / Cheio

// --- ENDEREÇOS I2C ---
#define ADDR_VL53_AQUARIO   0x30
#define ADDR_VL53_RESERV    0x31

// --- CONSTANTES DE SEGURANÇA HIDRÁULICA ---
#define MARGEM_SEGURANCA_TRANSBORDO_MM 10 // 1 cm acima do nível cheio bloqueia bomba manual

struct SystemConfig {
  char wifi_ssid[32];
  char wifi_pass[64];

  // --- INTEGRAÇÃO COM SERVIDOR LOCAL (FASTAPI + MYSQL) ---
  bool servidor_ativo;
  char servidor_url[96]; // Ex: "http://192.168.15.10:5000"

  int tpa_periodicidade; // 1 = 1x ao dia, 2 = 2x ao dia
  char tpa_hora1[6];     // Ex: "09:00"
  char tpa_hora2[6];     // Ex: "21:00"

  uint32_t proxima_tpa_epoch;
  uint32_t ultima_tpa_epoch;
  float vol_ultima_tpa;

  uint16_t aq_dist_max_mm;  // Nível cheio (mm - menor distância ao sensor)
  uint16_t aq_dist_min_mm;  // Nível drenado seguro (mm - maior distância ao sensor)
  uint16_t res_dist_max_mm; // Reservatório cheio (mm)
  uint16_t res_dist_min_mm; // Reservatório vazio (mm)

  float res_volume_total_l;
  float res_percent_critico;

  uint32_t tempo_max_drenagem_seg;
  uint32_t tempo_max_enchimento_seg;
  uint32_t tempo_pausa_pos_dreno_seg;
  uint32_t tempo_estabilizacao_seg;
  uint16_t tolerancia_estabilizacao_mm;

  // --- CONTROLE DE REPOSIÇÃO DE NÍVEL (EVAPORAÇÃO) ---
  bool nivel_auto_ativo;
  char nivel_hora_validacao[6];          // Ex: "15:00"
  uint16_t nivel_min_toleravel_mm;       // Queda máxima tolerada abaixo do nível cheio (mm)
  uint32_t ultima_validacao_nivel_epoch; // Evita repetir validação no mesmo dia

  // --- CONTROLE TÉRMICO (DUPLA VIA) ---
  bool temp_controle_ativo;
  float temp_min_liga;
  float temp_min_desliga;
  float temp_max_liga;
  float temp_max_desliga;

  uint32_t boot_counter;

  char device_id[32];
  char device_nome[32];
  char ip_local[20];
};