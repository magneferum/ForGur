#include<Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// --- 1. KONFIGURASI PIN LORA ---
#define NSS_PIN   5
#define RST_PIN   14
#define DIO0_PIN  2
#define SCK_PIN   18
#define MISO_PIN  19
#define MOSI_PIN  23
#define BAND      433E6 

// --- 2. KONFIGURASI PIN SENSOR & BATERAI ---
#define ONE_WIRE_BUS    4    // Pin Data DS18B20 (Suhu Tanah)
#define PIN_MQ_SENSOR   33   // Pin Analog Sensor Gas/Asap
#define PIN_SOIL_MOIST  32   // <--- Ubah ini sesuai jalur Soil Moisture di PCB Anda
#define PIN_BATT        35   // Pin ADC Baterai (Voltage Divider 100k & 100k)

// --- 3. INSTANSIASI OBJEK ---
Adafruit_BME280 bme; 
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature ds18b20(&oneWire);

// Konstanta Kalibrasi
const int keringMentok = 0; 
const int basahMentok = 1500;  
const float BATT_CALIBRATION = 1.00; // Ubah misal 1.05 jika hasil bacaan kurang akurat

void setup() {
  Serial.begin(115200);
  Serial.println("\n--- Booting Slave Node ---");

// A. Setup LoRa
  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, NSS_PIN);
  LoRa.setPins(NSS_PIN, RST_PIN, DIO0_PIN);
  if (!LoRa.begin(BAND)) {
    Serial.println("LoRa Error! Cek solderan SPI.");
    while (1);
  }
  
  // --- TAMBAHKAN 2 BARIS INI AGAR SAMA DENGAN MASTER ---
  LoRa.setSpreadingFactor(10); 
  LoRa.setSignalBandwidth(125E3);
  
  Serial.println("LoRa OK.");
  // Setup BME280 (I2C)
  if (!bme.begin(0x76)) { // Coba 0x77 jika error
    Serial.println("BME280 Error!");
    while (1);
  }

  // Setup DS18B20
  ds18b20.begin();

  // Setup Resolusi ADC
  analogReadResolution(12);
}

void loop() {
  // 1. Baca Suhu BME280
  float suhuUdara = bme.readTemperature();
  if (isnan(suhuUdara)) suhuUdara = 0.0;
  
  // 2. Baca Gas MQ
  int gasAsap = analogRead(PIN_MQ_SENSOR); 

  // 3. Baca Soil Moisture
  int nilaiAnalogTanah = analogRead(PIN_SOIL_MOIST);
  int lembabTanah = map(nilaiAnalogTanah, keringMentok, basahMentok, 0, 100);
  lembabTanah = constrain(lembabTanah, 0, 100); 
  Serial.print("Data Mentah Sensor Tanah: ");
  Serial.println(nilaiAnalogTanah); // <--- Tambahkan baris ini

  // 4. Baca Suhu Tanah DS18B20
  ds18b20.requestTemperatures(); 
  float suhuTanah = ds18b20.getTempCByIndex(0);
  if (suhuTanah == DEVICE_DISCONNECTED_C) suhuTanah = 0.0;

  // 5. BACA TEGANGAN BATERAI
  int adcBatt = analogRead(PIN_BATT);
  // Rumus: (Nilai ADC / Resolusi) * Tegangan Referensi ESP32 * Rasio Pembagi Tegangan (2x)
  // Tegangan referensi ESP32 aktual biasanya sekitar 3.3V (terkadang drop jadi 3.2V)
  float teganganBaterai = ((float)adcBatt / 4095.0) * 3.3 * 2.0;
  teganganBaterai = teganganBaterai * BATT_CALIBRATION;

  // 6. FORMAT DATA (Tambah baterai di urutan ke-5)
  // Format baru: "suhu,gas,lembab,suhuTanah,baterai"
  String dataKirim = String(suhuUdara, 1) + "," + 
                     String(gasAsap) + "," + 
                     String(lembabTanah) + "," + 
                     String(suhuTanah, 1) + "," +
                     String(teganganBaterai, 2);

  // 7. KIRIM VIA LORA
  Serial.print("Mengirim: "); 
  Serial.println(dataKirim);

  LoRa.beginPacket();
  LoRa.print(dataKirim);
  LoRa.endPacket();

  delay(5000); 
}