/*
 * Sistema IoT para Monitoramento de Frequência Cardíaca
 * Autora: Victoria Brizolla de Carvalho Tosetto – Universidade Presbiteriana Mackenzie
 *
 * Placa:    ESP32-DevKitC (Arduino IDE, pacote "esp32" da Espressif)
 * Sensor:   AD8232 (front-end de ECG de uma derivação) + 3 eletrodos
 * Atuadores: LED (GPIO 2, com resistor de 220 ohms) e buzzer ativo (GPIO 25)
 * Protocolo: MQTT 3.1.1 sobre TCP/IP (Wi-Fi), biblioteca PubSubClient
 *
 * Tópicos MQTT (prefixo configurável em TOPICO_BASE):
 *   <base>/bpm     (publica)  JSON com BPM, horário da detecção e estado dos eletrodos – 1 vez por segundo
 *   <base>/alerta  (publica)  "1" quando o BPM sai da faixa configurada, "0" quando volta (retained)
 *   <base>/cmd     (assina)   comandos remotos: LED_ON, LED_OFF, BUZZER_ON, BUZZER_OFF, AUTO
 *                             ou JSON {"id":7,"acao":"LED_ON","t0":1732050000123}
 *   <base>/ack     (publica)  confirmação do comando executado, com o horário exato do acionamento
 *   <base>/status  (publica)  "online"/"offline" (Last Will) – retained
 *
 * Dependências (Gerenciador de Bibliotecas da Arduino IDE):
 *   - PubSubClient (Nick O'Leary)
 *   - ArduinoJson (Benoit Blanchon) – versão 7
 *
 * Aviso: protótipo acadêmico. NÃO é equipamento médico e não deve ser usado para diagnóstico.
 */

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <time.h>

// ======================= CONFIGURAÇÃO =======================
// No Wokwi a rede é sempre "Wokwi-GUEST", sem senha (canal 6)
const char* WIFI_SSID     = "Wokwi-GUEST";
const char* WIFI_SENHA    = "";

const char* MQTT_BROKER   = "broker.hivemq.com";   // broker público usado nos testes
const uint16_t MQTT_PORTA = 1883;
const char* TOPICO_BASE   = "mackenzie/victoria/cardio";

// Pinos (iguais ao diagrama de montagem do artigo)
const int PINO_ECG      = 34;  // saída OUTPUT do AD8232 (ADC1, somente entrada)
const int PINO_LO_MAIS  = 32;  // LO+ do AD8232 (eletrodo solto)
const int PINO_LO_MENOS = 33;  // LO- do AD8232 (eletrodo solto)
const int PINO_LED      = 2;   // LED via resistor de 220 ohms
const int PINO_BUZZER   = 25;  // buzzer ativo

// Faixa considerada "normal" para fins de demonstração (BPM)
int bpmMinimo = 50;
int bpmMaximo = 120;

// Detecção de batimentos
const uint32_t PERIODO_AMOSTRA_US = 4000;  // 250 amostras por segundo
const uint32_t REFRATARIO_MS      = 300;   // ignora picos a menos de 300 ms (máx. 200 BPM)
const uint32_t PERIODO_PUBLICA_MS = 1000;  // publica o BPM a cada 1 s
// ============================================================

WiFiClient wifiCliente;
PubSubClient mqtt(wifiCliente);

String tBpm, tAlerta, tCmd, tAck, tStatus;

// Estado da detecção
uint32_t ultimaAmostraUs = 0;
uint32_t ultimoBatimentoMs = 0;
int64_t  horaUltimoBatimentoMs = 0;   // horário (epoch, ms) do último batimento detectado
float    limiarAdaptativo = 2500;
float    picoMovel = 3000, valeMovel = 1500;
bool     acimaDoLimiar = false;
uint32_t intervalosRR[5] = {0};
uint8_t  idxRR = 0, qtdRR = 0;
int      bpmAtual = 0;
bool     eletrodoSolto = false;

// Estado dos atuadores
bool modoAutomatico = true;   // true: atuadores seguem o alerta; false: controle remoto manual
bool alertaAtivo = false;
uint32_t ultimaPublicacaoMs = 0;

// ---------- Utilidades de tempo ----------
// Horário atual em milissegundos desde 1970 (sincronizado por NTP).
int64_t agoraEpochMs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (int64_t)tv.tv_sec * 1000LL + tv.tv_usec / 1000;
}

