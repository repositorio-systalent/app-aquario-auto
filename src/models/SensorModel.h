#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <VL53L0X.h>
#include <RtcDS3231.h>
#include <time.h>
#include "config.h"

class SensorModel {
private:
  VL53L0X sensorAq;
  VL53L0X sensorRes;
  RtcDS3231<TwoWire> rtc;

  uint8_t falhasI2CAq = 0;
  uint8_t falhasI2CRes = 0;
  uint16_t ultimaDistAqValida = 0;
  uint16_t ultimaDistResValida = 0;

  bool configurarSensorAquario();
  bool configurarSensorReservatorio();
  uint16_t lerSensorComFiltro(VL53L0X &sensor, uint8_t &contadorFalhas, uint16_t &ultimaValida, bool isAquario);

public:
  SensorModel();
  bool initSensors();
  void sincronizarNTPeAtualizarRTC();
  float getTemperatura();
  uint16_t getDistanciaAquario();
  uint16_t getDistanciaReservatorio();
  float getVolumeAquario(const SystemConfig &config);
  float getVolumeReservatorio(const SystemConfig &config);
  float getPercentualReservatorio(const SystemConfig &config);
  String getDataHoraAtual();
  uint32_t getEpochAtual();
  RtcDateTime getDateTimeAtual();
  String formatarDataHora(uint32_t epoch);
};