#include <driver/twai.h>
#include <WiFi.h>
#include <WebServer.h>
#include <cstdarg>

// =================== GPIO Определения  ===================

#define CAN_TX    GPIO_NUM_5
#define CAN_RX    GPIO_NUM_4
#define RGB_PIN   8

// =================== Глобальные переменные ===================

WebServer server(80);
const char* AP_SSID = "VolvoP2";
const char* AP_PASS = "volvo123";

String debugLog;
const int MAX_DEBUG = 3000;
unsigned long msgCount = 0;
unsigned long errCount = 0;
bool canStarted = false;

struct CanLogEntry {
    uint32_t id;
    bool extd;
    uint8_t dlc;
    uint8_t data[8];
};

#define LOG_SIZE 40
CanLogEntry canLog[LOG_SIZE];
int logHead = 0;
int logCount = 0;

// =================== Отладочное протоколирование ===================

void dbg(const char* fmt, ...) {
    char buf[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    Serial.print(buf);
    debugLog += buf;
    if (debugLog.length() > MAX_DEBUG) {
        debugLog = debugLog.substring(debugLog.length() - MAX_DEBUG);
    }
}

// =================== RGB ===================

uint32_t hsvToRgb(uint16_t h, uint8_t s, uint8_t v) {
    uint8_t region = h / 60;
    uint8_t remainder = (h - (region * 60)) * 255 / 60;
    uint8_t p = (v * (255 - s)) >> 8;
    uint8_t q = (v * (255 - ((s * remainder) >> 8))) >> 8;
    uint8_t t = (v * (255 - ((s * (255 - remainder)) >> 8))) >> 8;
    switch (region) {
        case 0: return ((uint32_t)v << 16) | ((uint32_t)t << 8) | p;
        case 1: return ((uint32_t)q << 16) | ((uint32_t)v << 8) | p;
        case 2: return ((uint32_t)p << 16) | ((uint32_t)v << 8) | t;
        case 3: return ((uint32_t)p << 16) | ((uint32_t)q << 8) | v;
        case 4: return ((uint32_t)t << 16) | ((uint32_t)p << 8) | v;
        default: return ((uint32_t)v << 16) | ((uint32_t)p << 8) | q;
    }
}

void rgbRainbow() {
    static uint16_t hue = 0;
    uint32_t color = hsvToRgb(hue, 255, 64);
    neopixelWrite(RGB_PIN, (color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF);
    hue = (hue + 2) % 360;
}

// =================== Веб сайт ===================

const char HTML[] PROGMEM = R"=====(
<!DOCTYPE html><html><head><meta charset='UTF-8'>
<meta name='viewport' content='width=device-width, initial-scale=1'>
<title>CAN Diag</title><style>
body{font-family:monospace;background:#1a1a2e;color:#eee;margin:0;padding:15px}
h1{color:#6d4aff;text-align:center}
.stats{text-align:center;margin:10px 0;font-size:1.2em}
.stats span{color:#6d4aff;font-weight:bold}
.log{background:#0d0d1a;border:1px solid #2a2a4a;border-radius:8px;padding:10px;max-height:300px;overflow-y:auto;font-size:0.8em}
.entry{color:#aaa;padding:2px 0;border-bottom:1px solid #1a1a2e}
.entry .id{color:#6d4aff;font-weight:bold}
.entry .data{color:#e0e0e0}
.debug{background:#0a0a14;border:1px solid #3a1a1a;border-radius:8px;padding:10px;max-height:200px;overflow-y:auto;font-size:0.75em;white-space:pre-wrap;color:#0f0}
</style></head><body>
<h1>CAN Diagnostic Tool</h1>
<div class='stats'>Messages: <span id='msgs'>0</span> | Errors: <span id='errs'>0</span></div>
<div class='log' id='log'></div>
<hr>
<div class='debug' id='dbg'></div>
<script>
setInterval(async()=>{
 try{
  const r=await fetch('/data');
  const d=await r.json();
  document.getElementById('msgs').textContent=d.msgs;
  document.getElementById('errs').textContent=d.errs;
  let lh='';
  if(d.log){
   for(let i=0;i<d.log.length;i++){
    const e=d.log[i];
    let ds='';
    for(let j=0;j<e.dlc;j++)ds+=((e.data[j]<16)?'0':'')+e.data[j].toString(16)+' ';
    lh+='<div class="entry"><span class="id">'+(e.extd?'E:':'S:')+e.id.toString(16).toUpperCase().padStart(3,'0')+'</span> ['+e.dlc+'] '+ds+'</div>';
   }
  }
  document.getElementById('log').innerHTML=lh;
  document.getElementById('dbg').textContent=d.debug;
 }catch(e){}
},1000);
</script>
</body></html>
)=====";

void handleRoot() {
    server.send_P(200, "text/html", HTML);
}

void handleData() {
    String json = "{\"msgs\":" + String(msgCount) + ",\"errs\":" + String(errCount);
   String escaped = debugLog;
escaped.replace('\\', '/');
escaped.replace('"', '`');
json += ",\"debug\":\"" + escaped + "\"";
    json += ",\"log\":[";
    int count = (logCount < LOG_SIZE) ? logCount : LOG_SIZE;
    for (int i = 0; i < count; i++) {
        int idx = (logHead - count + i + LOG_SIZE) % LOG_SIZE;
        if (i > 0) json += ",";
        json += "{\"id\":" + String(canLog[idx].id);
        json += ",\"extd\":" + String(canLog[idx].extd ? "true" : "false");
        json += ",\"dlc\":" + String(canLog[idx].dlc);
        json += ",\"data\":[";
        for (int j = 0; j < canLog[idx].dlc; j++) {
            if (j > 0) json += ",";
            json += String(canLog[idx].data[j]);
        }
        json += "]}";
    }
    json += "]}";
    server.send(200, "application/json", json);
}

// =================== выправка ===================

void setup() {
    Serial.begin(115200);
    delay(300);

    // Убедитесь в отсутствии активности на второй шине CAN.
    pinMode(GPIO_NUM_21, OUTPUT);
    digitalWrite(GPIO_NUM_21, HIGH);

    pinMode(GPIO_NUM_5, OUTPUT);
    digitalWrite(GPIO_NUM_5, HIGH);  // Поскольку я не веду трансляцию оставьте устройство здесь в режиме ожидания.

    dbg("========================================\n");
    dbg("OBD2 Transciever P2\n");
    dbg("========================================\n");

    // Setup CAN (500 kbps high-speed)
    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(CAN_TX, CAN_RX, TWAI_MODE_LISTEN_ONLY);
    g_config.tx_queue_len = 5;
    g_config.rx_queue_len = 30;
    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    esp_err_t err = twai_driver_install(&g_config, &t_config, &f_config);
    if (err == ESP_OK) {
        esp_err_t err2 = twai_start();
        if (err2 == ESP_OK) {
            dbg("[OK] CAN started (500 kbps)\n");
            canStarted = true;
        } else {
            dbg("[ERROR] CAN start failed: %s\n", esp_err_to_name(err2));
        }
    } else {
        dbg("[ERROR] CAN install failed: %s\n", esp_err_to_name(err));
    }

    // сетка
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    dbg("[OK] WiFi IP: %s\n", WiFi.softAPIP().toString().c_str());
    server.on("/", handleRoot);
    server.on("/data", handleData);
    server.begin();
    dbg("[OK] Web server: http://192.168.4.1\n");
    dbg("========================================\n");
    dbg("Waiting for CAN messages...\n");
}


void loop() {
    
    rgbRainbow();

    // Проверьте сигнал CAN RX.
    if (canStarted) {
        twai_message_t msg;
        while (twai_receive(&msg, pdMS_TO_TICKS(1)) == ESP_OK) {
            msgCount++;

            // Отладочные сообщения
            canLog[logHead].id = msg.identifier;
            canLog[logHead].extd = msg.extd;
            canLog[logHead].dlc = msg.data_length_code;
            memcpy(canLog[logHead].data, msg.data, msg.data_length_code);
            logHead = (logHead + 1) % LOG_SIZE;
            if (logCount < LOG_SIZE) logCount++;

            // Вывести 10 отладочных сообщений.
            if (msgCount <= 10) {
                char buf[128];
                snprintf(buf, sizeof(buf), "RX %s 0x%03X [%d] %02X %02X %02X %02X %02X %02X %02X %02X\n",
                    msg.extd ? "EXT" : "STD",
                    (unsigned int)msg.identifier,
                    msg.data_length_code,
                    msg.data[0], msg.data[1], msg.data[2], msg.data[3],
                    msg.data[4], msg.data[5], msg.data[6], msg.data[7]);
                dbg(buf);
            }
        }

        // Проверьте наличие ошибок CAN
        twai_status_info_t status;
        twai_get_status_info(&status);
        if (status.state != TWAI_STATE_RUNNING) {
            errCount++;
            dbg("[WARN] CAN state changed: %d\n", status.state);
            twai_start();
            delay(100);
        }
    }

    server.handleClient();
    delay(2);
}
