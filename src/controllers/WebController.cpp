#include "controllers/WebController.h"
#include "views/WebViews.h"
#include "network/TelemetryClient.h"
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

WebController::WebController(SystemConfig &cfg, SensorModel &sens, TPAController &tpaCtrl, TempController &temp)
  : server(80), config(cfg), sensores(sens), tpa(tpaCtrl), tempCtrl(temp) {}

void WebController::init() {
  if (!LittleFS.begin(true)) {
    logPrintln("[WEB] Erro ao montar LittleFS!");
  } else {
    logPrintln("[WEB] LittleFS montado com sucesso.");
  }

  server.on("/", HTTP_GET, [this]() {
    if (LittleFS.exists("/index.html")) {
      File f = LittleFS.open("/index.html", "r");
      server.streamFile(f, "text/html");
      f.close();
    } else {
      server.send(404, "text/plain", "index.html nao encontrado");
    }
  });

  server.on("/style.css", HTTP_GET, [this]() {
    if (LittleFS.exists("/style.css")) {
      File f = LittleFS.open("/style.css", "r");
      server.streamFile(f, "text/css");
      f.close();
    }
  });

  server.on("/script.js", HTTP_GET, [this]() {
    if (LittleFS.exists("/script.js")) {
      File f = LittleFS.open("/script.js", "r");
      server.streamFile(f, "application/javascript");
      f.close();
    }
  });

  server.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
  server.on("/api/config", HTTP_GET, [this]() {
    server.send(200, "application/json", WebViews::renderConfigJson(config));
  });

  server.on("/api/config_tpa", HTTP_POST, [this]() { handleSaveConfigTPA(); });
  server.on("/api/config_temp", HTTP_POST, [this]() { handleSaveConfigTemp(); });
  server.on("/api/config_nivel", HTTP_POST, [this]() { handleSaveConfigNivel(); });
  server.on("/api/config_wifi", HTTP_POST, [this]() { handleSaveConfigWiFi(); });
  server.on("/api/wifi_scan", HTTP_GET, [this]() { handleWifiScan(); });
  server.on("/api/config_servidor", HTTP_POST, [this]() { handleSaveConfigServidor(); });
  server.on("/api/config_recuperar_servidor", HTTP_POST, [this]() { handleRecuperarBackupServidor(); });
  server.on("/api/sensores/reconfigurar", HTTP_POST, [this]() { handleReconfigurarSensores(); });

  server.on("/api/bomba", HTTP_GET, [this]() { handleBomba(); });
  server.on("/api/reset_boot", HTTP_POST, [this]() { handleResetBoot(); });

  server.on("/api/logs", HTTP_GET, [this]() {
    String tpaLog = StorageModel::readLogFile("/tpa_history.csv");
    String errLog = StorageModel::readLogFile("/errors.log");

    DynamicJsonDocument respDoc(8192);
    respDoc["tpa_log"] = tpaLog;
    respDoc["err_log"] = errLog;

    String out;
    serializeJson(respDoc, out);
    server.send(200, "application/json", out);
  });

  server.on("/api/logs/clear", HTTP_POST, [this]() {
    if (server.hasArg("tipo")) {
      String tipo = server.arg("tipo");
      if (tipo == "tpa") StorageModel::clearLogFile("/tpa_history.csv");
      else if (tipo == "erro") StorageModel::clearLogFile("/errors.log");
    }
    server.send(200, "application/json", WebViews::renderSuccessJson("Log limpo"));
  });

  server.on("/api/tpa/abort", HTTP_POST, [this]() {
    tpa.interromperManualmente();
    server.send(200, "application/json", WebViews::renderSuccessJson("Operacao interrompida com seguranca"));
  });

  server.on("/api/tpa/start", HTTP_POST, [this]() {
    if (tpa.isEmAndamento()) {
      server.send(400, "application/json", WebViews::renderErrorJson("Ja existe uma operacao em andamento"));
      return;
    }
    tpa.dispararTPAManual();
    server.send(200, "application/json", WebViews::renderSuccessJson("TPA manual iniciada!"));
  });

  server.on("/api/nivel/start", HTTP_POST, [this]() {
    if (tpa.isEmAndamento()) {
      server.send(400, "application/json", WebViews::renderErrorJson("Ja existe uma operacao em andamento"));
      return;
    }
    tpa.dispararReposicaoNivel();
    server.send(200, "application/json", WebViews::renderSuccessJson("Validacao de nivel executada!"));
  });

  server.onNotFound([this]() { handleNotFound(); });

  server.begin();
  logPrintln("[WEB] Servidor HTTP pronto na porta 80");
}

