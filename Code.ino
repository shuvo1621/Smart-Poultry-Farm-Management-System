//==================================
#include <Wire.h>
#include "DHT.h"
#include <Buzzer.h>
#include <LiquidCrystal_I2C.h>

//==================================
#define DHTPIN 2     
#define DHTTYPE DHT11   
#define FAN 18         // Preserved Fan Pin
#define MQ137_PIN 34   // Gas Sensor Pin

// Preserved TB6612FNG Pin Assignments (Untouched)
#define MOTOR_PWMA 26
#define MOTOR_AIN1 27
#define MOTOR_AIN2 14

// NEW: Fresh Independent Pins for Status LEDs
#define LED_GREEN  12
#define LED_YELLOW 13
#define LED_RED    15

// Musical Note Definitions (Buzzer frequencies in Hz)
#define NOTE_C3 131
#define NOTE_C4 262
#define NOTE_C5 523

//=================================
Buzzer buzzer(23, 19); // Preserved Buzzer Pins
DHT dht(DHTPIN, DHTTYPE);
LiquidCrystal_I2C lcd(0x27, 16, 2);

// Timing variables for environmental sampling
unsigned long previousMillis = 0;
const long interval = 2500; 

const float ESP_3V3_MAX = 3.3;
const int ADC_RESOLUTION = 4095; 
const float DIVIDER_RATIO = 1.64; 

// Automation Thresholds
const float TEMP_THRESHOLD = 27.30;   
const float AMMONIA_THRESHOLD = 3.00; 

// Modern ESP32 Core 3.x PWM Configuration
const int pwmFreq = 5000;       
const int pwmResolution = 8;    

//--- ITERATIVE FORWARD STATE MACHINE ---
enum CleanState { IDLE, ROTATING_FORWARD, PAUSED_INTERVAL };
CleanState currentTrayState = IDLE;

unsigned long trayStateStartTime = 0;
int currentIterationCount = 0;

// Iteration Tuning Parameters
const int MAX_ITERATIONS = 4;                 
const unsigned long ROTATION_DURATION = 3000; 
const unsigned long PAUSE_DURATION = 1500;    
const int CLEANING_SPEED = 180;               

void setup() {
  Wire.begin(33, 32);     
  Serial.begin(115200);   
  Serial.println(F("Ecosystem Firmware Core 3.x - Visual LED Profile")); 
  
  dht.begin();            
  pinMode(FAN, OUTPUT);   
  digitalWrite(FAN, LOW); 
  buzzer.begin(0);        
  
  // Initialize LED indicator tracks
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_YELLOW, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  
  // Boot flash check to confirm LEDs work
  digitalWrite(LED_GREEN, HIGH); digitalWrite(LED_YELLOW, HIGH); digitalWrite(LED_RED, HIGH);
  delay(500);
  digitalWrite(LED_GREEN, LOW);  digitalWrite(LED_YELLOW, LOW);  digitalWrite(LED_RED, LOW);
  
  // Initialize TB6612FNG motor control lines
  pinMode(MOTOR_AIN1, OUTPUT);
  pinMode(MOTOR_AIN2, OUTPUT);
  
  // Fixed: Setup PWM channel before attaching
  ledcSetup(0, pwmFreq, pwmResolution);
  ledcAttachPin(MOTOR_PWMA, 0);
  
  stopMotor(); 

  lcd.init();             
  lcd.backlight();        
  
  lcd.setCursor(0, 0);  
  lcd.print("ESP32 Working!");
  lcd.setCursor(0, 1);
  lcd.print("Hello, UIU!");
  delay(2500);            
  lcd.clear();
}

