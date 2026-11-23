#include "TPAController.h"
#include "logic/AquarioLogic.h"

TPAController::TPAController(SystemConfig &cfg, SensorModel &sens)
  : config(cfg), sensores(sens), estado(IDLE), tempoInicioEtapa(0), ultimoCheckMinuto(0) {}

static uint32_t duracaoDrenagemReal = 0;
static uint16_t nivelDrenagemRealMm = 0;
static String motivoDrenagemReal = "";
static uint32_t tempoTotalEnchimento = 0;

void TPAController::init() {
  pinMode(PIN_RELE_DRENAGEM, OUTPUT);
  pinMode(PIN_RELE_ENCHIMENTO, OUTPUT);
  pinMode(PIN_RELE_RESERVA1, OUTPUT);
  pinMode(PIN_RELE_RESERVA2, OUTPUT);

  pinMode(PIN_LED_VERMELHO, OUTPUT);
  pinMode(PIN_LED_AMARELO, OUTPUT);
  pinMode(PIN_LED_VERDE, OUTPUT);

  digitalWrite(PIN_RELE_DRENAGEM, HIGH);
  digitalWrite(PIN_RELE_ENCHIMENTO, HIGH);
  digitalWrite(PIN_RELE_RESERVA1, HIGH);
  digitalWrite(PIN_RELE_RESERVA2, HIGH);

  digitalWrite(PIN_LED_VERMELHO, LOW);
  digitalWrite(PIN_LED_AMARELO, LOW);
  digitalWrite(PIN_LED_VERDE, LOW);

  uint32_t agoraEpoch = sensores.getEpochAtual();

  if (config.proxima_tpa_epoch == 0) {
    config.proxima_tpa_epoch = calcularProximaTPAConfiguracao(
      config.tpa_hora1, config.tpa_hora2, config.tpa_periodicidade, sensores
    );
    StorageModel::saveConfig(config);
  } else if (agoraEpoch >= config.proxima_tpa_epoch) {
    logPrintln("[TPA-SEGURANCA] TPA pendente detectada no boot!");
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), "TPA pendente executada no Boot");
    dispararTPA();
  }
}

void TPAController::atualizarLedsReservatorio() {
  uint16_t distRes = sensores.getDistanciaReservatorio();
  if (distRes == 0 || distRes >= 8000) return; // Ignora falha momentânea de I2C

  float percRes = sensores.getPercentualReservatorio(config);

  if (distRes >= config.res_dist_min_mm) {
    digitalWrite(PIN_LED_VERMELHO, HIGH);
    digitalWrite(PIN_LED_AMARELO, LOW);
    digitalWrite(PIN_LED_VERDE, LOW);
  } else if (percRes <= config.res_percent_critico) {
    digitalWrite(PIN_LED_VERMELHO, LOW);
    digitalWrite(PIN_LED_AMARELO, HIGH);
    digitalWrite(PIN_LED_VERDE, LOW);
  } else {
    digitalWrite(PIN_LED_VERMELHO, LOW);
    digitalWrite(PIN_LED_AMARELO, LOW);
    digitalWrite(PIN_LED_VERDE, HIGH);
  }
}

void TPAController::iniciarEnchimentoComEstabilizacao(bool modoReposicao) {
  reposicaoNivelEmAndamento = modoReposicao;
  tempoTotalEnchimento = 0;
  tempoInicioEtapa = millis();
  estado = ENCHENDO;
  digitalWrite(PIN_RELE_ENCHIMENTO, LOW);
}

