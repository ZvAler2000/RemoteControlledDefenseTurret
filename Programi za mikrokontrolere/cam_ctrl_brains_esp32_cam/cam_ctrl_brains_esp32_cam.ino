#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_now.h>
#include "esp_camera.h"

// Definicija pinova CAM modula
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// Zapis MAC adrese standardnog esp32 kontrolera
uint8_t controllerMAC[] = {0x00, 0x4B, 0x12, 0x8E, 0xD3, 0x3C};

// Struktura komande koja se salje izmedu kontrolera putem ESP-NOW protokola
// Mora biti ista u oba koda jer inace nece primati paket
typedef struct {
  int8_t panDir;
  int8_t tiltDir;
  bool fire;
} TurretCommand;

// Globalne varijable
esp_now_peer_info_t peerInfo;
WebServer cmdServer(80);
WiFiServer streamServer(81);
WiFiClient streamClient;

// Komanda za slanje paketa
// Vrijednosti ucitane sa tipki pretvara u strukturu
// paketa koji se salje drugom kontroleru
void sendCommand(int8_t panDir, int8_t tiltDir, bool fire) {
  TurretCommand cmd = {panDir, tiltDir, fire};
  esp_err_t result = esp_now_send(
    controllerMAC,
    (uint8_t*)&cmd,
    sizeof(cmd));
  Serial.print("[ESP-NOW] Send: ");
  Serial.println(result == ESP_OK ? "OK" : String(result));
}

