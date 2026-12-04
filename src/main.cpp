#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <esp_task_wdt.h>
#include <stdarg.h>
#include <esp_system.h>
#include "config.h"
#include "models/StorageModel.h"
#include "models/SensorModel.h"
#include "controllers/TPAController.h"
#include "controllers/TempController.h"
#include "controllers/WebController.h"
#include "views/WebViews.h"
#include "network/TelemetryClient.h"

#define WDT_TIMEOUT_SEG 20

SystemConfig sysConfig;
SensorModel sensores;
TPAController tpa(sysConfig, sensores);
TempController tempCtrl(sysConfig, sensores);
WebController web(sysConfig, sensores, tpa, tempCtrl);

WiFiServer telnetServer(23);
WiFiClient telnetClient;

static uint32_t ultimoCheckWifiMs = 0;
static uint32_t ultimoPushTelemetriaMs = 0;
static uint32_t ultimoCheckBackupMs = 0;
static bool wifiEstavaConectado = false;

// Controle do Backup Diário às 00:00h (Regra 5)
static uint32_t ultimoDiaBackupSucesso = 0;
static uint32_t diaControleTentativasBackup = 0;
static uint8_t tentativasBackupHoje = 0;
static uint32_t epochUltimaTentativaBackup = 0;

void logPrint(const String &msg) {
  Serial.print(msg);
  if (telnetClient && telnetClient.connected()) {
    telnetClient.print(msg);
  }
}

void logPrintln(const String &msg) {
  Serial.println(msg);
  if (telnetClient && telnetClient.connected()) {
    telnetClient.println(msg);
  }
}

void logPrintf(const char *format, ...) {
  char buf[512];
  va_list args;
  va_start(args, format);
  vsnprintf(buf, sizeof(buf), format, args);
  va_end(args);

  Serial.print(buf);
  if (telnetClient && telnetClient.connected()) {
    telnetClient.print(buf);
  }
}

void setupOTA() {
  ArduinoOTA.setHostname("aquario-esp32");
  ArduinoOTA.setPassword("admin123");

  ArduinoOTA.onStart([]() {
    tpa.abortar();
    esp_task_wdt_delete(NULL);
    logPrintln("[OTA] Iniciando atualizacao via Wi-Fi...");
  });

  ArduinoOTA.onEnd([]() {
    logPrintln("\n[OTA] Atualizacao concluida! Reiniciando...");
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("[OTA] Progresso: %u%%\r", (progress / (total / 100)));
  });

  ArduinoOTA.onError([](ota_error_t error) {
    logPrintf("[OTA] Erro [%u]\n", error);
    ESP.restart();
  });

  ArduinoOTA.begin();
  logPrintln("[OTA] Servico OTA ativo (Hostname: aquario-esp32)");
}

const char* obterMotivoReset(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "POWERON (Energia ligada/religada)";
    case ESP_RST_EXT: return "EXT (Pino EN/Reset externo)";
    case ESP_RST_SW: return "SW (Reinicio via software / ESP.restart)";
    case ESP_RST_PANIC: return "PANIC (Crash/Excecao no firmware)";
    case ESP_RST_INT_WDT: return "INT_WDT (Watchdog de interrupcao)";
    case ESP_RST_TASK_WDT: return "TASK_WDT (Travamento do loop > 20s)";
    case ESP_RST_WDT: return "WDT (Outro Watchdog de hardware)";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP (Saida de sono profundo)";
    case ESP_RST_BROWNOUT: return "BROWNOUT (Queda de tensao na alimentacao!)";
    case ESP_RST_SDIO: return "SDIO (Reset via SDIO)";
    default: return "DESCONHECIDO";
  }
}