void TPAController::dispararTPA() {
  uint16_t distRes = sensores.getDistanciaReservatorio();
  if (!AquarioLogic::podeIniciarTPA(estado != IDLE, distRes, config.res_dist_min_mm)) {
    if (estado == IDLE) {
      logPrintln("[TPA-BLOQUEIO] Reservatorio vazio! TPA abortada por seguranca.");
      StorageModel::logError(sensores.getDataHoraAtual().c_str(), "TPA abortada: Reservatorio vazio");
      recalcularProximaTPAAposCiclo();
    }
    return;
  }

  logPrintln("[TPA] Iniciando drenagem do aquario...");
  reposicaoNivelEmAndamento = false;
  tempoTotalEnchimento = 0;
  tempoInicioEtapa = millis();
  estado = DRENANDO;
  digitalWrite(PIN_RELE_DRENAGEM, LOW);
}

void TPAController::dispararReposicaoNivel() {
  uint16_t distAq = sensores.getDistanciaAquario();
  uint16_t distRes = sensores.getDistanciaReservatorio();

  if (!AquarioLogic::podeIniciarTPA(estado != IDLE, distRes, config.res_dist_min_mm)) {
    if (estado == IDLE) {
      logPrintln("[NIVEL-BLOQUEIO] Reservatorio vazio! Reposicao de nivel cancelada.");
      StorageModel::logError(sensores.getDataHoraAtual().c_str(), "Reposicao de nivel abortada: Reservatorio vazio");
    }
    return;
  }

  if (!AquarioLogic::precisaReposicaoNivel(
        distAq, config.aq_dist_max_mm, config.nivel_min_toleravel_mm,
        distRes, config.res_dist_min_mm)) {
    logPrintf("[NIVEL] Nivel OK (%u mm <= alvo %u + tol %u mm). Reposicao desnecessaria.\n",
              distAq, config.aq_dist_max_mm, config.nivel_min_toleravel_mm);
    return;
  }

  logPrintf("[NIVEL] Nivel baixo detectado (%u mm). Iniciando reposicao ate %u mm com estabilizacao...\n",
            distAq, config.aq_dist_max_mm);
  iniciarEnchimentoComEstabilizacao(true);
}

void TPAController::abortar() {
  digitalWrite(PIN_RELE_DRENAGEM, HIGH);
  digitalWrite(PIN_RELE_ENCHIMENTO, HIGH);
  reposicaoNivelEmAndamento = false;
  tpaManualEmAndamento = false;
  estado = IDLE;
}

void TPAController::ligarBombaDrenagemManual() {
  digitalWrite(PIN_RELE_DRENAGEM, LOW);
}

void TPAController::desligarBombaDrenagemManual() {
  digitalWrite(PIN_RELE_DRENAGEM, HIGH);
}

bool TPAController::ligarBombaEnchimentoManual(String &motivoBloqueio) {
  if (estado != IDLE) {
    motivoBloqueio = "Existe uma operacao automatica em andamento (" + getNomeEstado() + ").";
    return false;
  }

  uint16_t distAq = sensores.getDistanciaAquario();
  if (AquarioLogic::bloquearEnchimentoPorNivelAlto(distAq, config.aq_dist_max_mm, MARGEM_SEGURANCA_TRANSBORDO_MM)) {
    char msg[160];
    snprintf(msg, sizeof(msg),
             "ALERTA DE SEGURANCA: Nao e seguro ligar a bomba de enchimento! Nivel atual (%u mm) esta 1 cm ou mais acima do maximo toleravel (%u mm).",
             distAq, config.aq_dist_max_mm);
    motivoBloqueio = String(msg);
    logPrintln("[BOMBA-BLOQUEIO] " + motivoBloqueio);
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), msg);
    return false;
  }

  digitalWrite(PIN_RELE_ENCHIMENTO, LOW);
  return true;
}

void TPAController::desligarBombaEnchimentoManual() {
  digitalWrite(PIN_RELE_ENCHIMENTO, HIGH);
}

uint32_t TPAController::calcularProximaTPAConfiguracao(const char* hora1Str, const char* hora2Str, int periodicidade, SensorModel &sens) {
  RtcDateTime agora = sens.getDateTimeAtual();
  int h1 = 9, m1 = 0, h2 = 21, m2 = 0;
  sscanf(hora1Str, "%d:%d", &h1, &m1);
  sscanf(hora2Str, "%d:%d", &h2, &m2);

  return AquarioLogic::calcularProximoEpochTPA(
    agora.TotalSeconds(), agora.Hour(), agora.Minute(), h1, m1, h2, m2, periodicidade, false
  );
}

