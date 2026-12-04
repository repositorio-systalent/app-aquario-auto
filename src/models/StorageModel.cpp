#include "StorageModel.h"
#include "logic/AquarioLogic.h"
#include "network/TelemetryClient.h"
#include <SPI.h>

static const char* CONFIG_FILE = "/config.json";
static const char* LOG_FILE = "/tpa_history.csv";
static bool sdDisponivel = false;

bool StorageModel::isSDDisponivel() {
  return sdDisponivel;
}

bool StorageModel::initSD() {
  pinMode(PIN_LED_VERMELHO, OUTPUT);
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  delay(20);

  SPI.begin(18, 19, 23, PIN_SD_CS);

  if (!SD.begin(PIN_SD_CS, SPI, 1000000)) {
    delay(150);
    if (!SD.begin(PIN_SD_CS, SPI, 1000000)) {
      logPrintln("[STORAGE] ERRO: Cartao SD nao montado na inicializacao!");
      sdDisponivel = false;
      return false;
    }
  }
  sdDisponivel = true;
  logPrintln("[STORAGE] Cartao SD montado com sucesso (1MHz SPI)");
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

static bool gravarStringEmFlash(const char* path, const String &conteudo) {
  File f = LittleFS.open(path, "w");
  if (!f) return false;
  size_t escritos = f.print(conteudo);
  f.flush();
  f.close();
  return (escritos == conteudo.length() && escritos >= 20);
}

static bool gravarStringEmSD(const char* path, const String &conteudo) {
  if (!sdDisponivel) return false;
  if (SD.exists(path)) {
    SD.remove(path);
  }
  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;
  size_t escritos = f.print(conteudo);
  f.flush();
  f.close();
  return (escritos == conteudo.length() && escritos >= 20);
}

String StorageModel::serializeConfigToJson(const SystemConfig &config) {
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

  String jsonStr;
  serializeJson(doc, jsonStr);
  return jsonStr;
}

static void aplicarJsonNaStruct(const DynamicJsonDocument &doc, SystemConfig &config) {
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
}

// Regra 6:
// 1. Se SD montou e tem config.json válido -> lê do SD e atualiza a Flash interna (LittleFS)
// 2. Se SD falhou -> tenta recuperar da Flash interna (LittleFS)
bool StorageModel::loadConfig(SystemConfig &config) {
  AquarioLogic::FonteCargaInicial fonte = AquarioLogic::selecionarFonteCargaInicial(
    sdDisponivel,
    validarArquivoJsonSD(CONFIG_FILE),
    validarArquivoJsonFlash(CONFIG_FILE)
  );

  File f;
  if (fonte == AquarioLogic::CARGA_INICIAL_SD) {
    logPrintln("[STORAGE] Carregando configuracao do Cartao SD e sincronizando Memoria Interna...");
    f = SD.open(CONFIG_FILE, FILE_READ);
  } else if (fonte == AquarioLogic::CARGA_INICIAL_FLASH) {
    logPrintln("[STORAGE] SD indisponivel. Recuperando configuracao da Memoria Interna (LittleFS)...");
    f = LittleFS.open(CONFIG_FILE, "r");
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

    String jsonPadrao = serializeConfigToJson(config);
    gravarStringEmFlash(CONFIG_FILE, jsonPadrao);
    if (sdDisponivel) gravarStringEmSD(CONFIG_FILE, jsonPadrao);
    return false;
  }

  DynamicJsonDocument doc(2048);
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) return false;

  aplicarJsonNaStruct(doc, config);

  // Regra 6: Se leu do SD com sucesso, atualiza a memória interna (LittleFS)
  if (fonte == AquarioLogic::CARGA_INICIAL_SD) {
    String jsonAtual = serializeConfigToJson(config);
    bool okFlash = gravarStringEmFlash(CONFIG_FILE, jsonAtual);
    logPrintf("[STORAGE] Memoria interna sincronizada a partir do SD: %s\n", okFlash ? "OK" : "FALHA");
  }
  return true;
}

// Regra 8:
// Qualquer atualização de parametrização:
// 1. Primeiro salva no Cartão SD
// 2. Só depois do sucesso no SD atualiza a memória interna (LittleFS)
bool StorageModel::saveConfigExclusivoSD(const SystemConfig &config, String &erroOut) {
  if (!sdDisponivel) {
    erroOut = "Cartao SD indisponivel para gravar parametrizacao";
    return false;
  }

  String jsonStr = serializeConfigToJson(config);
  if (jsonStr.length() < 20) {
    erroOut = "Falha ao serializar JSON de configuracao";
    return false;
  }

  if (!gravarStringEmSD(CONFIG_FILE, jsonStr)) {
    erroOut = "Erro ao gravar config.json no Cartao SD";
    return false;
  }

  if (!gravarStringEmFlash(CONFIG_FILE, jsonStr)) {
    erroOut = "Salvo no SD, mas falhou ao atualizar memoria interna (LittleFS)";
    return false;
  }

  logPrintln("[STORAGE] Parametrizacao salva no Cartao SD e atualizada na Memoria Interna (OK)");
  return true;
}

