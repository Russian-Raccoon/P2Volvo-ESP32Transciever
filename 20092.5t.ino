#include <driver/twai.h>
#include <WiFi.h>
#include <WebServer.h>
#include <cstdarg>

// =================== PIN DEFINITIONS ===================

#define CAN_TX    GPIO_NUM_5
#define CAN_RX    GPIO_NUM_4
#define RGB_PIN   8

// =================== TIMING ===================

#define WAIT_MS     60
#define DELAY_MS    15
#define POLL_MS     1000

// =================== MODULE CAN ID ===================

#define NON_ID   0x00000000UL
#define DEM_ID   0x01204001UL
#define ECM_ID   0x01200021UL
#define REM_ID   0x00800401UL
#define CCM_ID   0x00801001UL
#define TCM_ID   0x01200005UL
#define DIA_ID   0x000FFFFEUL
#define MSK_ID   0x1FFFFFFFUL

// =================== PARAMETER TABLE ===================

struct request_t {
    uint32_t id;
    uint8_t cmd[8];
    uint8_t form[6];
    const char* text;
};

static const request_t req[] = {
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x93,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x02,0x00}, "ENGINE RPM"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xB8,0x01,0x00,0x00}, {0x05,0x01,0x05,0x00,0x02,0x30}, "COOLANT TEMP"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xEE,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x08,0x00}, "BOOST *0.1"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xAF,0x01,0x00,0x00}, {0x05,0x01,0x05,0x00,0x02,0x30}, "INT AIR TEMP"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x01,0x01,0x00,0x00}, {0x05,0x04,0x04,0x00,0x00,0xB0}, "AC PRESS"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x02,0x01,0x00,0x00}, {0x05,0x0F,0x04,0x00,0x0F,0x00}, "COMPRESSOR"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x05,0x01,0x00,0x00}, {0x05,0x02,0x05,0x00,0x00,0x00}, "ATMO PRESS"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x12,0x48,0x01,0x00,0x00}, {0x05,0x10,0x05,0x00,0x08,0x00}, "ENG FAN"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xAD,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x00,0x00}, "MISFIRES"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x15,0x7D,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x04,0x45}, "FUEL PRESS"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x15,0x83,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x09,0x00}, "FUEL PUMP"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x2D,0x01,0x00,0x00}, {0x05,0x07,0x05,0x00,0x08,0x00}, "TCV"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x4E,0x01,0x00,0x00}, {0x05,0x10,0x05,0x00,0x08,0x00}, "THROTTLE"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x9A,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x00,0x00}, "MAF"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x13,0x63,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x08,0x00}, "CVVT IN"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x13,0x62,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x08,0x00}, "CVVT EX"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x2C,0x01,0x00,0x00}, {0x05,0x07,0x05,0x00,0x08,0x00}, "BTDC"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xF8,0x01,0x00,0x00}, {0x05,0x02,0x05,0x00,0x02,0x00}, "SPEED"},
    {TCM_ID, {0xCC,0x6E,0xA5,0x0C,0x01,0x00,0x00,0x00}, {0x06,0x08,0x07,0x00,0x00,0x00}, "ATF TEMP"},
    {TCM_ID, {0xCC,0x6E,0xA5,0x01,0x01,0x00,0x00,0x00}, {0x05,0x0E,0x06,0x08,0x0E,0x00}, "GEARBOX POS"},
    {TCM_ID, {0xCC,0x6E,0xA5,0x93,0x01,0x00,0x00,0x00}, {0x04,0x08,0x05,0x00,0x0A,0x00}, "GEAR RATIO"},
    {TCM_ID, {0xCC,0x6E,0xA5,0x15,0x01,0x00,0x00,0x00}, {0x06,0x08,0x07,0x00,0x00,0x00}, "ENG TORQ"},
    {DEM_ID, {0xCD,0x1A,0xA6,0x00,0x05,0x01,0x00,0x00}, {0x05,0x08,0x06,0x00,0x00,0x00}, "DEM PUMP"},
    {DEM_ID, {0xCD,0x1A,0xA6,0x00,0x03,0x01,0x00,0x00}, {0x06,0x00,0x05,0x06,0x00,0x00}, "OIL PRESS"},
    {DEM_ID, {0xCD,0x1A,0xA6,0x00,0x02,0x01,0x00,0x00}, {0x05,0x00,0x05,0x10,0x00,0x00}, "OIL TEMP"},
};

