#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SPI.h>
#include <LoRa.h>
#include <WiFi.h>
#include <FirebaseESP32.h>
#include <Fuzzy.h>

// --- 1. KONFIGURASI WIFI & FIREBASE ---
#define WIFI_SSID "ehe te nandayo"
#define WIFI_PASSWORD "024681012"
#define FIREBASE_HOST "blueads-246b3-default-rtdb.firebaseio.com" 
#define FIREBASE_AUTH "Ubw9JemK0VTb8Y7CuHbWF0tNwbZkGJaOV7GkWLmj"

// --- 2. KONFIGURASI PIN LORA ---
#define NSS_PIN   5
#define RST_PIN   14
#define DIO0_PIN  2
#define SCK_PIN   18
#define MISO_PIN  19
#define MOSI_PIN  23
#define BAND      433E6 

// --- 3. KONFIGURASI PIN AKTUATOR ---
#define LED_GREEN   13
#define LED_YELLOW  27
#define LED_RED     12
#define BUZZER_PIN  26

// --- 4. OBJEK GLOBAL ---
LiquidCrystal_I2C lcd(0x27, 20, 4); 
FirebaseData fbData;
FirebaseAuth fbAuth;
FirebaseConfig fbConfig;
Fuzzy *fuzzy = new Fuzzy();

// Variabel Penyimpan Data Slave
float airTemp = 0.0;
int gasVal = 0;
int soilMoist = 0;
float soilTemp = 0.0;
float battVoltage = 0.0;
float fuzzyScore = 0.0;
String statusFuzzy = "Safe";

// --- 5. DEFINISI HIMPUNAN FUZZY (Sesuai Rancangan Asli) ---

// 1. Moisture (Input 1)
FuzzySet *dry   = new FuzzySet(10, 20, 30, 40);
FuzzySet *moist = new FuzzySet(30, 45, 55, 70);
FuzzySet *wet   = new FuzzySet(60, 70, 80, 100);

// 2. Temperature (Input 2)
FuzzySet *normal = new FuzzySet(0, 10, 20, 30);
FuzzySet *warm   = new FuzzySet(30, 35, 40, 45);
FuzzySet *hot    = new FuzzySet(40, 50, 80, 100);

// 3. Gas (Input 3)
FuzzySet *clear = new FuzzySet(0, 150, 300, 400);
FuzzySet *faint = new FuzzySet(300, 500, 800, 1000);
FuzzySet *thick = new FuzzySet(800, 1500, 2500, 4096);

// 4. Potential (Output 1)
FuzzySet *safe    = new FuzzySet(0, 10, 25, 40);
FuzzySet *alert   = new FuzzySet(30, 40, 50, 70);
FuzzySet *caution = new FuzzySet(60, 80, 90, 100);

// Helper function untuk mempermudah penambahan rules 3 input
void addRule3Inputs(int id, FuzzySet *in1, FuzzySet *in2, FuzzySet *in3, FuzzySet *out) {
  FuzzyRuleAntecedent *join1 = new FuzzyRuleAntecedent(); join1->joinWithAND(in1, in2);
  FuzzyRuleAntecedent *join2 = new FuzzyRuleAntecedent(); join2->joinWithAND(join1, in3);
  FuzzyRuleConsequent *then = new FuzzyRuleConsequent(); then->addOutput(out);
  FuzzyRule *rule = new FuzzyRule(id, join2, then); fuzzy->addFuzzyRule(rule);
}

