// Smart Parking System - Entry ESP32-CAM QR scanner
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ESP32QRCodeReader.h>

#define FLASH_LED_PIN 4
ESP32QRCodeReader reader(CAMERA_MODEL_AI_THINKER);

// Replace with the main ESP32 controller's station MAC address.
uint8_t mainBoardMac[] = {0x88, 0x57, 0x21, 0xB3, 0x53, 0x6C};

typedef struct struct_message { char payload[64]; } struct_message;
struct_message qrMessage;
esp_now_peer_info_t peerInfo;
volatile bool scanRequested = false;

void onDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  (void)mac_addr;
  Serial.print("Result send status: ");
  Serial.println(status == ESP_NOW_SEND_SUCCESS ? "Success" : "Fail");
}

void onDataRecv(const uint8_t *mac, const uint8_t *data, int len) {
  (void)mac;
  if (len < (int)sizeof(struct_message)) return;
  struct_message cmd;
  memcpy(&cmd, data, sizeof(cmd));
  if (strncmp(cmd.payload, "SCAN", 4) == 0) {
    Serial.println("Received SCAN command from main board");
    scanRequested = true;
  }
}

void onQrCodeTask(void *pvParameters) {
  (void)pvParameters;
  struct QRCodeData qrCodeData;
  while (true) {
    if (scanRequested && reader.receiveQrCode(&qrCodeData, 100)) {
      Serial.println("-----------------------------");
      if (qrCodeData.valid) {
        digitalWrite(FLASH_LED_PIN, HIGH);
        Serial.println("Entry QR Code Detected!");
        Serial.print("Value : ");
        Serial.println((const char *)qrCodeData.payload);
        memset(qrMessage.payload, 0, sizeof(qrMessage.payload));
        strncpy(qrMessage.payload, (const char *)qrCodeData.payload, sizeof(qrMessage.payload) - 1);
        esp_now_send(mainBoardMac, (uint8_t *)&qrMessage, sizeof(qrMessage));
        delay(1000);
        digitalWrite(FLASH_LED_PIN, LOW);
        scanRequested = false;
      } else {
        Serial.println("Invalid QR Code, retrying...");
      }
      Serial.println("-----------------------------");
    }
    vTaskDelay(10 / portTICK_PERIOD_MS);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW);
  Serial.println("ESP32-CAM QR Reader ENTRY (command-triggered) + ESP-NOW");
  WiFi.mode(WIFI_STA);
  // Must match the main controller's ESP-NOW channel.
  esp_wifi_set_channel(13, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    return;
  }
  esp_now_register_send_cb(onDataSent);
  esp_now_register_recv_cb(onDataRecv);
  memcpy(peerInfo.peer_addr, mainBoardMac, 6);
  peerInfo.channel = 13;
  peerInfo.encrypt = false;
  if (esp_now_add_peer(&peerInfo) != ESP_OK) Serial.println("Failed to add ESP-NOW peer (main board)");
  reader.setup();
  Serial.println("Camera Initialized");
  reader.begin();
  xTaskCreate(onQrCodeTask, "onQrCode", 4 * 1024, NULL, 4, NULL);
  Serial.println("Waiting for SCAN command...");
}

void loop() { delay(100); }