// HTTP rukovatelj - Definira internetsku stranicu koja sluzi kao korisnicko sucelje za upravljanje smjerom i ispucavanjem kupole
// Definira HTTP, CSS i JS datoteke potrebne za stvaranje stranice
void handleRoot() {
  Serial.println("[HTTP] Page requested");
  cmdServer.sendHeader("Access-Control-Allow-Origin", "*");
  cmdServer.sendHeader("Cache-Control", "no-cache");
  cmdServer.setContentLength(CONTENT_LENGTH_UNKNOWN);
  cmdServer.send(200, "text/html", "");

  cmdServer.sendContent(F("<!DOCTYPE html><html><head>"));
  cmdServer.sendContent(F("<meta charset='utf-8'>"));
  cmdServer.sendContent(F("<meta name='viewport' content='width=device-width,initial-scale=1,user-scalable=no'>"));
  cmdServer.sendContent(F("<title>Turret</title>"));
  cmdServer.sendContent(F("<style>"));
  cmdServer.sendContent(F("*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}"));
  cmdServer.sendContent(F("body{font-family:sans-serif;background:#111;color:#eee;display:flex;flex-direction:column;align-items:center;padding:16px;gap:14px}"));
  cmdServer.sendContent(F("h2{font-size:16px;letter-spacing:2px;color:#aaa;text-transform:uppercase}"));
  cmdServer.sendContent(F(".sw{position:relative; width:100%; max-width:400px; height:300px; display:flex; align-items:center; justify-content:center; overflow:hidden; border:2px solid #333; border-radius:6px; background:#000;}"));
  cmdServer.sendContent(F(".sw img{min-width:100%; min-height:100%; transform: rotate(90deg) scale(1.5) translateY(8%) translateX(-15%); transform-origin:center; object-fit: cover; flex-shrink:0;}"));
  cmdServer.sendContent(F(".hm{position:absolute; top:50%; left:50%; transform:translate(-50%,-50%); width:20px; height:20px; pointer-events:none; z-index:10;}"));
  cmdServer.sendContent(F(".hm::before,.hm::after{content:'';position:absolute;background:rgba(255,80,80,0.85)}"));
  cmdServer.sendContent(F(".hm::before{width:2px;height:100%;left:50%;transform:translateX(-50%)}"));
  cmdServer.sendContent(F(".hm::after{width:100%;height:2px;top:50%;transform:translateY(-50%)}"));
  cmdServer.sendContent(F(".controls{display:grid;grid-template-columns:80px 80px 80px;grid-template-rows:80px 80px 80px;gap:8px;margin-top:8px}"));
  cmdServer.sendContent(F(".btn{width:80px;height:80px;font-size:24px;border-radius:12px;background:#1e1e1e;color:#ccc;border:1px solid #333;display:flex;align-items:center;justify-content:center;box-shadow:0 4px 0 #000;touch-action:none;user-select:none;-webkit-user-select:none;cursor:pointer}"));
  cmdServer.sendContent(F(".btn.pressed{background:#1a3a5c;transform:translateY(3px);box-shadow:0 1px 0 #000}"));
  cmdServer.sendContent(F("#bu{grid-column:2;grid-row:1}"));
  cmdServer.sendContent(F("#bl{grid-column:1;grid-row:2}"));
  cmdServer.sendContent(F("#bf{grid-column:2;grid-row:2;background:#5c1a1a;color:#ff4444;font-size:13px;font-weight:bold;border-color:#7a2222;box-shadow:0 4px 0 #1a0000}"));
  cmdServer.sendContent(F("#bf.pressed{background:#8b0000;transform:translateY(3px);box-shadow:0 1px 0 #1a0000}"));
  cmdServer.sendContent(F("#br{grid-column:3;grid-row:2}"));
  cmdServer.sendContent(F("#bd{grid-column:2;grid-row:3}"));
  cmdServer.sendContent(F("#dbg{color:#00ff00;background:#0a0a0a;font-family:monospace;font-size:11px;width:100%;max-width:640px;height:100px;overflow-y:auto;padding:8px;border:1px solid #222;border-radius:6px;white-space:pre-wrap;margin-top:8px}"));
  cmdServer.sendContent(F("</style></head><body>"));
  cmdServer.sendContent(F("<h2>Turret Control</h2>"));
  cmdServer.sendContent(F("<div class='sw'>"));
  cmdServer.sendContent(F("<img src='http://192.168.4.1:81'>"));
  cmdServer.sendContent(F("<div class='hm'></div>"));
  cmdServer.sendContent(F("</div>"));
  cmdServer.sendContent(F("<div class='controls'>"));
  cmdServer.sendContent(F("<div id='bu' class='btn'>&#9650;</div>"));
  cmdServer.sendContent(F("<div id='bl' class='btn'>&#9664;</div>"));
  cmdServer.sendContent(F("<div id='bf' class='btn'>FIRE</div>"));
  cmdServer.sendContent(F("<div id='br' class='btn'>&#9654;</div>"));
  cmdServer.sendContent(F("<div id='bd' class='btn'>&#9660;</div>"));
  cmdServer.sendContent(F("</div>"));
  cmdServer.sendContent(F("<div id='dbg'>JS starting...</div>"));
  cmdServer.sendContent(F("<script>"));
  cmdServer.sendContent(F("var itv=null;"));
  cmdServer.sendContent(F("function log(m){var d=document.getElementById('dbg');d.innerText=m+'\\n'+d.innerText;}"));
  cmdServer.sendContent(F("function send(p,t,f){"));
  cmdServer.sendContent(F("var u='http://192.168.4.1/cmd?pan='+p+'&tilt='+t+'&fire='+(f?1:0)+'&t='+Date.now();"));
  cmdServer.sendContent(F("log('send p='+p+' t='+t+' f='+f);"));
  cmdServer.sendContent(F("var i=new Image();"));
  cmdServer.sendContent(F("i.onload=function(){log('ok')};"));
  cmdServer.sendContent(F("i.onerror=function(){log('sent')};"));
  cmdServer.sendContent(F("i.src=u;}"));
  cmdServer.sendContent(F("function startMove(p,t,el){stopMove();el.classList.add('pressed');send(p,t,false);itv=setInterval(function(){send(p,t,false)},80);}"));
  cmdServer.sendContent(F("function stopMove(){if(itv){clearInterval(itv);itv=null;}document.querySelectorAll('.btn').forEach(function(b){b.classList.remove('pressed')});send(0,0,false);}"));
  cmdServer.sendContent(F("function bind(id,p,t){var el=document.getElementById(id);if(!el){log('missing:'+id);return;}"));
  cmdServer.sendContent(F("el.addEventListener('pointerdown',function(e){e.preventDefault();log('down:'+id);startMove(p,t,el);});"));
  cmdServer.sendContent(F("el.addEventListener('pointerup',function(e){e.preventDefault();log('up:'+id);stopMove();});"));
  cmdServer.sendContent(F("el.addEventListener('pointercancel',function(e){stopMove();});}"));
  cmdServer.sendContent(F("var fb=document.getElementById('bf');"));
  cmdServer.sendContent(F("var fireLocked=false;"));
  cmdServer.sendContent(F("fb.addEventListener('pointerdown',function(e){"));
  cmdServer.sendContent(F("e.preventDefault();"));
  cmdServer.sendContent(F("if(fireLocked){log('FIRE locked — cooldown');return;}"));
  cmdServer.sendContent(F("log('FIRE');"));
  cmdServer.sendContent(F("fireLocked=true;"));
  cmdServer.sendContent(F("fb.style.opacity='0.4';"));
  cmdServer.sendContent(F("fb.classList.add('pressed');"));
  cmdServer.sendContent(F("send(0,0,true);"));
  cmdServer.sendContent(F("setTimeout(function(){"));
  cmdServer.sendContent(F("fb.classList.remove('pressed');"));
  cmdServer.sendContent(F("fb.style.opacity='1';"));
  cmdServer.sendContent(F("fireLocked=false;"));
  cmdServer.sendContent(F("log('FIRE ready');"));
  cmdServer.sendContent(F("},1400);"));
  cmdServer.sendContent(F("});"));
  cmdServer.sendContent(F("bind('bl',1,0);bind('br',-1,0);bind('bu',0,-1);bind('bd',0,1);"));
  cmdServer.sendContent(F("log('Ready. Press a button.');"));
  cmdServer.sendContent(F("</script></body></html>"));
}