void WebController::handleClient() {
  server.handleClient();

  if (deveReiniciar && ((uint32_t)(millis() - tempoPedidoRestart) >= 1500UL)) {
    ESP.restart();
  }
}

void WebController::handleStatus() {
  server.send(200, "application/json", WebViews::renderStatusJson(sensores, config, tpa, tempCtrl));
}

void WebController::handleReconfigurarSensores() {
  if (tpa.isEmAndamento()) {
    server.send(400, "application/json", WebViews::renderErrorJson("Nao e possivel reconfigurar sensores durante TPA/Reposicao"));
    return;
  }

  DiagnosticoI2C diag = sensores.reconfigurarSensoresI2C();
  StaticJsonDocument<384> doc;
  doc["status"] = (diag.sensorAquarioOk && diag.sensorReservatorioOk) ? "ok" : "alerta";
  doc["aquario_ok"] = diag.sensorAquarioOk;
  doc["reservatorio_ok"] = diag.sensorReservatorioOk;
  doc["dist_aquario"] = diag.distAquarioMm;
  doc["dist_reservatorio"] = diag.distReservatorioMm;

  char msg[180];
  snprintf(msg, sizeof(msg),
           "Sensores I2C reconfigurados! Aquario (0x30): %s (%u mm) | Reservatorio (0x31): %s (%u mm)",
           diag.sensorAquarioOk ? "OK" : "FALHA", diag.distAquarioMm,
           diag.sensorReservatorioOk ? "OK" : "FALHA", diag.distReservatorioMm);
  doc["mensagem"] = msg;

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

// Regra 4 & Regra 8:
// - Salva primeiro no Cartao SD, registra no Historicos Execucao e depois atualiza a memoria interna
// - Aplica imediatamente sem reiniciar o ESP32
void WebController::handleSaveConfigTPA() {
  logPrintln("[WEB] Recebido POST /api/config_tpa");
  esp_task_wdt_reset();

  SystemConfig candidato = config;

  if (server.hasArg("plain") && server.arg("plain").length() > 0) {
    StaticJsonDocument<1024> doc;
    DeserializationError err = deserializeJson(doc, server.arg("plain"));
    if (err) {
      server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
      return;
    }
    candidato.tpa_periodicidade = doc["tpa_periodicidade"] | candidato.tpa_periodicidade;
    strlcpy(candidato.tpa_hora1, doc["tpa_hora1"] | candidato.tpa_hora1, sizeof(candidato.tpa_hora1));
    strlcpy(candidato.tpa_hora2, doc["tpa_hora2"] | candidato.tpa_hora2, sizeof(candidato.tpa_hora2));
    candidato.aq_dist_max_mm = doc["aq_dist_max_mm"] | candidato.aq_dist_max_mm;
    candidato.aq_dist_min_mm = doc["aq_dist_min_mm"] | candidato.aq_dist_min_mm;
    candidato.res_dist_max_mm = doc["res_dist_max_mm"] | candidato.res_dist_max_mm;
    candidato.res_dist_min_mm = doc["res_dist_min_mm"] | candidato.res_dist_min_mm;
    candidato.res_volume_total_l = doc["res_volume_total_l"] | candidato.res_volume_total_l;
    candidato.res_percent_critico = doc["res_percent_critico"] | candidato.res_percent_critico;
    candidato.tempo_max_drenagem_seg = doc["tempo_max_drenagem_seg"] | candidato.tempo_max_drenagem_seg;
    candidato.tempo_max_enchimento_seg = doc["tempo_max_enchimento_seg"] | candidato.tempo_max_enchimento_seg;
    candidato.tempo_pausa_pos_dreno_seg = doc["tempo_pausa_pos_dreno_seg"] | candidato.tempo_pausa_pos_dreno_seg;
    candidato.tempo_estabilizacao_seg = doc["tempo_estabilizacao_seg"] | candidato.tempo_estabilizacao_seg;
    candidato.tolerancia_estabilizacao_mm = doc["tolerancia_estabilizacao_mm"] | candidato.tolerancia_estabilizacao_mm;
  } else if (server.args() > 0) {
    if (server.hasArg("periodicidade")) candidato.tpa_periodicidade = server.arg("periodicidade").toInt();
    if (server.hasArg("hora1")) strlcpy(candidato.tpa_hora1, server.arg("hora1").c_str(), sizeof(candidato.tpa_hora1));
    if (server.hasArg("hora2")) strlcpy(candidato.tpa_hora2, server.arg("hora2").c_str(), sizeof(candidato.tpa_hora2));
    if (server.hasArg("aq_max")) candidato.aq_dist_max_mm = server.arg("aq_max").toInt();
    if (server.hasArg("aq_min")) candidato.aq_dist_min_mm = server.arg("aq_min").toInt();
    if (server.hasArg("res_max")) candidato.res_dist_max_mm = server.arg("res_max").toInt();
    if (server.hasArg("res_min")) candidato.res_dist_min_mm = server.arg("res_min").toInt();
    if (server.hasArg("res_vol")) candidato.res_volume_total_l = server.arg("res_vol").toFloat();
    if (server.hasArg("res_crit")) candidato.res_percent_critico = server.arg("res_crit").toFloat();
    if (server.hasArg("t_dreno")) candidato.tempo_max_drenagem_seg = server.arg("t_dreno").toInt();
    if (server.hasArg("t_enche")) candidato.tempo_max_enchimento_seg = server.arg("t_enche").toInt();
    if (server.hasArg("t_pausa")) candidato.tempo_pausa_pos_dreno_seg = server.arg("t_pausa").toInt();
    if (server.hasArg("t_estab")) candidato.tempo_estabilizacao_seg = server.arg("t_estab").toInt();
    if (server.hasArg("tol_estab")) candidato.tolerancia_estabilizacao_mm = server.arg("tol_estab").toInt();
  } else {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  candidato.proxima_tpa_epoch = TPAController::calcularProximaTPAConfiguracao(
    candidato.tpa_hora1, candidato.tpa_hora2, candidato.tpa_periodicidade, sensores
  );

  String erroSave;
  if (StorageModel::saveConfigExclusivoSD(candidato, erroSave)) {
    config = candidato;
    String dh = sensores.getDataHoraAtual();
    StorageModel::logExecucao(dh.c_str(), "Parametros de TPA atualizados no SD e memoria interna");
    esp_task_wdt_reset();
    server.send(200, "application/json", WebViews::renderSuccessJson("Configuracoes de TPA salvas e aplicadas!"));
  } else {
    String dh = sensores.getDataHoraAtual();
    String msgErr = "Erro ao salvar TPA: " + erroSave;
    StorageModel::logError(dh.c_str(), msgErr.c_str());
    esp_task_wdt_reset();
    server.send(500, "application/json", WebViews::renderErrorJson(msgErr.c_str()));
  }
}

void WebController::handleSaveConfigTemp() {
  logPrintln("[WEB] Recebido POST /api/config_temp");
  esp_task_wdt_reset();

  SystemConfig candidato = config;

  if (server.hasArg("plain") && server.arg("plain").length() > 0) {
    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, server.arg("plain"))) {
      server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
      return;
    }
    if (doc.containsKey("temp_controle_ativo")) {
      candidato.temp_controle_ativo = doc["temp_controle_ativo"];
    }
    candidato.temp_min_liga = doc["temp_min_liga"] | candidato.temp_min_liga;
    candidato.temp_min_desliga = doc["temp_min_desliga"] | candidato.temp_min_desliga;
    candidato.temp_max_liga = doc["temp_max_liga"] | candidato.temp_max_liga;
    candidato.temp_max_desliga = doc["temp_max_desliga"] | candidato.temp_max_desliga;
  } else if (server.args() > 0) {
    if (server.hasArg("ativo")) candidato.temp_controle_ativo = (server.arg("ativo") == "1" || server.arg("ativo") == "true");
    if (server.hasArg("min_liga")) candidato.temp_min_liga = server.arg("min_liga").toFloat();
    if (server.hasArg("min_desliga")) candidato.temp_min_desliga = server.arg("min_desliga").toFloat();
    if (server.hasArg("max_liga")) candidato.temp_max_liga = server.arg("max_liga").toFloat();
    if (server.hasArg("max_desliga")) candidato.temp_max_desliga = server.arg("max_desliga").toFloat();
  } else {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  String erroSave;
  if (StorageModel::saveConfigExclusivoSD(candidato, erroSave)) {
    config = candidato;
    String dh = sensores.getDataHoraAtual();
    StorageModel::logExecucao(dh.c_str(), "Parametros de Temperatura atualizados no SD e memoria interna");
    esp_task_wdt_reset();
    server.send(200, "application/json", WebViews::renderSuccessJson("Configuracoes de temperatura salvas com sucesso!"));
  } else {
    String dh = sensores.getDataHoraAtual();
    String msgErr = "Erro ao salvar Temperatura: " + erroSave;
    StorageModel::logError(dh.c_str(), msgErr.c_str());
    esp_task_wdt_reset();
    server.send(500, "application/json", WebViews::renderErrorJson(msgErr.c_str()));
  }
}

void WebController::handleSaveConfigNivel() {
  logPrintln("[WEB] Recebido POST /api/config_nivel");
  esp_task_wdt_reset();

  SystemConfig candidato = config;

  if (server.hasArg("plain") && server.arg("plain").length() > 0) {
    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, server.arg("plain"))) {
      server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
      return;
    }
    if (doc.containsKey("nivel_auto_ativo")) {
      candidato.nivel_auto_ativo = doc["nivel_auto_ativo"];
    }
    strlcpy(candidato.nivel_hora_validacao, doc["nivel_hora_validacao"] | candidato.nivel_hora_validacao, sizeof(candidato.nivel_hora_validacao));
    candidato.nivel_min_toleravel_mm = doc["nivel_min_toleravel_mm"] | candidato.nivel_min_toleravel_mm;
  } else if (server.args() > 0) {
    if (server.hasArg("ativo")) candidato.nivel_auto_ativo = (server.arg("ativo") == "1" || server.arg("ativo") == "true");
    if (server.hasArg("hora")) strlcpy(candidato.nivel_hora_validacao, server.arg("hora").c_str(), sizeof(candidato.nivel_hora_validacao));
    if (server.hasArg("tolerancia_mm")) candidato.nivel_min_toleravel_mm = server.arg("tolerancia_mm").toInt();
  } else {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  candidato.ultima_validacao_nivel_epoch = 0;

  String erroSave;
  if (StorageModel::saveConfigExclusivoSD(candidato, erroSave)) {
    config = candidato;
    String dh = sensores.getDataHoraAtual();
    StorageModel::logExecucao(dh.c_str(), "Ajustes do Nivel da Agua atualizados no SD e memoria interna");
    esp_task_wdt_reset();
    server.send(200, "application/json", WebViews::renderSuccessJson("Ajustes do nivel da agua salvos com sucesso!"));
  } else {
    String dh = sensores.getDataHoraAtual();
    String msgErr = "Erro ao salvar Nivel: " + erroSave;
    StorageModel::logError(dh.c_str(), msgErr.c_str());
    esp_task_wdt_reset();
    server.send(500, "application/json", WebViews::renderErrorJson(msgErr.c_str()));
  }
}

