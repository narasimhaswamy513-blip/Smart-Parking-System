# Smart Parking System

An ESP32-based smart parking prototype with QR-code vehicle identification, entry/exit sensing, servo-operated barriers, an LCD status display, local slot/wallet persistence, and optional Firebase Realtime Database monitoring. The main controller communicates with two ESP32-CAM QR scanners over ESP-NOW.

## Repository structure

```text
Smart-Parking-System/
├── esp32-main/
│   └── esp_main.ino
├── entry-camera/
│   └── entry_cam.ino
├── exit-camera/
│   └── exit_cam.ino
├── docs/
│   └── ARCHITECTURE.md
├── .gitignore
└── README.md
```

## Hardware (as reflected by the sketches)

- 1 × ESP32 main controller
- 2 × AI-Thinker ESP32-CAM modules (entry and exit)
- Entry and exit IR sensors
- Entry and exit servo motors with a separate regulated 5 V supply
- 16×2 I2C LCD (configured at address `0x27`)
- Wi-Fi network and Firebase Realtime Database (optional cloud features)

## Main controller pin configuration

| Function | ESP32 GPIO |
|---|---:|
| Entry IR sensor | 14 |
| Exit IR sensor | 27 |
| Entry servo | 26 |
| Exit servo | 25 |
| I2C LCD | Default ESP32 I2C pins (board configuration) |

Both camera sketches use GPIO 4 for the flash LED. Confirm wiring and board pin mappings against the actual modules before powering the system.

## Software and libraries

Install the ESP32 board support package in Arduino IDE and the libraries used by the source:

- ESP32 Arduino core (Wi-Fi, ESP-NOW, Preferences and system headers)
- LiquidCrystal_I2C
- ESP32Servo
- ESP32QRCodeReader
- Firebase ESP Client (Mobizt), when Firebase is enabled

The main sketch includes Firebase support with `ENABLE_FIREBASE` set to `1`. Configure your own Wi-Fi and Firebase values in `esp32-main/esp_main.ino` before compiling. Do not commit real credentials. Set `ENABLE_FIREBASE` to `0` to build without Firebase support, if the remaining sketch configuration is suitable for your deployment.

## Configuration checklist

1. Set `WIFI_SSID`, `WIFI_PASSWORD`, `API_KEY` and `DATABASE_URL` in your local main-controller sketch. Use Firebase rules and authentication appropriate for your project; do not expose privileged service-account credentials.
2. Read the station MAC address of the main ESP32 and set `mainBoardMac` in both camera sketches.
3. Read the station MAC addresses of both camera boards and set `entryCamMac` and `exitCamMac` in the main sketch.
4. Ensure the ESP-NOW channel is identical on all three devices. The camera sketches currently use channel 13. The main sketch selects its connected router's channel when Wi-Fi connects, otherwise channel 13. Configure the router and all boards consistently; otherwise ESP-NOW communication may fail.
5. Confirm that the vehicle registration strings in `vehicleNumbers` correspond exactly to the QR-code payloads you intend to scan.
6. Review the parking fee, slot count, wallet starting values and Firebase database paths for your deployment.
7. Upload the correct sketch to each board: main controller, entry camera and exit camera.

## Flow overview

- An IR sensor detects a vehicle at the entry or exit lane.
- The main ESP32 sends a `SCAN` request to the corresponding ESP32-CAM over ESP-NOW.
- The camera reads a QR code and sends its payload to the main controller.
- The main controller validates the vehicle against its configured list, assigns/releases a slot, updates local Preferences storage, and optionally updates Firebase.
- The relevant servo barrier is operated and the LCD displays the status.

## Important notes

- The sketches are uploaded as source; they have not been compiled or validated on physical hardware as part of this repository update.
- The camera sketches were very similar in the supplied source. The repository versions label the entry/exit role in their serial messages, while preserving the scan and ESP-NOW behaviour.
- The main sketch originally contained Wi-Fi and Firebase values. Those values were replaced with placeholders before publishing. If the original values were real, rotate the Wi-Fi password and Firebase API key as appropriate, and review Firebase access rules.
- The source uses fixed example vehicle numbers and wallet balances. Replace these with your own test data.
- Servo motors should use a suitable external 5 V supply, with supply ground connected to ESP32 ground. Do not power servos directly from the ESP32 3.3 V pin.

## Author

Narasimha Swamy