void executarRotinaBackupServidor(uint32_t epochAgora) {
  uint32_t diaAtual = epochAgora / 86400UL;
  if (diaControleTentativasBackup != diaAtual) {
    diaControleTentativasBackup = diaAtual;
    tentativasBackupHoje = 0;
  }

  tentativasBackupHoje++;
  epochUltimaTentativaBackup = epochAgora;
  String dh = sensores.getDataHoraAtual();

  logPrintf("[BACKUP-SRV] Iniciando backup diario no servidor (tentativa %u/4)...\n", tentativasBackupHoje);
  esp_task_wdt_reset();

  // Antes de cada tentativa valida se o Wi-Fi esta OK e tenta reconectar se necessario
  if (WiFi.status() != WL_CONNECTED) {
    logPrintln("[BACKUP-SRV] Wi-Fi desconectado. Tentando reconectar antes do backup...");
    WiFi.disconnect();
    WiFi.reconnect();
    uint8_t espera = 0;
    while (WiFi.status() != WL_CONNECTED && espera < 16) {
      delay(500);
      esp_task_wdt_reset();
      espera++;
    }
  }

  if (WiFi.status() != WL_CONNECTED) {
    char msgErr[180];
    snprintf(msgErr, sizeof(msgErr),
             "Falha no backup diario (tentativa %u/4): Wi-Fi desconectado mesmo apos tentativa de reconexao",
             tentativasBackupHoje);
    StorageModel::logError(dh.c_str(), msgErr);
    return;
  }

  String jsonCfg = StorageModel::serializeConfigToJson(sysConfig);
  String erroBackup;
  if (TelemetryClient::enviarBackupConfig(jsonCfg, erroBackup)) {
    ultimoDiaBackupSucesso = diaAtual;
    char msgOk[160];
    snprintf(msgOk, sizeof(msgOk), "Backup diario de configuracoes enviado ao servidor com sucesso (tentativa %u)", tentativasBackupHoje);
    StorageModel::logExecucao(dh.c_str(), String(msgOk));
    logPrintln(String("[BACKUP-SRV] ") + msgOk);
  } else {
    char msgErr[210];
    snprintf(msgErr, sizeof(msgErr),
             "Falha no backup diario (tentativa %u/4): %s",
             tentativasBackupHoje, erroBackup.c_str());
    StorageModel::logError(dh.c_str(), msgErr);
  }
  esp_task_wdt_reset();
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.printf("[SYS] SDK Version: %s\n", ESP.getSdkVersion());

  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = WDT_TIMEOUT_SEG * 1000,
    .idle_core_mask = (1 << portNUM_PROCESSORS) - 1,
    .trigger_panic = true
  };
  esp_task_wdt_reconfigure(&wdt_config);
  esp_task_wdt_add(NULL);

  LittleFS.begin(true);

  // Regra 6: Primeiro monta o SD; se montar, le do SD e atualiza memoria interna; senao tenta memoria interna
  bool sdOk = StorageModel::initSD();
  bool cfgOk = StorageModel::loadConfig(sysConfig);
  StorageModel::incrementBootCounter(sysConfig);
  TelemetryClient::init(sysConfig);

  sensores.initSensors();

  if (!sdOk) {
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), "Falha na inicializacao do Cartao SD no boot (usando memoria interna)");
  }
  if (!cfgOk) {
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), "Falha ao ler configuracao no boot (usando padroes)");
  }

  esp_reset_reason_t motivo = esp_reset_reason();
  if (motivo != ESP_RST_SW) {
    char msgBoot[160];
    snprintf(msgBoot, sizeof(msgBoot), "Boot #%lu | Motivo: %s | Heap livre: %lu bytes",
             sysConfig.boot_counter, obterMotivoReset(motivo), (unsigned long)ESP.getFreeHeap());
    logPrintln(String("[BOOT-DIAG] ") + msgBoot);
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), msgBoot);
  }

  tpa.init();
  tempCtrl.init();

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.begin(sysConfig.wifi_ssid, sysConfig.wifi_pass);
  Serial.printf("[WIFI] Conectando a %s", sysConfig.wifi_ssid);

  uint8_t timeout = 0;
  while (WiFi.status() != WL_CONNECTED && timeout < 20) {
    delay(500);
    Serial.print(".");
    esp_task_wdt_reset();
    timeout++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiEstavaConectado = true;
    Serial.println("\n[WIFI] Conectado! IP: " + WiFi.localIP().toString());
    sensores.sincronizarNTPeAtualizarRTC();
    setupOTA();
    telnetServer.begin();
    telnetServer.setNoDelay(true);
  } else {
    wifiEstavaConectado = false;
    Serial.println("\n[WIFI] Modo Offline.");
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), "Falha na conexao Wi-Fi durante inicializacao");
  }

  web.init();
}

void loop() {
  esp_task_wdt_reset();
  ArduinoOTA.handle();

  if (telnetServer.hasClient()) {
    if (!telnetClient || !telnetClient.connected()) {
      if (telnetClient) telnetClient.stop();
      telnetClient = telnetServer.accept();
      if (telnetClient) {
        telnetClient.setTimeout(1);
        telnetClient.println("=== TERMINAL REMOTO AQUARIO ESP32 CONECTADO ===");
      }
    } else {
      telnetServer.accept().stop();
    }
  }

  web.handleClient();
  tpa.update();
  tempCtrl.update(tpa.isEmAndamento());

  if (!tpa.isEmAndamento()) {
    uint32_t agoraMs = millis();

    if ((uint32_t)(agoraMs - ultimoCheckWifiMs) >= 30000UL) {
      ultimoCheckWifiMs = agoraMs;
      bool conectadoAgora = (WiFi.status() == WL_CONNECTED);
      if (!conectadoAgora) {
        if (wifiEstavaConectado) {
          wifiEstavaConectado = false;
          StorageModel::logError(sensores.getDataHoraAtual().c_str(), "Conexao Wi-Fi perdida em operacao");
        }
        logPrintln("[WIFI-RECOVERY] Conexao perdida. Tentando reconectar...");
        WiFi.disconnect();
        WiFi.reconnect();
      } else {
        wifiEstavaConectado = true;
      }
    }

    // Regra 5: Backup diário às 00:00h + até 3 retentivas a cada 15 min
    if ((uint32_t)(agoraMs - ultimoCheckBackupMs) >= 15000UL) {
      ultimoCheckBackupMs = agoraMs;
      uint32_t ep = sensores.getEpochAtual();
      RtcDateTime dt = sensores.getDateTimeAtual();
      uint32_t diaAtual = (ep > 0) ? (ep / 86400UL) : 0;
      uint8_t tentDia = (diaControleTentativasBackup == diaAtual) ? tentativasBackupHoje : 0;

      if (AquarioLogic::deveExecutarBackupDiario(
            sysConfig.servidor_ativo,
            tpa.isEmAndamento(),
            ep,
            dt.Hour(),
            dt.Minute(),
            ultimoDiaBackupSucesso,
            tentDia,
            epochUltimaTentativaBackup,
            3,
            900UL)) {
        executarRotinaBackupServidor(ep);
      }
    }

    if (AquarioLogic::deveEnviarTelemetria(
          sysConfig.servidor_ativo,
          WiFi.status() == WL_CONNECTED,
          tpa.isEmAndamento(),
          agoraMs,
          ultimoPushTelemetriaMs,
          60000UL)) {
      ultimoPushTelemetriaMs = agoraMs;
      esp_task_wdt_reset();
      String statusJson = WebViews::renderStatusJson(sensores, sysConfig, tpa, tempCtrl);
      TelemetryClient::enviarTelemetria(statusJson);
      esp_task_wdt_reset();
    }
  }
}
