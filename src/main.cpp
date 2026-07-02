/*
 * ESP32-S3 Tank Sensor for Victron GX
 * 
 * Reads Precision Circuits Digi-Level tank sensors via current sensing
 * and publishes levels to Victron GX devices via dbus-mqtt-devices driver.
 * 
 * Hardware: Seeed Studio XIAO ESP32-S3
 * 
 * See config.h for configuration options.
 */

#include <WiFi.h>
#include "config.h"
#if MQTT_USE_TLS
#include <WiFiClientSecure.h>
#endif
#include <ESPmDNS.h>
#include <WebServer.h>
#include <Update.h>
#include <esp_task_wdt.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <GxSession.h>
#include <GxClient.h>

// ============================================================================
// Data Structures
// ============================================================================

struct TankConfig {
    const char* serviceId;
    const char* name;
    uint8_t pin;
    uint8_t fluidType;
    uint8_t probeCount;
    float capacity;        // Liters
};

struct TankState {
    int rawADC;            // Raw ADC reading
    int level;             // Level percentage (0-100)
};

// State machine states (registration itself rides gxClient.connect(); WAIT polls
// the async DBus binding)
enum DeviceState {
    STATE_INIT,
    STATE_WIFI_CONNECT,
    STATE_MQTT_CONNECT,
    STATE_WAIT_REGISTRATION,
    STATE_RUNNING
};

// ============================================================================
// Tank Configuration
// ============================================================================

const TankConfig tanks[] = {
    { TANK_FRESH_SERVICE_ID, TANK_FRESH_NAME, TANK_FRESH_PIN, 
      TANK_FRESH_FLUID_TYPE, TANK_FRESH_PROBES, TANK_FRESH_CAPACITY },
    { TANK_GREY_SERVICE_ID, TANK_GREY_NAME, TANK_GREY_PIN,
      TANK_GREY_FLUID_TYPE, TANK_GREY_PROBES, TANK_GREY_CAPACITY },
    { TANK_BLACK_SERVICE_ID, TANK_BLACK_NAME, TANK_BLACK_PIN,
      TANK_BLACK_FLUID_TYPE, TANK_BLACK_PROBES, TANK_BLACK_CAPACITY }
};
const int TANK_COUNT = sizeof(tanks) / sizeof(tanks[0]);

// gx-projector-client service table: one Victron "tank" dbus service per tank
// (bus names become tank.mqtt_tanksensor_<serviceId>)
const gx::ServiceDef gxServices[] = {
    { TANK_FRESH_SERVICE_ID, "tank" },
    { TANK_GREY_SERVICE_ID, "tank" },
    { TANK_BLACK_SERVICE_ID, "tank" },
};

// ============================================================================
// Global State
// ============================================================================

#if MQTT_USE_TLS
WiFiClientSecure wifiClient;
#else
WiFiClient wifiClient;
#endif
PubSubClient mqttClient(wifiClient);

TankState tankStates[TANK_COUNT];
DeviceState deviceState = STATE_INIT;
WebServer otaServer(OTA_PORT);
bool otaInitialized = false;

// The gx-device-projector contract (registration/binding, online liveness, cookie
// re-announce, Proxy relay) lives in the shared library. dusa has no non-contract
// topics, so every inbound MQTT message is the library's to consume.
gx::GxSession gxSession(CLIENT_ID, DEVICE_VERSION, gxServices, TANK_COUNT);
gx::GxClient gxClient(mqttClient, gxSession);

int vrefADC = 0;  // Voltage reference reading from 5V rail
IPAddress mqttServerIP;

// Timing
unsigned long lastReadTime = 0;
unsigned long lastPublishTime = 0;
unsigned long stateEnteredTime = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastMQTTAttempt = 0;
unsigned long lastLedToggle = 0;
bool ledState = false;

// ============================================================================
// Debug Logging
// ============================================================================

#if ENABLE_SERIAL_DEBUG
    #define DEBUG_PRINT(x) Serial.print(x)
    #define DEBUG_PRINTLN(x) Serial.println(x)
    #define DEBUG_PRINTF(...) Serial.printf(__VA_ARGS__)
