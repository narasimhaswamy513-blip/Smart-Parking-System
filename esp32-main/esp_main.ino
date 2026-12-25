// Smart Parking System main ESP32 controller
// Public-safe version: configure Wi-Fi and Firebase credentials locally.
// Original source uploaded by the user had literal credentials; those values
// have intentionally been replaced before publishing.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP32Servo.h>
#include <Preferences.h>
#include <esp_system.h>

#define ENABLE_FIREBASE 1
#define ENABLE_FIREBASE_EVENT_LOGS 0
#define CLEAR_LOCAL_STATE_ON_BOOT 0

#if ENABLE_FIREBASE
#include <Firebase_ESP_Client.h>
#include "addons/TokenHelper.h"
#include "addons/RTDBHelper.h"
#endif

// Configure these values locally. Never commit real credentials.
#define WIFI_SSID "YOUR_WIFI_SSID"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#define API_KEY "YOUR_FIREBASE_WEB_API_KEY"
#define DATABASE_URL "https://YOUR_PROJECT-default-rtdb.firebaseio.com"

#if ENABLE_FIREBASE
FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;
#endif

volatile bool firebaseReady = false;

#define IR_ENTRY_PIN 14
#define IR_EXIT_PIN 27
#define SERVO_ENTRY_PIN 26
#define SERVO_EXIT_PIN 25

Servo entryServo;
Servo exitServo;
LiquidCrystal_I2C lcd(0x27, 16, 2);
Preferences prefs;
portMUX_TYPE resultMux = portMUX_INITIALIZER_UNLOCKED;

// Replace with the actual station MAC addresses of the two ESP32-CAM boards.
uint8_t entryCamMac[] = {0xF8, 0xB3, 0xB7, 0xA6, 0xD8, 0xB4};
uint8_t exitCamMac[]  = {0xAC, 0x15, 0x18, 0x66, 0x21, 0x9C};
uint8_t espNowChannel = 1;

typedef struct struct_message { char payload[64]; } struct_message;
struct_message outgoing;

#define NUM_SLOTS 4
#define ENTRY_FEE 10.0
#define SCAN_TIMEOUT_MS 15000
String slotNames[NUM_SLOTS] = {"1", "2", "3", "4"};
bool slotOccupied[NUM_SLOTS] = {false, false, false, false};
String slotVehicle[NUM_SLOTS] = {"", "", "", ""};

#define NUM_VEHICLES 3
String vehicleNumbers[NUM_VEHICLES] = {"AP09CD5678", "KA01AB1234", "KA05MN4321"};
float vehicleWallet[NUM_VEHICLES] = {100.0, 100.0, 100.0};

volatile bool irEntryTriggered = false, irExitTriggered = false;
volatile bool entryScanPending = false, exitScanPending = false;
volatile bool entryResultReady = false, exitResultReady = false;
volatile bool espNowSendReportReady = false;
volatile bool espNowLastSendOk = false;
char entryResultPayload[64] = "";
char exitResultPayload[64] = "";
bool entryRestingState = HIGH;
bool exitRestingState = HIGH;
bool entryLastStableReading = HIGH;
bool exitLastStableReading = HIGH;
bool espNowReady = false;
unsigned long entryScanStartMs = 0;
unsigned long exitScanStartMs = 0;
unsigned long lastIrPollMs = 0;

