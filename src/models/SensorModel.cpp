#include "SensorModel.h"
#include "logic/AquarioLogic.h"
#include "models/StorageModel.h"
#include <esp_task_wdt.h>
#include <math.h>

const float R_FIXO = 10000.0; // Resistor fixo medido no multímetro
const float VCC_MV = 3280.0;  // Tensão real medida no pino 3.3V

SensorModel::SensorModel() : rtc(Wire) {}

bool SensorModel::configurarSensorAquario() {
  digitalWrite(PIN_XSHUT_AQUARIO, LOW);
  delay(15);
  digitalWrite(PIN_XSHUT_AQUARIO, HIGH);
  delay(20);

  sensorAq.setTimeout(100);
  if (sensorAq.init()) {
    sensorAq.setAddress(ADDR_VL53_AQUARIO);
    sensorAq.setMeasurementTimingBudget(50000);
    sensorAq.startContinuous();
    return true;
  }
  logPrintln("[I2C] Aviso: Sensor VL53L0X Aquario nao respondeu no init.");
  return false;
}

bool SensorModel::configurarSensorReservatorio() {
  digitalWrite(PIN_XSHUT_RESERV, LOW);
  delay(15);
  digitalWrite(PIN_XSHUT_RESERV, HIGH);
  delay(20);

  sensorRes.setTimeout(100);
  if (sensorRes.init()) {
    sensorRes.setAddress(ADDR_VL53_RESERV);
    sensorRes.setMeasurementTimingBudget(50000);
    sensorRes.startContinuous();
    return true;
  }
  logPrintln("[I2C] Aviso: Sensor VL53L0X Reservatorio nao respondeu no init.");
  return false;
}

bool SensorModel::initSensors() {
  Wire.begin(21, 22);
  Wire.setTimeOut(100);

  pinMode(PIN_XSHUT_AQUARIO, OUTPUT);
  pinMode(PIN_XSHUT_RESERV, OUTPUT);

  digitalWrite(PIN_XSHUT_AQUARIO, LOW);
  digitalWrite(PIN_XSHUT_RESERV, LOW);
  delay(25);

  bool okAq = configurarSensorAquario();
  bool okRes = configurarSensorReservatorio();

  rtc.Begin();

  if (!okAq) {
    reiniciosConsecutivosAq = 10;
    uint32_t ep = getEpochAtual();
    ultimoDiaLogErroAq = (ep > 0) ? (ep / 86400UL) : 1UL;
    StorageModel::logError(getDataHoraAtual().c_str(), "Falha na inicializacao do sensor VL53L0X Aquario (0x30)");
  }
  if (!okRes) {
    reiniciosConsecutivosRes = 10;
    uint32_t ep = getEpochAtual();
    ultimoDiaLogErroRes = (ep > 0) ? (ep / 86400UL) : 1UL;
    StorageModel::logError(getDataHoraAtual().c_str(), "Falha na inicializacao do sensor VL53L0X Reservatorio (0x31)");
  }

  return (okAq && okRes);
}

DiagnosticoI2C SensorModel::reconfigurarSensoresI2C() {
  logPrintln("[I2C-DIAG] Executando reconfiguracao completa dos sensores VL53L0X via XSHUT...");
  esp_task_wdt_reset();

  falhasI2CAq = 0;
  falhasI2CRes = 0;
  reiniciosConsecutivosAq = 0;
  reiniciosConsecutivosRes = 0;

  Wire.end();
  delay(20);
  Wire.begin(21, 22);
  Wire.setTimeOut(100);

  digitalWrite(PIN_XSHUT_AQUARIO, LOW);
  digitalWrite(PIN_XSHUT_RESERV, LOW);
  delay(30);

  bool okAq = configurarSensorAquario();
  bool okRes = configurarSensorReservatorio();
  rtc.Begin();

  delay(30);
  uint16_t dAq = okAq ? getDistanciaAquario() : 8191;
  uint16_t dRes = okRes ? getDistanciaReservatorio() : 8191;

  if (!okAq || dAq == 0 || dAq >= 2000) {
    reiniciosConsecutivosAq = 10;
  }
  if (!okRes || dRes == 0 || dRes >= 2000) {
    reiniciosConsecutivosRes = 10;
  }

  logPrintf("[I2C-DIAG] Resultado: Aquario=%s (%u mm) | Reservatorio=%s (%u mm)\n",
            (reiniciosConsecutivosAq == 0) ? "OK" : "FALHA", dAq,
            (reiniciosConsecutivosRes == 0) ? "OK" : "FALHA", dRes);

  return {
    (reiniciosConsecutivosAq == 0),
    (reiniciosConsecutivosRes == 0),
    dAq,
    dRes,
    reiniciosConsecutivosAq,
    reiniciosConsecutivosRes
  };
}