void setupFuzzySystem() {
  FuzzyInput *moistureInput = new FuzzyInput(1); 
  moistureInput->addFuzzySet(dry); moistureInput->addFuzzySet(moist); moistureInput->addFuzzySet(wet); 
  fuzzy->addFuzzyInput(moistureInput);

  FuzzyInput *tempInput = new FuzzyInput(2); 
  tempInput->addFuzzySet(normal); tempInput->addFuzzySet(warm); tempInput->addFuzzySet(hot); 
  fuzzy->addFuzzyInput(tempInput);

  FuzzyInput *gasInput = new FuzzyInput(3); 
  gasInput->addFuzzySet(clear); gasInput->addFuzzySet(faint); gasInput->addFuzzySet(thick); 
  fuzzy->addFuzzyInput(gasInput);

  FuzzyOutput *potentialOutput = new FuzzyOutput(1); 
  potentialOutput->addFuzzySet(safe); potentialOutput->addFuzzySet(alert); potentialOutput->addFuzzySet(caution); 
  fuzzy->addFuzzyOutput(potentialOutput);

  // --- 27 RULES FUZZY ---
  // Group 1: Gas = Clear
  addRule3Inputs(1, dry, normal, clear, safe);
  addRule3Inputs(2, moist, normal, clear, safe);
  addRule3Inputs(3, wet, normal, clear, safe);
  addRule3Inputs(4, dry, warm, clear, safe);
  addRule3Inputs(5, moist, warm, clear, safe);
  addRule3Inputs(6, dry, hot, clear, alert);
  addRule3Inputs(7, moist, hot, clear, alert);
  addRule3Inputs(8, wet, hot, clear, alert);

  // Group 2: Gas = Faint
  addRule3Inputs(9, dry, normal, faint, alert);
  addRule3Inputs(10, moist, normal, faint, alert);
  addRule3Inputs(11, wet, normal, faint, alert);
  addRule3Inputs(12, dry, warm, faint, alert);
  addRule3Inputs(13, moist, warm, faint, alert);
  addRule3Inputs(14, wet, warm, faint, alert);
  addRule3Inputs(15, dry, hot, faint, caution);
  addRule3Inputs(16, moist, hot, faint, caution);
  addRule3Inputs(17, wet, hot, faint, caution);

  // Group 3: Gas = Thick
  addRule3Inputs(18, dry, normal, thick, caution);
  addRule3Inputs(19, moist, normal, thick, caution);
  addRule3Inputs(20, wet, normal, thick, caution);
  addRule3Inputs(21, dry, warm, thick, caution);
  addRule3Inputs(22, moist, warm, thick, caution);
  addRule3Inputs(23, wet, warm, thick, caution);
  addRule3Inputs(24, dry, hot, thick, caution);
  addRule3Inputs(25, moist, hot, thick, caution);
  addRule3Inputs(26, wet, hot, thick, caution);
  addRule3Inputs(27, wet, hot, thick, caution); 
}

// --- FUNGSI PARSING ANTI ERROR (Menggunakan indexOf) ---
bool parseData(String data) {
  data.trim(); 
  Serial.println("Data Mentah LoRa: " + data);

  int idx1 = data.indexOf(',');
  int idx2 = data.indexOf(',', idx1 + 1);
  int idx3 = data.indexOf(',', idx2 + 1);
  int idx4 = data.indexOf(',', idx3 + 1);

  if (idx1 > 0 && idx2 > 0 && idx3 > 0 && idx4 > 0) {
    airTemp     = data.substring(0, idx1).toFloat();
    gasVal      = data.substring(idx1 + 1, idx2).toInt();
    soilMoist   = data.substring(idx2 + 1, idx3).toInt();
    soilTemp    = data.substring(idx3 + 1, idx4).toFloat();
    battVoltage = data.substring(idx4 + 1).toFloat();
    return true;
  }
  return false;
}

void eksekusiFuzzyDanAktuator() {
  // Debugging: Tampilkan nilai yang masuk ke Fuzzy (Sekarang menggunakan Suhu Tanah/ST)
  Serial.printf("[DEBUG] Masuk Fuzzy -> M:%d, ST:%.1f, G:%d\n", soilMoist, soilTemp, gasVal);

  // Masukkan nilai sensor ke sistem Fuzzy
  fuzzy->setInput(1, (float)soilMoist);
  fuzzy->setInput(2, soilTemp);         // <--- UBAH DI SINI: Menggunakan soilTemp
  fuzzy->setInput(3, (float)gasVal);
  
  // Eksekusi kalkulasi
  fuzzy->fuzzify();
  fuzzyScore = fuzzy->defuzzify(1);
  
  // Tampilkan hasil skor murni
  Serial.printf("[DEBUG] Skor Output Fuzzy: %.2f\n", fuzzyScore);
  
  // Reset Aktuator
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_YELLOW, LOW);
  digitalWrite(LED_RED, LOW);
  digitalWrite(BUZZER_PIN, LOW);

  // Tentukan Status dan Nyalakan Aktuator sesuai Ambang Batas Potensial
  if (fuzzyScore >= 60.0) { 
    statusFuzzy = "Caution";
    digitalWrite(LED_RED, HIGH);
    digitalWrite(BUZZER_PIN, HIGH); 
  } else if (fuzzyScore >= 30.0) { 
    statusFuzzy = "Alert";
    digitalWrite(LED_YELLOW, HIGH);
  } else {
    statusFuzzy = "Safe";
    digitalWrite(LED_GREEN, HIGH);
  }
}
// Tambahkan variabel global ini tepat di atas fungsi updateLCD
bool halamanLCD = false; 