int findVehicleIndex(String number) {
  for (int i = 0; i < NUM_VEHICLES; i++) if (vehicleNumbers[i] == number) return i;
  return -1;
}
int findFreeSlot() {
  for (int i = 0; i < NUM_SLOTS; i++) if (!slotOccupied[i]) return i;
  return -1;
}
int findSlotByVehicle(String number) {
  for (int i = 0; i < NUM_SLOTS; i++) if (slotOccupied[i] && slotVehicle[i] == number) return i;
  return -1;
}
bool stableRead(int pin) {
  int highCount = 0;
  for (int i = 0; i < 8; i++) { if (digitalRead(pin) == HIGH) highCount++; delay(2); }
  return highCount >= 5 ? HIGH : LOW;
}
void lcdShow(String line1, String line2) {
  lcd.clear(); lcd.setCursor(0, 0); lcd.print(line1.substring(0, 16));
  lcd.setCursor(0, 1); lcd.print(line2.substring(0, 16));
}
void printResetReason() {
  esp_reset_reason_t reason = esp_reset_reason();
  Serial.print("Last reset reason: ");
  switch (reason) {
    case ESP_RST_POWERON: Serial.println("Power on"); break;
    case ESP_RST_BROWNOUT: Serial.println("Brownout / weak power"); break;
    case ESP_RST_SW: Serial.println("Software reset"); break;
    case ESP_RST_PANIC: Serial.println("Crash / panic"); break;
    case ESP_RST_TASK_WDT: Serial.println("Task watchdog"); break;
    case ESP_RST_WDT: Serial.println("Watchdog"); break;
    default: Serial.println((int)reason); break;
  }
}
void openGate(Servo &servo, int servoPin, String gateName) {
  lcdShow(gateName, "Gate Open"); servo.attach(servoPin); servo.write(0); delay(250);
  servo.write(90); delay(6000); servo.write(0); delay(700); servo.detach();
  lcdShow(gateName, "Gate Closed"); delay(1000);
}
void updateSlotInFirebase(int idx) {
#if ENABLE_FIREBASE
  if (!firebaseReady) { Serial.println("Firebase slot update skipped: not ready"); return; }
  if (idx < 0 || idx >= NUM_SLOTS) { Serial.println("Firebase slot update skipped: bad slot index"); return; }
  String base = "/slots/slot" + slotNames[idx];
  String occupiedPath = base + "/occupied", statusPath = base + "/status", vehiclePath = base + "/vehicle";
  const char *statusValue = slotOccupied[idx] ? "parking" : "free";
  const char *vehicleValue = slotOccupied[idx] ? slotVehicle[idx].c_str() : "none";
  Serial.println("Firebase slot write 1: occupied");
  if (!Firebase.RTDB.setBool(&fbdo, occupiedPath, slotOccupied[idx])) { Serial.print("Firebase occupied failed: "); Serial.println(fbdo.errorReason()); }
  delay(30);
  Serial.println("Firebase slot write 2: status");
  if (!Firebase.RTDB.setString(&fbdo, statusPath, statusValue)) { Serial.print("Firebase status failed: "); Serial.println(fbdo.errorReason()); }
  delay(30);
  Serial.println("Firebase slot write 3: vehicle");
  if (!Firebase.RTDB.setString(&fbdo, vehiclePath, vehicleValue)) { Serial.print("Firebase vehicle failed: "); Serial.println(fbdo.errorReason()); }
  delay(30);
#else
  (void)idx;
#endif
}
void updateWalletInFirebase(int idx) {
#if ENABLE_FIREBASE
  if (!firebaseReady) return;
  Firebase.RTDB.setString(&fbdo, "/vehicles/" + vehicleNumbers[idx] + "/number", vehicleNumbers[idx]); delay(30);
  Firebase.RTDB.setFloat(&fbdo, "/vehicles/" + vehicleNumbers[idx] + "/wallet", vehicleWallet[idx]); delay(30);
#else
  (void)idx;
#endif
}
void logEventToFirebase(String type, String vehicle, String slot) {
#if ENABLE_FIREBASE
  if (!firebaseReady || !ENABLE_FIREBASE_EVENT_LOGS) return;
  FirebaseJson json; json.set("vehicle", vehicle); json.set("slot", slot); json.set("type", type);
  json.set("timestamp", (int)(millis() / 1000)); Firebase.RTDB.setJSON(&fbdo, "/logs/" + type + "_" + String(millis()), &json); delay(30);
#else
  (void)type; (void)vehicle; (void)slot;
#endif
}
void saveLocalState() {
  prefs.begin("parking", false);
  for (int i = 0; i < NUM_SLOTS; i++) {
    String key = "occ" + String(i); prefs.putBool(key.c_str(), slotOccupied[i]);
    key = "veh" + String(i); prefs.putString(key.c_str(), slotVehicle[i]);
  }
  for (int i = 0; i < NUM_VEHICLES; i++) { String key = "wal" + String(i); prefs.putFloat(key.c_str(), vehicleWallet[i]); }
  prefs.end();
}
void loadLocalState() {
  prefs.begin("parking", true);
  for (int i = 0; i < NUM_SLOTS; i++) {
    String key = "occ" + String(i); slotOccupied[i] = prefs.getBool(key.c_str(), false);
    key = "veh" + String(i); slotVehicle[i] = prefs.getString(key.c_str(), "");
  }
  for (int i = 0; i < NUM_VEHICLES; i++) { String key = "wal" + String(i); vehicleWallet[i] = prefs.getFloat(key.c_str(), 100.0); }
  prefs.end();
}
void clearLocalState() {
  prefs.begin("parking", false); prefs.clear(); prefs.end();
  for (int i = 0; i < NUM_SLOTS; i++) { slotOccupied[i] = false; slotVehicle[i] = ""; }
  for (int i = 0; i < NUM_VEHICLES; i++) vehicleWallet[i] = 100.0;
}
void onDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  (void)mac_addr; portENTER_CRITICAL(&resultMux); espNowLastSendOk = (status == ESP_NOW_SEND_SUCCESS); espNowSendReportReady = true; portEXIT_CRITICAL(&resultMux);
}
void onDataRecv(const uint8_t *mac, const uint8_t *data, int len) {
  if (len < (int)sizeof(struct_message)) return;
  struct_message incoming; memcpy(&incoming, data, sizeof(incoming));
  if (memcmp(mac, entryCamMac, 6) == 0) {
    portENTER_CRITICAL(&resultMux); strncpy(entryResultPayload, incoming.payload, sizeof(entryResultPayload) - 1); entryResultPayload[sizeof(entryResultPayload) - 1] = '\0'; entryResultReady = true; portEXIT_CRITICAL(&resultMux);
  } else if (memcmp(mac, exitCamMac, 6) == 0) {
    portENTER_CRITICAL(&resultMux); strncpy(exitResultPayload, incoming.payload, sizeof(exitResultPayload) - 1); exitResultPayload[sizeof(exitResultPayload) - 1] = '\0'; exitResultReady = true; portEXIT_CRITICAL(&resultMux);
  }
}
bool addPeer(const uint8_t *mac) {
  esp_now_peer_info_t peerInfo = {}; memcpy(peerInfo.peer_addr, mac, 6); peerInfo.channel = espNowChannel; peerInfo.encrypt = false;
  if (esp_now_is_peer_exist(mac)) return true;
  return esp_now_add_peer(&peerInfo) == ESP_OK;
}
void sendScanCommand(const uint8_t *mac, bool entry) {
  memset(outgoing.payload, 0, sizeof(outgoing.payload)); strncpy(outgoing.payload, "SCAN", sizeof(outgoing.payload) - 1);
  esp_err_t result = esp_now_send(mac, (uint8_t *)&outgoing, sizeof(outgoing));
  Serial.println(result == ESP_OK ? "SCAN command queued" : "SCAN command failed");
  if (entry) { entryScanPending = true; entryScanStartMs = millis(); }
  else { exitScanPending = true; exitScanStartMs = millis(); }
}
void processEntryResult() {
  if (!entryResultReady) return;
  char payload[64]; portENTER_CRITICAL(&resultMux); strncpy(payload, entryResultPayload, sizeof(payload)); entryResultReady = false; entryResultPayload[0] = '\0'; portEXIT_CRITICAL(&resultMux);
  String number(payload); number.trim(); entryScanPending = false;
  int vehicleIdx = findVehicleIndex(number); int slotIdx = findFreeSlot();
  if (vehicleIdx < 0) { lcdShow("Unknown Vehicle", number); logEventToFirebase("unknown_entry", number, "none"); return; }
  if (findSlotByVehicle(number) >= 0) { lcdShow("Already Parked", number); return; }
  if (slotIdx < 0) { lcdShow("Parking Full", "Please Wait"); return; }
  slotOccupied[slotIdx] = true; slotVehicle[slotIdx] = number; saveLocalState(); updateSlotInFirebase(slotIdx);
  lcdShow("Welcome", "Slot " + slotNames[slotIdx]); logEventToFirebase("entry", number, slotNames[slotIdx]); openGate(entryServo, SERVO_ENTRY_PIN, "Entry Gate");
}
void processExitResult() {
  if (!exitResultReady) return;
  char payload[64]; portENTER_CRITICAL(&resultMux); strncpy(payload, exitResultPayload, sizeof(payload)); exitResultReady = false; exitResultPayload[0] = '\0'; portEXIT_CRITICAL(&resultMux);
  String number(payload); number.trim(); exitScanPending = false;
  int slotIdx = findSlotByVehicle(number); int vehicleIdx = findVehicleIndex(number);
  if (slotIdx < 0 || vehicleIdx < 0) { lcdShow("Vehicle Not Found", number); return; }
  if (vehicleWallet[vehicleIdx] < ENTRY_FEE) { lcdShow("Low Wallet", "Recharge Needed"); return; }
  vehicleWallet[vehicleIdx] -= ENTRY_FEE; updateWalletInFirebase(vehicleIdx);
  slotOccupied[slotIdx] = false; slotVehicle[slotIdx] = ""; saveLocalState(); updateSlotInFirebase(slotIdx);
  lcdShow("Exit Approved", "Fee Rs " + String(ENTRY_FEE, 0)); logEventToFirebase("exit", number, slotNames[slotIdx]); openGate(exitServo, SERVO_EXIT_PIN, "Exit Gate");
}
void setup() {
  Serial.begin(115200); delay(500); printResetReason();
  pinMode(IR_ENTRY_PIN, INPUT_PULLUP); pinMode(IR_EXIT_PIN, INPUT_PULLUP);
  lcd.init(); lcd.backlight(); lcdShow("Smart Parking", "Starting...");
  if (CLEAR_LOCAL_STATE_ON_BOOT) clearLocalState(); else loadLocalState();
  WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long wifiStart = millis(); while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 15000) { delay(300); Serial.print("."); }