bool SensorModel::isSensoresDistanciaOk() const {
  return (reiniciosConsecutivosAq < 10 && reiniciosConsecutivosRes < 10);
}

void SensorModel::sincronizarNTPeAtualizarRTC() {
  configTime(-3 * 3600, 0, "a.st1.ntp.br", "b.st1.ntp.br", "pool.ntp.org");
  Serial.println("[RTC] Aguardando sincronizacao NTP...");

  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 5000)) {
    RtcDateTime ntpTime(
      timeinfo.tm_year + 1900,
      timeinfo.tm_mon + 1,
      timeinfo.tm_mday,
      timeinfo.tm_hour,
      timeinfo.tm_min,
      timeinfo.tm_sec
    );
    rtc.SetDateTime(ntpTime);
    Serial.println("[RTC] Data e Hora atualizadas no DS3231 com sucesso via NTP!");
  } else {
    Serial.println("[RTC] Falha ao consultar NTP. Mantendo horario gravado no DS3231.");
  }
}

float SensorModel::getTemperatura() {
  long somaMv = 0;
  for (int i = 0; i < 16; i++) {
    somaMv += analogReadMilliVolts(PIN_NTC_ADC);
    delay(2);
  }
  float vOut_mv = (float)somaMv / 16.0;
  if (vOut_mv < 50.0 || vOut_mv > (VCC_MV - 50.0)) return -99.0;

  float rNtc = R_FIXO * (vOut_mv / (VCC_MV - vOut_mv));
  return AquarioLogic::calcularTemperaturaNTC(rNtc);
}

uint16_t SensorModel::lerSensorComFiltro(
    VL53L0X &sensor,
    uint8_t &contadorFalhas,
    uint8_t &reiniciosConsecutivos,
    uint32_t &ultimoDiaLogErro,
    uint16_t &ultimaValida,
    bool isAquario) {

  uint16_t amostrasValidas[3];
  uint8_t qtdValidas = 0;

  for (int i = 0; i < 3; i++) {
    uint16_t leitura = sensor.readRangeContinuousMillimeters();
    if (!sensor.timeoutOccurred() && leitura > 0 && leitura < 2000) {
      amostrasValidas[qtdValidas++] = leitura;
    }
    if (i < 2) delay(2);
  }

  if (qtdValidas > 0) {
    contadorFalhas = 0;
    reiniciosConsecutivos = 0;
    uint16_t resultado = amostrasValidas[0];

    if (qtdValidas == 2) {
      resultado = (amostrasValidas[0] + amostrasValidas[1]) / 2;
    } else if (qtdValidas == 3) {
      if (amostrasValidas[0] > amostrasValidas[1]) {
        uint16_t t = amostrasValidas[0]; amostrasValidas[0] = amostrasValidas[1]; amostrasValidas[1] = t;
      }
      if (amostrasValidas[1] > amostrasValidas[2]) {
        uint16_t t = amostrasValidas[1]; amostrasValidas[1] = amostrasValidas[2]; amostrasValidas[2] = t;
      }
      if (amostrasValidas[0] > amostrasValidas[1]) {
        uint16_t t = amostrasValidas[0]; amostrasValidas[0] = amostrasValidas[1]; amostrasValidas[1] = t;
      }
      resultado = amostrasValidas[1];
    }

    ultimaValida = resultado;
    return resultado;
  }

  // Tolerância a ruído transitório: exige 5 leituras seguidas inválidas (~10s) antes de reiniciar o sensor
  contadorFalhas++;
  if (contadorFalhas >= 5) {
    contadorFalhas = 0;
    if (reiniciosConsecutivos < 250) {
      reiniciosConsecutivos++;
    }

    logPrintf("[I2C-XSHUT] Falha no sensor %s (tentativa reinicio #%u). Reiniciando sensor individual...\n",
              isAquario ? "AQUARIO" : "RESERVATORIO", reiniciosConsecutivos);

    uint32_t epochAgora = getEpochAtual();
    if (AquarioLogic::deveRegistrarErroSensorDiario(reiniciosConsecutivos, 10, epochAgora, ultimoDiaLogErro)) {
      ultimoDiaLogErro = (epochAgora > 0) ? (epochAgora / 86400UL) : 1UL;
      char msgErro[160];
      snprintf(msgErro, sizeof(msgErro),
               "Falha persistente sensor VL53L0X %s apos 10 tentativas de reinicializacao",
               isAquario ? "Aquario" : "Reservatorio");
      StorageModel::logError(getDataHoraAtual().c_str(), msgErro);
    }

    esp_task_wdt_reset();

    // Reinicia APENAS o sensor que falhou, mantendo o outro intacto no seu endereço I2C!
    bool okIndiv = isAquario ? configurarSensorAquario() : configurarSensorReservatorio();

    // Só reseta o barramento Wire completo se ambos os sensores estiverem em falha
    if (!okIndiv && falhasI2CAq > 0 && falhasI2CRes > 0) {
      Wire.end();
      delay(15);
      Wire.begin(21, 22);
      Wire.setTimeOut(100);
      digitalWrite(PIN_XSHUT_AQUARIO, LOW);
      digitalWrite(PIN_XSHUT_RESERV, LOW);
      delay(20);
      configurarSensorAquario();
      configurarSensorReservatorio();
    }
  }

  return 8191;
}

