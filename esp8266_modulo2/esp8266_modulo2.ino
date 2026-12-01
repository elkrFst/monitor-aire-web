#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <DHT.h>

//const char* WIFI_SSID = "Practicas";
//const char* WIFI_PASSWORD = "ucolfie26";
//const char* SERVER_URL = "https://monitordeaire.site/api/readings";

//const char* WIFI_SSID = "iPhone kris";
//const char* WIFI_PASSWORD = "hola123456";
//const char* SERVER_URL = "https://monitordeaire.site/api/readings";

//const char* WIFI_SSID = "FLOZAR";
//const char* WIFI_PASSWORD = "Salairalekri25$";
//const char* SERVER_URL = "https://monitordeaire.site/api/readings";
//const char* BUZZER_URL = "https://monitordeaire.site/api/buzzer";

const char* WIFI_SSID = "Lab_IoT_Pot";
const char* WIFI_PASSWORD = "iotfie2025";
const char* SERVER_URL = "https://monitordeaire.site/api/readings";
const char* BUZZER_URL = "https://monitordeaire.site/api/buzzer";

#define DHT_PIN D1
#define DHT_TYPE DHT11
#define MQ2_PIN A0
#define LED_RED_PIN D5
#define LED_GREEN_PIN D6
#define LED_YELLOW_PIN D7
#define BUZZER_PIN D2

const unsigned long READ_INTERVAL_MS = 2000;
const unsigned long POST_INTERVAL_MS = 2000;
const unsigned long BUZZER_POLL_INTERVAL_MS = 3000;
const float TEMPERATURE_WARNING_C = 30.0;
const float TEMPERATURE_CRITICAL_C = 40.0;

DHT dht(DHT_PIN, DHT_TYPE);
float temperature2 = NAN;
float humidity2 = NAN;
float mq2Raw = NAN;
unsigned long lastRead = 0;
unsigned long lastPost = 0;
unsigned long lastBuzzerPoll = 0;
unsigned long lastBuzzerRevision = 0;
bool hasBuzzerRevision = false;
bool buzzerMuted = false;

void updateAlarm(float temperature) {
  bool red = false;
  bool green = false;
  bool yellow = false;
  bool buzzer = false;

  if (!isfinite(temperature)) {
    digitalWrite(LED_RED_PIN, LOW);
    digitalWrite(LED_GREEN_PIN, LOW);
    digitalWrite(LED_YELLOW_PIN, LOW);
    digitalWrite(BUZZER_PIN, LOW);
    return;
  }

  if (temperature >= TEMPERATURE_CRITICAL_C) {
    red = true;
    buzzer = !buzzerMuted;
  } else if (temperature >= TEMPERATURE_WARNING_C) {
    yellow = true;
  } else {
    green = true;
  }

  digitalWrite(LED_RED_PIN, red ? HIGH : LOW);
  digitalWrite(LED_GREEN_PIN, green ? HIGH : LOW);
  digitalWrite(LED_YELLOW_PIN, yellow ? HIGH : LOW);
  digitalWrite(BUZZER_PIN, buzzer ? HIGH : LOW);
}

bool parseBuzzerControl(const String& body, bool& muted, unsigned long& revision) {
  const int mutedKey = body.indexOf("\"muted\"");
  const int revisionKey = body.indexOf("\"revision\"");
  if (mutedKey < 0 || revisionKey < 0) return false;
  const int mutedColon = body.indexOf(':', mutedKey);
  const int revisionColon = body.indexOf(':', revisionKey);
  if (mutedColon < 0 || revisionColon < 0) return false;

  String mutedValue = body.substring(mutedColon + 1);
  mutedValue.trim();
  if (mutedValue.startsWith("true")) {
    muted = true;
  } else if (mutedValue.startsWith("false")) {
    muted = false;
  } else {
    return false;
  }

  String revisionValue = body.substring(revisionColon + 1);
  revisionValue.trim();
  const int revisionEnd = revisionValue.indexOf('}');
  if (revisionEnd >= 0) revisionValue.remove(revisionEnd);
  revisionValue.trim();
  if (revisionValue.length() == 0) return false;
  for (unsigned int index = 0; index < revisionValue.length(); index++) {
    if (revisionValue[index] < '0' || revisionValue[index] > '9') return false;
  }
  revision = (unsigned long)revisionValue.toInt();
  return true;
}

void setRemoteBuzzerMuted(bool muted) {
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  if (!http.begin(client, BUZZER_URL)) {
    Serial.println("No se pudo iniciar la conexion al control del buzzer.");
    return;
  }

  char payload[24];
  snprintf(payload, sizeof(payload), "{\"muted\":%s}", muted ? "true" : "false");
  http.addHeader("Content-Type", "application/json");
  const int statusCode = http.POST(payload);
  if (statusCode == HTTP_CODE_OK) {
    bool confirmedMuted;
    unsigned long revision;
    if (parseBuzzerControl(http.getString(), confirmedMuted, revision)) {
      buzzerMuted = confirmedMuted;
      lastBuzzerRevision = revision;
      hasBuzzerRevision = true;
    } else {
      Serial.println("Respuesta no valida del control del buzzer.");
    }
  } else if (statusCode > 0) {
    Serial.printf("No se pudo actualizar el buzzer. HTTP %d\n", statusCode);
  } else {
    Serial.printf("Error al actualizar el buzzer: %s\n", http.errorToString(statusCode).c_str());
  }
  http.end();
}

