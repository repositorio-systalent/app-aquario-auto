#include <unity.h>
#include <math.h>
#include "../src/logic/AquarioLogic.h"

using namespace AquarioLogic;

// ============================================================================
// SUÍTE 1: SENSORES (NTC 100k Beta 3750 & RESERVATÓRIO)
// ============================================================================
void test_ntc_100k_beta_3750() {
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 25.0f, calcularTemperaturaNTC(100000.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 20.0f, calcularTemperaturaNTC(123500.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 30.0f, calcularTemperaturaNTC(81400.0f));
  TEST_ASSERT_TRUE(isnan(calcularTemperaturaNTC(0.0f)));
  TEST_ASSERT_TRUE(isnan(calcularTemperaturaNTC(-10.0f)));
}

void test_percentual_reservatorio() {
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, calcularPercentualReservatorio(180, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calcularPercentualReservatorio(680, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, calcularPercentualReservatorio(430, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, calcularPercentualReservatorio(150, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calcularPercentualReservatorio(8191, 180, 680));
}

// ============================================================================
// SUÍTE 2: CONTROLE TÉRMICO DE DUPLA VIA
// ============================================================================
void test_controle_termico_aquecimento_e_histerese() {
  DecisaoTermica d1 = avaliarControleTermico(24.7f, true, false, false, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(d1.ligarAquecedor);
  TEST_ASSERT_FALSE(d1.ligarCooler);

  DecisaoTermica d2 = avaliarControleTermico(25.0f, true, false, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(d2.ligarAquecedor);

  DecisaoTermica d3 = avaliarControleTermico(25.3f, true, false, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(d3.ligarAquecedor);
}

void test_controle_termico_resfriamento_e_histerese() {
  DecisaoTermica d1 = avaliarControleTermico(26.9f, true, false, false, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(d1.ligarAquecedor);
  TEST_ASSERT_TRUE(d1.ligarCooler);

  DecisaoTermica d2 = avaliarControleTermico(26.5f, true, false, false, true, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(d2.ligarCooler);

  DecisaoTermica d3 = avaliarControleTermico(26.2f, true, false, false, true, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(d3.ligarCooler);
}

void test_seguranca_termica_tpa_e_sensor_invalido() {
  DecisaoTermica dTpa = avaliarControleTermico(22.0f, true, true, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(dTpa.ligarAquecedor);
  TEST_ASSERT_FALSE(dTpa.ligarCooler);

  DecisaoTermica dErro = avaliarControleTermico(48.0f, true, false, false, true, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(dErro.erroSensor);
  TEST_ASSERT_FALSE(dErro.ligarAquecedor);
  TEST_ASSERT_FALSE(dErro.ligarCooler);

  DecisaoTermica dDesativado = avaliarControleTermico(20.0f, false, false, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(dDesativado.ligarAquecedor);
  TEST_ASSERT_FALSE(dDesativado.ligarCooler);
}

// ============================================================================
// SUÍTE 3: CICLO COMPLETO, RETRY E SEGURANÇA DA TPA
// ============================================================================
void test_tpa_bloqueio_inicio() {
  TEST_ASSERT_TRUE(podeIniciarTPA(false, 300, 680));
  TEST_ASSERT_FALSE(podeIniciarTPA(true, 300, 680));
  TEST_ASSERT_FALSE(podeIniciarTPA(false, 680, 680));
  TEST_ASSERT_FALSE(podeIniciarTPA(false, 8191, 680));
}

void test_tpa_retry_vs_abort_reservatorio() {
  // Reservatório OK e sistema livre -> inicia normalmente
  TEST_ASSERT_EQUAL(TPA_INICIAR_OK, avaliarInicioTPA(false, 330, 680));

  // Operação já em andamento -> ignora chamada duplicada
  TEST_ASSERT_EQUAL(TPA_IGNORAR_OCUPADO, avaliarInicioTPA(true, 330, 680));

  // Leitura inválida (8191 ou 0 mm) -> NÃO descarta o dia, sinaliza RETRY (+15 min)
  TEST_ASSERT_EQUAL(TPA_ADIAR_RETRY_SENSOR, avaliarInicioTPA(false, 8191, 680));
  TEST_ASSERT_EQUAL(TPA_ADIAR_RETRY_SENSOR, avaliarInicioTPA(false, 0, 680));

  // Reservatório realmente vazio (680 mm ou 700 mm >= 680 mm) -> aborta ciclo do horário
  TEST_ASSERT_EQUAL(TPA_ABORTAR_RESERVATORIO_VAZIO, avaliarInicioTPA(false, 680, 680));
  TEST_ASSERT_EQUAL(TPA_ABORTAR_RESERVATORIO_VAZIO, avaliarInicioTPA(false, 700, 680));
}

void test_tpa_etapa_drenagem() {
  TEST_ASSERT_EQUAL(TPA_CONTINUAR, avaliarEtapaDrenagem(160, 185, 10, 30));
  TEST_ASSERT_EQUAL(TPA_FIM_NIVEL_ATINGIDO, avaliarEtapaDrenagem(185, 185, 12, 30));
  TEST_ASSERT_EQUAL(TPA_FIM_TIMEOUT_SEGURANCA, avaliarEtapaDrenagem(165, 185, 30, 30));
  TEST_ASSERT_EQUAL(TPA_CONTINUAR, avaliarEtapaDrenagem(8191, 185, 10, 30));
  TEST_ASSERT_EQUAL(TPA_FIM_TIMEOUT_SEGURANCA, avaliarEtapaDrenagem(8191, 185, 30, 30));
}

void test_tpa_etapa_enchimento() {
  TEST_ASSERT_EQUAL(TPA_CONTINUAR, avaliarEtapaEnchimento(160, 140, 300, 680, 40, 150, 0));
  TEST_ASSERT_EQUAL(TPA_FIM_ERRO_SENSOR, avaliarEtapaEnchimento(8191, 140, 300, 680, 15, 150, 1));
  TEST_ASSERT_EQUAL(TPA_FIM_ERRO_SENSOR, avaliarEtapaEnchimento(0, 140, 300, 680, 15, 150, 1));
  TEST_ASSERT_EQUAL(TPA_FIM_NIVEL_ATINGIDO, avaliarEtapaEnchimento(140, 140, 350, 680, 65, 150, 0));
  TEST_ASSERT_EQUAL(TPA_FIM_RESERVATORIO_VAZIO, avaliarEtapaEnchimento(155, 140, 680, 680, 50, 150, 0));
  TEST_ASSERT_EQUAL(TPA_FIM_TIMEOUT_SEGURANCA, avaliarEtapaEnchimento(150, 140, 400, 680, 150, 150, 0));
}

void test_tpa_estabilizacao_e_pulso_complementar() {
  TEST_ASSERT_FALSE(precisaPulsoComplementarTPA(140, 140, 2));
  TEST_ASSERT_FALSE(precisaPulsoComplementarTPA(142, 140, 2));
  TEST_ASSERT_TRUE(precisaPulsoComplementarTPA(144, 140, 2));
  TEST_ASSERT_FALSE(precisaPulsoComplementarTPA(8191, 140, 2));
}

void test_tpa_agendamento_1x_e_2x_dia() {
  uint32_t baseDia = 1000000UL;
  uint32_t epoch08h00 = baseDia + (8 * 3600);

  uint32_t prox1 = calcularProximoEpochTPA(epoch08h00, 8, 0, 9, 0, 21, 0, 1, false);
  TEST_ASSERT_EQUAL_UINT32(baseDia + (9 * 3600), prox1);

  uint32_t epoch10h00 = baseDia + (10 * 3600);
  uint32_t prox2 = calcularProximoEpochTPA(epoch10h00, 10, 0, 9, 0, 21, 0, 1, false);
  TEST_ASSERT_EQUAL_UINT32(baseDia + (9 * 3600) + 86400UL, prox2);

  uint32_t prox3 = calcularProximoEpochTPA(epoch10h00, 10, 0, 9, 0, 21, 0, 2, false);
  TEST_ASSERT_EQUAL_UINT32(baseDia + (21 * 3600), prox3);

  uint32_t epoch09h00 = baseDia + (9 * 3600);
  uint32_t prox4 = calcularProximoEpochTPA(epoch09h00, 9, 0, 9, 0, 21, 0, 2, true);
  TEST_ASSERT_EQUAL_UINT32(baseDia + (21 * 3600), prox4);

  uint32_t epoch21h30 = baseDia + (21 * 3600) + (30 * 60);
  uint32_t prox5 = calcularProximoEpochTPA(epoch21h30, 21, 30, 9, 0, 21, 0, 2, true);
  TEST_ASSERT_EQUAL_UINT32(baseDia + (9 * 3600) + 86400UL, prox5);
}

// ============================================================================
// SUÍTE 4: SEGURANÇA HIDRÁULICA E TELEMETRIA EXTERNA
// ============================================================================
void test_nivel_trava_seguranca_bomba_manual() {
  TEST_ASSERT_FALSE(bloquearEnchimentoPorNivelAlto(145, 140, 10));
  TEST_ASSERT_FALSE(bloquearEnchimentoPorNivelAlto(140, 140, 10));
  TEST_ASSERT_FALSE(bloquearEnchimentoPorNivelAlto(131, 140, 10));
  TEST_ASSERT_TRUE(bloquearEnchimentoPorNivelAlto(130, 140, 10));
  TEST_ASSERT_TRUE(bloquearEnchimentoPorNivelAlto(120, 140, 10));
  TEST_ASSERT_TRUE(bloquearEnchimentoPorNivelAlto(0, 140, 10));
  TEST_ASSERT_TRUE(bloquearEnchimentoPorNivelAlto(8191, 140, 10));
}

void test_nivel_horario_validacao_diaria() {
  uint32_t baseDia = 1000000UL;
  uint32_t epoch14h59 = baseDia + (14 * 3600) + (59 * 60);
  uint32_t epoch15h00 = baseDia + (15 * 3600);
  uint32_t epoch15h10 = baseDia + (15 * 3600) + (10 * 60);

  TEST_ASSERT_FALSE(deveValidarNivelNoHorario(true, false, epoch14h59, 14, 59, 15, 0, 0));
  TEST_ASSERT_TRUE(deveValidarNivelNoHorario(true, false, epoch15h00, 15, 0, 15, 0, 0));
  TEST_ASSERT_FALSE(deveValidarNivelNoHorario(true, false, epoch15h10, 15, 10, 15, 0, epoch15h00));
  TEST_ASSERT_FALSE(deveValidarNivelNoHorario(true, true, epoch15h00, 15, 0, 15, 0, 0));
  TEST_ASSERT_FALSE(deveValidarNivelNoHorario(false, false, epoch15h00, 15, 0, 15, 0, 0));
}

void test_nivel_disparo_reposicao_evaporacao() {
  TEST_ASSERT_FALSE(precisaReposicaoNivel(145, 140, 10, 300, 680));
  TEST_ASSERT_TRUE(precisaReposicaoNivel(150, 140, 10, 300, 680));
  TEST_ASSERT_TRUE(precisaReposicaoNivel(155, 140, 10, 300, 680));
  TEST_ASSERT_FALSE(precisaReposicaoNivel(155, 140, 10, 680, 680));
  TEST_ASSERT_FALSE(precisaReposicaoNivel(8191, 140, 10, 300, 680));
}

void test_telemetria_push_elegibilidade() {
  // Desativado ou offline -> não envia
  TEST_ASSERT_FALSE(deveEnviarTelemetria(false, true, false, 120000UL, 0UL, 60000UL));
  TEST_ASSERT_FALSE(deveEnviarTelemetria(true, false, false, 120000UL, 0UL, 60000UL));

  // TPA ou reposição em andamento -> bloqueia HTTP para não atrasar bombas
  TEST_ASSERT_FALSE(deveEnviarTelemetria(true, true, true, 120000UL, 0UL, 60000UL));

  // Intervalo ainda não atingido (59s < 60s) -> aguarda
  TEST_ASSERT_FALSE(deveEnviarTelemetria(true, true, false, 119999UL, 60000UL, 60000UL));

  // Condições ideais (>= 60s, Wi-Fi OK, IDLE) -> libera envio
  TEST_ASSERT_TRUE(deveEnviarTelemetria(true, true, false, 120000UL, 60000UL, 60000UL));

  // Wrap-around (rollover) de millis() após 49 dias: 256 ms + 60000 ms = 60256 ms >= 60000 ms
  TEST_ASSERT_TRUE(deveEnviarTelemetria(true, true, false, 60000UL, 0xFFFFFF00UL, 60000UL));
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  // Sensores
  RUN_TEST(test_ntc_100k_beta_3750);
  RUN_TEST(test_percentual_reservatorio);
  // Controle Térmico
  RUN_TEST(test_controle_termico_aquecimento_e_histerese);
  RUN_TEST(test_controle_termico_resfriamento_e_histerese);
  RUN_TEST(test_seguranca_termica_tpa_e_sensor_invalido);
  // Máquina de Estados, Retry e Segurança da TPA
  RUN_TEST(test_tpa_bloqueio_inicio);
  RUN_TEST(test_tpa_retry_vs_abort_reservatorio);
  RUN_TEST(test_tpa_etapa_drenagem);
  RUN_TEST(test_tpa_etapa_enchimento);
  RUN_TEST(test_tpa_estabilizacao_e_pulso_complementar);
  RUN_TEST(test_tpa_agendamento_1x_e_2x_dia);
  // Segurança Hidráulica e Telemetria Externa
  RUN_TEST(test_nivel_trava_seguranca_bomba_manual);
  RUN_TEST(test_nivel_horario_validacao_diaria);
  RUN_TEST(test_nivel_disparo_reposicao_evaporacao);
  RUN_TEST(test_telemetria_push_elegibilidade);
  return UNITY_END();
}