#if ENABLE_FIREBASE
  if (WiFi.status() == WL_CONNECTED) {
    config.api_key = API_KEY; config.database_url = DATABASE_URL;
    config.token_status_callback = tokenStatusCallback;
    if (Firebase.signUp(&config, &auth, "", "")) firebaseReady = true;
    Firebase.begin(&config, &auth); Firebase.reconnectWiFi(true);
  }
#endif
  espNowChannel = WiFi.status() == WL_CONNECTED ? WiFi.channel() : 13;
  if (esp_now_init() == ESP_OK) {
    esp_now_register_send_cb(onDataSent); esp_now_register_recv_cb(onDataRecv);
    espNowReady = addPeer(entryCamMac) && addPeer(exitCamMac);
  }
  lcdShow("System Ready", espNowReady ? "Scan Vehicle" : "ESP-NOW Error");
}
void loop() {
  unsigned long now = millis();
  if (now - lastIrPollMs >= 40) {
    lastIrPollMs = now;
    bool entryRead = stableRead(IR_ENTRY_PIN), exitRead = stableRead(IR_EXIT_PIN);
    if (entryRead == LOW && entryLastStableReading == HIGH && !entryScanPending && !exitScanPending) { irEntryTriggered = true; }
    if (exitRead == LOW && exitLastStableReading == HIGH && !exitScanPending && !entryScanPending) { irExitTriggered = true; }
    entryLastStableReading = entryRead; exitLastStableReading = exitRead;
  }
  if (irEntryTriggered) { irEntryTriggered = false; sendScanCommand(entryCamMac, true); lcdShow("Entry Detected", "Scanning QR..."); }
  if (irExitTriggered) { irExitTriggered = false; sendScanCommand(exitCamMac, false); lcdShow("Exit Detected", "Scanning QR..."); }
  processEntryResult(); processExitResult();
  if (entryScanPending && now - entryScanStartMs > SCAN_TIMEOUT_MS) { entryScanPending = false; lcdShow("Entry Scan", "Timed Out"); }
  if (exitScanPending && now - exitScanStartMs > SCAN_TIMEOUT_MS) { exitScanPending = false; lcdShow("Exit Scan", "Timed Out"); }
  delay(5);
}
