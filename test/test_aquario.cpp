#include <unity.h>
#include <math.h>
#include "logic/AquarioLogic.h"

using namespace AquarioLogic;

void setUp(void) {}
void tearDown(void) {}

void test_termico_liga_aquecedor_abaixo_minimo() {
  DecisaoTermica d = avaliarControleTermico(24.7f, true, false, false, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(d.ligarAquecedor);
  TEST_ASSERT_FALSE(d.ligarCooler);
  TEST_ASSERT_FALSE(d.erroSensor);
}

void test_termico_histerese_mantem_aquecedor_ate_desligar() {
  DecisaoTermica d1 = avaliarControleTermico(25.0f, true, false, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(d1.ligarAquecedor);

  DecisaoTermica d2 = avaliarControleTermico(25.3f, true, false, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(d2.ligarAquecedor);
}

void test_termico_liga_cooler_acima_maximo_e_desliga_na_histerese() {
  DecisaoTermica d1 = avaliarControleTermico(26.9f, true, false, false, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(d1.ligarAquecedor);
  TEST_ASSERT_TRUE(d1.ligarCooler);

  DecisaoTermica d2 = avaliarControleTermico(26.5f, true, false, false, true, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(d2.ligarCooler);

  DecisaoTermica d3 = avaliarControleTermico(26.2f, true, false, false, true, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(d3.ligarCooler);
}

void test_termico_desliga_tudo_durante_tpa_ou_erro_sensor() {
  DecisaoTermica dTpa = avaliarControleTermico(24.0f, true, true, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_FALSE(dTpa.ligarAquecedor);
  TEST_ASSERT_FALSE(dTpa.ligarCooler);

  DecisaoTermica dErr = avaliarControleTermico(-99.0f, true, false, true, false, 24.8f, 25.3f, 26.8f, 26.2f);
  TEST_ASSERT_TRUE(dErr.erroSensor);
  TEST_ASSERT_FALSE(dErr.ligarAquecedor);
}

void test_ntc_10k_beta_3950() {
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 25.0f, calcularTemperaturaNTC(10000.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 20.0f, calcularTemperaturaNTC(12545.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 30.0f, calcularTemperaturaNTC(8026.0f));
  TEST_ASSERT_TRUE(isnan(calcularTemperaturaNTC(0.0f)));
  TEST_ASSERT_TRUE(isnan(calcularTemperaturaNTC(-10.0f)));
}

void test_percentual_reservatorio() {
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, calcularPercentualReservatorio(180, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, calcularPercentualReservatorio(150, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, calcularPercentualReservatorio(430, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calcularPercentualReservatorio(680, 180, 680));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calcularPercentualReservatorio(700, 180, 680));
}

void test_tpa_validacao_inicio_e_retry_sensor() {
  TEST_ASSERT_EQUAL(TPA_INICIAR_OK, avaliarInicioTPA(false, 350, 680));
  TEST_ASSERT_EQUAL(TPA_IGNORAR_OCUPADO, avaliarInicioTPA(true, 350, 680));
  TEST_ASSERT_EQUAL(TPA_ABORTAR_RESERVATORIO_VAZIO, avaliarInicioTPA(false, 680, 680));
  TEST_ASSERT_EQUAL(TPA_ADIAR_RETRY_SENSOR, avaliarInicioTPA(false, 8191, 680));
  TEST_ASSERT_EQUAL(TPA_ADIAR_RETRY_SENSOR, avaliarInicioTPA(false, 0, 680));

  TEST_ASSERT_TRUE(podeIniciarTPA(false, 350, 680));
  TEST_ASSERT_FALSE(podeIniciarTPA(false, 8191, 680));
}

void test_tpa_etapa_drenagem() {
  TEST_ASSERT_EQUAL(TPA_CONTINUAR, avaliarEtapaDrenagem(160, 175, 10, 60));
  TEST_ASSERT_EQUAL(TPA_FIM_NIVEL_ATINGIDO, avaliarEtapaDrenagem(175, 175, 10, 60));
  TEST_ASSERT_EQUAL(TPA_FIM_TIMEOUT_SEGURANCA, avaliarEtapaDrenagem(160, 175, 60, 60));
}

void test_tpa_etapa_enchimento_prioridade_seguranca() {
  TEST_ASSERT_EQUAL(TPA_CONTINUAR, avaliarEtapaEnchimento(160, 149, 350, 680, 20, 150, 0));
  TEST_ASSERT_EQUAL(TPA_FIM_NIVEL_ATINGIDO, avaliarEtapaEnchimento(149, 149, 350, 680, 20, 150, 0));
  TEST_ASSERT_EQUAL(TPA_FIM_RESERVATORIO_VAZIO, avaliarEtapaEnchimento(160, 149, 680, 680, 20, 150, 0));
  TEST_ASSERT_EQUAL(TPA_FIM_TIMEOUT_SEGURANCA, avaliarEtapaEnchimento(160, 149, 350, 680, 150, 150, 0));
  TEST_ASSERT_EQUAL(TPA_FIM_ERRO_SENSOR, avaliarEtapaEnchimento(8191, 149, 350, 680, 10, 150, 1));
  TEST_ASSERT_EQUAL(TPA_FIM_ERRO_SENSOR, avaliarEtapaEnchimento(0, 149, 350, 680, 10, 150, 1));
}

void test_tpa_estabilizacao_pulso_complementar() {
  TEST_ASSERT_FALSE(precisaPulsoComplementarTPA(149, 149, 2));
  TEST_ASSERT_FALSE(precisaPulsoComplementarTPA(151, 149, 2));
  TEST_ASSERT_TRUE(precisaPulsoComplementarTPA(152, 149, 2));
  TEST_ASSERT_FALSE(precisaPulsoComplementarTPA(8191, 149, 2));
}

void test_agendamento_1x_e_2x_ao_dia() {
  uint32_t base = 1700000000UL - (1700000000UL % 86400UL);
  uint32_t agora = base + 8 * 3600;

  uint32_t prox1 = calcularProximoEpochTPA(agora, 8, 0, 9, 0, 21, 0, 1, false);
  TEST_ASSERT_EQUAL_UINT32(base + 9 * 3600, prox1);

  uint32_t prox2 = calcularProximoEpochTPA(agora, 8, 0, 9, 0, 21, 0, 2, true);
  TEST_ASSERT_EQUAL_UINT32(base + 9 * 3600, prox2);

  uint32_t agoraTarde = base + 10 * 3600;
  uint32_t prox3 = calcularProximoEpochTPA(agoraTarde, 10, 0, 9, 0, 21, 0, 2, true);
  TEST_ASSERT_EQUAL_UINT32(base + 21 * 3600, prox3);
}

void test_trava_transbordo_bomba_manual() {
  TEST_ASSERT_FALSE(bloquearEnchimentoPorNivelAlto(149, 149, 10));
  TEST_ASSERT_FALSE(bloquearEnchimentoPorNivelAlto(140, 149, 10));
  TEST_ASSERT_TRUE(bloquearEnchimentoPorNivelAlto(139, 149, 10));
  TEST_ASSERT_TRUE(bloquearEnchimentoPorNivelAlto(8191, 149, 10));
}

void test_reposicao_nivel_evaporacao() {
  TEST_ASSERT_FALSE(precisaReposicaoNivel(150, 149, 2, 300, 680));
  TEST_ASSERT_TRUE(precisaReposicaoNivel(151, 149, 2, 300, 680));
  TEST_ASSERT_FALSE(precisaReposicaoNivel(155, 149, 2, 680, 680));
}

void test_leds_diagnostico_e_throttle_log_vl53l0x() {
  EstadoLedsSistema lSdOn = avaliarLedsSistema(false, true, true, true, 300, 680, 70.0f, 15.0f);
  TEST_ASSERT_TRUE(lSdOn.vermelho);
  TEST_ASSERT_FALSE(lSdOn.amarelo);
  TEST_ASSERT_FALSE(lSdOn.verde);

  EstadoLedsSistema lSdOff = avaliarLedsSistema(false, true, true, false, 300, 680, 70.0f, 15.0f);
  TEST_ASSERT_FALSE(lSdOff.vermelho);

  EstadoLedsSistema lSens = avaliarLedsSistema(true, false, true, true, 300, 680, 70.0f, 15.0f);
  TEST_ASSERT_TRUE(lSens.vermelho);

  EstadoLedsSistema lWifi = avaliarLedsSistema(true, true, false, true, 300, 680, 70.0f, 15.0f);
  TEST_ASSERT_FALSE(lWifi.vermelho);
  TEST_ASSERT_TRUE(lWifi.amarelo);
  TEST_ASSERT_FALSE(lWifi.verde);

  EstadoLedsSistema lOk = avaliarLedsSistema(true, true, true, true, 300, 680, 70.0f, 15.0f);
  TEST_ASSERT_FALSE(lOk.vermelho);
  TEST_ASSERT_FALSE(lOk.amarelo);
  TEST_ASSERT_TRUE(lOk.verde);

  uint32_t dia1 = 20000UL * 86400UL + 3600UL;
  uint32_t dia2 = 20001UL * 86400UL + 3600UL;
  TEST_ASSERT_FALSE(deveRegistrarErroSensorDiario(9, 10, dia1, 0));
  TEST_ASSERT_TRUE(deveRegistrarErroSensorDiario(10, 10, dia1, 0));
  TEST_ASSERT_FALSE(deveRegistrarErroSensorDiario(10, 10, dia1, 20000UL));
  TEST_ASSERT_TRUE(deveRegistrarErroSensorDiario(10, 10, dia2, 20000UL));
}

void test_autocura_selecao_fonte_config() {
  TEST_ASSERT_EQUAL(CFG_FONTE_SD_PRINCIPAL, selecionarFonteConfiguracao(true, true, true, true, true));
  TEST_ASSERT_EQUAL(CFG_FONTE_SD_BACKUP, selecionarFonteConfiguracao(true, false, true, true, true));
  TEST_ASSERT_EQUAL(CFG_FONTE_FLASH_PRINCIPAL, selecionarFonteConfiguracao(false, false, false, true, true));
  TEST_ASSERT_EQUAL(CFG_FONTE_FLASH_BACKUP, selecionarFonteConfiguracao(false, false, false, false, true));
  TEST_ASSERT_EQUAL(CFG_FONTE_NENHUMA, selecionarFonteConfiguracao(false, false, false, false, false));
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_termico_liga_aquecedor_abaixo_minimo);
  RUN_TEST(test_termico_histerese_mantem_aquecedor_ate_desligar);
  RUN_TEST(test_termico_liga_cooler_acima_maximo_e_desliga_na_histerese);
  RUN_TEST(test_termico_desliga_tudo_durante_tpa_ou_erro_sensor);
  RUN_TEST(test_ntc_10k_beta_3950);
  RUN_TEST(test_percentual_reservatorio);
  RUN_TEST(test_tpa_validacao_inicio_e_retry_sensor);
  RUN_TEST(test_tpa_etapa_drenagem);
  RUN_TEST(test_tpa_etapa_enchimento_prioridade_seguranca);
  RUN_TEST(test_tpa_estabilizacao_pulso_complementar);
  RUN_TEST(test_agendamento_1x_e_2x_ao_dia);
  RUN_TEST(test_trava_transbordo_bomba_manual);
  RUN_TEST(test_reposicao_nivel_evaporacao);
  RUN_TEST(test_leds_diagnostico_e_throttle_log_vl53l0x);
  RUN_TEST(test_autocura_selecao_fonte_config);
  return UNITY_END();
}