#else
    #define DEBUG_PRINT(x)
    #define DEBUG_PRINTLN(x)
    #define DEBUG_PRINTF(...)
#endif

// ============================================================================
// LED Status Functions
// ============================================================================

#if ENABLE_LED_STATUS
void ledSetup() {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LED_OFF);
}

void ledSolid() {
    digitalWrite(LED_PIN, LED_ON);
}

void ledOff() {
    digitalWrite(LED_PIN, LED_OFF);
}

void ledBlink(unsigned long intervalMs) {
    unsigned long now = millis();
    if (now - lastLedToggle >= intervalMs) {
        lastLedToggle = now;
        ledState = !ledState;
        digitalWrite(LED_PIN, ledState ? LED_ON : LED_OFF);
    }
}

void ledDoubleBlink() {
    // Pattern: ON-OFF-ON-OFF----
    unsigned long phase = (millis() / 100) % 20;
    if (phase == 0 || phase == 2) {
        digitalWrite(LED_PIN, LED_ON);
    } else {
        digitalWrite(LED_PIN, LED_OFF);
    }
}

void updateLedStatus() {
    switch (deviceState) {
        case STATE_WIFI_CONNECT:
            ledBlink(500);  // 1Hz - slow blink
            break;
        case STATE_MQTT_CONNECT:
            ledBlink(125);  // 4Hz - fast blink
            break;
        case STATE_WAIT_REGISTRATION:
            ledDoubleBlink();
            break;
        case STATE_RUNNING:
            ledSolid();
            break;
        default:
            ledOff();
            break;
    }
}
#else
void ledSetup() {}
void ledSolid() {}
void ledOff() {}
void updateLedStatus() {}
#endif

// ============================================================================
// ADC Functions
// ============================================================================

void adcSetup() {
    analogReadResolution(ADC_RESOLUTION);
    analogSetAttenuation(ADC_11db);  // Full range 0-3.3V
    
    // Initialize each tank's ADC pin
    for (int i = 0; i < TANK_COUNT; i++) {
        pinMode(tanks[i].pin, INPUT);
    }
    pinMode(PIN_VREF, INPUT);
}

int readADCAverage(uint8_t pin) {
    long sum = 0;
    for (int i = 0; i < ADC_SAMPLES; i++) {
        sum += analogRead(pin);
        delayMicroseconds(ADC_SAMPLE_DELAY_US);
    }
    return sum / ADC_SAMPLES;
}

// Convert ADC to level percentage
// Signal is INVERTED: higher ADC = emptier tank
// Thresholds calculated dynamically from voltage reference
int adcToLevel(int adcValue, int probeCount) {
    if (vrefADC == 0) return 0;  // Not calibrated yet
    
    if (probeCount == 3) {
        // Thresholds as ratio of reference voltage
        int thresh0  = (vrefADC * THRESH_0_RATIO) / 1000;
        int thresh33 = (vrefADC * THRESH_33_RATIO) / 1000;
        int thresh66 = (vrefADC * THRESH_66_RATIO) / 1000;
        
        if (adcValue > thresh0)  return 0;
        if (adcValue > thresh33) return 33;
        if (adcValue > thresh66) return 66;
        return 100;
    }
    
    // Fallback: linear interpolation
    int adcFull = (vrefADC * FULL_RATIO) / 1000;
    int level = (vrefADC - adcValue) * 100 / (vrefADC - adcFull);
    return constrain(level, 0, 100);
}

void readAllTanks() {
    // Read voltage reference first (5V through same divider, no sensor)
    vrefADC = readADCAverage(PIN_VREF);
    
    for (int i = 0; i < TANK_COUNT; i++) {
        tankStates[i].rawADC = readADCAverage(tanks[i].pin);
        tankStates[i].level = adcToLevel(tankStates[i].rawADC, tanks[i].probeCount);
    }
}

// ============================================================================
// WiFi Functions
// ============================================================================

void wifiSetup() {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
}

