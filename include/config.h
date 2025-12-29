#ifndef CONFIG_H
#define CONFIG_H

// ============================================================================
// WiFi Configuration
// ============================================================================
#define WIFI_SSID "your_ssid"
#define WIFI_PASS "your_password"

// ============================================================================
// MQTT Configuration (Victron GX Device)
// ============================================================================
#define MQTT_SERVER "192.168.1.100"  // Cerbo GX / Ekrano IP address
#define MQTT_PORT 1883

// ============================================================================
// Device Identity
// ============================================================================
#define CLIENT_ID "tanksensor"
#define DEVICE_VERSION "v1.0.0"

// ============================================================================
// ADC Configuration
// ============================================================================
#define ADC_RESOLUTION 12              // 12-bit ADC (0-4095)
#define ADC_MAX 4095
#define ADC_VREF 3.3f
#define SENSE_RESISTOR 390.0f          // Ohms - current sense resistor

// ADC reading parameters
#define ADC_SAMPLES 16                 // Number of samples to average
#define ADC_SAMPLE_DELAY_US 100        // Microseconds between samples

// Threshold calculation constants
// Each probe adds ~2.5mA through 390Ω = ~0.975V = ~1210 counts
#define COUNTS_PER_PROBE 1210
#define NOISE_MARGIN 200               // ADC counts below this = empty

// ============================================================================
// Timing Configuration (milliseconds)
// ============================================================================
#define READ_INTERVAL_MS 5000          // Read ADC every 5 seconds
#define PUBLISH_INTERVAL_MS 30000      // Publish to MQTT every 30 seconds
#define HEARTBEAT_INTERVAL_MS 60000    // Keepalive every 60 seconds

// Connection timeouts
#define WIFI_CONNECT_TIMEOUT_MS 30000  // WiFi connection timeout
#define MQTT_CONNECT_TIMEOUT_MS 10000  // MQTT connection timeout
#define REGISTRATION_TIMEOUT_MS 10000  // Wait for DBus response

// Reconnection delays
#define WIFI_RECONNECT_DELAY_MS 5000   // Delay between WiFi reconnect attempts
#define MQTT_RECONNECT_DELAY_MS 2000   // Delay between MQTT reconnect attempts

// ============================================================================
// Pin Assignments (XIAO ESP32-S3)
// ============================================================================
#define PIN_FRESH_WATER A0             // GPIO1 - ADC1_CH0
#define PIN_GREY_WATER  A1             // GPIO2 - ADC1_CH1
#define PIN_BLACK_WATER A2             // GPIO3 - ADC1_CH2
// #define PIN_FUEL     A3             // GPIO4 - Reserved for future use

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
#define TANK_FRESH_PROBES       4       // Number of level sensors
#define TANK_FRESH_CAPACITY     300.0f  // Liters

#define TANK_GREY_SERVICE_ID    "grey"
#define TANK_GREY_NAME          "Grey Water"
#define TANK_GREY_PIN           PIN_GREY_WATER
#define TANK_GREY_FLUID_TYPE    2       // Waste water
#define TANK_GREY_PROBES        3
#define TANK_GREY_CAPACITY      150.0f

#define TANK_BLACK_SERVICE_ID   "black"
#define TANK_BLACK_NAME         "Black Water"
#define TANK_BLACK_PIN          PIN_BLACK_WATER
#define TANK_BLACK_FLUID_TYPE   5       // Black water
#define TANK_BLACK_PROBES       3
#define TANK_BLACK_CAPACITY     150.0f

// ============================================================================
// Feature Toggles
// ============================================================================
#define ENABLE_SERIAL_DEBUG 1          // Enable Serial debug output
#define ENABLE_CALIBRATION_MODE 1      // Enable serial calibration commands
#define ENABLE_LED_STATUS 1            // Enable LED status indicators

// Serial baud rate
#define SERIAL_BAUD 115200

#endif // CONFIG_H