// Ganti fungsi updateLCD Anda dengan yang ini:
void updateLCD(int rssi) {
  lcd.clear(); // Bersihkan sisa karakter sebelumnya

  // --- Baris 1: Udara & Gas ---
  // Contoh Tampil: Udara:32C  Gas:400
  lcd.setCursor(0, 0);
  lcd.print("Air Temp:"); lcd.print((int)airTemp); lcd.print("C  Gass:"); lcd.print(gasVal);

  // --- Baris 2: Data Tanah ---
  // Contoh Tampil: Tanah:28C  Lmb:50%
  lcd.setCursor(0, 1);
  lcd.print("Soil Temp:"); lcd.print((int)soilTemp); lcd.print("C  Moist:"); lcd.print(soilMoist); lcd.print("%");

  // --- Baris 3: Status Sistem ---
  // Contoh Tampil: Baterai:4.1V R:-105
  lcd.setCursor(0, 2);
  lcd.print("Battery:"); lcd.print(battVoltage, 1); lcd.print("V R:"); lcd.print(rssi);

  // --- Baris 4: Keputusan Fuzzy Logic ---
  // Contoh Tampil: EWS: Caution (85)
  lcd.setCursor(0, 3);
  lcd.print("Status: "); lcd.print(statusFuzzy); 
  lcd.print(" ("); lcd.print((int)fuzzyScore); lcd.print(")");
}
void uploadKeFirebase(int rssi) {
  Serial.println("Upload ke Firebase...");
  
  // Menggunakan FirebaseJson untuk membungkus data agar persis seperti gambar
  FirebaseJson json;
  
  // Penamaan keys disesuaikan persis dengan huruf besar/kecil di gambar Anda
  json.set("Air Temperature", airTemp);
  json.set("Battery Voltage", battVoltage);
  json.set("Fuzzy Score", fuzzyScore);
  json.set("Gas", gasVal);
  json.set("Soil Moisture", soilMoist);
  json.set("Soil Temperature", soilTemp);
  json.set("status", statusFuzzy); // Menggunakan huruf 's' kecil sesuai gambar
  
  // Opsional: Jika Anda ingin menyimpan nilai sinyal LoRa juga, 
  // hapus tanda komentar di bawah ini (jika aplikasi Anda tidak butuh, biarkan saja).
  // json.set("RSSI", rssi); 

  // Mengirim seluruh bundle JSON langsung ke node /MonitoringData
  Firebase.setJSON(fbData, "/MonitoringData", json);

  // Cek apakah pengiriman sukses
  if (fbData.dataType() != "") {
    Serial.println("Berhasil update database ke /MonitoringData!");
  } else {
    Serial.println("Gagal update database: " + fbData.errorReason());
  }
}

void setup() {
  Serial.begin(115200);

  // Setup Aktuator
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_YELLOW, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // Setup I2C & LCD
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  
  // Setup Fuzzy
  setupFuzzySystem();

  lcd.setCursor(0, 0); lcd.print("ForestGuard v1.0");
  lcd.setCursor(0, 1); lcd.print("Booting...");
  delay(1500);
  
  // Setup WiFi
  lcd.clear(); lcd.print("Connecting WiFi...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) { delay(500); }
  
  // Setup Firebase (Dengan optimasi RAM BSSL Buffer)
  fbConfig.host = FIREBASE_HOST;
  fbConfig.signer.tokens.legacy_token = FIREBASE_AUTH;
  fbData.setBSSLBufferSize(1024, 512); 
  fbData.setResponseSize(1024);
  Firebase.begin(&fbConfig, &fbAuth);
  Firebase.reconnectWiFi(true);

  // Setup LoRa
  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, NSS_PIN);
  LoRa.setPins(NSS_PIN, RST_PIN, DIO0_PIN);
  if (!LoRa.begin(BAND)) {
    lcd.clear(); lcd.print("ERROR: LoRa!");
    while (1);
  }
  LoRa.setSpreadingFactor(10); 
  LoRa.setSignalBandwidth(125E3);
  
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("System Activated");
  lcd.setCursor(0, 1); lcd.print("Waiting Data...");
  Serial.println("\nMaster Node ForestGuard Ready!");
}

void loop() {
  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    String incomingCSV = "";
    while (LoRa.available()) {
      incomingCSV += (char)LoRa.read();
    }
    int rssi = LoRa.packetRssi();
    
    // Alur Program Utama
    if (parseData(incomingCSV)) {
      eksekusiFuzzyDanAktuator();
      updateLCD(rssi);
      uploadKeFirebase(rssi);
      
      Serial.printf("Status: %s (Skor: %.1f)\n", statusFuzzy.c_str(), fuzzyScore);
      Serial.println("-------------------------");
    } else {
      Serial.println("Format data LoRa salah, diabaikan.");
    }
  }
}