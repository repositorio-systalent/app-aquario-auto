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
static bool wifiEstavaConectado = false;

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
  bool sdOk = StorageModel::initSD();
  bool cfgOk = StorageModel::loadConfig(sysConfig);
  StorageModel::incrementBootCounter(sysConfig);
  TelemetryClient::init(sysConfig);

  // Inicializa sensores I2C e RTC antes de gravar logs de boot para ter timestamp válido
  sensores.initSensors();

  if (!sdOk) {
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), "Falha na inicializacao do Cartao SD no boot");
  }
  if (!cfgOk) {
    StorageModel::logError(sensores.getDataHoraAtual().c_str(), "Falha ao ler config.json no boot (usando padroes)");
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