uint16_t SensorModel::getDistanciaAquario() {
  return lerSensorComFiltro(sensorAq, falhasI2CAq, reiniciosConsecutivosAq, ultimoDiaLogErroAq, ultimaDistAqValida, true);
}

uint16_t SensorModel::getDistanciaReservatorio() {
  return lerSensorComFiltro(sensorRes, falhasI2CRes, reiniciosConsecutivosRes, ultimoDiaLogErroRes, ultimaDistResValida, false);
}

float SensorModel::getVolumeAquario(const SystemConfig &config) {
  uint16_t d = getDistanciaAquario();
  if (d <= config.aq_dist_max_mm) return 12.0;
  if (d >= config.aq_dist_min_mm) return 0.0;
  float perc = (float)(config.aq_dist_min_mm - d) / (float)(config.aq_dist_min_mm - config.aq_dist_max_mm);
  return perc * 12.0;
}

float SensorModel::getVolumeReservatorio(const SystemConfig &config) {
  float perc = getPercentualReservatorio(config) / 100.0f;
  return perc * config.res_volume_total_l;
}

float SensorModel::getPercentualReservatorio(const SystemConfig &config) {
  uint16_t d = getDistanciaReservatorio();
  return AquarioLogic::calcularPercentualReservatorio(d, config.res_dist_max_mm, config.res_dist_min_mm);
}

String SensorModel::getDataHoraAtual() {
  RtcDateTime now = rtc.GetDateTime();
  char buf[20];
  snprintf(buf, sizeof(buf), "%02d/%02d/%04d %02d:%02d:%02d",
           now.Day(), now.Month(), now.Year(), now.Hour(), now.Minute(), now.Second());
  return String(buf);
}

uint32_t SensorModel::getEpochAtual() {
  RtcDateTime now = rtc.GetDateTime();
  return now.TotalSeconds();
}

RtcDateTime SensorModel::getDateTimeAtual() {
  return rtc.GetDateTime();
}

String SensorModel::formatarDataHora(uint32_t epoch) {
  if (epoch == 0) return "Nenhuma";

  RtcDateTime dt(epoch);
  char buf[25];
  snprintf(buf, sizeof(buf), "%02d/%02d/%04d %02d:%02d",
           dt.Day(), dt.Month(), dt.Year(), dt.Hour(), dt.Minute());
  return String(buf);
}