bool wifiConnect() {
    if (WiFi.status() == WL_CONNECTED) {
        return true;
    }
    
    unsigned long now = millis();
    if (now - lastWiFiAttempt < WIFI_RECONNECT_DELAY_MS) {
        return false;
    }
    lastWiFiAttempt = now;
    
    DEBUG_PRINTF("Connecting to WiFi: %s\n", WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    
    // Non-blocking - we'll check status on next loop
    return false;
}

bool wifiIsConnected() {
    return WiFi.status() == WL_CONNECTED;
}

bool resolveMqttServer() {
    // Check if MQTT_SERVER is already an IP address
    if (mqttServerIP.fromString(MQTT_SERVER)) {
        DEBUG_PRINTF("MQTT server is IP: %s\n", mqttServerIP.toString().c_str());
        return true;
    }
    
    // Resolve hostname (handles .local mDNS names)
    DEBUG_PRINTF("Resolving %s...\n", MQTT_SERVER);
    if (WiFi.hostByName(MQTT_SERVER, mqttServerIP)) {
        DEBUG_PRINTF("Resolved %s to %s\n", MQTT_SERVER, mqttServerIP.toString().c_str());
        return true;
    }
    
    DEBUG_PRINTF("Failed to resolve %s\n", MQTT_SERVER);
    return false;
}

// ============================================================================
// OTA Functions
// ============================================================================

void otaSetup() {
    if (otaInitialized) return;

    MDNS.begin(MDNS_HOSTNAME);

    otaServer.on("/", HTTP_GET, []() {
        otaServer.send(200, "text/html",
            "<html><head><title>Dusa OTA</title></head><body>"
            "<h1>Dusa OTA Update</h1>"
            "<p>Version: " DEVICE_VERSION "</p>"
            "<form method='POST' action='/update' enctype='multipart/form-data'>"
            "<input type='file' name='firmware' accept='.bin'><br><br>"
            "<input type='submit' value='Upload Firmware'>"
            "</form></body></html>"
        );
    });

    otaServer.on("/version", HTTP_GET, []() {
        otaServer.send(200, "application/json",
            "{\"version\":\"" DEVICE_VERSION "\",\"client_id\":\"" CLIENT_ID "\"}");
    });

    otaServer.on("/update", HTTP_POST, []() {
        bool ok = !Update.hasError();
        otaServer.sendHeader("Connection", "close");
        otaServer.send(ok ? 200 : 500, "text/plain", ok ? "OK\n" : "FAIL\n");
        if (ok) {
            delay(500);
            ESP.restart();
        }
    }, []() {
        HTTPUpload& upload = otaServer.upload();
        if (upload.status == UPLOAD_FILE_START) {
            DEBUG_PRINTF("OTA update: %s\n", upload.filename.c_str());
            if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
                DEBUG_PRINTF("OTA begin failed: %s\n", Update.errorString());
            }
        } else if (upload.status == UPLOAD_FILE_WRITE) {
            esp_task_wdt_reset();
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                DEBUG_PRINTF("OTA write failed: %s\n", Update.errorString());
            }
        } else if (upload.status == UPLOAD_FILE_END) {
            if (Update.end(true)) {
                DEBUG_PRINTF("OTA complete: %u bytes\n", upload.totalSize);
            } else {
                DEBUG_PRINTF("OTA end failed: %s\n", Update.errorString());
            }
        } else if (upload.status == UPLOAD_FILE_ABORTED) {
            Update.abort();
            DEBUG_PRINTLN("OTA aborted");
        }
    });

    otaServer.begin();
    otaInitialized = true;
    DEBUG_PRINTF("OTA ready: http://%s.local/update\n", MDNS_HOSTNAME);
}

// ============================================================================
// MQTT Functions
// ============================================================================

void mqttCallback(char* topic, byte* payload, unsigned int length);

void mqttSetup() {
    #if MQTT_USE_TLS
    // Skip certificate verification for self-signed certs
    wifiClient.setInsecure();
    #endif
    mqttClient.setCallback(mqttCallback);
    // (No setBufferSize needed: gxClient.connect() floors the buffer at 1024 —
    // the old 512 was borderline for a 3-tank DBus reply.)
}