void WebController::handleSaveConfigWiFi() {
  logPrintln("[WEB] Recebido POST /api/config_wifi");

  if (!server.hasArg("plain")) {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  StaticJsonDocument<512> doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
    return;
  }

  SystemConfig candidato = config;
  const char* novoSsid = doc["wifi_ssid"] | "";
  const char* novaSenha = doc["wifi_pass"] | "";

  if (strlen(novoSsid) > 0) {
    strlcpy(candidato.wifi_ssid, novoSsid, sizeof(candidato.wifi_ssid));
  }
  if (strlen(novaSenha) > 0) {
    strlcpy(candidato.wifi_pass, novaSenha, sizeof(candidato.wifi_pass));
  }

  String erroSave;
  if (StorageModel::saveConfigExclusivoSD(candidato, erroSave)) {
    config = candidato;
    StorageModel::logExecucao(sensores.getDataHoraAtual().c_str(), "Configuracoes de Wi-Fi atualizadas no SD e memoria interna");
    server.send(200, "application/json", WebViews::renderSuccessJson("Configuracoes de Wi-Fi salvas. Reiniciando..."));
    deveReiniciar = true;
    tempoPedidoRestart = millis();
  } else {
    String msgErr = "Erro ao salvar Wi-Fi: " + erroSave;
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), msgErr.c_str());
    server.send(500, "application/json", WebViews::renderErrorJson(msgErr.c_str()));
  }
}

