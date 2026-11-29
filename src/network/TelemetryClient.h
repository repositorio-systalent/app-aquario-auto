#pragma once
#include <Arduino.h>
#include "config.h"

class TelemetryClient {
public:
  static void init(const SystemConfig &cfg);
  static void enviarTelemetria(const String &jsonStatus);
  static void enviarEventoLog(const char *tipo, const char *dataHora, const String &detalhe);
};