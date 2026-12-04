#pragma once
#include <math.h>
#include <stdint.h>

namespace AquarioLogic {

// ============================================================================
// 1. CONTROLE TÉRMICO
// ============================================================================
struct DecisaoTermica {
  bool ligarAquecedor;
  bool ligarCooler;
  bool erroSensor;
};

inline DecisaoTermica avaliarControleTermico(
    float tempAtual,
    bool controleAtivo,
    bool tpaEmAndamento,
    bool aquecedorAtual,
    bool coolerAtual,
    float minLiga,
    float minDesliga,
    float maxLiga,
    float maxDesliga) {

  if (!controleAtivo || tpaEmAndamento) {
    return {false, false, false};
  }

  if (isnan(tempAtual) || tempAtual < 5.0f || tempAtual > 45.0f) {
    return {false, false, true};
  }

  bool proxAquecedor = aquecedorAtual;
  bool proxCooler = coolerAtual;

  if (!proxAquecedor && tempAtual <= minLiga) {
    proxCooler = false;
    proxAquecedor = true;
  } else if (proxAquecedor && tempAtual >= minDesliga) {
    proxAquecedor = false;
  }

  if (!proxCooler && tempAtual >= maxLiga) {
    proxAquecedor = false;
    proxCooler = true;
  } else if (proxCooler && tempAtual <= maxDesliga) {
    proxCooler = false;
  }

  if (proxAquecedor && proxCooler) {
    proxAquecedor = false;
    proxCooler = false;
  }

  return {proxAquecedor, proxCooler, false};
}

// ============================================================================
// 2. SENSORES (NTC 10k Beta 3950 & Reservatório VL53L0X)
// ============================================================================
inline float calcularPercentualReservatorio(uint16_t distAtualMm, uint16_t distCheioMm, uint16_t distVazioMm) {
  if (distVazioMm <= distCheioMm) return 0.0f;
  if (distAtualMm <= distCheioMm) return 100.0f;
  if (distAtualMm >= distVazioMm) return 0.0f;

  float total = (float)(distVazioMm - distCheioMm);
  float restante = (float)(distVazioMm - distAtualMm);
  return (restante / total) * 100.0f;
}

inline float calcularTemperaturaNTC(float resistenciaOhms) {
  if (resistenciaOhms <= 0.0f) return NAN;
  const float R0 = 10000.0f;   // NTC 10k a 25°C
  const float T0 = 298.15f;    // 25°C em Kelvin
  const float BETA = 3950.0f;  // Beta do sensor NTC 10K 3950

  float steinhart = log(resistenciaOhms / R0) / BETA;
  steinhart += 1.0f / T0;
  return (1.0f / steinhart) - 273.15f;
}

// ============================================================================
// 3. REGRAS DE NEGÓCIO E SEGURANÇA DA TPA
// ============================================================================
enum MotivoFimEtapaTPA {
  TPA_CONTINUAR = 0,
  TPA_FIM_NIVEL_ATINGIDO,
  TPA_FIM_TIMEOUT_SEGURANCA,
  TPA_FIM_RESERVATORIO_VAZIO,
  TPA_FIM_ERRO_SENSOR
};

enum AcaoInicioTPA {
  TPA_INICIAR_OK = 0,
  TPA_ADIAR_RETRY_SENSOR,
  TPA_ABORTAR_RESERVATORIO_VAZIO,
  TPA_IGNORAR_OCUPADO
};

inline AcaoInicioTPA avaliarInicioTPA(bool jaEmAndamento, uint16_t distResMm, uint16_t resDistMinMm) {
  if (jaEmAndamento) return TPA_IGNORAR_OCUPADO;
  if (distResMm == 0 || distResMm >= 2000) return TPA_ADIAR_RETRY_SENSOR;
  if (distResMm >= resDistMinMm) return TPA_ABORTAR_RESERVATORIO_VAZIO;
  return TPA_INICIAR_OK;
}

inline bool podeIniciarTPA(bool jaEmAndamento, uint16_t distResMm, uint16_t resDistMinMm) {
  return avaliarInicioTPA(jaEmAndamento, distResMm, resDistMinMm) == TPA_INICIAR_OK;
}

inline MotivoFimEtapaTPA avaliarEtapaDrenagem(
    uint16_t distAqMm,
    uint16_t aqDistMinMm,
    uint32_t segDecorridos,
    uint32_t tempoMaxDrenoSeg) {

  bool leituraValida = (distAqMm > 0 && distAqMm < 2000);
  bool atingeNivel = (leituraValida && distAqMm >= aqDistMinMm);
  bool atingeTempo = (tempoMaxDrenoSeg > 0 && segDecorridos >= tempoMaxDrenoSeg);

  if (atingeNivel) return TPA_FIM_NIVEL_ATINGIDO;
  if (atingeTempo) return TPA_FIM_TIMEOUT_SEGURANCA;
  return TPA_CONTINUAR;
}

inline MotivoFimEtapaTPA avaliarEtapaEnchimento(
    uint16_t distAqMm,
    uint16_t aqDistMaxMm,
    uint16_t distResMm,
    uint16_t resDistMinMm,
    uint32_t tempoTotalEnchimentoSeg,
    uint32_t tempoMaxEnchimentoSeg,
    uint8_t falhasSensorConsecutivas = 1) {

  bool leituraAqValida = (distAqMm > 0 && distAqMm < 2000);
  bool leituraResValida = (distResMm > 0 && distResMm < 2000);

  if (!leituraAqValida && falhasSensorConsecutivas >= 1) {
    return TPA_FIM_ERRO_SENSOR;
  }

  bool atingeNivel = (leituraAqValida && distAqMm <= aqDistMaxMm);
  if (atingeNivel) return TPA_FIM_NIVEL_ATINGIDO;

  bool resEsvaziou = (leituraResValida && distResMm >= resDistMinMm);
  if (resEsvaziou) return TPA_FIM_RESERVATORIO_VAZIO;

  bool atingeTempo = (tempoMaxEnchimentoSeg > 0 && tempoTotalEnchimentoSeg >= tempoMaxEnchimentoSeg);
  if (atingeTempo) return TPA_FIM_TIMEOUT_SEGURANCA;

  return TPA_CONTINUAR;
}

inline bool precisaPulsoComplementarTPA(
    uint16_t distAqEstabilizadaMm,
    uint16_t aqDistMaxMm,
    uint16_t toleranciaMm) {
  if (distAqEstabilizadaMm == 0 || distAqEstabilizadaMm >= 2000) return false;
  return distAqEstabilizadaMm > (aqDistMaxMm + toleranciaMm);
}

inline uint32_t calcularProximoEpochTPA(
    uint32_t epochAtual,
    int horaAtual,
    int minAtual,
    int h1, int m1,
    int h2, int m2,
    int periodicidade,
    bool aposCicloConcluido) {

  uint32_t segNoDiaAtual = (uint32_t)(horaAtual * 3600 + minAtual * 60);
  uint32_t baseMeiaNoite = epochAtual - segNoDiaAtual;

  uint32_t alvoH1 = baseMeiaNoite + (uint32_t)(h1 * 3600 + m1 * 60);
  uint32_t alvoH2 = baseMeiaNoite + (uint32_t)(h2 * 3600 + m2 * 60);

  if (!aposCicloConcluido) {
    if (alvoH1 >= epochAtual) return alvoH1;
    if (periodicidade == 2 && alvoH2 >= epochAtual) return alvoH2;
  } else {
    if (alvoH1 > epochAtual) return alvoH1;
    if (periodicidade == 2 && alvoH2 > epochAtual) return alvoH2;
  }

  return alvoH1 + 86400UL;
}

// ============================================================================
// 4. CONTROLE AUTOMÁTICO DE NÍVEL (EVAPORAÇÃO) E TRAVA DE TRANSBORDO
// ============================================================================

inline bool bloquearEnchimentoPorNivelAlto(
    uint16_t distAqMm,
    uint16_t aqDistMaxMm,
    uint16_t margemSegurancaMm = 10) {
  if (distAqMm == 0 || distAqMm >= 2000) return true;
  uint16_t limiteCriticoSuperiorMm = (aqDistMaxMm > margemSegurancaMm) ? (aqDistMaxMm - margemSegurancaMm) : 0;
  return distAqMm <= limiteCriticoSuperiorMm;
}

inline bool deveValidarNivelNoHorario(
    bool controleAtivo,
    bool operacaoEmAndamento,
    uint32_t epochAtual,
    int horaAtual,
    int minAtual,
    int horaAlvo,
    int minAlvo,
    uint32_t ultimaValidacaoEpoch) {
  if (!controleAtivo || operacaoEmAndamento || epochAtual == 0) return false;

  uint32_t segNoDiaAtual = (uint32_t)(horaAtual * 3600 + minAtual * 60);
  uint32_t baseMeiaNoite = epochAtual - segNoDiaAtual;
  uint32_t alvoHojeEpoch = baseMeiaNoite + (uint32_t)(horaAlvo * 3600 + minAlvo * 60);

  if (epochAtual < alvoHojeEpoch) return false;
  if (ultimaValidacaoEpoch >= alvoHojeEpoch) return false;

  return true;
}

inline bool precisaReposicaoNivel(
    uint16_t distAqMm,
    uint16_t aqDistMaxMm,
    uint16_t toleranciaQuedaMm,
    uint16_t distResMm,
    uint16_t resDistMinMm) {
  if (distAqMm == 0 || distAqMm >= 2000) return false;
  if (distResMm == 0 || distResMm >= resDistMinMm) return false;

  uint16_t limiteDisparoMm = aqDistMaxMm + toleranciaQuedaMm;
  return distAqMm >= limiteDisparoMm;
}

// ============================================================================
// 5. ELEGIBILIDADE DE ENVIO DE TELEMETRIA AO SERVIDOR EXTERNO
// ============================================================================

inline bool deveEnviarTelemetria(
    bool servidorAtivo,
    bool wifiConectado,
    bool operacaoEmAndamento,
    uint32_t agoraMs,
    uint32_t ultimoEnvioMs,
    uint32_t intervaloMs = 60000UL) {
  if (!servidorAtivo || !wifiConectado || operacaoEmAndamento) return false;
  return ((uint32_t)(agoraMs - ultimoEnvioMs) >= intervaloMs);
}

// ============================================================================
// 6. SINALIZAÇÃO VISUAL DE DIAGNÓSTICO (LEDS) E THROTTLE DE LOG VL53L0X
// ============================================================================

struct EstadoLedsSistema {
  bool vermelho;
  bool amarelo;
  bool verde;
};

inline EstadoLedsSistema avaliarLedsSistema(
    bool sdOk,
    bool sensoresOk,
    bool wifiConectado,
    bool fasePisca,
    uint16_t distResMm,
    uint16_t resDistMinMm,
    float percRes,
    float resPercentCritico) {

  if (!sdOk || !sensoresOk) {
    return {fasePisca, false, false};
  }

  if (!wifiConectado) {
    return {false, fasePisca, false};
  }

  if (distResMm >= resDistMinMm) {
    return {true, false, false};
  }
  if (percRes <= resPercentCritico) {
    return {false, true, false};
  }
  return {false, false, true};
}

inline bool deveRegistrarErroSensorDiario(
    uint8_t tentativasConsecutivas,
    uint8_t limiteTentativas,
    uint32_t epochAtual,
    uint32_t ultimoDiaLogado) {
  if (tentativasConsecutivas != limiteTentativas) return false;
  uint32_t diaAtual = (epochAtual > 0) ? (epochAtual / 86400UL) : 1UL;
  return diaAtual != ultimoDiaLogado;
}

// ============================================================================
// 7. FLUXO DE CARGA INICIAL E BACKUP DIÁRIO NO SERVIDOR (00:00h + 3 RETRIES)
// ============================================================================

enum FonteCargaInicial {
  CARGA_INICIAL_NENHUMA = 0,
  CARGA_INICIAL_SD,
  CARGA_INICIAL_FLASH
};

// Regra 6:
// 1. Se SD montou e possui config válido -> lê do SD e atualiza a Flash interna
// 2. Se SD falhou (ou não tem config válido) -> tenta ler da Flash interna
inline FonteCargaInicial selecionarFonteCargaInicial(
    bool sdDisponivel,
    bool sdConfigValido,
    bool flashConfigValido) {
  if (sdDisponivel && sdConfigValido) return CARGA_INICIAL_SD;
  if (flashConfigValido) return CARGA_INICIAL_FLASH;
  return CARGA_INICIAL_NENHUMA;
}

// Regra 5:
// Avalia se deve disparar o backup diário às 00:00h ou uma das 3 retentivas a cada 15 min (900s)
inline bool deveExecutarBackupDiario(
    bool servidorAtivo,
    bool operacaoEmAndamento,
    uint32_t epochAtual,
    int horaAtual,
    int minAtual,
    uint32_t ultimoDiaBackupSucesso,
    uint8_t tentativasNoDia,
    uint32_t epochUltimaTentativa,
    uint8_t maxRetentivas = 3,
    uint32_t intervaloRetrySeg = 900UL) {

  if (!servidorAtivo || operacaoEmAndamento || epochAtual == 0) return false;

  uint32_t diaAtual = epochAtual / 86400UL;
  if (ultimoDiaBackupSucesso == diaAtual) return false;

  // Disparo inicial às 00:00h (primeira tentativa do dia)
  if (tentativasNoDia == 0) {
    return (horaAtual == 0 && minAtual == 0);
  }

  // Máximo de 1 tentativa inicial + 3 retentivas = 4 tentativas totais no dia
  if (tentativasNoDia > maxRetentivas) return false;

  return ((uint32_t)(epochAtual - epochUltimaTentativa) >= intervaloRetrySeg);
}

} // namespace AquarioLogic