void TPAController::recalcularProximaTPAAposCiclo() {
  RtcDateTime agora = sensores.getDateTimeAtual();
  int h1 = 9, m1 = 0, h2 = 21, m2 = 0;
  sscanf(config.tpa_hora1, "%d:%d", &h1, &m1);
  sscanf(config.tpa_hora2, "%d:%d", &h2, &m2);

  config.proxima_tpa_epoch = AquarioLogic::calcularProximoEpochTPA(
    agora.TotalSeconds(), agora.Hour(), agora.Minute(), h1, m1, h2, m2, config.tpa_periodicidade, true
  );
  StorageModel::saveConfig(config);
}

void TPAController::finalizarCicloTPA(uint32_t tempoEnche, uint16_t nivelEncheMm, const char* motivoEnche) {
  // Se foi reposição de evaporação, registra conclusão sem alterar o agendamento nem o histórico de TPA
  if (reposicaoNivelEmAndamento) {
    reposicaoNivelEmAndamento = false;
    logPrintf("[NIVEL] Reposicao de nivel concluida (%lu s totais) -> Nivel final: %u mm (%s)\n",
              tempoEnche, nivelEncheMm, motivoEnche);
    estado = IDLE;
    return;
  }

  config.vol_ultima_tpa = 1.0;

  StorageModel::logTPA(
    sensores.getDataHoraAtual().c_str(),
    duracaoDrenagemReal,
    nivelDrenagemRealMm,
    motivoDrenagemReal.c_str(),
    tempoEnche,
    nivelEncheMm,
    motivoEnche
  );

  if (tpaManualEmAndamento) {
    config.ultima_tpa_epoch = sensores.getEpochAtual();
    tpaManualEmAndamento = false;
    StorageModel::saveConfig(config);
    logPrintln("[TPA] Ciclo manual concluido. Agendamento programado mantido sem alteracoes.");
  } else {
    config.ultima_tpa_epoch = config.proxima_tpa_epoch;
    recalcularProximaTPAAposCiclo();
  }

  estado = IDLE;
}