// handleCmd funkcija koja obraduje HTTP zahtjeve
// Ograničava panDir i tiltDir na interval (-1,1)
void handleCmd() {
  Serial.println("[HTTP] /cmd received");
  cmdServer.sendHeader("Access-Control-Allow-Origin", "*");
  int8_t pan  = (int8_t)cmdServer.arg("pan").toInt();
  int8_t tilt = (int8_t)cmdServer.arg("tilt").toInt();
  bool fire   = cmdServer.arg("fire") == "1";
  pan  = constrain(pan,  -1, 1);
  tilt = constrain(tilt, -1, 1);
  sendCommand(pan, tilt, fire);
  cmdServer.send(200, "text/plain", "ok");
}

// Jezgra 2 - Video prijenos
void streamTask(void* pvParameters) {
  for (;;) {
    WiFiClient newClient = streamServer.accept();
    if (newClient) {
      if (streamClient && streamClient.connected()) {
        streamClient.stop();
      }
      streamClient = newClient;
      streamClient.print(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: multipart/x-mixed-replace;"
        "boundary=frame\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "\r\n");
    }
    if (streamClient && streamClient.connected()) {
      camera_fb_t* fb = esp_camera_fb_get();
      if (fb) {
        streamClient.printf(
          "--frame\r\nContent-Type: image/jpeg\r\n"
          "Content-Length: %d\r\n\r\n", fb->len);
        streamClient.write(fb->buf, fb->len);
        streamClient.print("\r\n");
        esp_camera_fb_return(fb);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// Setup funkcija
void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

  Serial.begin(115200);
  delay(500);
  Serial.println("=================================");
  Serial.println("[BOOT] ESP32-CAM starting");
  Serial.println("=================================");

  // Konfiguracija i inicijalizacija kamere
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM; config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM; config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM; config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM; config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size   = FRAMESIZE_VGA;
  config.jpeg_quality = 12;
  config.fb_count     = 2;

  if (esp_camera_init(&config) != ESP_OK) {
    Serial.println("[ERROR] Camera init FAILED");
  } else {
    Serial.println("[SETUP] Camera OK");
  }

  // WiFi inicijalizacija
  // Inicijalizira se u "access point" modu
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("TurretAP", "turret123");
  delay(1000);

  Serial.print("[SETUP] AP IP: ");
  Serial.println(WiFi.softAPIP());
  Serial.print("[SETUP] Channel: ");
  Serial.println(WiFi.channel());
  Serial.print("[SETUP] CAM STA MAC: ");
  Serial.println(WiFi.macAddress());

  // Inicijalizacija ESP-NOW protokola
  if (esp_now_init() != ESP_OK) {
    Serial.println("[ERROR] ESP-NOW init FAILED");
    ESP.restart();
  }
  Serial.println("[SETUP] ESP-NOW OK");

  // Registriranje kontrolera kao člana putem MAC adrese
  memset(&peerInfo, 0, sizeof(peerInfo));
  memcpy(peerInfo.peer_addr, controllerMAC, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;

  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    Serial.println("[ERROR] Peer add FAILED");
  } else {
    Serial.println("[SETUP] Peer registered OK");
  }

  // Pokretanje servera
  cmdServer.on("/",    handleRoot);
  cmdServer.on("/cmd", handleCmd);
  cmdServer.begin();
  Serial.println("[SETUP] Command server on port 80");

  streamServer.begin();
  Serial.println("[SETUP] Stream server on port 81");

  xTaskCreatePinnedToCore(
    streamTask, "streamTask",
    8192, NULL, 1, NULL, 0);
  Serial.println("[SETUP] Stream task on core 0");

  Serial.println("=================================");
  Serial.println("[BOOT] Ready");
  Serial.println("[BOOT] Connect to TurretAP");
  Serial.println("[BOOT] Open 192.168.4.1");
  Serial.println("=================================");
}

// Loop funkcija - Obavlja zadatke na prvoj jezgri
void loop() {
  cmdServer.handleClient();
}