// Board-authored initial values for one tank's registration init, rebuilt from the
// tank table on every (re-)announce. Under v2 these seed the dbus paths once at
// device build (freakent applies init only while the device isn't already online),
// so the static identity leaves the periodic Proxy publish.
void fillTankInit(const char* tag, JsonObject init, void* ctx) {
    (void)ctx;
    for (int i = 0; i < TANK_COUNT; i++) {
        if (strcmp(tanks[i].serviceId, tag) != 0) continue;
        init["CustomName"] = tanks[i].name;
        init["FluidType"] = tanks[i].fluidType;
        init["Capacity"] = tanks[i].capacity / 1000.0f;  // Convert L to m³
        return;
    }
}

bool mqttConnect() {
    if (mqttClient.connected()) {
        return true;
    }

    unsigned long now = millis();
    if (now - lastMQTTAttempt < MQTT_RECONNECT_DELAY_MS) {
        return false;
    }
    lastMQTTAttempt = now;

    DEBUG_PRINTF("Connecting to MQTT: %s:%d\n", mqttServerIP.toString().c_str(), MQTT_PORT);

    // The lib runs the whole contract prologue: CONNECT with will = RETAINED "0" on
    // device/<id>/online (a dead sensor can no longer leave ghost tanks — the old
    // non-retained /Status will only reached live subscribers), retained online=1,
    // subscribe DBus, publish the NON-retained v2 registration. Binding completes
    // asynchronously in STATE_WAIT_REGISTRATION.
    if (gxClient.connect(MQTT_USER, MQTT_PASS)) {
        DEBUG_PRINTLN("MQTT connected");
        return true;
    } else {
        DEBUG_PRINTF("MQTT connect failed, rc=%d\n", mqttClient.state());
        return false;
    }
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    // Everything dusa receives is projector-contract traffic (DBus binding, online
    // self-heal, cookie re-announce) — all consumed inside the library.
    gxClient.handleMessage(topic, payload, length);
}

// ============================================================================
// Publishing Functions
// ============================================================================

void publishTankViaProxy(int tankIndex) {
    TankConfig const& tank = tanks[tankIndex];
    TankState& state = tankStates[tankIndex];

    float remaining = tank.capacity * state.level / 100.0f;

    // {"topicPath":"W/<portal>/tank/<inst>","values":{...}} — null when not bound.
    // Static identity (CustomName/FluidType/Capacity) rides the registration init
    // now; only the measurements flow per publish.
    JsonDocument doc;
    JsonObject values = gxSession.proxyValues(doc, tank.serviceId);
    if (values.isNull()) return;

    values["Level"] = state.level;
    values["Remaining"] = remaining / 1000.0f;  // Convert L to m³
    values["Status"] = 0;                       // 0 = OK

    DEBUG_PRINTF("Publishing %s: %s=%d%%\n", gxSession.proxyTopic(), tank.serviceId, state.level);
    gxClient.publishProxy(doc);     // streamed, non-retained
}

void publishAllTanks() {
    for (int i = 0; i < TANK_COUNT; i++) {
        publishTankViaProxy(i);
    }
}

// ============================================================================
// State Machine
// ============================================================================

void changeState(DeviceState newState) {
    if (deviceState != newState) {
        DEBUG_PRINTF("State: %d -> %d\n", deviceState, newState);
        deviceState = newState;
        stateEnteredTime = millis();
    }
}

