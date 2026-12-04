#include "StorageModel.h"
#include "logic/AquarioLogic.h"
#include "network/TelemetryClient.h"

static const char* CONFIG_FILE = "/config.json";
static const char* CONFIG_BAK_FILE = "/config.bak";
static const char* CONFIG_TMP_FILE = "/config.tmp";
static const char* LOG_FILE = "/tpa_history.csv";
static bool sdDisponivel = false;

bool StorageModel::isSDDisponivel() {
  return sdDisponivel;
}

bool StorageModel::initSD() {
  pinMode(PIN_LED_VERMELHO, OUTPUT);
  if (!SD.begin(PIN_SD_CS, SPI, 4000000)) {
    delay(150);
    if (!SD.begin(PIN_SD_CS, SPI, 4000000)) {
      logPrintln("[STORAGE] ERRO: Cartao SD nao montado na inicializacao!");
      sdDisponivel = false;
      return false;
    }
  }
  sdDisponivel = true;
  logPrintln("[STORAGE] Cartao SD montado com sucesso (4MHz)");
  return true;
}

static bool validarArquivoJsonSD(const char* path) {
  if (!sdDisponivel || !SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  if (!f || f.size() < 20) {
    if (f) f.close();
    return false;
  }
  DynamicJsonDocument doc(2048);
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  return (!err && doc.containsKey("wifi_ssid"));
}

static bool validarArquivoJsonFlash(const char* path) {
  if (!LittleFS.exists(path)) return false;
  File f = LittleFS.open(path, "r");
  if (!f || f.size() < 20) {
    if (f) f.close();
    return false;
  }
  DynamicJsonDocument doc(2048);
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  return (!err && doc.containsKey("wifi_ssid"));
}

bool StorageModel::loadConfig(SystemConfig &config) {
  AquarioLogic::FonteConfiguracao fonte = AquarioLogic::selecionarFonteConfiguracao(
    sdDisponivel,
    validarArquivoJsonSD(CONFIG_FILE),
    validarArquivoJsonSD(CONFIG_BAK_FILE),
    validarArquivoJsonFlash(CONFIG_FILE),
    validarArquivoJsonFlash(CONFIG_BAK_FILE)
  );

  File f;
  switch (fonte) {
    case AquarioLogic::CFG_FONTE_SD_PRINCIPAL:
      f = SD.open(CONFIG_FILE, FILE_READ);
      break;
    case AquarioLogic::CFG_FONTE_SD_BACKUP:
      logPrintln("[STORAGE-AUTOCURA] Restaurando config.json a partir do backup do SD (/config.bak)...");
      f = SD.open(CONFIG_BAK_FILE, FILE_READ);
      break;
    case AquarioLogic::CFG_FONTE_FLASH_PRINCIPAL:
      logPrintln("[STORAGE] Carregando configuracao da Flash interna (LittleFS)...");
      f = LittleFS.open(CONFIG_FILE, "r");
      break;
    case AquarioLogic::CFG_FONTE_FLASH_BACKUP:
      logPrintln("[STORAGE-AUTOCURA] Restaurando config.json a partir do backup da Flash (/config.bak)...");
      f = LittleFS.open(CONFIG_BAK_FILE, "r");
      break;
    default:
      break;
  }

  if (!f) {
    strlcpy(config.wifi_ssid, "SEU_WIFI", sizeof(config.wifi_ssid));
    strlcpy(config.wifi_pass, "SUA_SENHA", sizeof(config.wifi_pass));
    config.servidor_ativo = false;
    strlcpy(config.servidor_url, "http://192.168.15.20:5000", sizeof(config.servidor_url));

    config.tpa_periodicidade = 1;
    strlcpy(config.tpa_hora1, "09:00", sizeof(config.tpa_hora1));
    strlcpy(config.tpa_hora2, "21:00", sizeof(config.tpa_hora2));
    config.proxima_tpa_epoch = 0;
    config.ultima_tpa_epoch = 0;
    config.vol_ultima_tpa = 0.0;
    config.aq_dist_max_mm = 149;
    config.aq_dist_min_mm = 175;
    config.res_dist_max_mm = 180;
    config.res_dist_min_mm = 680;
    config.res_volume_total_l = 20.0;
    config.res_percent_critico = 15.0;
    config.tempo_max_drenagem_seg = 60;
    config.tempo_max_enchimento_seg = 150;
    config.tempo_pausa_pos_dreno_seg = 120;
    config.tempo_estabilizacao_seg = 10;
    config.tolerancia_estabilizacao_mm = 2;

    config.temp_controle_ativo = true;
    config.temp_min_liga = 24.8f;
    config.temp_min_desliga = 25.3f;
    config.temp_max_liga = 26.8f;
    config.temp_max_desliga = 26.2f;

    config.nivel_auto_ativo = true;
    strlcpy(config.nivel_hora_validacao, "18:00", sizeof(config.nivel_hora_validacao));
    config.nivel_min_toleravel_mm = 2;
    config.ultima_validacao_nivel_epoch = 0;

    config.boot_counter = 0;
    saveConfig(config);
    return false;
  }

  DynamicJsonDocument doc(2048);
  DeserializationError err = deserializeJson(doc, f);
  f.close();

  if (err) {
    return false;
  }

  strlcpy(config.wifi_ssid, doc["wifi_ssid"] | "SEU_WIFI", sizeof(config.wifi_ssid));
  strlcpy(config.wifi_pass, doc["wifi_pass"] | "SUA_SENHA", sizeof(config.wifi_pass));
  if (doc.containsKey("device_nome")) {
    strlcpy(config.device_nome, doc["device_nome"] | "", sizeof(config.device_nome));
  }
  config.servidor_ativo = doc["servidor_ativo"] | false;
  strlcpy(config.servidor_url, doc["servidor_url"] | "http://192.168.15.20:5000", sizeof(config.servidor_url));

  config.tpa_periodicidade = doc["tpa_periodicidade"] | 1;
  strlcpy(config.tpa_hora1, doc["tpa_hora1"] | "09:00", sizeof(config.tpa_hora1));
  strlcpy(config.tpa_hora2, doc["tpa_hora2"] | "21:00", sizeof(config.tpa_hora2));
  config.proxima_tpa_epoch = doc["proxima_tpa_epoch"] | 0;
  config.ultima_tpa_epoch = doc["ultima_tpa_epoch"] | 0;
  config.vol_ultima_tpa = doc["vol_ultima_tpa"] | 0.0;
  config.aq_dist_max_mm = doc["aq_dist_max_mm"] | 149;
  config.aq_dist_min_mm = doc["aq_dist_min_mm"] | 175;
  config.res_dist_max_mm = doc["res_dist_max_mm"] | 180;
  config.res_dist_min_mm = doc["res_dist_min_mm"] | 680;
  config.res_volume_total_l = doc["res_volume_total_l"] | 20.0;
  config.res_percent_critico = doc["res_percent_critico"] | 15.0;
  config.tempo_max_drenagem_seg = doc["tempo_max_drenagem_seg"] | 60;
  config.tempo_max_enchimento_seg = doc["tempo_max_enchimento_seg"] | 150;
  config.tempo_pausa_pos_dreno_seg = doc["tempo_pausa_pos_dreno_seg"] | 120;
  config.tempo_estabilizacao_seg = doc["tempo_estabilizacao_seg"] | 10;
  config.tolerancia_estabilizacao_mm = doc["tolerancia_estabilizacao_mm"] | 2;

  config.temp_controle_ativo = doc["temp_controle_ativo"] | true;
  config.temp_min_liga = doc["temp_min_liga"] | 24.8f;
  config.temp_min_desliga = doc["temp_min_desliga"] | 25.3f;
  config.temp_max_liga = doc["temp_max_liga"] | 26.8f;
  config.temp_max_desliga = doc["temp_max_desliga"] | 26.2f;

  config.nivel_auto_ativo = doc["nivel_auto_ativo"] | true;
  strlcpy(config.nivel_hora_validacao, doc["nivel_hora_validacao"] | "18:00", sizeof(config.nivel_hora_validacao));
  config.nivel_min_toleravel_mm = doc["nivel_min_toleravel_mm"] | 2;
  config.ultima_validacao_nivel_epoch = doc["ultima_validacao_nivel_epoch"] | 0;

  config.boot_counter = doc["boot_counter"] | 0;

  if (fonte == AquarioLogic::CFG_FONTE_SD_BACKUP ||
      fonte == AquarioLogic::CFG_FONTE_FLASH_BACKUP ||
      (fonte == AquarioLogic::CFG_FONTE_SD_PRINCIPAL && strcmp(config.wifi_ssid, "SEU_WIFI") != 0)) {
    saveConfig(config);
  }
  return true;
}

static bool copiarArquivoLittleFS(const char* origem, const char* destino) {
  if (!LittleFS.exists(origem)) return false;
  File fOrig = LittleFS.open(origem, "r");
  if (!fOrig || fOrig.size() < 20) {
    if (fOrig) fOrig.close();
    return false;
  }
  File fDest = LittleFS.open(destino, "w");
  if (!fDest) {
    fOrig.close();
    return false;
  }
  uint8_t buf[256];
  while (fOrig.available()) {
    size_t lidos = fOrig.read(buf, sizeof(buf));
    if (lidos > 0) fDest.write(buf, lidos);
  }
  fOrig.close();
  fDest.close();
  return true;
}

static bool gravarJsonAtomicoFlash(const DynamicJsonDocument &doc) {
  File fTmp = LittleFS.open(CONFIG_TMP_FILE, "w");
  if (!fTmp) return false;
  size_t escritos = serializeJson(doc, fTmp);
  fTmp.close();
  if (escritos < 20) {
    LittleFS.remove(CONFIG_TMP_FILE);
    return false;
  }

  // Salva backup antes de sobrescrever o principal
  if (LittleFS.exists(CONFIG_FILE)) {
    copiarArquivoLittleFS(CONFIG_FILE, CONFIG_BAK_FILE);
    LittleFS.remove(CONFIG_FILE);
  }

  // Tenta rename; se o driver VFS recusar, faz cópia direta
  if (LittleFS.rename(CONFIG_TMP_FILE, CONFIG_FILE)) {
    return true;
  }
  bool copiado = copiarArquivoLittleFS(CONFIG_TMP_FILE, CONFIG_FILE);
  LittleFS.remove(CONFIG_TMP_FILE);
  return copiado;
}

static bool copiarArquivoSD(const char* origem, const char* destino) {
  if (!sdDisponivel || !SD.exists(origem)) return false;
  File fOrig = SD.open(origem, FILE_READ);
  if (!fOrig || fOrig.size() < 20) {
    if (fOrig) fOrig.close();
    return false;
  }
  if (SD.exists(destino)) SD.remove(destino);
  File fDest = SD.open(destino, FILE_WRITE);
  if (!fDest) {
    fOrig.close();
    return false;
  }
  uint8_t buf[256];
  while (fOrig.available()) {
    size_t lidos = fOrig.read(buf, sizeof(buf));
    if (lidos > 0) fDest.write(buf, lidos);
  }
  fOrig.close();
  fDest.close();
  return true;
}

static bool gravarJsonAtomicoSD(const DynamicJsonDocument &doc) {
  if (!sdDisponivel) return false;
  if (SD.exists(CONFIG_TMP_FILE)) SD.remove(CONFIG_TMP_FILE);

  File fTmp = SD.open(CONFIG_TMP_FILE, FILE_WRITE);
  if (!fTmp) return false;
  size_t escritos = serializeJson(doc, fTmp);
  fTmp.close();
  if (escritos < 20) {
    SD.remove(CONFIG_TMP_FILE);
    return false;
  }

  // Backup seguro do arquivo anterior
  if (SD.exists(CONFIG_FILE)) {
    copiarArquivoSD(CONFIG_FILE, CONFIG_BAK_FILE);
    SD.remove(CONFIG_FILE);
  }

  // Tenta rename; no ESP32 SD.rename frequentemente falha se caminho não tiver barra ou conforme versão do SdFat, então faz fallback com cópia direta
  if (SD.rename(CONFIG_TMP_FILE, CONFIG_FILE)) {
    return true;
  }
  bool copiado = copiarArquivoSD(CONFIG_TMP_FILE, CONFIG_FILE);
  SD.remove(CONFIG_TMP_FILE);
  return copiado;
}

bool StorageModel::saveConfig(const SystemConfig &config) {
  DynamicJsonDocument doc(2048);
  doc["wifi_ssid"] = config.wifi_ssid;
  doc["wifi_pass"] = config.wifi_pass;
  doc["device_nome"] = config.device_nome;
  doc["servidor_ativo"] = config.servidor_ativo;
  doc["servidor_url"] = config.servidor_url;
  doc["tpa_periodicidade"] = config.tpa_periodicidade;
  doc["tpa_hora1"] = config.tpa_hora1;
  doc["tpa_hora2"] = config.tpa_hora2;
  doc["proxima_tpa_epoch"] = config.proxima_tpa_epoch;
  doc["ultima_tpa_epoch"] = config.ultima_tpa_epoch;
  doc["vol_ultima_tpa"] = config.vol_ultima_tpa;
  doc["aq_dist_max_mm"] = config.aq_dist_max_mm;
  doc["aq_dist_min_mm"] = config.aq_dist_min_mm;
  doc["res_dist_max_mm"] = config.res_dist_max_mm;
  doc["res_dist_min_mm"] = config.res_dist_min_mm;
  doc["res_volume_total_l"] = config.res_volume_total_l;
  doc["res_percent_critico"] = config.res_percent_critico;
  doc["tempo_max_drenagem_seg"] = config.tempo_max_drenagem_seg;
  doc["tempo_max_enchimento_seg"] = config.tempo_max_enchimento_seg;
  doc["tempo_pausa_pos_dreno_seg"] = config.tempo_pausa_pos_dreno_seg;
  doc["tempo_estabilizacao_seg"] = config.tempo_estabilizacao_seg;
  doc["tolerancia_estabilizacao_mm"] = config.tolerancia_estabilizacao_mm;
  doc["temp_controle_ativo"] = config.temp_controle_ativo;
  doc["temp_min_liga"] = config.temp_min_liga;
  doc["temp_min_desliga"] = config.temp_min_desliga;
  doc["temp_max_liga"] = config.temp_max_liga;
  doc["temp_max_desliga"] = config.temp_max_desliga;
  doc["nivel_auto_ativo"] = config.nivel_auto_ativo;
  doc["nivel_hora_validacao"] = config.nivel_hora_validacao;
  doc["nivel_min_toleravel_mm"] = config.nivel_min_toleravel_mm;
  doc["ultima_validacao_nivel_epoch"] = config.ultima_validacao_nivel_epoch;
  doc["boot_counter"] = config.boot_counter;

  bool okFlash = gravarJsonAtomicoFlash(doc);
  bool okSD = gravarJsonAtomicoSD(doc);

  logPrintf("[STORAGE] Config salva com backup (Flash: %s | SD: %s)\n", okFlash ? "OK" : "FALHA", okSD ? "OK" : "N/A");
  return (okFlash || okSD);
}

void StorageModel::incrementBootCounter(SystemConfig &config) {
  config.boot_counter++;
  saveConfig(config);
}

void StorageModel::resetBootCounter(SystemConfig &config) {
  config.boot_counter = 0;
  saveConfig(config);
}

void StorageModel::logTPA(const char* dataHora, uint32_t tempoDreno, const char* motivoDreno, uint32_t tempoEnche, const char* motivoEnche) {
  logTPA(dataHora, tempoDreno, 0, motivoDreno, tempoEnche, 0, motivoEnche);
}

void StorageModel::logTPA(const char* dataHora, uint32_t tempoDreno, uint16_t nivelDrenoMm, const char* motivoDreno, uint32_t tempoEnche, uint16_t nivelEncheMm, const char* motivoEnche) {
  char linha[180];
  snprintf(linha, sizeof(linha), "%s | Dreno: %lus (%umm - %s) | Enche: %lus (%umm - %s)",
           dataHora, tempoDreno, nivelDrenoMm, motivoDreno, tempoEnche, nivelEncheMm, motivoEnche);

  if (sdDisponivel) {
    File f = SD.open(LOG_FILE, FILE_APPEND);
    if (f) {
      f.println(linha);
      f.close();
    }
  } else {
    File f = LittleFS.open(LOG_FILE, "a");
    if (f) {
      f.println(linha);
      f.close();
    }
  }

  TelemetryClient::enviarEventoLog("TPA", dataHora, String(linha));
}

void StorageModel::logError(const char* dataHora, const char* mensagem) {
  char linha[220];
  snprintf(linha, sizeof(linha), "[%s] %s", dataHora, mensagem);

  if (sdDisponivel) {
    File f = SD.open("/errors.log", FILE_APPEND);
    if (f) {
      f.println(linha);
      f.close();
      logPrintf("[STORAGE] Log de erro/evento gravado no SD: %s\n", mensagem);
    }
  } else {
    File f = LittleFS.open("/errors.log", "a");
    if (f) {
      f.println(linha);
      f.close();
      logPrintf("[STORAGE] Log de erro/evento gravado na Flash: %s\n", mensagem);
    }
  }

  TelemetryClient::enviarEventoLog("ALERTA", dataHora, String(mensagem));
}

String StorageModel::readLogFile(const char* path) {
  File f;
  if (sdDisponivel && SD.exists(path)) {
    f = SD.open(path, FILE_READ);
  } else if (LittleFS.exists(path)) {
    f = LittleFS.open(path, "r");
  }

  if (!f) return "Nenhum registro encontrado.";

  size_t tamanho = f.size();
  if (tamanho > 6144) {
    f.seek(tamanho - 6144);
    f.readStringUntil('\n');
  }

  String conteudo = "";
  while (f.available()) {
    conteudo += (char)f.read();
  }
  f.close();
  return conteudo.length() > 0 ? conteudo : "Arquivo vazio.";
}

void StorageModel::clearLogFile(const char* path) {
  if (sdDisponivel && SD.exists(path)) SD.remove(path);
  if (LittleFS.exists(path)) LittleFS.remove(path);
}