void pollBuzzerControl() {
  if (WiFi.status() != WL_CONNECTED) return;

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  if (!http.begin(client, BUZZER_URL)) {
    Serial.println("No se pudo iniciar la consulta del control del buzzer.");
    return;
  }

  const int statusCode = http.GET();
  if (statusCode != HTTP_CODE_OK) {
    if (statusCode > 0) {
      Serial.printf("No se pudo consultar el buzzer. HTTP %d\n", statusCode);
    } else {
      Serial.printf("Error al consultar el buzzer: %s\n", http.errorToString(statusCode).c_str());
    }
    http.end();
    return;
  }

  bool requestedMute;
  unsigned long revision;
  const bool validControl = parseBuzzerControl(http.getString(), requestedMute, revision);
  http.end();
  if (!validControl) {
    Serial.println("Respuesta no valida del control del buzzer.");
    return;
  }

  if (!hasBuzzerRevision || revision != lastBuzzerRevision) {
    lastBuzzerRevision = revision;
    hasBuzzerRevision = true;
    buzzerMuted = requestedMute && isfinite(temperature2) && temperature2 >= TEMPERATURE_CRITICAL_C;
  }

  const bool alarmActive = isfinite(temperature2) && temperature2 >= TEMPERATURE_CRITICAL_C;
  if (!alarmActive) {
    buzzerMuted = false;
    if (requestedMute) setRemoteBuzzerMuted(false);
  }
  updateAlarm(temperature2);
}

void appendFloatField(char* buffer, size_t bufferSize, bool& hasField, const char* key, float value, int decimals) {
  char numBuf[16];
  if (isfinite(value)) {
    snprintf(numBuf, sizeof(numBuf), decimals == 0 ? "%.0f" : "%.1f", value);
  } else {
    snprintf(numBuf, sizeof(numBuf), "null");
  }

  char entry[48];
  snprintf(entry, sizeof(entry), "%s\"%s\":%s", hasField ? "," : "", key, numBuf);
  strncat(buffer, entry, bufferSize - strlen(buffer) - 1);
  hasField = true;
}

void postReadings() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi desconectado; se omitio el envio.");
    return;
  }

  char payload[128] = "{\"source\":\"esp8266\"";
  bool hasField = true;
  appendFloatField(payload, sizeof(payload), hasField, "temperature2", temperature2, 1);
  appendFloatField(payload, sizeof(payload), hasField, "humidity2", humidity2, 1);
  appendFloatField(payload, sizeof(payload), hasField, "mq2", mq2Raw, 0);

  strncat(payload, "}", sizeof(payload) - strlen(payload) - 1);

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  if (!http.begin(client, SERVER_URL)) {
    Serial.println("No se pudo iniciar la conexion HTTP al servidor.");
    return;
  }
  http.addHeader("Content-Type", "application/json");
  const int statusCode = http.POST(payload);
  if (statusCode > 0) {
    Serial.printf("Lecturas enviadas (%s). HTTP %d\n", payload, statusCode);
    if (statusCode >= 400) {
      Serial.println(http.getString());
    }
  } else {
    Serial.printf("Error al enviar lecturas: %s\n", http.errorToString(statusCode).c_str());
  }
  http.end();
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_RED_PIN, OUTPUT);
  pinMode(LED_GREEN_PIN, OUTPUT);
  pinMode(LED_YELLOW_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(LED_RED_PIN, LOW);
  digitalWrite(LED_GREEN_PIN, LOW);
  digitalWrite(LED_YELLOW_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);
  dht.begin();
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Conectando a Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
  }
  Serial.println();
  Serial.print("ESP8266 conectado; IP: ");
  Serial.println(WiFi.localIP());
}

void loop() {
  const unsigned long now = millis();

  if (now - lastRead >= READ_INTERVAL_MS) {
    lastRead = now;
    float measuredTemperature = dht.readTemperature();
    float measuredHumidity = dht.readHumidity();
    temperature2 = isnan(measuredTemperature) ? NAN : measuredTemperature;
    humidity2 = isnan(measuredHumidity) ? NAN : measuredHumidity;
    mq2Raw = analogRead(MQ2_PIN);
    updateAlarm(temperature2);
    Serial.printf("Temperatura: %.1f C | aviso desde %.1f C | alarma desde %.1f C\n",
      temperature2, TEMPERATURE_WARNING_C, TEMPERATURE_CRITICAL_C);
    if (isnan(measuredTemperature) || isnan(measuredHumidity)) {
      Serial.println("DHT11 del modulo 2 no respondio. Revise DATA, GND y VCC.");
    }
  }

  if (now - lastBuzzerPoll >= BUZZER_POLL_INTERVAL_MS) {
    lastBuzzerPoll = now;
    pollBuzzerControl();
  }

  if (now - lastPost >= POST_INTERVAL_MS) {
    lastPost = now;
    postReadings();
  }
}