void runStateMachine() {
    unsigned long now = millis();
    unsigned long stateTime = now - stateEnteredTime;
    
    switch (deviceState) {
        case STATE_INIT:
            changeState(STATE_WIFI_CONNECT);
            break;
            
        case STATE_WIFI_CONNECT:
            if (wifiIsConnected()) {
                DEBUG_PRINTF("WiFi connected, IP: %s\n", WiFi.localIP().toString().c_str());
                otaSetup();

                // Resolve MQTT server hostname (supports mDNS .local names)
                if (resolveMqttServer()) {
                    mqttClient.setServer(mqttServerIP, MQTT_PORT);
                    changeState(STATE_MQTT_CONNECT);
                } else {
                    // Resolution failed, will retry on next loop
                    DEBUG_PRINTLN("MQTT server resolution failed, retrying...");
                }
            } else {
                wifiConnect();
                // Timeout check
                if (stateTime > WIFI_CONNECT_TIMEOUT_MS) {
                    DEBUG_PRINTLN("WiFi timeout, retrying...");
                    WiFi.disconnect();
                    stateEnteredTime = now;
                }
            }
            break;
            
        case STATE_MQTT_CONNECT:
            if (!wifiIsConnected()) {
                changeState(STATE_WIFI_CONNECT);
                break;
            }
            
            if (mqttConnect()) {
                // gxClient.connect() already published the registration; wait for
                // the async DBus binding.
                changeState(STATE_WAIT_REGISTRATION);
            } else if (stateTime > MQTT_CONNECT_TIMEOUT_MS) {
                DEBUG_PRINTLN("MQTT timeout, retrying...");
                stateEnteredTime = now;
            }
            break;

        case STATE_WAIT_REGISTRATION:
            if (!mqttClient.connected()) {
                changeState(STATE_MQTT_CONNECT);
                break;
            }

            if (gxSession.bound()) {
                DEBUG_PRINTLN("All tanks registered successfully");
                changeState(STATE_RUNNING);
                // Force immediate publish
                lastPublishTime = 0;
            } else if (stateTime > REGISTRATION_TIMEOUT_MS) {
                // Registration and binding are per-connection: retry means redoing
                // the whole handshake on a fresh connection.
                DEBUG_PRINTLN("Registration timeout, reconnecting...");
                mqttClient.disconnect();
                changeState(STATE_MQTT_CONNECT);
            }
            break;

        case STATE_RUNNING:
            if (!wifiIsConnected()) {
                changeState(STATE_WIFI_CONNECT);
                break;
            }

            if (!mqttClient.connected()) {
                resolveMqttServer();
                mqttClient.setServer(mqttServerIP, MQTT_PORT);
                changeState(STATE_MQTT_CONNECT);
                break;
            }

            if (gxClient.needsRebind()) {
                // A re-announce reply carried different instances: our topic bases
                // are stale. Reconnect to rebind cleanly (connect() clears the flag).
                DEBUG_PRINTLN("Instance rebind required, reconnecting...");
                mqttClient.disconnect();
                changeState(STATE_MQTT_CONNECT);
                break;
            }

            // Normal operation handled in main loop
            break;
    }
}

// ============================================================================
// Serial Calibration Interface
// ============================================================================

#if ENABLE_CALIBRATION_MODE
void processSerialCommand(String cmd) {
    cmd.trim();
    cmd.toUpperCase();
    
    if (cmd == "RAW") {
        Serial.println("\n--- Raw ADC Readings ---");
        int ref = readADCAverage(PIN_VREF);
        Serial.printf("Reference (5V): ADC=%d\n", ref);
        Serial.printf("Thresholds: 0%%=%d, 33%%=%d, 66%%=%d\n",
            (ref * THRESH_0_RATIO) / 1000,
            (ref * THRESH_33_RATIO) / 1000,
            (ref * THRESH_66_RATIO) / 1000);
        Serial.println("(Inverted: higher ADC = emptier)");
        for (int i = 0; i < TANK_COUNT; i++) {
            int raw = readADCAverage(tanks[i].pin);
            int level = adcToLevel(raw, tanks[i].probeCount);
            Serial.printf("%s: ADC=%d  Level=%d%%\n",
                         tanks[i].name, raw, level);
        }
    }
    else if (cmd == "STATUS") {
        Serial.println("\n--- Status ---");
        Serial.printf("State: %d\n", deviceState);
        Serial.printf("WiFi: %s (%s)\n", 
                     wifiIsConnected() ? "Connected" : "Disconnected",
                     WiFi.localIP().toString().c_str());
        Serial.printf("MQTT: %s\n", mqttClient.connected() ? "Connected" : "Disconnected");
        Serial.printf("Portal ID: %s\n", gxSession.portalId());
        Serial.printf("Registered: %s\n", gxSession.bound() ? "yes" : "no");
        Serial.printf("Vref ADC: %d\n", vrefADC);
        Serial.println("\nTanks:");
        for (int i = 0; i < TANK_COUNT; i++) {
            Serial.printf("  %s: %d%% (ADC=%d, instance=%d)\n",
                         tanks[i].name,
                         tankStates[i].level,
                         tankStates[i].rawADC,
                         gxSession.instance(tanks[i].serviceId));
        }
    }
    else if (cmd == "HELP") {
        Serial.println("\n--- Commands ---");
        Serial.println("RAW    - Show raw ADC readings");
        Serial.println("STATUS - Show device status");
        Serial.println("HELP   - Show this help");
    }
    else if (cmd.length() > 0) {
        Serial.printf("Unknown command: %s\n", cmd.c_str());
        Serial.println("Type HELP for available commands");
    }
}