const uint8_t TOTAL_PARAMS = sizeof(req) / sizeof(request_t);

// Indices of the 10 gauges shown on the Gauges tab
// 0=ENGINE RPM, 17=SPEED, 2=BOOST, 1=COOLANT TEMP, 24=OIL TEMP
// 3=INT AIR TEMP, 8=MISFIRES, 9=FUEL PRESS, 13=MAF, 21=ENG TORQ
const int gaugeIdx[10] = {0, 17, 2, 1, 24, 3, 8, 9, 13, 21};
const char* gaugeNames[10] = {"RPM","SPEED","BOOST","COOLANT","OIL TEMP","INTAKE AIR","MISFIRES","FUEL PRESS","MAF","TORQUE"};
const char* gaugeUnits[10] = {"RPM","km/h","PSI","C","C","C","","bar","kg/h","Nm"};

// =================== SETTINGS ===================

bool gaugeVisible[10] = {true,true,true,true,true,true,true,true,true,true};
bool logRawCAN = true;
bool logResponses = true;
bool logErrors = true;

// =================== RESULT STORAGE ===================

struct result_t {
    float res;
    bool rdy;
};

result_t results[25];

// =================== GLOBALS ===================

WebServer server(80);
const char* AP_SSID = "VolvoP2";
const char* AP_PASS = "volvo123";

String debugLog;
const int MAX_DEBUG = 3000;
unsigned long msgCount = 0;
bool canStarted = false;
bool wifiConnected = false;

struct CanLogEntry {
    uint32_t id;
    bool extd;
    uint8_t dlc;
    uint8_t data[8];
};

#define LOG_SIZE 30
CanLogEntry canLog[LOG_SIZE];
int logHead = 0;
int logCount = 0;

// =================== DEBUG LOG ===================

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

// =================== LED ===================

void ledOn() {
    neopixelWrite(RGB_PIN, 255, 255, 255);
}

void ledOff() {
    neopixelWrite(RGB_PIN, 0, 0, 0);
}

// =================== CAN SEND REQUEST ===================

void sendDiagnosticRequest(uint8_t index) {
    twai_message_t txMsg = {};
    txMsg.identifier = DIA_ID;
    txMsg.data_length_code = 8;
    txMsg.extd = true;
    for (int i = 0; i < 8; i++) {
        txMsg.data[i] = req[index].cmd[i];
    }

    esp_err_t err = twai_transmit(&txMsg, pdMS_TO_TICKS(50));
    if (err == ESP_OK) {
        if (logErrors) {
            dbg("[REQ] %s\n", req[index].text);
        }
    } else {
        if (logErrors) {
            dbg("[TX ERR] %s: %s\n", req[index].text, esp_err_to_name(err));
        }
    }
}

// =================== CAN RECEIVE  & RESPONSE PARSER ===================

