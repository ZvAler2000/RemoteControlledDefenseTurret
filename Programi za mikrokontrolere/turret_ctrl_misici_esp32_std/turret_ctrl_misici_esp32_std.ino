#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <ESP32Servo.h>
// Definicija pinova
#define PIN_PAN_SERVO      13
#define PIN_TILT_SERVO     32
#define PIN_L298N_IN1      26
#define PIN_PELLET_SENSOR  34
#define LED                 2

// Definicija granica servo motora
#define PAN_CENTER   90
#define PAN_MIN      25
#define PAN_MAX     155
#define TILT_CENTER  90
#define TILT_MIN     80
#define TILT_MAX    110

// Definicija vremenskih postavki micanja DC i servo motora
#define MOVE_INTERVAL_MS   20
#define SERVO_STEP        0.5
#define MOTOR_PWM_SPEED   200
#define FIRE_TIMEOUT_MS  1515
#define FIRE_COOLDOWN_MS  1400

// Deklaracija varijabli koristenih u kodu
Servo panServo;
Servo tiltServo;

float panAngle  = PAN_CENTER;
float tiltAngle = TILT_CENTER;
int8_t panDir   = 0;
int8_t tiltDir  = 0;

bool firing              = false;
bool cooldown            = false;
unsigned long fireStartMs       = 0;
unsigned long lastFireCompleteMs = 0;
unsigned long lastMoveMs         = 0;

// Definicija strukture komande koja se salje i prima medu mikrokontrolerima preko ESP-NOW protokola
typedef struct {
  int8_t panDir;
  int8_t tiltDir;
  bool fire;
} TurretCommand;

// motorForward funkcija - sluzi za rotiranje DC motora u mehanizmu za pucanje
// IN1 HIGH - motor se rotira punom brzinom jer je ENA pin uvijek uključen
// IN1 LOW  - motor se zaustavlja
// IN2 pin je trajno uzemljen kako bi se motor uvijek rotirao samo unaprijed
void motorForward() {
  // Kratko postavljanje pina IN1 na LOW kako bi se uklonili potencijalni raniji signali za rotaciju motora
  digitalWrite(PIN_L298N_IN1, LOW);
  delay(50);

  // Provjera je li se pucanje i dalje izvrsava
  if (!firing) {
    Serial.println("[MOTOR] Start cancelled — firing already stopped");
    return;
  }

  digitalWrite(PIN_L298N_IN1, HIGH);

  Serial.println("[MOTOR] Forward — full speed");
}

void motorStop() {
  digitalWrite(PIN_L298N_IN1, LOW);
  Serial.println("[MOTOR] Stopped");
}

// ESP-NOW primanje povratnog poziva — 2.0.17 verzija se koristi jer esp32-WROOM-32D ne funkcionira ispravno pri novijim verzijama
void onDataRecv(const uint8_t* mac,
                const uint8_t* data, int len) {
  // LED dioda zatreperi kada se primi paket
  digitalWrite(LED, HIGH); delay(30); digitalWrite(LED, LOW);

  if (len != sizeof(TurretCommand)) {
    Serial.println("[ESP-NOW] Wrong packet size — ignored");
    return;
  }

  TurretCommand cmd;
  memcpy(&cmd, data, sizeof(cmd));

  Serial.println("[ESP-NOW] Packet received:");
  Serial.print("  pan=");  Serial.print(cmd.panDir);
  Serial.print(" tilt="); Serial.print(cmd.tiltDir);
  Serial.print(" fire="); Serial.println(cmd.fire ? "YES" : "NO");

  // Azuriranje smjerova servo motora
  panDir  = cmd.panDir;
  tiltDir = cmd.tiltDir;

  // Varijabla panDir se azurira jedino ako dode do znatne promjene
    // Kada se otpusti tipka za rotiranje serva po azimutu, servo se odvaja
    // kako bi se sprijecili trzaji
    if (cmd.panDir != panDir) {
      panDir = cmd.panDir;
      if (panDir == 0) {
        if (panServo.attached()) {
          panServo.detach();
          Serial.println("[SERVO] Pan stopped and detached");
        }
      }
    }

  if (tiltDir == -1)     Serial.println("[SERVO] Tilt: UP");
  else if (tiltDir == 1) Serial.println("[SERVO] Tilt: DOWN");
  else                   Serial.println("[SERVO] Tilt: STOP");

  // Komanda za ispucavanje
  if (cmd.fire) {
    if (firing) {
      Serial.println("[FIRE] Ignored — motor already running");

    } else if (cooldown) {
      unsigned long remaining = FIRE_COOLDOWN_MS -
                                (millis() - lastFireCompleteMs);
      Serial.print("[FIRE] Ignored — cooldown active, ");
      Serial.print(remaining);
      Serial.println("ms remaining");

    } else {
      Serial.println("[FIRE] Starting motor");
      firing      = true;
      cooldown    = false;
      fireStartMs = millis();
      motorForward();
    }
  }
}

