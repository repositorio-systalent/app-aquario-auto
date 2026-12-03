#include "TelemetryClient.h"
#include "views/WebViews.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

static bool ativo = false;
static char baseUrl[96] = "";
static char devIdCache[32] = "";

void TelemetryClient::init(const SystemConfig &cfg) {
  ativo = cfg.servidor_ativo;
  strlcpy(baseUrl, cfg.servidor_url, sizeof(baseUrl));
  if (cfg.device_id[0] != '\0') {
    strlcpy(devIdCache, cfg.device_id, sizeof(devIdCache));
  } else {
    strlcpy(devIdCache, WebViews::gerarDeviceId().c_str(), sizeof(devIdCache));
  }
}

void TelemetryClient::enviarTelemetria(const String &jsonStatus) {
  if (!ativo || baseUrl[0] == '\0' || WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  String endpoint = String(baseUrl) + "/api/ingest/telemetria";
  http.begin(endpoint);
  http.setConnectTimeout(1000);
  http.setTimeout(1200);
  http.addHeader("Content-Type", "application/json");

  int code = http.POST(jsonStatus);
  if (code <= 0) {
    logPrintf("[NET-PUSH] Falha ao enviar telemetria (%s)\n", http.errorToString(code).c_str());
  }
  http.end();
}

void TelemetryClient::enviarEventoLog(const char *tipo, const char *dataHora, const String &detalhe) {
  if (!ativo || baseUrl[0] == '\0' || WiFi.status() != WL_CONNECTED) return;

  String idFinal = (devIdCache[0] != '\0') ? String(devIdCache) : WebViews::gerarDeviceId();

  StaticJsonDocument<512> doc;
  doc["device_id"] = idFinal;
  doc["tipo"] = tipo;
  doc["data_hora"] = dataHora;
  doc["detalhe"] = detalhe;

  String payload;
  serializeJson(doc, payload);

  HTTPClient http;
  String endpoint = String(baseUrl) + "/api/ingest/evento";
  http.begin(endpoint);
  http.setConnectTimeout(1000);
  http.setTimeout(1200);
  http.addHeader("Content-Type", "application/json");

  http.POST(payload);
  http.end();
}