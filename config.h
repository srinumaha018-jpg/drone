#pragma once

// Wi-Fi credentials
#define WIFI_SSID "Nothing Phone (3a)_2505"
#define WIFI_PASS "praveen DSP"

// Downward-facing Ultrasonic Sensor (HC-SR04)
#define TRIG_PIN 5
#define ECHO_PIN 18
#define MAX_DISTANCE_CM 400.0f
#define ECHO_TIMEOUT_US 25000UL
#define SAMPLE_COUNT 3

// Battery Voltage Sensor (ADC pin via voltage divider, e.g. 3S LiPo 12.6V max)
#define VOLTAGE_PIN 34
#define VOLTAGE_DIVIDER_RATIO 5.0f   // Adjust to match your resistor divider (e.g. 30k / 7.5k -> 5.0)
#define ADC_REF_VOLTAGE 3.3f
#define ADC_MAX_VALUE 4095.0f
#define BATTERY_WARNING_VOLTS 11.6f

// LDR Sensor & LED Relay
#define LDR_PIN 35                   // Analog LDR module (higher/lower depending on module; threshold below)
#define LDR_DARK_THRESHOLD 1500      // Below this ADC value = dark ("no light") -> turn ON relay
#define LED_RELAY_PIN 26             // Relay control pin for drone LEDs
#define RELAY_ACTIVE_HIGH true       // Set false if your relay module is active-LOW

// Fire / Heat Sensor, Buzzer & Status LEDs
#define FIRE_SENSOR_PIN 27           // Digital flame/heat sensor (usually LOW when fire/heat detected)
#define FIRE_ACTIVE_LOW true         // Set false if your fire sensor outputs HIGH on heat
#define BUZZER_PIN 25                // Active buzzer pin
#define RED_LED_PIN 14               // Red alert LED
#define GREEN_LED_PIN 12             // Green safe LED

// MQ Air Quality / Smoke Sensor (e.g., MQ-2 / MQ-135)
#define MQ_SENSOR_PIN 32             // Analog output of MQ sensor

// Optional Render / Express Backend Sync
// Example: "https://dron-altitude-monitor.onrender.com" (no trailing slash)
#define BACKEND_BASE_URL ""
#define BACKEND_API_KEY ""
#define DEVICE_ID "esp32-drone-1"
#define CLOUD_PUSH_INTERVAL_MS 1000
