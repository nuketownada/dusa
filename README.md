# ESP32-S3 Tank Sensor for Victron GX

Arduino firmware for Seeed XIAO ESP32-S3 that reads Precision Circuits Digi-Level tank sensors and publishes levels to Victron GX devices via the dbus-mqtt-devices driver.

## Hardware Requirements

- Seeed Studio XIAO ESP32-S3
- 3× 390Ω resistors (1/4W) - current sense resistors
- Enclosure (weather-resistant if installing in bay)
- USB-C cable for power

## Wiring

```
                          ┌─────────────────┐
                          │  XIAO ESP32-S3  │
                          │                 │
Panel Tank 1 ────┬────────┤ A0         5V  ├──── USB Power
                 │        │                 │
                390Ω      │                 │
                 │        │                 │
                 ├────────┤ GND             │
                 │        │                 │
Panel Tank 2 ────┬────────┤ A1              │
                 │        │                 │
                390Ω      │                 │
                 │        │                 │
                 ├────────┤ GND             │
                 │        │                 │
Panel Tank 3 ────┬────────┤ A2              │
                 │        │                 │
                390Ω      │                 │
                 │        │                 │
                 └────────┤ GND             │
                          └─────────────────┘
```

Connect the ESP32 ground to your tank panel's ground reference.

## Software Setup

### Prerequisites

1. Install Arduino IDE or PlatformIO
2. Add ESP32 board support (use Espressif's ESP32 board package)
3. Install required libraries:
   - **PubSubClient** by Nick O'Leary (MQTT)
   - **ArduinoJson** by Benoit Blanchon

### Configuration

Edit `config.h` with your settings:

```cpp
// WiFi
#define WIFI_SSID "your_ssid"
#define WIFI_PASS "your_password"

// MQTT - your Cerbo GX or Ekrano IP address
#define MQTT_SERVER "192.168.1.100"

// Tank capacities (liters) and probe counts
#define TANK_FRESH_PROBES       4
#define TANK_FRESH_CAPACITY     300.0f
// ... etc
```

### Victron GX Setup

1. Enable MQTT on your Victron GX device:
   - Go to Settings → Services → MQTT
   - Enable "MQTT on LAN (SSL)"
   - Note the IP address

2. Install dbus-mqtt-devices driver if not present:
   - This driver allows MQTT devices to register with the GX
   - See: https://github.com/freakent/dbus-mqtt-devices

### Upload

1. Select board: "XIAO_ESP32S3"
2. Connect via USB-C
3. Upload the sketch

## LED Status Indicators

| Pattern | Meaning |
|---------|---------|
| Solid ON | Running normally |
| Slow blink (1Hz) | Connecting to WiFi |
| Fast blink (4Hz) | Connecting to MQTT |
| Double blink | Waiting for registration |
| OFF | Error or initializing |

## Serial Commands

Connect at 115200 baud for debugging:

| Command | Description |
|---------|-------------|
| `RAW` | Show raw ADC readings, voltage, and current |
| `STATUS` | Show device status, WiFi, MQTT, and tank levels |
| `HELP` | List available commands |

## How It Works

### Sensor Circuit

The Digi-Level system uses capacitive sensors that switch ~2kΩ resistors in parallel when water is detected. By measuring current through a 390Ω sense resistor, we can determine how many sensors are active:

| Level | Sensors | Current | ADC Count |
|-------|---------|---------|-----------|
| Empty | 0 | 0mA | ~0 |
| 1/3 | 1 | 2.5mA | ~1210 |
| 2/3 | 2 | 5.0mA | ~2420 |
| Full | 3 | 7.5mA | ~3630 |

### MQTT Protocol

The firmware uses the dbus-mqtt-devices registration protocol:

1. On connect, publishes registration to `device/tanksensor/Status`
2. Receives device instance assignments on `device/tanksensor/DBus`
3. Publishes tank values via `device/tanksensor/Proxy`
4. Last Will message notifies GX on disconnect

### State Machine

```
INIT → WIFI_CONNECT → MQTT_CONNECT → REGISTER → WAIT_REGISTRATION → RUNNING
         ↑                  ↑              ↑                            │
         └──────────────────┴──────────────┴────────────────────────────┘
                              (on connection loss)
```

## Calibration

If your ADC readings don't match the expected values:

1. Connect via serial and run `RAW` command
2. Note actual ADC counts at each tank level
3. Adjust `COUNTS_PER_PROBE` and `NOISE_MARGIN` in `config.h`

For more precise calibration, you can implement the threshold table approach in the spec document.

## Troubleshooting

**No WiFi connection:**
- Check SSID and password in config.h
- Verify ESP32 is in range
- LED will slow-blink continuously

**MQTT won't connect:**
- Verify GX device IP address
- Check that MQTT is enabled on GX
- Ensure no firewall blocking port 1883
- LED will fast-blink continuously

**Tanks not appearing in VRM:**
- Verify dbus-mqtt-devices driver is installed
- Check serial output for registration errors
- Confirm portalId is being received

**ADC readings seem wrong:**
- Use `RAW` command to see actual values
- Verify 390Ω resistors are installed correctly
- Check ground reference connection

## License

MIT License - See LICENSE file