void TPAController::update() {
  atualizarLedsReservatorio();

  uint32_t agoraLoopMs = millis();
  if (estado == IDLE && ((uint32_t)(agoraLoopMs - ultimoCheckMinuto) >= 15000UL || ultimoCheckMinuto == 0)) {
    ultimoCheckMinuto = agoraLoopMs;
    uint32_t agoraEpoch = sensores.getEpochAtual();

    // Prioridade 1: Agendamento de TPA completa
    if (config.proxima_tpa_epoch > 0 && agoraEpoch >= config.proxima_tpa_epoch) {
      logPrintln("[TPA] Horario alcancado pelo RTC.");
      dispararTPA();
    }
    // Prioridade 2: Validação diária de nível por evaporação (somente se nenhuma TPA iniciou)
    else if (estado == IDLE) {
      RtcDateTime agoraDt = sensores.getDateTimeAtual();
      int hNiv = 15, mNiv = 0;
      sscanf(config.nivel_hora_validacao, "%d:%d", &hNiv, &mNiv);

      if (AquarioLogic::deveValidarNivelNoHorario(
            config.nivel_auto_ativo, false, agoraEpoch,
            agoraDt.Hour(), agoraDt.Minute(), hNiv, mNiv,
            config.ultima_validacao_nivel_epoch)) {
        config.ultima_validacao_nivel_epoch = agoraEpoch;
        StorageModel::saveConfig(config);
        dispararReposicaoNivel();
      }
    }
  }

  // Etapa 1: Drenagem (exclusiva da TPA)
  if (estado == DRENANDO) {
    uint32_t segDecorridos = (uint32_t)(millis() - tempoInicioEtapa) / 1000UL;
    uint16_t distAq = sensores.getDistanciaAquario();

    AquarioLogic::MotivoFimEtapaTPA resDreno = AquarioLogic::avaliarEtapaDrenagem(
      distAq, config.aq_dist_min_mm, segDecorridos, config.tempo_max_drenagem_seg
    );

    if (resDreno != AquarioLogic::TPA_CONTINUAR) {
      digitalWrite(PIN_RELE_DRENAGEM, HIGH);
      duracaoDrenagemReal = segDecorridos;
      nivelDrenagemRealMm = distAq;
      motivoDrenagemReal = (resDreno == AquarioLogic::TPA_FIM_NIVEL_ATINGIDO) ? "NIVEL_MINIMO" : "TIMEOUT_SEGURANCA";
      logPrintf("[TPA] Drenagem finalizada por %s (%lu s) - Nivel: %u mm\n",
                motivoDrenagemReal.c_str(), segDecorridos, distAq);

      logPrintf("[TPA] Aguardando %u s para escoamento final do sifao...\n", config.tempo_pausa_pos_dreno_seg);
      tempoInicioEtapa = millis();
      estado = PAUSA_POS_DRENO;
    }
  }
  // Etapa 1.5: Pausa configurável após drenagem
  else if (estado == PAUSA_POS_DRENO) {
    uint32_t segPausa = (uint32_t)(millis() - tempoInicioEtapa) / 1000UL;

    if (segPausa >= config.tempo_pausa_pos_dreno_seg) {
      logPrintln("[TPA] Pausa concluida. Iniciando reposicao de agua...");
      iniciarEnchimentoComEstabilizacao(false);
    }
  }
  // Etapa 2: Enchimento (compartilhado entre TPA e Reposição de Nível)
  else if (estado == ENCHENDO) {
    uint32_t segDecorridos = (uint32_t)(millis() - tempoInicioEtapa) / 1000UL;
    uint16_t distAq = sensores.getDistanciaAquario();
    uint16_t distRes = sensores.getDistanciaReservatorio();

    AquarioLogic::MotivoFimEtapaTPA resEnche = AquarioLogic::avaliarEtapaEnchimento(
      distAq, config.aq_dist_max_mm, distRes, config.res_dist_min_mm,
      tempoTotalEnchimento + segDecorridos, config.tempo_max_enchimento_seg
    );

    if (resEnche != AquarioLogic::TPA_CONTINUAR) {
      digitalWrite(PIN_RELE_ENCHIMENTO, HIGH);
      tempoTotalEnchimento += segDecorridos;

      const char* prefixo = reposicaoNivelEmAndamento ? "[NIVEL]" : "[TPA]";

      if (resEnche == AquarioLogic::TPA_FIM_NIVEL_ATINGIDO) {
        logPrintf("%s Nivel alvo atingido (%u mm). Estabilizando por %u s...\n",
                  prefixo, distAq, config.tempo_estabilizacao_seg);
        tempoInicioEtapa = millis();
        estado = ESTABILIZANDO;
      } else {
        const char* motivo = (resEnche == AquarioLogic::TPA_FIM_RESERVATORIO_VAZIO) ? "RESERVATORIO_VAZIO" : "TIMEOUT_SEGURANCA";
        logPrintf("%s Enchimento finalizado por %s (%lu s totais) - Nivel: %u mm\n",
                  prefixo, motivo, tempoTotalEnchimento, distAq);
        finalizarCicloTPA(tempoTotalEnchimento, distAq, motivo);
      }
    }
  }
  // Etapa 3: Estabilização pós-enchimento com compensação de vasos comunicantes
  else if (estado == ESTABILIZANDO) {
    uint32_t segEstab = (uint32_t)(millis() - tempoInicioEtapa) / 1000UL;

    if (segEstab >= config.tempo_estabilizacao_seg) {
      uint16_t distAqEstabilizada = sensores.getDistanciaAquario();
      const char* prefixo = reposicaoNivelEmAndamento ? "[NIVEL]" : "[TPA]";

      if (AquarioLogic::precisaPulsoComplementarTPA(distAqEstabilizada, config.aq_dist_max_mm, config.tolerancia_estabilizacao_mm)) {
        logPrintf("%s Nivel estabilizou em %u mm (alvo %u + tol %u mm). Acionando pulso complementar...\n",
                  prefixo, distAqEstabilizada, config.aq_dist_max_mm, config.tolerancia_estabilizacao_mm);
        tempoInicioEtapa = millis();
        estado = ENCHENDO;
        digitalWrite(PIN_RELE_ENCHIMENTO, LOW);
      } else {
        logPrintf("%s Enchimento concluido e estabilizado em %u mm (%lu s totais)\n",
                  prefixo, distAqEstabilizada, tempoTotalEnchimento);
        finalizarCicloTPA(tempoTotalEnchimento, distAqEstabilizada, "NIVEL_MAXIMO_ESTABILIZADO");
      }
    }
  }
}