// ---------- Atuadores ----------
// O buzzer é acionado com um tom de 2 kHz: funciona com buzzer ativo e também
// com o buzzer piezo do simulador Wokwi, que só emite som com sinal oscilante.
void buzzer(bool ligado) {
  if (ligado) tone(PINO_BUZZER, 2000);
  else noTone(PINO_BUZZER);
}

void acionarAtuadores(bool led, bool ligarBuzzer) {
  digitalWrite(PINO_LED, led ? HIGH : LOW);
  buzzer(ligarBuzzer);
}

void publicarAck(long id, const char* acao, int64_t t0, int64_t tAcao) {
  JsonDocument doc;
  doc["id"] = id;
  doc["acao"] = acao;
  doc["t0"] = t0;                 // horário em que o cliente enviou o comando
  doc["t_acao"] = tAcao;          // horário em que o pino foi acionado no ESP32
  if (t0 > 0) doc["latencia_ms"] = (long)(tAcao - t0);
  char buf[160];
  serializeJson(doc, buf);
  mqtt.publish(tAck.c_str(), buf);
}

// ---------- Recepção de comandos MQTT ----------
void aoReceberMensagem(char* topico, byte* payload, unsigned int tamanho) {
  String msg;
  for (unsigned int i = 0; i < tamanho; i++) msg += (char)payload[i];
  msg.trim();

  long id = 0;
  int64_t t0 = 0;
  String acao = msg;

  // Aceita texto simples ("LED_ON") ou JSON ({"id":1,"acao":"LED_ON","t0":...})
  if (msg.startsWith("{")) {
    JsonDocument doc;
    if (deserializeJson(doc, msg) == DeserializationError::Ok) {
      id = doc["id"] | 0;
      t0 = doc["t0"] | (int64_t)0;
      acao = String((const char*)(doc["acao"] | ""));
    }
  }
  acao.toUpperCase();

  if      (acao == "LED_ON")     { modoAutomatico = false; digitalWrite(PINO_LED, HIGH); }
  else if (acao == "LED_OFF")    { modoAutomatico = false; digitalWrite(PINO_LED, LOW); }
  else if (acao == "BUZZER_ON")  { modoAutomatico = false; buzzer(true); }
  else if (acao == "BUZZER_OFF") { modoAutomatico = false; buzzer(false); }
  else if (acao == "AUTO")       { modoAutomatico = true; acionarAtuadores(alertaAtivo, alertaAtivo); }
  else { Serial.printf("Comando desconhecido: %s\n", acao.c_str()); return; }

  int64_t tAcao = agoraEpochMs();   // registrado logo após o acionamento do pino
  Serial.printf("Comando %s executado (id=%ld)\n", acao.c_str(), id);
  publicarAck(id, acao.c_str(), t0, tAcao);
}

// ---------- Conexões ----------
void conectarWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.printf("Conectando ao Wi-Fi %s", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_SENHA, 6);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.printf("\nWi-Fi conectado. IP: %s\n", WiFi.localIP().toString().c_str());
}

void conectarMQTT() {
  while (!mqtt.connected()) {
    String idCliente = "esp32-cardio-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    Serial.printf("Conectando ao broker %s:%d ... ", MQTT_BROKER, MQTT_PORTA);
    // Last Will: o broker publica "offline" se o ESP32 cair sem desconectar
    if (mqtt.connect(idCliente.c_str(), nullptr, nullptr, tStatus.c_str(), 1, true, "offline")) {
      Serial.println("conectado");
      mqtt.publish(tStatus.c_str(), "online", true);
      mqtt.subscribe(tCmd.c_str(), 1);   // QoS 1 para os comandos
    } else {
      Serial.printf("falhou (rc=%d). Nova tentativa em 2 s\n", mqtt.state());
      delay(2000);
    }
  }
}

