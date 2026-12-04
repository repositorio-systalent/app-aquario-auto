#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <VL53L0X.h>
#include <RtcDS3231.h>
#include <time.h>
#include "config.h"

struct DiagnosticoI2C {
  bool sensorAquarioOk;
  bool sensorReservatorioOk;
  uint16_t distAquarioMm;
  uint16_t distReservatorioMm;
  uint8_t reiniciosConsecutivosAq;
  uint8_t reiniciosConsecutivosRes;
};

class SensorModel {
private:
  VL53L0X sensorAq;
  VL53L0X sensorRes;
  RtcDS3231<TwoWire> rtc;

  uint8_t falhasI2CAq = 0;
  uint8_t falhasI2CRes = 0;
  uint8_t reiniciosConsecutivosAq = 0;
  uint8_t reiniciosConsecutivosRes = 0;
  uint32_t ultimoDiaLogErroAq = 0;
  uint32_t ultimoDiaLogErroRes = 0;
  uint16_t ultimaDistAqValida = 0;
  uint16_t ultimaDistResValida = 0;

  bool configurarSensorAquario();
  bool configurarSensorReservatorio();
  uint16_t lerSensorComFiltro(
      VL53L0X &sensor,
      uint8_t &contadorFalhas,
      uint8_t &reiniciosConsecutivos,
      uint32_t &ultimoDiaLogErro,
      uint16_t &ultimaValida,
      bool isAquario);

public:
  SensorModel();
  bool initSensors();
  DiagnosticoI2C reconfigurarSensoresI2C();
  void sincronizarNTPeAtualizarRTC();
  float getTemperatura();
  uint16_t getDistanciaAquario();
  uint16_t getDistanciaReservatorio();
  bool isSensoresDistanciaOk() const;
  float getVolumeAquario(const SystemConfig &config);
  float getVolumeReservatorio(const SystemConfig &config);
  float getPercentualReservatorio(const SystemConfig &config);
  String getDataHoraAtual();
  uint32_t getEpochAtual();
  RtcDateTime getDateTimeAtual();
  String formatarDataHora(uint32_t epoch);
};
