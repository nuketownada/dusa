#ifndef CONFIG_H
#define CONFIG_H
#if __has_include("secrets.h")
#include "secrets.h"
#endif

// ============================================================================
// WiFi Configuration
// Can be overridden via build flags: -DWIFI_SSID=\"...\" -DWIFI_PASS=\"...\"
// ============================================================================
#ifndef WIFI_SSID
#define WIFI_SSID "your_ssid"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "your_password"
#endif

// ============================================================================
// MQTT Configuration (Victron GX Device)
// Uses TLS on port 8883 (Venus OS secure mode default)
// Can be overridden via build flag: -DMQTT_SERVER=\"...\"
// ============================================================================
#ifndef MQTT_SERVER
#define MQTT_SERVER "venus.local"        // mDNS hostname (or IP address)
#endif
#define MQTT_PORT 8883                   // TLS port (use 1883 for insecure)
#define MQTT_USE_TLS 1                   // Enable TLS (set to 0 for insecure)

#ifndef MQTT_USER
#define MQTT_USER "victron"
#endif
#ifndef MQTT_PASS
#define MQTT_PASS ""
#endif

// ============================================================================
// Device Identity
// ============================================================================
#define CLIENT_ID "tanksensor"
#define DEVICE_VERSION "v1.0.0"
#define MDNS_HOSTNAME "dusa"
#define OTA_PORT 80

// ============================================================================
// ADC Configuration
// ============================================================================
#define ADC_RESOLUTION 12              // 12-bit ADC (0-4095)

// ADC reading parameters
#define ADC_SAMPLES 64                 // Number of samples to average
#define ADC_SAMPLE_DELAY_US 100        // Microseconds between samples

// Threshold ratios (parts per 1000) relative to voltage reference
// Empirical: Empty=3820, 1/3=3690, 2/3=3560, Full=3450
// Midpoints as ratio of empty: 98.3%, 94.9%, 91.8%
#define THRESH_0_RATIO   983           // above = 0% (Empty)
#define THRESH_33_RATIO  949           // above = 33%
#define THRESH_66_RATIO  918           // above = 66%
#define FULL_RATIO       903           // ~90.3% of ref = full

// ============================================================================
// Timing Configuration (milliseconds)
// ============================================================================
#define READ_INTERVAL_MS 5000          // Read ADC every 5 seconds
#define PUBLISH_INTERVAL_MS 30000      // Publish to MQTT every 30 seconds

// Connection timeouts
#define WIFI_CONNECT_TIMEOUT_MS 30000  // WiFi connection timeout
#define MQTT_CONNECT_TIMEOUT_MS 10000  // MQTT connection timeout
#define REGISTRATION_TIMEOUT_MS 10000  // Wait for DBus response

// Reconnection delays
#define WIFI_RECONNECT_DELAY_MS 5000   // Delay between WiFi reconnect attempts
#define MQTT_RECONNECT_DELAY_MS 2000   // Delay between MQTT reconnect attempts

// Watchdog
#define WDT_TIMEOUT_S 30              // Hardware watchdog timeout (seconds)

// ============================================================================
// Pin Assignments (XIAO ESP32-S3)
// ============================================================================
#define PIN_FRESH_WATER A0             // GPIO1 - ADC1_CH0
#define PIN_GREY_WATER  A1             // GPIO2 - ADC1_CH1
#define PIN_VREF        A2             // GPIO3 - 5V reference (6.8k/10k divider, no sensor)
#define PIN_BLACK_WATER A3             // GPIO4 - ADC1_CH3

// LED Pin (XIAO ESP32-S3 onboard LED is active LOW)
#define LED_PIN LED_BUILTIN
#define LED_ON LOW
#define LED_OFF HIGH

// ============================================================================
// Tank Configuration
// ============================================================================
// Victron Fluid Types:
//   0 = Fuel, 1 = Fresh water, 2 = Waste water, 3 = Live well,
//   4 = Oil, 5 = Black water, 6 = Gasoline, 7 = Diesel,
//   8 = LPG, 9 = LNG, 10 = Hydraulic oil, 11 = Raw water

// Tank definitions - adjust capacities and probe counts for your setup
// Format: { serviceId, name, pin, fluidType, probeCount, capacityLiters }

#define TANK_FRESH_SERVICE_ID   "fresh"
#define TANK_FRESH_NAME         "Fresh Water"
#define TANK_FRESH_PIN          PIN_FRESH_WATER
#define TANK_FRESH_FLUID_TYPE   1       // Fresh water
#define TANK_FRESH_PROBES       3       // Number of level sensors
#define TANK_FRESH_CAPACITY     397.5f  //(105Gal) Liters

#define TANK_GREY_SERVICE_ID    "grey"
#define TANK_GREY_NAME          "Grey Water"
#define TANK_GREY_PIN           PIN_GREY_WATER
#define TANK_GREY_FLUID_TYPE    2       //(65Gal) Waste water
#define TANK_GREY_PROBES        3
#define TANK_GREY_CAPACITY      246.0f

#define TANK_BLACK_SERVICE_ID   "black"
#define TANK_BLACK_NAME         "Black Water"
#define TANK_BLACK_PIN          PIN_BLACK_WATER
#define TANK_BLACK_FLUID_TYPE   5       //(45Gal) Black water
#define TANK_BLACK_PROBES       3
#define TANK_BLACK_CAPACITY     170.3f

// ============================================================================
// Feature Toggles
// ============================================================================
#define ENABLE_SERIAL_DEBUG 1          // Enable Serial debug output
#define ENABLE_CALIBRATION_MODE 1      // Enable serial calibration commands
#define ENABLE_LED_STATUS 1            // Enable LED status indicators

// Serial baud rate
#define SERIAL_BAUD 115200

#endif // CONFIG_H