void handleSerialInput() {
    static String inputBuffer;
    
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\n' || c == '\r') {
            if (inputBuffer.length() > 0) {
                processSerialCommand(inputBuffer);
                inputBuffer = "";
            }
        } else {
            inputBuffer += c;
        }
    }
}
#else
void handleSerialInput() {}
#endif

// ============================================================================
// Arduino Setup & Loop
// ============================================================================

void setup() {
    #if ENABLE_SERIAL_DEBUG
    Serial.begin(SERIAL_BAUD);
    delay(1000);  // Allow serial to initialize
    Serial.println("\n\n================================");
    Serial.println("ESP32-S3 Tank Sensor");
    Serial.printf("Version: %s\n", DEVICE_VERSION);
    Serial.printf("Client ID: %s\n", CLIENT_ID);
    Serial.println("================================\n");
    #endif
    
    // Initialize tank states
    for (int i = 0; i < TANK_COUNT; i++) {
        tankStates[i].rawADC = 0;
        tankStates[i].level = 0;
    }

    // Projector contract wiring: init values per tank (no message handler — dusa
    // has no non-contract topics)
    gxClient.setInitFiller(fillTankInit, nullptr);

    ledSetup();
    adcSetup();
    wifiSetup();
    mqttSetup();

    // Hardware watchdog — resets device if loop() stalls
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    esp_task_wdt_config_t wdtConfig = {
        .timeout_ms = WDT_TIMEOUT_S * 1000,
        .idle_core_mask = 0,
        .trigger_panic = true,
    };
    esp_task_wdt_reconfigure(&wdtConfig);
#else
    // arduino-esp32 2.x (IDF 4.4) API
    esp_task_wdt_init(WDT_TIMEOUT_S, true);
#endif
    esp_task_wdt_add(NULL);

    DEBUG_PRINTLN("Setup complete, starting state machine");
}

void loop() {
    unsigned long now = millis();
    esp_task_wdt_reset();
    otaServer.handleClient();

    // Always process MQTT messages
    if (mqttClient.connected()) {
        mqttClient.loop();
    }
    
    // Run state machine
    runStateMachine();
    
    // Update LED
    updateLedStatus();
    
    // Handle serial commands
    handleSerialInput();
    
    // Only do tank operations when running
    if (deviceState != STATE_RUNNING) {
        return;
    }
    
    // Read ADC periodically
    if (now - lastReadTime >= READ_INTERVAL_MS) {
        lastReadTime = now;
        readAllTanks();
        
        #if ENABLE_SERIAL_DEBUG
        // Log readings periodically
        for (int i = 0; i < TANK_COUNT; i++) {
            DEBUG_PRINTF("%s: %d%% (ADC=%d, vref=%d)\n", 
                        tanks[i].name, tankStates[i].level, tankStates[i].rawADC, vrefADC);
        }
        #endif
    }
    
    // Publish periodically
    if (now - lastPublishTime >= PUBLISH_INTERVAL_MS) {
        lastPublishTime = now;
        publishAllTanks();
    }
}