void processIncomingCAN() {
    twai_message_t msg;
    while (twai_receive(&msg, pdMS_TO_TICKS(1)) == ESP_OK) {
        msgCount++;

        if (logRawCAN) {
            canLog[logHead].id = msg.identifier;
            canLog[logHead].extd = msg.extd;
            canLog[logHead].dlc = msg.data_length_code;
            for (int i = 0; i < msg.data_length_code && i < 8; i++) {
                canLog[logHead].data[i] = msg.data[i];
            }
            logHead = (logHead + 1) % LOG_SIZE;
            if (logCount < LOG_SIZE) logCount++;
        }

        if (msgCount <= 20) {
            char buf[128];
            snprintf(buf, sizeof(buf),
                "RX %s 0x%lX [%d] %02X %02X %02X %02X %02X %02X %02X %02X\n",
                msg.extd ? "EXT" : "STD",
                (unsigned long)msg.identifier,
                msg.data_length_code,
                msg.data[0], msg.data[1], msg.data[2], msg.data[3],
                msg.data[4], msg.data[5], msg.data[6], msg.data[7]);
            dbg(buf);
        }

        if (msg.extd && msg.data_length_code >= 6) {
            uint32_t maskedId = msg.identifier & MSK_ID;
            for (int i = 0; i < TOTAL_PARAMS; i++) {
                if (maskedId == (req[i].id & MSK_ID)) {
                    uint8_t a = req[i].form[0];
                    uint8_t b = req[i].form[1];
                    uint8_t c = req[i].form[2];
                    uint8_t d = req[i].form[3];
                    uint8_t e = req[i].form[4];
                    uint8_t f = req[i].form[5];

                    uint8_t byteA = (a < msg.data_length_code) ? msg.data[a] : 0;
                    uint8_t byteC = (c < msg.data_length_code) ? msg.data[c] : 0;

                    int32_t raw = ((int32_t)((uint16_t)byteA << b) + (byteC >> d)) >> e;
                    results[i].res = (float)(raw - f);
                    results[i].rdy = true;

                    if (logResponses) {
                        dbg("[PARSED] %s = %.2f\n", req[i].text, results[i].res);
                    }
                    break;
                }
            }
        }
    }
}

// =================== REQUEST-RESPONSE CYCLE ===================

void runPollCycle() {
    for (int i = 0; i < TOTAL_PARAMS; i++) {
        sendDiagnosticRequest(i);
        delay(DELAY_MS);
        processIncomingCAN();
    }
}

// =================== WEB PAGE ===================

