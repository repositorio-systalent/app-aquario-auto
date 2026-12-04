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

void WebController::handleSaveConfigTPA() {
  logPrintln("[WEB] Recebido POST /api/config_tpa");
  esp_task_wdt_reset();

  if (server.hasArg("plain") && server.arg("plain").length() > 0) {
    StaticJsonDocument<1024> doc;
    DeserializationError err = deserializeJson(doc, server.arg("plain"));
    if (err) {
      server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
      return;
    }
    config.tpa_periodicidade = doc["tpa_periodicidade"] | config.tpa_periodicidade;
    strlcpy(config.tpa_hora1, doc["tpa_hora1"] | config.tpa_hora1, sizeof(config.tpa_hora1));
    strlcpy(config.tpa_hora2, doc["tpa_hora2"] | config.tpa_hora2, sizeof(config.tpa_hora2));
    config.aq_dist_max_mm = doc["aq_dist_max_mm"] | config.aq_dist_max_mm;
    config.aq_dist_min_mm = doc["aq_dist_min_mm"] | config.aq_dist_min_mm;
    config.res_dist_max_mm = doc["res_dist_max_mm"] | config.res_dist_max_mm;
    config.res_dist_min_mm = doc["res_dist_min_mm"] | config.res_dist_min_mm;
    config.res_volume_total_l = doc["res_volume_total_l"] | config.res_volume_total_l;
    config.res_percent_critico = doc["res_percent_critico"] | config.res_percent_critico;
    config.tempo_max_drenagem_seg = doc["tempo_max_drenagem_seg"] | config.tempo_max_drenagem_seg;
    config.tempo_max_enchimento_seg = doc["tempo_max_enchimento_seg"] | config.tempo_max_enchimento_seg;
    config.tempo_pausa_pos_dreno_seg = doc["tempo_pausa_pos_dreno_seg"] | config.tempo_pausa_pos_dreno_seg;
    config.tempo_estabilizacao_seg = doc["tempo_estabilizacao_seg"] | config.tempo_estabilizacao_seg;
    config.tolerancia_estabilizacao_mm = doc["tolerancia_estabilizacao_mm"] | config.tolerancia_estabilizacao_mm;
  } else if (server.args() > 0) {
    // Fallback para requisições form URL-encoded / query params (compatível com servidor antigo)
    if (server.hasArg("periodicidade")) config.tpa_periodicidade = server.arg("periodicidade").toInt();
    if (server.hasArg("hora1")) strlcpy(config.tpa_hora1, server.arg("hora1").c_str(), sizeof(config.tpa_hora1));
    if (server.hasArg("hora2")) strlcpy(config.tpa_hora2, server.arg("hora2").c_str(), sizeof(config.tpa_hora2));
    if (server.hasArg("aq_max")) config.aq_dist_max_mm = server.arg("aq_max").toInt();
    if (server.hasArg("aq_min")) config.aq_dist_min_mm = server.arg("aq_min").toInt();
    if (server.hasArg("res_max")) config.res_dist_max_mm = server.arg("res_max").toInt();
    if (server.hasArg("res_min")) config.res_dist_min_mm = server.arg("res_min").toInt();
    if (server.hasArg("res_vol")) config.res_volume_total_l = server.arg("res_vol").toFloat();
    if (server.hasArg("res_crit")) config.res_percent_critico = server.arg("res_crit").toFloat();
    if (server.hasArg("t_dreno")) config.tempo_max_drenagem_seg = server.arg("t_dreno").toInt();
    if (server.hasArg("t_enche")) config.tempo_max_enchimento_seg = server.arg("t_enche").toInt();
    if (server.hasArg("t_pausa")) config.tempo_pausa_pos_dreno_seg = server.arg("t_pausa").toInt();
    if (server.hasArg("t_estab")) config.tempo_estabilizacao_seg = server.arg("t_estab").toInt();
    if (server.hasArg("tol_estab")) config.tolerancia_estabilizacao_mm = server.arg("tol_estab").toInt();
  } else {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  config.proxima_tpa_epoch = TPAController::calcularProximaTPAConfiguracao(
    config.tpa_hora1, config.tpa_hora2, config.tpa_periodicidade, sensores
  );

  bool ok = StorageModel::saveConfig(config);
  esp_task_wdt_reset();

  if (ok) {
    logPrintf("[TPA-CFG] Salvo: aq_max=%u | aq_min=%u | hora1=%s\n",
              config.aq_dist_max_mm, config.aq_dist_min_mm, config.tpa_hora1);
    server.send(200, "application/json", WebViews::renderSuccessJson("Configuracoes de TPA salvas e aplicadas!"));
  } else {
    server.send(500, "application/json", WebViews::renderErrorJson("Falha ao gravar configuracoes de TPA"));
  }
}

void WebController::handleSaveConfigTemp() {
  logPrintln("[WEB] Recebido POST /api/config_temp");
  esp_task_wdt_reset();

  if (server.hasArg("plain") && server.arg("plain").length() > 0) {
    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, server.arg("plain"))) {
      server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
      return;
    }
    if (doc.containsKey("temp_controle_ativo")) {
      config.temp_controle_ativo = doc["temp_controle_ativo"];
    }
    config.temp_min_liga = doc["temp_min_liga"] | config.temp_min_liga;
    config.temp_min_desliga = doc["temp_min_desliga"] | config.temp_min_desliga;
    config.temp_max_liga = doc["temp_max_liga"] | config.temp_max_liga;
    config.temp_max_desliga = doc["temp_max_desliga"] | config.temp_max_desliga;
  } else if (server.args() > 0) {
    if (server.hasArg("ativo")) config.temp_controle_ativo = (server.arg("ativo") == "1" || server.arg("ativo") == "true");
    if (server.hasArg("min_liga")) config.temp_min_liga = server.arg("min_liga").toFloat();
    if (server.hasArg("min_desliga")) config.temp_min_desliga = server.arg("min_desliga").toFloat();
    if (server.hasArg("max_liga")) config.temp_max_liga = server.arg("max_liga").toFloat();
    if (server.hasArg("max_desliga")) config.temp_max_desliga = server.arg("max_desliga").toFloat();
  } else {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  bool ok = StorageModel::saveConfig(config);
  esp_task_wdt_reset();

  if (ok) {
    logPrintf("[TEMP-CFG] Salvo: Ativo=%d | Aquec: %.1f->%.1f | Cooler: %.1f->%.1f\n",
              config.temp_controle_ativo, config.temp_min_liga, config.temp_min_desliga,
              config.temp_max_liga, config.temp_max_desliga);
    server.send(200, "application/json", WebViews::renderSuccessJson("Configuracoes de temperatura salvas com sucesso!"));
  } else {
    server.send(500, "application/json", WebViews::renderErrorJson("Falha ao gravar configuracoes de temperatura"));
  }
}

