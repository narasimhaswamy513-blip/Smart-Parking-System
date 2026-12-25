# System Architecture

```mermaid
flowchart TD
  IR1[Entry IR Sensor] --> MCU[Main ESP32 Controller]
  IR2[Exit IR Sensor] --> MCU
  MCU <-->|ESP-NOW: SCAN request / QR payload| CAM1[Entry ESP32-CAM]
  MCU <-->|ESP-NOW: SCAN request / QR payload| CAM2[Exit ESP32-CAM]
  CAM1 --> Q1[Entry QR Identification]
  CAM2 --> Q2[Exit QR Identification]
  MCU --> LCD[16x2 I2C LCD]
  MCU --> SG1[Entry Servo Gate]
  MCU --> SG2[Exit Servo Gate]
  MCU --> MEM[ESP32 Preferences: slots and wallets]
  MCU <-->|Wi-Fi / Realtime Database| FB[Firebase RTDB - optional]
```

## Responsibilities

- **Main ESP32:** polls IR sensors, requests QR scans, validates vehicle IDs, allocates/releases one of four slots, updates wallet balances, controls barriers and LCD, saves local state, and optionally syncs Firebase.
- **Entry ESP32-CAM:** waits for a scan request, reads the arriving vehicle's QR payload and sends it to the main controller.
- **Exit ESP32-CAM:** performs the corresponding QR scan for departing vehicles.

## Communication configuration

ESP-NOW requires compatible channel settings across the peers. The current camera sketches are configured for channel 13. The main controller should be set to the same channel, including when connected to Wi-Fi; verify the router channel and local regulatory constraints for the deployment country before selecting a channel.