const char HTML[] PROGMEM = R"=====(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset='UTF-8'>
<meta name='viewport' content='width=device-width, initial-scale=1'>
<title>Paradox | P2 Informer</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:'Inter',system-ui,-apple-system,sans-serif;background:#0a0a14;color:#eee;min-height:100vh}
.header{background:linear-gradient(135deg,#1a1a2e 0%,#0a0a14 100%);padding:20px 30px;display:flex;justify-content:space-between;align-items:center;border-bottom:1px solid rgba(109,74,255,0.2)}
.logo{color:#fff;font-size:1.5em;font-weight:700;letter-spacing:-1px}
.logo span{color:#6d4aff}
.nav-tabs{display:flex;gap:5px}
.tab-btn{background:transparent;color:#aaa;padding:12px 24px;border:none;cursor:pointer;font-size:0.95em;border-radius:8px 8px 0 0;transition:all 0.3s;font-family:inherit}
.tab-btn:hover{background:#1a1a2e;color:#fff}
.tab-btn.active{background:#6d4aff;color:#fff;font-weight:500}
.container{max-width:1400px;margin:0 auto;padding:30px}
.stats-row{display:grid;grid-template-columns:repeat(3,1fr);gap:15px;margin-bottom:25px}
.stat-card{background:linear-gradient(135deg,#111122 0%,#0d0d1a 100%);border:1px solid rgba(109,74,255,0.2);border-radius:12px;padding:20px;text-align:center}
.stat-value{font-size:2.2em;font-weight:700;color:#6d4aff;margin-bottom:5px}
.stat-label{color:#888;font-size:0.8em;text-transform:uppercase;letter-spacing:1px}
.gauge-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:18px}
.gauge-card{background:linear-gradient(135deg,#111122 0%,#0d0d1a 100%);border:1px solid rgba(109,74,255,0.2);border-radius:16px;padding:25px;position:relative;overflow:hidden;transition:all 0.3s}
.gauge-card:hover{transform:translateY(-4px);border-color:rgba(109,74,255,0.5)}
.gauge-card.hidden-gauge{display:none}
.gauge-header{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px}
.gauge-name{color:#ccc;font-size:0.85em;text-transform:uppercase;letter-spacing:1px;font-weight:500}
.gauge-status{font-size:0.8em}
.gauge-status.ok{color:#4ade80}
.gauge-status.err{color:#ef4444}
.gauge-value{font-size:2.6em;font-weight:700;color:#fff;margin:10px 0;line-height:1}
.gauge-unit{font-size:0.85em;color:#666;margin-left:4px;font-weight:400}
.gauge-bar{height:4px;background:#1a1a2e;border-radius:2px;overflow:hidden;margin-top:12px}
.gauge-fill{height:100%;background:linear-gradient(90deg,#6d4aff,#a855f7);border-radius:2px;transition:width 0.3s;width:0%}
.debug-container{background:linear-gradient(135deg,#111122 0%,#0d0d1a 100%);border:1px solid rgba(109,74,255,0.2);border-radius:16px;padding:25px}
.debug-section{margin-bottom:20px}
.debug-section h3{color:#6d4aff;font-size:1em;margin-bottom:10px;border-bottom:1px solid rgba(109,74,255,0.15);padding-bottom:8px}
.can-log{background:#0a0a14;border-radius:8px;padding:15px;font-family:'Courier New',monospace;font-size:0.78em;max-height:350px;overflow-y:auto;color:#aaa;line-height:1.6}
.can-log::-webkit-scrollbar{width:6px}
.can-log::-webkit-scrollbar-track{background:#0a0a14}
.can-log::-webkit-scrollbar-thumb{background:#6d4aff44;border-radius:3px}
.log-entry{padding:3px 0;border-bottom:1px solid #1a1a2e}
.log-entry .id{color:#6d4aff;font-weight:600}
.debug-text{background:#0a0a14;border-radius:8px;padding:15px;font-family:'Courier New',monospace;font-size:0.75em;max-height:200px;overflow-y:auto;color:#4ade80;white-space:pre-wrap;line-height:1.5}
.debug-text::-webkit-scrollbar{width:6px}
.debug-text::-webkit-scrollbar-track{background:#0a0a14}
.debug-text::-webkit-scrollbar-thumb{background:#6d4aff44;border-radius:3px}
.settings-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:20px}
.setting-card{background:linear-gradient(135deg,#111122 0%,#0d0d1a 100%);border:1px solid rgba(109,74,255,0.2);border-radius:16px;padding:25px}
.setting-card h3{color:#6d4aff;margin-bottom:15px;font-size:1.05em}
.toggle-item{display:flex;align-items:center;margin:10px 0;padding:12px 15px;background:#0a0a14;border-radius:10px;transition:all 0.2s}
.toggle-item:hover{background:#1a1a2e}
.toggle-item input{margin-right:14px;width:20px;height:20px;accent-color:#6d4aff;cursor:pointer}
.toggle-item label{flex:1;cursor:pointer;color:#ccc;font-size:0.92em}
.save-btn{background:#6d4aff;color:#fff;border:none;padding:12px 30px;border-radius:8px;font-size:1em;cursor:pointer;margin-top:15px;transition:all 0.2s;font-family:inherit}
.save-btn:hover{background:#5a3ae0}
.save-btn:active{transform:scale(0.98)}
@media(max-width:768px){.gauge-grid{grid-template-columns:1fr}.stats-row{grid-template-columns:1fr}.header{flex-direction:column;gap:15px}}
</style>
</head>
<body>
<header class="header">
<div class="logo">Paradox<span>Sec</span></div>
<nav class="nav-tabs">
<button class="tab-btn active" onclick="showTab('gauges',this)">Gauges</button>
<button class="tab-btn" onclick="showTab('debug',this)">Debug</button>
<button class="tab-btn" onclick="showTab('settings',this)">Settings</button>
</nav>
</header>

<div class="container" id="gauges-tab">
<div class="stats-row">
<div class="stat-card"><div class="stat-value" id="msg-count">0</div><div class="stat-label">CAN Messages</div></div>
<div class="stat-card"><div class="stat-value" id="active-count">0</div><div class="stat-label">Active Sensors</div></div>
<div class="stat-card"><div class="stat-value" id="hp-calc">0</div><div class="stat-label">Horsepower</div></div>
</div>
<div class="gauge-grid" id="gauges"></div>
</div>

<div class="container" id="debug-tab" style="display:none">
<div class="debug-container">
<div class="debug-section">
<h3>Raw CAN Bus Data</h3>
<div class="can-log" id="can-log"></div>
</div>
<div class="debug-section">
<h3>Debug &amp; Error Log</h3>
<div class="debug-text" id="debug-text"></div>
</div>
</div>
</div>

<div class="container" id="settings-tab" style="display:none">
<div class="settings-grid">
<div class="setting-card">
<h3>Gauge Visibility</h3>
<div id="gauge-toggles"></div>
</div>
<div class="setting-card">
<h3>Logging Options</h3>
<div class="toggle-item"><input type="checkbox" id="log-raw" checked><label for="log-raw">Log Raw CAN Frames</label></div>
<div class="toggle-item"><input type="checkbox" id="log-resp" checked><label for="log-resp">Log Response Parsing</label></div>
<div class="toggle-item"><input type="checkbox" id="log-err" checked><label for="log-err">Log Errors &amp; Requests</label></div>
<button class="save-btn" onclick="saveSettings()">Save Settings</button>
</div>
</div>
</div>

<script>
var gaugeNames=["RPM","SPEED","BOOST","COOLANT","OIL TEMP","INTAKE AIR","MISFIRES","FUEL PRESS","MAF","TORQUE"];
var gaugeUnits=["RPM","km/h","PSI","C","C","C","","bar","kg/h","Nm"];
var gaugeVis=[true,true,true,true,true,true,true,true,true,true];

function showTab(name,btn){
  document.querySelectorAll(".tab-btn").forEach(function(b){b.classList.remove("active");});
  btn.classList.add("active");
  document.getElementById("gauges-tab").style.display=name==="gauges"?"block":"none";
  document.getElementById("debug-tab").style.display=name==="debug"?"block":"none";
  document.getElementById("settings-tab").style.display=name==="settings"?"block":"none";
}

function buildGaugeCards(){
  var html="";
  for(var i=0;i<gaugeNames.length;i++){
    html+="<div class=\"gauge-card"+(gaugeVis[i]?"":" hidden-gauge")+"\" id=\"gauge-"+i+"\">";
    html+="<div class=\"gauge-header\"><span class=\"gauge-name\">"+gaugeNames[i]+"</span>";
    html+="<span class=\"gauge-status err\" id=\"status-"+i+"\">--</span></div>";
    html+="<div class=\"gauge-value\" id=\"val-"+i+"\">---<span class=\"gauge-unit\">"+gaugeUnits[i]+"</span></div>";
    html+="<div class=\"gauge-bar\"><div class=\"gauge-fill\" id=\"fill-"+i+"\"></div></div></div>";
  }
  document.getElementById("gauges").innerHTML=html;
}

function buildGaugeToggles(){
  var html="";
  for(var i=0;i<gaugeNames.length;i++){
    html+="<div class=\"toggle-item\"><input type=\"checkbox\" id=\"vis-"+i+"\" "+(gaugeVis[i]?"checked":"")+">";
    html+="<label for=\"vis-"+i+"\">Show "+gaugeNames[i]+"</label></div>";
  }
  document.getElementById("gauge-toggles").innerHTML=html;
}

function saveSettings(){
  var url="/settings?";
  for(var i=0;i<gaugeNames.length;i++){
    gaugeVis[i]=document.getElementById("vis-"+i).checked;
    url+="g"+i+"="+(gaugeVis[i]?"1":"0")+"&";
  }
  url+="lograw="+(document.getElementById("log-raw").checked?"1":"0")+"&";
  url+="logresp="+(document.getElementById("log-resp").checked?"1":"0")+"&";
  url+="logerr="+(document.getElementById("log-err").checked?"1":"0");
  fetch(url).then(function(){buildGaugeCards();});
}

function updateData(){
  fetch("/data").then(function(r){return r.json();}).then(function(d){
    document.getElementById("msg-count").textContent=d.msgs||0;
    document.getElementById("debug-text").textContent=d.debug||"";

    var lh="";
    if(d.log&&d.log.length>0){
      for(var i=0;i<d.log.length;i++){
        var e=d.log[i];
        var ds="";
        for(var j=0;j<e.dlc;j++){
          var h=e.data[j].toString(16);
          if(h.length<2)h="0"+h;
          ds+=h+" ";
        }
        var idH=e.id.toString(16).toUpperCase();
        while(idH.length<3)idH="0"+idH;
        lh+="<div class=\"log-entry\"><span class=\"id\">"+(e.extd?"EXT:":"STD:")+idH+"</span> ["+e.dlc+"] "+ds+"</div>";
      }
    }else{
      lh="<div>No CAN traffic</div>";
    }
    document.getElementById("can-log").innerHTML=lh;

    var active=0;
    var rpm=0;
    var torque=0;

    for(var i=0;i<gaugeNames.length;i++){
      var idx=gaugeIdx[i];
      var p=d.params&&d.params[idx]?d.params[idx]:null;
      if(p&&p.rdy){
        active++;
        var val=p.value;
        if(gaugeNames[i]==="BOOST"){val=val*14.504;}
        if(gaugeNames[i]==="RPM"){rpm=val;}
        if(gaugeNames[i]==="TORQUE"){torque=val;}

        var el=document.getElementById("val-"+i);
        if(el){
          el.innerHTML=val.toFixed(1)+"<span class=\"gauge-unit\">"+gaugeUnits[i]+"</span>";
        }
        var st=document.getElementById("status-"+i);
        if(st){st.textContent="OK";st.className="gauge-status ok";}
        var maxVal=100;
        if(gaugeNames[i]==="RPM")maxVal=7000;
        if(gaugeNames[i]==="SPEED")maxVal=250;
        if(gaugeNames[i]==="BOOST")maxVal=30;
        if(gaugeNames[i]==="COOLANT")maxVal=120;
        if(gaugeNames[i]==="OIL TEMP")maxVal=150;
        if(gaugeNames[i]==="INTAKE AIR")maxVal=80;
        if(gaugeNames[i]==="FUEL PRESS")maxVal=5;
        if(gaugeNames[i]==="MAF")maxVal=300;
        if(gaugeNames[i]==="TORQUE")maxVal=400;
        var pct=Math.min((val/maxVal)*100,100);
        var fill=document.getElementById("fill-"+i);
        if(fill){fill.style.width=pct+"%";}
      }
    }

    if(rpm>0&&torque>0){
      document.getElementById("hp-calc").textContent=Math.round((torque*rpm)/7121);
    }

    document.getElementById("active-count").textContent=active;
  }).catch(function(){});
}

var gaugeIdx=[0,17,2,1,24,3,8,9,13,21];

buildGaugeCards();
buildGaugeToggles();
setInterval(updateData,1000);
updateData();
</script>
</body>
</html>
)=====";

void handleRoot() {
    server.send_P(200, "text/html", HTML);
}

void handleData() {
    String json = "{";
    json += "\"msgs\":";
    json += String(msgCount);

    json += ",\"params\":[";
    for (int i = 0; i < TOTAL_PARAMS; i++) {
        if (i > 0) json += ",";
        json += "{\"name\":\"";
        json += String(req[i].text);
        json += "\",\"value\":";
        json += String(results[i].res, 2);
        json += ",\"rdy\":";
        json += (results[i].rdy ? "true" : "false");
        json += "}";
    }
    json += "]";

    json += ",\"debug\":\"";
    String esc = debugLog;
    esc.replace("\\", "/");
    esc.replace("\"", "'");
    esc.replace("\n", "\\n");
    json += esc;
    json += "\"";

    json += ",\"log\":[";
    int count = (logCount < LOG_SIZE) ? logCount : LOG_SIZE;
    for (int i = 0; i < count; i++) {
        int idx = (logHead - count + i + LOG_SIZE) % LOG_SIZE;
        if (i > 0) json += ",";
        json += "{\"id\":";
        json += String(canLog[idx].id);
        json += ",\"extd\":";
        json += (canLog[idx].extd ? "true" : "false");
        json += ",\"dlc\":";
        json += String(canLog[idx].dlc);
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

void handleSettings() {
    for (int i = 0; i < 10; i++) {
        String key = "g" + String(i);
        if (server.hasArg(key)) {
            gaugeVisible[i] = server.arg(key) == "1";
        }
    }
    if (server.hasArg("lograw")) logRawCAN = server.arg("lograw") == "1";
    if (server.hasArg("logresp")) logResponses = server.arg("logresp") == "1";
    if (server.hasArg("logerr")) logErrors = server.arg("logerr") == "1";
    dbg("[SETTINGS] Updated - raw:%d resp:%d err:%d\n", logRawCAN, logResponses, logErrors);
    server.send(200, "text/plain", "OK");
}

// =================== SETUP ===================

void setup() {
    Serial.begin(115200);
    delay(300);

    pinMode(GPIO_NUM_21, OUTPUT);
    digitalWrite(GPIO_NUM_21, HIGH);

    ledOff();

    for (int i = 0; i < TOTAL_PARAMS; i++) {
        results[i].res = 0;
        results[i].rdy = false;
    }

    dbg("========================================\n");
    dbg("Paradox P2 Informer - ESP32-C6\n");
    dbg("HighSpeedCan - 500 kbps\n");
    dbg("LowSpeedCan - 125 kbps\n");
    dbg("========================================\n");
    dbg("[INFO] %d parameters loaded\n", TOTAL_PARAMS);

    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(CAN_TX, CAN_RX, TWAI_MODE_NORMAL);
    g_config.tx_queue_len = 10;
    g_config.rx_queue_len = 50;
    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    esp_err_t err = twai_driver_install(&g_config, &t_config, &f_config);
    if (err == ESP_OK) {
        esp_err_t err2 = twai_start();
        if (err2 == ESP_OK) {
            dbg("[OK] CAN started (NORMAL 500kbps)\n");
            canStarted = true;
        } else {
            dbg("[ERROR] CAN start: %s\n", esp_err_to_name(err2));
        }
    } else {
        dbg("[ERROR] CAN install: %s\n", esp_err_to_name(err));
    }

    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    IPAddress ip = WiFi.softAPIP();
    dbg("[OK] WiFi AP: ");
    dbg(ip.toString().c_str());
    dbg("\n");

    server.on("/", handleRoot);
    server.on("/data", handleData);
    server.on("/settings", handleSettings);
    server.begin();
    dbg("[OK] Web: http://192.168.4.1\n");
    dbg("========================================\n");
    dbg("Send diagnostic requests every %dms\n", POLL_MS);
    dbg("Listening for responses...\n");
}

// =================== LOOP ===================

void loop() {
    if (!wifiConnected && WiFi.softAPgetStationNum() > 0) {
        wifiConnected = true;
        ledOn();
        dbg("[INFO] Client connected, LED ON\n");
    } else if (wifiConnected && WiFi.softAPgetStationNum() == 0) {
        wifiConnected = false;
        ledOff();
    }

    if (canStarted) {
        processIncomingCAN();
    }

    static unsigned long lastPoll = 0;
    if (canStarted && (millis() - lastPoll >= POLL_MS)) {
        lastPoll = millis();
        runPollCycle();
    }

    server.handleClient();
    delay(2);
}