void WebController::handleSaveConfigNivel() {
  logPrintln("[WEB] Recebido POST /api/config_nivel");
  esp_task_wdt_reset();

  if (server.hasArg("plain") && server.arg("plain").length() > 0) {
    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, server.arg("plain"))) {
      server.send(400, "application/json", WebViews::renderErrorJson("JSON invalido"));
      return;
    }
    if (doc.containsKey("nivel_auto_ativo")) {
      config.nivel_auto_ativo = doc["nivel_auto_ativo"];
    }
    strlcpy(config.nivel_hora_validacao, doc["nivel_hora_validacao"] | config.nivel_hora_validacao, sizeof(config.nivel_hora_validacao));
    config.nivel_min_toleravel_mm = doc["nivel_min_toleravel_mm"] | config.nivel_min_toleravel_mm;
  } else if (server.args() > 0) {
    if (server.hasArg("ativo")) config.nivel_auto_ativo = (server.arg("ativo") == "1" || server.arg("ativo") == "true");
    if (server.hasArg("hora")) strlcpy(config.nivel_hora_validacao, server.arg("hora").c_str(), sizeof(config.nivel_hora_validacao));
    if (server.hasArg("tolerancia_mm")) config.nivel_min_toleravel_mm = server.arg("tolerancia_mm").toInt();
  } else {
    server.send(400, "application/json", WebViews::renderErrorJson("Payload vazio"));
    return;
  }

  config.ultima_validacao_nivel_epoch = 0;

  bool ok = StorageModel::saveConfig(config);
  esp_task_wdt_reset();

  if (ok) {
    TelemetryClient::enviarEventoLog("NIVEL", sensores.getDataHoraAtual().c_str(), "Ajuste de nivel atualizado remotamente");
    logPrintf("[NIVEL-CFG] Salvo: Ativo=%d | Hora=%s | Tolerancia=%u mm\n",
              config.nivel_auto_ativo, config.nivel_hora_validacao, config.nivel_min_toleravel_mm);
    server.send(200, "application/json", WebViews::renderSuccessJson("Ajustes do nivel da agua salvos com sucesso!"));
  } else {
    server.send(500, "application/json", WebViews::renderErrorJson("Falha ao gravar ajustes de nivel"));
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

  const char* novoSsid = doc["wifi_ssid"] | "";
  const char* novaSenha = doc["wifi_pass"] | "";

  if (strlen(novoSsid) > 0) {
    strlcpy(config.wifi_ssid, novoSsid, sizeof(config.wifi_ssid));
  }
  if (strlen(novaSenha) > 0) {
    strlcpy(config.wifi_pass, novaSenha, sizeof(config.wifi_pass));
  }

  StorageModel::saveConfig(config);
  server.send(200, "application/json", WebViews::renderSuccessJson("Configuracoes de Wi-Fi salvas. Reiniciando..."));

  deveReiniciar = true;
  tempoPedidoRestart = millis();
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

  if (doc.containsKey("device_nome")) {
    strlcpy(config.device_nome, doc["device_nome"] | "", sizeof(config.device_nome));
  }
  if (doc.containsKey("servidor_ativo")) {
    config.servidor_ativo = doc["servidor_ativo"];
  }
  if (doc.containsKey("servidor_url")) {
    strlcpy(config.servidor_url, doc["servidor_url"] | "", sizeof(config.servidor_url));
  }

  bool ok = StorageModel::saveConfig(config);
  if (ok) {
    TelemetryClient::init(config);
    logPrintf("[NET-CFG] Servidor atualizado: Ativo=%d | URL=%s | Nome=%s\n",
              config.servidor_ativo, config.servidor_url, config.device_nome);
    if (config.servidor_ativo) {
      TelemetryClient::enviarTelemetria(WebViews::renderStatusJson(sensores, config, tpa, tempCtrl));
    }
    server.send(200, "application/json", WebViews::renderSuccessJson("Integracao com servidor atualizada com sucesso!"));
  } else {
    server.send(500, "application/json", WebViews::renderErrorJson("Falha ao gravar configuracoes do servidor"));
  }
}

void WebController::handleResetBoot() {
  StorageModel::resetBootCounter(config);
  server.send(200, "application/json", WebViews::renderSuccessJson("Contador zerado"));
}

void WebController::handleNotFound() { server.send(404, "text/plain", "Recurso nao encontrado"); }