void loop() {
  unsigned long currentMillis = millis();

  // Part 1: Environmental Sensor Processing (Runs every 2.5 seconds)
  if (currentMillis - previousMillis >= interval) {
    previousMillis = currentMillis;

    float h = dht.readHumidity();
    float t = dht.readTemperature(); 

    int rawADC = analogRead(MQ137_PIN);
    // Fixed: Ensure proper float conversion for precision
    float pinVoltage = (rawADC * ESP_3V3_MAX) / (float)ADC_RESOLUTION;
    float gasVoltage = pinVoltage * DIVIDER_RATIO; 

    if (isnan(h) || isnan(t)) {
      Serial.println(F("Failed to read from DHT sensor!"));
      return;
    }

    // Output status to Serial
    Serial.print(F("Humid: ")); Serial.print(h);
    Serial.print(F("% | Temp: ")); Serial.print(t);
    Serial.print(F("C | Gas: ")); Serial.print(gasVoltage);
    Serial.println(F("V"));

    bool isOverheated = (t >= TEMP_THRESHOLD);
    bool isAmmoniaHigh = (gasVoltage >= AMMONIA_THRESHOLD);
    
    // Trigger the cleaning cycle if an alert is met and system is currently idle
    if ((isAmmoniaHigh || isOverheated) && currentTrayState == IDLE) {
      Serial.println(F("[AUTOMATION] Alert met! Starting iterative forward scraping..."));
      currentTrayState = ROTATING_FORWARD;
      currentIterationCount = 1;
      trayStateStartTime = currentMillis; 
    }

    // Update normal LCD display and Status LEDs ONLY if the tray is sitting idle
    if (currentTrayState == IDLE) {
      if (isAmmoniaHigh) {
        digitalWrite(FAN, HIGH);
        
        // Visual Alert State 1: Critical Gas (Red ON, others OFF)
        digitalWrite(LED_RED, HIGH);
        digitalWrite(LED_YELLOW, LOW);
        digitalWrite(LED_GREEN, LOW);

        lcd.setCursor(0, 0); lcd.print("!! TOXIC GAS !! ");
        lcd.setCursor(0, 1); lcd.print("G: "); lcd.print(gasVoltage, 1); lcd.print("V  H: "); lcd.print(h, 0); lcd.print("% ");
        buzzer.distortion(NOTE_C4, NOTE_C5); buzzer.end(200);
      } 
      else if (isOverheated) {
        digitalWrite(FAN, HIGH);
        
        // Visual Alert State 2: Climate Overheat (Yellow ON, others OFF)
        digitalWrite(LED_RED, LOW);
        digitalWrite(LED_YELLOW, HIGH);
        digitalWrite(LED_GREEN, LOW);

        lcd.setCursor(0, 0); lcd.print("!! OVERHEAT !!  ");
        lcd.setCursor(0, 1); lcd.print("T: "); lcd.print(t, 1); lcd.print("C  H: "); lcd.print(h, 0); lcd.print("% ");
        buzzer.distortion(NOTE_C3, NOTE_C5); buzzer.end(200);
      } 
      else {
        digitalWrite(FAN, LOW);
        
        // Visual Alert State 3: Safe Operation (Green ON, alerts OFF)
        digitalWrite(LED_RED, LOW);
        digitalWrite(LED_YELLOW, LOW);
        digitalWrite(LED_GREEN, HIGH);

        lcd.setCursor(0, 0); lcd.print("Temp: "); lcd.print(t, 1); lcd.print((char)223); lcd.print("C    ");   
        lcd.setCursor(0, 1); lcd.print("H: "); lcd.print(h, 0); lcd.print("%   G: "); lcd.print(gasVoltage, 1); lcd.print("V ");
      }
    }
  }

  // Part 2: Pure Timer-Based Iterative Forward Control (Non-blocking)
  switch (currentTrayState) {
    
    case ROTATING_FORWARD:
      moveMotorForward(CLEANING_SPEED);
      digitalWrite(FAN, HIGH); 
      
      // Override LEDs during mechanical cleaning cycle to signal active operation
      digitalWrite(LED_GREEN, LOW);
      digitalWrite(LED_YELLOW, (millis() % 300 < 150) ? HIGH : LOW); // Blink yellow as a hazard warning
      
      lcd.setCursor(0, 0); lcd.print("[TRAY ROTATING] ");
      lcd.setCursor(0, 1); lcd.print("Step: "); lcd.print(currentIterationCount); lcd.print("/"); lcd.print(MAX_ITERATIONS); lcd.print("    ");

      if (currentMillis - trayStateStartTime >= ROTATION_DURATION) {
        stopMotor();
        currentTrayState = PAUSED_INTERVAL;
        trayStateStartTime = currentMillis; 
        Serial.print(F("[AUTOMATION] Rotation step ")); Serial.print(currentIterationCount); Serial.println(F(" completed. Pausing..."));
      }
      break;

    case PAUSED_INTERVAL:
      stopMotor(); 
      digitalWrite(LED_YELLOW, HIGH); // Steady yellow during mid-cycle rest
      
      lcd.setCursor(0, 0); lcd.print("[TRAY PAUSED]   ");
      lcd.setCursor(0, 1); lcd.print("Waiting...      ");

      if (currentMillis - trayStateStartTime >= PAUSE_DURATION) {
        if (currentIterationCount >= MAX_ITERATIONS) {
          currentTrayState = IDLE;
          lcd.clear();
          Serial.println(F("[AUTOMATION] All forward iterations complete. System IDLE."));
        } else {
          currentIterationCount++;
          currentTrayState = ROTATING_FORWARD;
          trayStateStartTime = currentMillis; 
        }
      }
      break;

    case IDLE:
    default:
      stopMotor(); 
      break;
  }
}

void moveMotorForward(int speed) {
  digitalWrite(MOTOR_AIN1, HIGH);
  digitalWrite(MOTOR_AIN2, LOW);
  ledcWrite(0, speed); 
}

void moveMotorBackward(int speed) {
  digitalWrite(MOTOR_AIN1, LOW);
  digitalWrite(MOTOR_AIN2, HIGH);
  ledcWrite(0, speed); 
}

void stopMotor() {
  digitalWrite(MOTOR_AIN1, LOW);
  digitalWrite(MOTOR_AIN2, LOW);
  ledcWrite(0, 0);     
}