// Regra 7:
// Recuperar backup do servidor -> grava apenas no SD (a Flash será atualizada no boot após reiniciar)
bool StorageModel::saveConfigJsonDiretoNoSD(const String &jsonPayload, String &erroOut) {
  if (!sdDisponivel) {
    erroOut = "Cartao SD indisponivel para restaurar backup do servidor";
    return false;
  }

  DynamicJsonDocument doc(2048);
  DeserializationError err = deserializeJson(doc, jsonPayload);
  if (err || !doc.containsKey("wifi_ssid")) {
    erroOut = "JSON de backup recebido do servidor e invalido ou incompleto";
    return false;
  }

  String limpo;
  serializeJson(doc, limpo);
  if (!gravarStringEmSD(CONFIG_FILE, limpo)) {
    erroOut = "Falha ao gravar config.json restaurado no Cartao SD";
    return false;
  }

  logPrintln("[STORAGE] Backup do servidor gravado com sucesso no Cartao SD!");
  return true;
}

// Gravação interna (agendamentos automáticos / boot_counter):
// Se SD disponível -> grava SD e atualiza Flash; se SD falhou no boot -> mantém estado na Flash
bool StorageModel::saveConfig(const SystemConfig &config) {
  String jsonStr = serializeConfigToJson(config);
  if (jsonStr.length() < 20) return false;

  if (sdDisponivel) {
    bool okSD = gravarStringEmSD(CONFIG_FILE, jsonStr);
    bool okFlash = okSD ? gravarStringEmFlash(CONFIG_FILE, jsonStr) : false;
    logPrintf("[STORAGE] Config atualizada (SD: %s | Flash: %s)\n", okSD ? "OK" : "FALHA", okFlash ? "OK" : "N/A");
    return (okSD && okFlash);
  } else {
    bool okFlash = gravarStringEmFlash(CONFIG_FILE, jsonStr);
    logPrintf("[STORAGE] Config atualizada em modo fallback (Flash: %s)\n", okFlash ? "OK" : "FALHA");
    return okFlash;
  }
}

void StorageModel::incrementBootCounter(SystemConfig &config) {
  config.boot_counter++;
  saveConfig(config);
}

void StorageModel::resetBootCounter(SystemConfig &config) {
  config.boot_counter = 0;
  saveConfig(config);
}

// Regra 1 & 5: Grava eventos gerais no "Históricos Execução" (/tpa_history.csv + servidor)
void StorageModel::logExecucao(const char* dataHora, const String &mensagem) {
  char linha[220];
  snprintf(linha, sizeof(linha), "%s | %s", dataHora, mensagem.c_str());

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

  TelemetryClient::enviarEventoLog("EXECUCAO", dataHora, String(linha));
}

void StorageModel::logTPA(const char* dataHora, uint32_t tempoDreno, const char* motivoDreno, uint32_t tempoEnche, const char* motivoEnche) {
  logTPA(dataHora, tempoDreno, 0, motivoDreno, tempoEnche, 0, motivoEnche);
}

void StorageModel::logTPA(const char* dataHora, uint32_t tempoDreno, uint16_t nivelDrenoMm, const char* motivoDreno, uint32_t tempoEnche, uint16_t nivelEncheMm, const char* motivoEnche) {
  char linha[180];
  snprintf(linha, sizeof(linha), "%s | TPA Dreno: %lus (%umm - %s) | Enche: %lus (%umm - %s)",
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

  TelemetryClient::enviarEventoLog("EXECUCAO", dataHora, String(linha));
}

void StorageModel::logError(const char* dataHora, const char* mensagem) {
  char linha[220];
  snprintf(linha, sizeof(linha), "[%s] %s", dataHora, mensagem);

  if (sdDisponivel) {
    File f = SD.open("/errors.log", FILE_APPEND);
    if (f) {
      f.println(linha);
      f.close();
      logPrintf("[STORAGE] Log de erro gravado no SD: %s\n", mensagem);
    }
  } else {
    File f = LittleFS.open("/errors.log", "a");
    if (f) {
      f.println(linha);
      f.close();
      logPrintf("[STORAGE] Log de erro gravado na Flash: %s\n", mensagem);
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