// Setup funkcija
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("=================================");
  Serial.println("[BOOT] Controller starting");
  Serial.println("=================================");

  // Inicijalizacija LED diode
  pinMode(LED, OUTPUT);
  digitalWrite(LED, LOW);

  // Inicijalizacija servo motora
  // Servo motori se pri pokretanju resetiraju na pocetne pozicije
  panServo.attach(PIN_PAN_SERVO,   500, 2400);
  tiltServo.attach(PIN_TILT_SERVO, 500, 2400);
  panServo.write(PAN_CENTER);
  tiltServo.write(TILT_CENTER);
  Serial.println("[SETUP] Servos centered at 90 degrees");

  // Konfiguracija DC motora mehanizma pucanja
  pinMode(PIN_L298N_IN1, OUTPUT);
  motorStop();
  Serial.println("[SETUP] Motor driver configured — IN1 only");

  // WiFi konfiguracija
  // Koristi se WiFI Station mode
  WiFi.mode(WIFI_STA);
  delay(1000);

  Serial.print("[SETUP] Controller MAC: ");
  Serial.println(WiFi.macAddress());

  // Inicijalizacija ESP-NOW protokola
  if (esp_now_init() != ESP_OK) {
    Serial.println("[ERROR] ESP-NOW init FAILED");
    while (true) {
      digitalWrite(LED, HIGH); delay(100);
      digitalWrite(LED, LOW);  delay(100);
    }
  }
  Serial.println("[SETUP] ESP-NOW OK");

  esp_now_register_recv_cb(onDataRecv);
  Serial.println("[SETUP] Receive callback registered");

  digitalWrite(LED, HIGH); delay(2000);
  digitalWrite(LED, LOW);

  Serial.println("=================================");
  Serial.println("[BOOT] Ready — waiting for commands");
  Serial.println("=================================");
}

// Loop funkcija
void loop() {
  unsigned long now = millis();

  // Zadatak 1 - glatko pomicanje serva svakih 20ms
  if (now - lastMoveMs >= MOVE_INTERVAL_MS) {
    lastMoveMs = now;

    static unsigned long panStopTime = 0;

    if (panDir != 0) {
      panStopTime = 0; // Resetiranje brojaca za stopiranje servo motora azimuta
      if (!panServo.attached()) {
        panServo.attach(PIN_PAN_SERVO, 500, 2400);
      }
      float newPan = constrain(
        panAngle + panDir * SERVO_STEP,
        PAN_MIN, PAN_MAX);
      if (newPan != panAngle) {
        panAngle = newPan;
        panServo.write((int)panAngle);
        Serial.print("[SERVO] Pan: ");
        Serial.print((int)panAngle);
        Serial.println("°");
      }
    } else {
      // Brojac se pokrece kada se servo prestane kretati
      if (panStopTime == 0) panStopTime = millis();

      // Nakon 300ms se odvaja servo azimuta
      // Daje mu se dovoljno vremena da se usmjeri na zeljeni kut
      if (panServo.attached() &&
          millis() - panStopTime >= 300) {
        panServo.detach();
        Serial.println("[SERVO] Pan detached — jitter eliminated");
      }
    }
  }

    // Komanda za upravljanje servom elevacije
    if (tiltDir != 0) {
      float newTilt = constrain(
        tiltAngle + tiltDir * SERVO_STEP,
        TILT_MIN, TILT_MAX);
      if (newTilt != tiltAngle) {
        tiltAngle = newTilt;
        tiltServo.write((int)tiltAngle);
        Serial.print("[SERVO] Tilt: ");
        Serial.print((int)tiltAngle);
        Serial.print("° (");
        Serial.print(TILT_MIN);
        Serial.print("–");
        Serial.print(TILT_MAX);
        Serial.println("°)");
      } else {
        static float lastTiltLimit = -1;
        if (lastTiltLimit != tiltAngle) {
          Serial.print("[SERVO] Tilt at limit: ");
          Serial.println((int)tiltAngle);
          lastTiltLimit = tiltAngle;
        }
      }
    }

  // Zadatak 2: Ispucavanje kuglice
  if (firing) {
    // Inicijaliziacija brojaca vremena ispucavanja
    unsigned long elapsed = now - fireStartMs;

    // Kada prode vrijeme ispucavanja, zaustavlja se DC motor
    if (elapsed > FIRE_TIMEOUT_MS) {
      Serial.println("[FIRE] Timeout — forcing motor stop");
      motorStop();
      firing             = false;
      cooldown           = true;
      lastFireCompleteMs = millis();
      Serial.println("[FIRE] Cooldown started after timeout");
    }
  }

  // Zadatak 3: Brojac za cooldown
  // Nakon ispucavanja sustavu se daje kratko vrijeme
  // Prije nove prilike za pucanje kako se DC motor
  // i zupcanici ne bi pregrijali
  if (cooldown) {
    if (millis() - lastFireCompleteMs >= FIRE_COOLDOWN_MS) {
      cooldown = false;
      Serial.println("[FIRE] Cooldown complete — ready to fire");
    }
  }
  
  // Printanje statusa mikrokontrolera svakih 5s
  static unsigned long lastStatus = 0;
  if (now - lastStatus >= 5000) {
    lastStatus = now;
    Serial.print("[STATUS] Pan: "); Serial.print((int)panAngle);
    Serial.print("° | Tilt: ");    Serial.print((int)tiltAngle);
    Serial.print("° | Firing: ");  Serial.print(firing ? "YES" : "NO");
    Serial.print(" | Cooldown: "); Serial.println(cooldown ? "YES" : "NO");
  }
}