void TPAController::interromperManualmente() {
  if (estado == IDLE) return;

  String etapaAnterior = getNomeEstado();
  bool eraReposicao = reposicaoNivelEmAndamento;

  digitalWrite(PIN_RELE_DRENAGEM, HIGH);
  digitalWrite(PIN_RELE_ENCHIMENTO, HIGH);
  reposicaoNivelEmAndamento = false;
  estado = IDLE;

  String msg = String(eraReposicao ? "Reposicao de nivel" : "TPA") + " interrompida manualmente durante a etapa: " + etapaAnterior;
  logPrintln("[TPA-ABORT] " + msg);
  StorageModel::logError(sensores.getDataHoraAtual().c_str(), msg.c_str());

  if (eraReposicao) {
    return;
  }

  if (tpaManualEmAndamento) {
    tpaManualEmAndamento = false;
  } else {
    recalcularProximaTPAAposCiclo();
  }
}

String TPAController::getNomeEstado() const {
  if (reposicaoNivelEmAndamento) {
    switch (estado) {
      case ENCHENDO: return "REPONDO NÍVEL";
      case ESTABILIZANDO: return "ESTABILIZANDO NÍVEL";
      default: return "OCIOSO";
    }
  }

  switch (estado) {
    case DRENANDO: return "DRENANDO";
    case PAUSA_POS_DRENO: return "AGUARDANDO SIFÃO";
    case ENCHENDO: return "ENCHENDO";
    case ESTABILIZANDO: return "ESTABILIZANDO NÍVEL";
    case ALARME_ERRO: return "ALARME DE ERRO";
    default: return "OCIOSO";
  }
}

void TPAController::dispararTPAManual() {
  uint16_t distRes = sensores.getDistanciaReservatorio();
  if (!AquarioLogic::podeIniciarTPA(estado != IDLE, distRes, config.res_dist_min_mm)) {
    if (estado == IDLE) {
      logPrintln("[TPA-BLOQUEIO] Reservatorio vazio! TPA manual abortada por seguranca.");
      StorageModel::logError(sensores.getDataHoraAtual().c_str(), "TPA manual abortada: Reservatorio vazio");
    }
    return;
  }

  logPrintln("[TPA] Iniciando TPA MANUAL a pedido do usuario...");
  reposicaoNivelEmAndamento = false;
  tpaManualEmAndamento = true;
  tempoTotalEnchimento = 0;
  tempoInicioEtapa = millis();
  estado = DRENANDO;
  digitalWrite(PIN_RELE_DRENAGEM, LOW);
}

String TPAController::getDataUltimaTPA() { return sensores.formatarDataHora(config.ultima_tpa_epoch); }
String TPAController::getDataProximaTPA() { return sensores.formatarDataHora(config.proxima_tpa_epoch); }