void WebController::handleWifiScan() {
  int n = WiFi.scanNetworks();
  DynamicJsonDocument doc(2048);
  JsonArray redes = doc.to<JsonArray>();

  for (int i = 0; i < n; i++) {
    JsonObject item = redes.createNestedObject();
    item["ssid"] = WiFi.SSID(i);
    item["rssi"] = WiFi.RSSI(i);
  }
  WiFi.scanDelete();

  String resp;
  serializeJson(doc, resp);
  server.send(200, "application/json", resp);
}

void WebController::handleBomba() {
  if (!server.hasArg("tipo") || !server.hasArg("acao")) {
    server.send(400, "application/json", WebViews::renderErrorJson("Parametros tipo/acao ausentes"));
    return;
  }

  String tipo = server.arg("tipo");
  String acao = server.arg("acao");

  if (tipo == "dreno") {
    if (acao == "liga") tpa.ligarBombaDrenagemManual();
    else tpa.desligarBombaDrenagemManual();
  } else if (tipo == "enche") {
    if (acao == "liga") {
      String motivoBloqueio;
      if (!tpa.ligarBombaEnchimentoManual(motivoBloqueio)) {
        server.send(400, "application/json", WebViews::renderErrorJson(motivoBloqueio.c_str()));
        return;
      }
    } else {
      tpa.desligarBombaEnchimentoManual();
    }
  }

  server.send(200, "application/json", WebViews::renderSuccessJson("OK"));
}

