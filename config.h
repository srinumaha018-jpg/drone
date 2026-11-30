#pragma once

// Wi-Fi credentials
#define WIFI_SSID "Nothing Phone (3a)_2505"
#define WIFI_PASS "praveen DSP"

// Downward-facing Ultrasonic Sensor (HC-SR04)
#define TRIG_PIN 33
#define ECHO_PIN 32
#define MAX_DISTANCE_CM 400.0f
#define ECHO_TIMEOUT_US 30000UL
#define SAMPLE_COUNT 3

// Battery Voltage Sensor (ADC pin via voltage divider, e.g. 3S LiPo 12.6V max)
#define VOLTAGE_PIN 35
#define VOLTAGE_DIVIDER_RATIO 5.271f  // Calibrated: 12.27V measured -> 12.10V actual
#define ADC_REF_VOLTAGE 3.3f
#define ADC_MAX_VALUE 4095.0f
#define BATTERY_WARNING_VOLTS 11.6f
#define BATTERY_CRITICAL_VOLTS 11.1f

// Battery Current Sensor (e.g., ACS712-30A / INA analog output on GPIO 34)
// Set HAS_CURRENT_SENSOR true once wired; when false, ESP32 reports current_valid=false
#define HAS_CURRENT_SENSOR false
#define CURRENT_PIN 34
#define CURRENT_ZERO_V 1.65f
#define CURRENT_V_PER_AMP 0.066f

// Analog Temperature Sensor (optional, e.g., LM35/TMP36 on GPIO 36)
// Set HAS_TEMP_SENSOR true once wired; when false, ESP32 reports temperature_c=null
#define HAS_TEMP_SENSOR false
#define TEMP_PIN 36
#define TEMP_THRESHOLD_C 55.0f

// LDR Sensor & Two-Channel Relay
#define LDR_PIN 36                   // VP (GPIO 36, ADC1)
#define LDR_DARK_THRESHOLD 1500
#define RELAY_1_PIN 25
#define RELAY_2_PIN 13
#define RELAY_ACTIVE_HIGH false      // Most relay modules are active-LOW (LOW = ON, HIGH = OFF)

// Fire / Heat Sensor, Buzzer & Status LEDs
#define FIRE_SENSOR_PIN 26
#define FIRE_ACTIVE_LOW true
#define BUZZER_PIN 14
#define RED_LED_PIN 12
#define GREEN_LED_PIN 2

// MQ Air Quality / Smoke Sensor (e.g., MQ-2 / MQ-135)
#define MQ_SENSOR_PIN 39             // VN (GPIO 39, ADC1)

// Render / Express Backend Sync
#define BACKEND_BASE_URL "https://drone-78an.onrender.com"
#define BACKEND_API_KEY ""
#define DEVICE_ID "esp32-drone-1"
#define CLOUD_PUSH_INTERVAL_MS 1000