// ---------- Processamento do ECG ----------
void processarAmostra() {
  eletrodoSolto = digitalRead(PINO_LO_MAIS) == HIGH || digitalRead(PINO_LO_MENOS) == HIGH;
  if (eletrodoSolto) { acimaDoLimiar = false; return; }

  int valor = analogRead(PINO_ECG);          // 0 a 4095 (12 bits)
  uint32_t agora = millis();

  // Envoltórias lentas de pico e vale -> limiar adaptativo no meio do caminho (60%)
  picoMovel = (valor > picoMovel) ? valor : picoMovel * 0.999f + valor * 0.001f;
  valeMovel = (valor < valeMovel) ? valor : valeMovel * 0.999f + valor * 0.001f;
  limiarAdaptativo = valeMovel + 0.6f * (picoMovel - valeMovel);

  // Borda de subida acima do limiar = complexo QRS (batimento)
  if (!acimaDoLimiar && valor > limiarAdaptativo && (agora - ultimoBatimentoMs) > REFRATARIO_MS) {
    acimaDoLimiar = true;
    if (ultimoBatimentoMs > 0) {
      uint32_t rr = agora - ultimoBatimentoMs;
      if (rr < 2000) {                       // descarta intervalos > 2 s (< 30 BPM)
        intervalosRR[idxRR] = rr;
        idxRR = (idxRR + 1) % 5;
        if (qtdRR < 5) qtdRR++;
        uint32_t soma = 0;
        for (uint8_t i = 0; i < qtdRR; i++) soma += intervalosRR[i];
        bpmAtual = (int)(60000.0f / (soma / (float)qtdRR) + 0.5f);   // média de até 5 intervalos R-R
      }
    }
    ultimoBatimentoMs = agora;
    horaUltimoBatimentoMs = agoraEpochMs();
  } else if (acimaDoLimiar && valor < limiarAdaptativo) {
    acimaDoLimiar = false;
  }
}

void avaliarAlerta() {
  bool novoAlerta = !eletrodoSolto && bpmAtual > 0 && (bpmAtual < bpmMinimo || bpmAtual > bpmMaximo);
  if (novoAlerta != alertaAtivo) {
    alertaAtivo = novoAlerta;
    mqtt.publish(tAlerta.c_str(), alertaAtivo ? "1" : "0", true);
  }
  if (modoAutomatico) acionarAtuadores(alertaAtivo, alertaAtivo);
}

void publicarBpm() {
  JsonDocument doc;
  doc["bpm"] = eletrodoSolto ? 0 : bpmAtual;
  doc["eletrodo_solto"] = eletrodoSolto;
  doc["alerta"] = alertaAtivo;
  doc["modo"] = modoAutomatico ? "auto" : "manual";
  doc["t_deteccao"] = horaUltimoBatimentoMs;   // horário do último batimento detectado (epoch ms)
  doc["t_envio"] = agoraEpochMs();
  char buf[200];
  serializeJson(doc, buf);
  mqtt.publish(tBpm.c_str(), buf);
  Serial.println(buf);
}

// ---------- Arduino ----------
void setup() {
  Serial.begin(115200);
  pinMode(PINO_LO_MAIS, INPUT);
  pinMode(PINO_LO_MENOS, INPUT);
  pinMode(PINO_LED, OUTPUT);
  pinMode(PINO_BUZZER, OUTPUT);
  acionarAtuadores(false, false);
  analogReadResolution(12);

  tBpm    = String(TOPICO_BASE) + "/bpm";
  tAlerta = String(TOPICO_BASE) + "/alerta";
  tCmd    = String(TOPICO_BASE) + "/cmd";
  tAck    = String(TOPICO_BASE) + "/ack";
  tStatus = String(TOPICO_BASE) + "/status";

  conectarWiFi();
  configTime(0, 0, "pool.ntp.org", "a.st1.ntp.br");   // relógio em UTC, usado nas medições de latência
  mqtt.setServer(MQTT_BROKER, MQTT_PORTA);
  mqtt.setCallback(aoReceberMensagem);
  mqtt.setKeepAlive(15);
  conectarMQTT();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) conectarWiFi();
  if (!mqtt.connected()) conectarMQTT();
  mqtt.loop();   // processa comandos recebidos e mantém a conexão (PINGREQ)

  uint32_t agoraUs = micros();
  if (agoraUs - ultimaAmostraUs >= PERIODO_AMOSTRA_US) {
    ultimaAmostraUs = agoraUs;
    processarAmostra();
  }

  if (millis() - ultimaPublicacaoMs >= PERIODO_PUBLICA_MS) {
    ultimaPublicacaoMs = millis();
    avaliarAlerta();
    publicarBpm();
  }
}