void WebController::handleSaveConfigServidor() {
  logPrintln("[WEB] Recebido POST /api/config_servidor");

  if (!server.hasArg("plain")) {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  StaticJsonDocument<512> doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
    return;
  }

  SystemConfig candidato = config;
  if (doc.containsKey("device_nome")) {
    strlcpy(candidato.device_nome, doc["device_nome"] | "", sizeof(candidato.device_nome));
  }
  if (doc.containsKey("servidor_ativo")) {
    candidato.servidor_ativo = doc["servidor_ativo"];
  }
  if (doc.containsKey("servidor_url")) {
    strlcpy(candidato.servidor_url, doc["servidor_url"] | "", sizeof(candidato.servidor_url));
  }

  String erroSave;
  if (StorageModel::saveConfigExclusivoSD(candidato, erroSave)) {
    config = candidato;
    TelemetryClient::init(config);
    String dh = sensores.getDataHoraAtual();
    StorageModel::logExecucao(dh.c_str(), "Integracao com servidor atualizada no SD e memoria interna");
    if (config.servidor_ativo) {
      TelemetryClient::enviarTelemetria(WebViews::renderStatusJson(sensores, config, tpa, tempCtrl));
    }
    server.send(200, "application/json", WebViews::renderSuccessJson("Integracao com servidor atualizada com sucesso!"));
  } else {
    String dh = sensores.getDataHoraAtual();
    String msgErr = "Erro ao salvar Servidor: " + erroSave;
    StorageModel::logError(dh.c_str(), msgErr.c_str());
    server.send(500, "application/json", WebViews::renderErrorJson(msgErr.c_str()));
  }
}

// Regra 7: Recuperar configuracoes do servidor -> grava no SD -> registra no Historicos Execucao -> reinicia ESP
void WebController::handleRecuperarBackupServidor() {
  logPrintln("[WEB] Recebido POST /api/config_recuperar_servidor");
  esp_task_wdt_reset();

  if (tpa.isEmAndamento()) {
    server.send(400, "application/json", WebViews::renderErrorJson("Nao e possivel restaurar backup durante TPA/Reposicao"));
    return;
  }

  String jsonBackup;
  String erroMsg;
  String dh = sensores.getDataHoraAtual();

  if (!TelemetryClient::recuperarBackupConfig(jsonBackup, erroMsg)) {
    String logErr = "Falha ao recuperar backup do servidor: " + erroMsg;
    StorageModel::logError(dh.c_str(), logErr.c_str());
    server.send(502, "application/json", WebViews::renderErrorJson(logErr.c_str()));
    return;
  }

  if (!StorageModel::saveConfigJsonDiretoNoSD(jsonBackup, erroMsg)) {
    String logErr = "Falha ao gravar backup no Cartao SD: " + erroMsg;
    StorageModel::logError(dh.c_str(), logErr.c_str());
    server.send(500, "application/json", WebViews::renderErrorJson(logErr.c_str()));
    return;
  }

  StorageModel::logExecucao(dh.c_str(), "Backup de configuracoes recuperado do servidor e gravado no Cartao SD. Reiniciando...");
  server.send(200, "application/json", WebViews::renderSuccessJson("Backup recuperado e gravado no Cartao SD com sucesso! Reiniciando ESP32..."));

  deveReiniciar = true;
  tempoPedidoRestart = millis();
}

void WebController::handleResetBoot() {
  StorageModel::resetBootCounter(config);
  server.send(200, "application/json", WebViews::renderSuccessJson("Contador zerado"));
}

void WebController::handleNotFound() { server.send(404, "text/plain", "Recurso nao encontrado"); }
