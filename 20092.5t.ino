/*8-22-2026 Added DTC Scanning: Buggy? , Fixed Params so everything reads and parses correctly my DEM Module 
is broken need to take out and fix. Fully init VIDA Program so access to all modules is set with no hassle once i find the bytes.
Next on list is to add more to settings and start working on a digital gauge for this to put near DIM as id rather have my DIM display 
default information too*/

#include <driver/twai.h>
#include <WiFi.h>
#include <WebServer.h>

// =================== PIN DEFINITIONS ===================

#define CAN_TX    GPIO_NUM_5
#define CAN_RX    GPIO_NUM_4
#define RGB_PIN   8

// =================== TIMING ===================

#define WAIT_MS        100
#define DELAY_MS       20
#define POLL_MS        1000
#define SESSION_RENEW  30000

// =================== MODULE CAN IDs ===================

#define DEM_ID   0x01204001UL
#define ECM_ID   0x01200021UL
#define TCM_ID   0x01200005UL
#define REM_ID   0x00800401UL
#define CCM_ID   0x00801001UL
#define DIA_ID   0x000FFFFEUL
#define MSK_ID   0x1FFFFFFFUL

// =================== PARAMETER TABLE (REAL FORMULAS) ===================
//
// New formula : 
//   byteA:  first data byte index
//   byteB:  second data byte index (0xFF = single-byte read)
//   mult:   multiplier applied to raw 16-bit value
//   offset: subtracted from result
//   flags:  0=standard, 1=bitwise_and(byteA, mask), 2=signed_byte(byteA)
//
// Formula (flags=0):  value = (data[byteA]*256 + data[byteB]) * mult - offset
//                     (or data[byteA] * mult - offset if byteB==0xFF)
// Formula (flags=1):  value = data[byteA] & (uint8_t)offset
// Formula (flags=2):  value = (int8_t)data[byteA]

enum FormulaFlags {
    FMT_STANDARD = 0,
    FMT_BITWISE  = 1,
    FMT_SIGNED   = 2,
};

struct request_t {
    uint32_t id;
    uint8_t cmd[8];
    uint8_t byteA;
    uint8_t byteB;
    float   mult;
    float   offset;
    uint8_t flags;
    const char* text;
};

static const request_t req[] = {
    // ECM: B5254T2 parameters
    // RPM: (byte[5]*256 + byte[6]) / 4
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x93,0x01,0x00,0x00}, 5, 6, 0.25, 0, FMT_STANDARD, "ENGINE RPM"},

    // COOLANT TEMP: byte[5] * 0.75 - 48
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xB8,0x01,0x00,0x00}, 5, 0xFF, 0.75, 48, FMT_STANDARD, "COOLANT TEMP"},

    // BOOST: (byte[5]*256 + byte[6]) / 25.6 = hPa absolute
    // Frontend converts: (hPa - 1000) * 0.014504 = PSI gauge
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xEF,0x01,0x00,0x00}, 5, 6, 1.0/25.6, 0, FMT_STANDARD, "BOOST"},

    // INT AIR TEMP: byte[5] * 0.75 - 48
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xAF,0x01,0x00,0x00}, 5, 0xFF, 0.75, 48, FMT_STANDARD, "INT AIR TEMP"},

    // AC PRESS: byte[5] * 13.54 - 176
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x01,0x01,0x00,0x00}, 5, 0xFF, 13.54, 176, FMT_STANDARD, "AC PRESS"},

    // COMPRESSOR ACT: byte[5] & 1
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x02,0x01,0x00,0x00}, 5, 0xFF, 1, 1, FMT_BITWISE, "COMPRESSOR"},

    // ATMO PRESS: byte[5] * 5
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x05,0x01,0x00,0x00}, 5, 0xFF, 5.0, 0, FMT_STANDARD, "ATMO PRESS"},

    // ENG FAN: byte[5] * 100 / 255
    {ECM_ID, {0xCD,0x7A,0xA6,0x12,0x48,0x01,0x00,0x00}, 5, 0xFF, 100.0/255.0, 0, FMT_STANDARD, "ENG FAN"},

    // MISFIRES: byte[5]*256 + byte[6]
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xAD,0x01,0x00,0x00}, 5, 6, 1.0, 0, FMT_STANDARD, "MISFIRES"},

    // FUEL PRESS: (byte[5]*256 + byte[6]) * 0.0724792480 - 69
    {ECM_ID, {0xCD,0x7A,0xA6,0x15,0x7D,0x01,0x00,0x00}, 5, 6, 0.0724792480, 69, FMT_STANDARD, "FUEL PRESS"},

    // FUEL PUMP: (byte[5]*256 + byte[6]) * 0.0015287890625
    {ECM_ID, {0xCD,0x7A,0xA6,0x15,0x83,0x01,0x00,0x00}, 5, 6, 0.0015287890625, 0, FMT_STANDARD, "FUEL PUMP"},

    // TCV: byte[5] * 191.25 / 255
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x2D,0x01,0x00,0x00}, 5, 0xFF, 191.25/255.0, 0, FMT_STANDARD, "TCV"},

    // THROTTLE: byte[5] * 100 / 255
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x4E,0x01,0x00,0x00}, 5, 0xFF, 100.0/255.0, 0, FMT_STANDARD, "THROTTLE"},

    // MAF: (byte[5]*256 + byte[6]) * 0.1
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x9A,0x01,0x00,0x00}, 5, 6, 0.1, 0, FMT_STANDARD, "MAF"},

    // CVVT IN: (byte[5]*256 + byte[6]) * 0.0390625
    {ECM_ID, {0xCD,0x7A,0xA6,0x13,0x63,0x01,0x00,0x00}, 5, 6, 0.0390625, 0, FMT_STANDARD, "CVVT IN"},

    // CVVT EX: (byte[5]*256 + byte[6]) * 0.0390625
    {ECM_ID, {0xCD,0x7A,0xA6,0x13,0x62,0x01,0x00,0x00}, 5, 6, 0.0390625, 0, FMT_STANDARD, "CVVT EX"},

    // BTDC: byte[5] * 191.25 / 255
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0x2C,0x01,0x00,0x00}, 5, 0xFF, 191.25/255.0, 0, FMT_STANDARD, "BTDC"},

    // SPEED: byte[5] * 1.25
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xF8,0x01,0x00,0x00}, 5, 0xFF, 1.25, 0, FMT_STANDARD, "SPEED"},

    // TCM: AW50/51 AWD parameters
    // ATF TEMP: byte[6]*256 + byte[7]
    {TCM_ID, {0xCC,0x6E,0xA5,0x0C,0x01,0x00,0x00,0x00}, 6, 7, 1.0, 0, FMT_STANDARD, "ATF TEMP"},

    // GEARBOX POS: byte[5] & 0x3
    {TCM_ID, {0xCC,0x6E,0xA5,0x01,0x01,0x00,0x00,0x00}, 5, 0xFF, 1, 3, FMT_BITWISE, "GEARBOX POS"},

    // GEAR RATIO: (byte[4]*256 + byte[5]) * 0.001
    {TCM_ID, {0xCC,0x6E,0xA5,0x93,0x01,0x00,0x00,0x00}, 4, 5, 0.001, 0, FMT_STANDARD, "GEAR RATIO"},

    // ENG TORQUE: byte[6]*256 + byte[7]
    {TCM_ID, {0xCC,0x6E,0xA5,0x15,0x01,0x00,0x00,0x00}, 6, 7, 1.0, 0, FMT_STANDARD, "ENG TORQ"},

    // DEM: Haldex4 parameters
    // DEM PUMP: byte[5]*256 + byte[6]
    {DEM_ID, {0xCD,0x1A,0xA6,0x00,0x05,0x01,0x00,0x00}, 5, 6, 1.0, 0, FMT_STANDARD, "DEM PUMP"},

    // OIL PRESS: byte[5] * 0.0164
    {DEM_ID, {0xCD,0x1A,0xA6,0x00,0x03,0x01,0x00,0x00}, 5, 0xFF, 0.0164, 0, FMT_STANDARD, "OIL PRESS"},

    // OIL TEMP: (signed char)byte[5]
    {DEM_ID, {0xCD,0x1A,0xA6,0x00,0x02,0x01,0x00,0x00}, 5, 0xFF, 1.0, 0, FMT_SIGNED, "OIL TEMP"},
};

const uint8_t TOTAL_PARAMS = sizeof(req) / sizeof(request_t);

// =================== DTC TABLE ===================

struct dtc_request_t {
    uint32_t id;
    uint8_t cmd[8];
    const char* name;
};

static const dtc_request_t dtc_req[] = {
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xD7,0x01,0x00,0x00}, "ECM DTC COUNT"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xD8,0x01,0x00,0x00}, "ECM DTC LIST"},
    {TCM_ID, {0xCD,0x7A,0xA5,0x0C,0xD7,0x01,0x00,0x00}, "TCM DTC COUNT"},
    {TCM_ID, {0xCD,0x7A,0xA5,0x0C,0xD8,0x01,0x00,0x00}, "TCM DTC LIST"},
    {ECM_ID, {0xCD,0x7A,0xA6,0x10,0xD9,0x01,0x00,0x00}, "CLEAR ECM DTC"},
    {TCM_ID, {0xCD,0x7A,0xA5,0x0C,0xD9,0x01,0x00,0x00}, "CLEAR TCM DTC"},
};

const uint8_t TOTAL_DTC = sizeof(dtc_req) / sizeof(dtc_request_t);
#define DTC_COUNT_ECM  0
#define DTC_COUNT_TCM  2
#define CLEAR_ECM      4
#define CLEAR_TCM      5

// =================== GAUGE CONFIG ===================

const int gaugeIdx[10] = {0, 17, 2, 1, 24, 3, 8, 9, 13, 21};
const char* gaugeNames[10] = {"RPM","SPEED","BOOST","COOLANT","OIL TEMP","INTAKE AIR","MISFIRES","FUEL PRESS","MAF","TORQUE"};
const char* gaugeUnits[10] = {"RPM","km/h","PSI","C","C","C","","bar","kg/h","Nm"};

bool gaugeVisible[10] = {true,true,true,true,true,true,true,true,true,true};
bool logRawCAN = true;
bool logResponses = true;
bool logErrors = true;

// =================== RESULT STORAGE ===================

struct result_t {
    float res;
    bool rdy;
};

result_t results[26];

uint8_t dtcResults[6];
bool dtcReady[6];

// =================== RING BUFFER DEBUG LOG ===================

#define DBG_BUF_SIZE 2048
char dbgBuf[DBG_BUF_SIZE];
int dbgHead = 0;
int dbgCount = 0;

void dbg(const char* fmt, ...) {
    char line[256];
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);

    Serial.print(line);

    for (int i = 0; i < len && i < 255; i++) {
        dbgBuf[dbgHead] = line[i];
        dbgHead = (dbgHead + 1) % DBG_BUF_SIZE;
        if (dbgCount < DBG_BUF_SIZE) dbgCount++;
    }
}

String getDebugLog() {
    String out;
    out.reserve(2048);
    int start = (dbgHead - dbgCount + DBG_BUF_SIZE) % DBG_BUF_SIZE;
    for (int i = 0; i < dbgCount; i++) {
        out += dbgBuf[(start + i) % DBG_BUF_SIZE];
    }
    return out;
}

// =================== CAN LOG ===================

struct CanLogEntry {
    uint32_t id;
    bool extd;
    uint8_t dlc;
    uint8_t data[8];
};

#define LOG_SIZE 20
CanLogEntry canLog[LOG_SIZE];
int logHead = 0;
int logCount = 0;

// =================== GLOBALS ===================

WebServer server(80);
const char* AP_SSID = "VolvoP2";
const char* AP_PASS = "volvo123";

unsigned long msgCount = 0;
bool canStarted = false;
bool wifiConnected = false;

volatile int8_t lastSentParamIdx = -1;
volatile int8_t lastSentDtcIdx = -1;
volatile bool responseReceived = false;

// =================== LED ===================

void ledOn() { neopixelWrite(RGB_PIN, 255, 255, 255); }
void ledOff() { neopixelWrite(RGB_PIN, 0, 0, 0); }

// =================== SESSION INIT ===================

void initDiagSession() {
    twai_message_t tx = {};
    tx.identifier = DIA_ID;
    tx.data_length_code = 8;
    tx.extd = true;
    tx.data[0] = 0xCD; tx.data[1] = 0x7A; tx.data[2] = 0xA6;
    tx.data[3] = 0x10; tx.data[4] = 0x01; tx.data[5] = 0x01;
    tx.data[6] = 0x00; tx.data[7] = 0x00;

    twai_message_t flush;
    while (twai_receive(&flush, pdMS_TO_TICKS(0)) == ESP_OK) {}

    if (twai_transmit(&tx, pdMS_TO_TICKS(100)) == ESP_OK) {
        dbg("[SESSION] Init sent to ECM\n");
    }

    delay(150);

    twai_message_t rx;
    int n = 0;
    while (twai_receive(&rx, pdMS_TO_TICKS(30)) == ESP_OK && n < 5) {
        dbg("[SESSION] RX 0x%08lX: %02X %02X %02X %02X %02X %02X %02X %02X\n",
            (unsigned long)rx.identifier,
            rx.data[0], rx.data[1], rx.data[2], rx.data[3],
            rx.data[4], rx.data[5], rx.data[6], rx.data[7]);
        n++;
    }
}

// =================== CAN SEND ===================

void sendDiagnosticRequest(uint8_t index) {
    twai_message_t tx = {};
    tx.identifier = DIA_ID;
    tx.data_length_code = 8;
    tx.extd = true;
    for (int i = 0; i < 8; i++) tx.data[i] = req[index].cmd[i];

    lastSentParamIdx = index;
    lastSentDtcIdx = -1;
    responseReceived = false;

    twai_message_t flush;
    while (twai_receive(&flush, pdMS_TO_TICKS(0)) == ESP_OK) {}

    if (twai_transmit(&tx, pdMS_TO_TICKS(100)) == ESP_OK) {
        if (logErrors) dbg("[REQ] %s\n", req[index].text);
    } else {
        if (logErrors) dbg("[TX ERR] %s\n", req[index].text);
        lastSentParamIdx = -1;
    }
}

void sendDtcRequest(uint8_t index) {
    twai_message_t tx = {};
    tx.identifier = DIA_ID;
    tx.data_length_code = 8;
    tx.extd = true;
    for (int i = 0; i < 8; i++) tx.data[i] = dtc_req[index].cmd[i];

    lastSentDtcIdx = index;
    lastSentParamIdx = -1;
    responseReceived = false;

    twai_message_t flush;
    while (twai_receive(&flush, pdMS_TO_TICKS(0)) == ESP_OK) {}

    if (twai_transmit(&tx, pdMS_TO_TICKS(100)) == ESP_OK) {
        if (logErrors) dbg("[DTC REQ] %s\n", dtc_req[index].name);
    } else {
        if (logErrors) dbg("[DTC TX ERR] %s\n", dtc_req[index].name);
        lastSentDtcIdx = -1;
    }
}

// =================== FORMULA PARSER ===================

float parseResponse(int i, const uint8_t* data, uint8_t dlc) {
    uint8_t byteA = req[i].byteA;
    uint8_t byteB = req[i].byteB;
    float mult = req[i].mult;
    float offset = req[i].offset;
    uint8_t flags = req[i].flags;

    // Bounds check
    if (byteA >= dlc) return 0;

    if (flags == FMT_BITWISE) {
        // data[byteA] & (uint8_t)offset
        return (float)(data[byteA] & (uint8_t)offset);
    }

    if (flags == FMT_SIGNED) {
        // (int8_t)data[byteA]
        return (float)((int8_t)data[byteA]);
    }

    // FMT_STANDARD
    uint8_t valA = data[byteA];
    uint16_t raw16;

    if (byteB != 0xFF && byteB < dlc) {
        raw16 = (uint16_t)valA * 256 + data[byteB];
    } else {
        raw16 = (uint16_t)valA;
    }

    return (float)raw16 * mult - offset;
}

// =================== CAN RECEIVE ===================

void processIncomingCAN() {
    twai_message_t msg;
    int processed = 0;

    while (processed < 8 && twai_receive(&msg, pdMS_TO_TICKS(0)) == ESP_OK) {
        processed++;
        msgCount++;

        // Log to ring buffer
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

        // Parse parameter responses
        if (msg.extd && msg.data_length_code >= 5 && lastSentParamIdx >= 0) {
            int i = lastSentParamIdx;

            if ((msg.identifier & MSK_ID) == (req[i].id & MSK_ID)) {
                // Skip echo check if first 3 bytes match our request
                bool isEcho = true;
                for (int j = 0; j < 3; j++) {
                    if (msg.data[j] != req[i].cmd[j]) { isEcho = false; break; }
                }

                if (!isEcho) {
                    // Apply real formula
                    results[i].res = parseResponse(i, msg.data, msg.data_length_code);
                    results[i].rdy = true;

                    if (logResponses) {
                        dbg("[PARSED] %s = %.1f [%02X %02X %02X %02X %02X %02X %02X %02X]\n",
                            req[i].text, results[i].res,
                            msg.data[0], msg.data[1], msg.data[2], msg.data[3],
                            msg.data[4], msg.data[5], msg.data[6], msg.data[7]);
                    }

                    responseReceived = true;
                    lastSentParamIdx = -1;
                }
            }
        }

        // Parse DTC responses
        if (msg.extd && msg.data_length_code >= 5 && lastSentDtcIdx >= 0) {
            int i = lastSentDtcIdx;

            if ((msg.identifier & MSK_ID) == (dtc_req[i].id & MSK_ID)) {
                bool isEcho = true;
                for (int j = 0; j < 3; j++) {
                    if (msg.data[j] != dtc_req[i].cmd[j]) { isEcho = false; break; }
                }

                if (!isEcho) {
                    dtcResults[i] = msg.data[4];
                    dtcReady[i] = true;

                    if (logResponses) {
                        dbg("[DTC] %s = 0x%02X [%02X %02X %02X %02X %02X %02X %02X %02X]\n",
                            dtc_req[i].name, msg.data[4],
                            msg.data[0], msg.data[1], msg.data[2], msg.data[3],
                            msg.data[4], msg.data[5], msg.data[6], msg.data[7]);
                    }

                    responseReceived = true;
                    lastSentDtcIdx = -1;
                }
            }
        }
    }
}

// =================== POLL STATE  ===================

enum PollState { POLL_IDLE, POLL_WAITING, POLL_DELAY };
PollState pollState = POLL_IDLE;
int8_t pollIdx = 0;
unsigned long pollTimer = 0;

void pollTick() {
    switch (pollState) {
        case POLL_IDLE: {
            twai_status_info_t st;
            twai_get_status_info(&st);
            if (st.state == TWAI_STATE_BUS_OFF) {
                dbg("[RECOVERY] BUS-OFF\n");
                twai_stop();
                delay(50);
                twai_start();
                return;
            }
            static unsigned long lastInit = 0;
            if (millis() - lastInit > SESSION_RENEW) {
                lastInit = millis();
                initDiagSession();
            }
            pollIdx = 0;
            pollState = POLL_WAITING;
            sendDiagnosticRequest(pollIdx);
            pollTimer = millis();
            break;
        }

        case POLL_WAITING:
            if (responseReceived) {
                results[pollIdx].rdy = true;
                pollState = POLL_DELAY;
                pollTimer = millis();
            } else if (millis() - pollTimer > WAIT_MS) {
                if (logErrors) dbg("[TIMEOUT] %s\n", req[pollIdx].text);
                results[pollIdx].rdy = false;
                pollState = POLL_DELAY;
                pollTimer = millis();
            }
            break;

        case POLL_DELAY:
            if (millis() - pollTimer >= DELAY_MS) {
                pollIdx++;
                if (pollIdx >= TOTAL_PARAMS) {
                    pollState = POLL_IDLE;
                } else {
                    sendDiagnosticRequest(pollIdx);
                    pollState = POLL_WAITING;
                    pollTimer = millis();
                }
            }
            break;
    }
}

// =================== DTC CYCLE ===================

void runDtCCycle() {
    for (int i = 0; i < 4; i++) {
        sendDtcRequest(i);
        unsigned long start = millis();
        while (millis() - start < WAIT_MS) {
            processIncomingCAN();
            if (responseReceived) break;
            server.handleClient();
            delay(2);
        }
        if (!responseReceived && logErrors) {
            dbg("[DTC TIMEOUT] %s\n", dtc_req[i].name);
        }
        delay(DELAY_MS);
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
.nav-tabs{display:flex;gap:5px;flex-wrap:wrap}
.tab-btn{background:transparent;color:#aaa;padding:12px 24px;border:none;cursor:pointer;font-size:0.9em;border-radius:8px 8px 0 0;transition:all 0.3s;font-family:inherit}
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
.can-log{background:#0a0a14;border-radius:8px;padding:15px;font-family:'Courier New',monospace;font-size:0.78em;max-height:300px;overflow-y:auto;color:#aaa;line-height:1.6}
.can-log::-webkit-scrollbar{width:6px}
.can-log::-webkit-scrollbar-thumb{background:rgba(109,74,255,0.27);border-radius:3px}
.log-entry{padding:3px 0;border-bottom:1px solid #1a1a2e}
.log-entry .id{color:#6d4aff;font-weight:600}
.debug-text{background:#0a0a14;border-radius:8px;padding:15px;font-family:'Courier New',monospace;font-size:0.72em;max-height:400px;overflow-y:auto;color:#4ade80;white-space:pre-wrap;line-height:1.5}
.debug-text::-webkit-scrollbar{width:6px}
.debug-text::-webkit-scrollbar-thumb{background:rgba(109,74,255,0.27);border-radius:3px}
.settings-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:20px}
.setting-card{background:linear-gradient(135deg,#111122 0%,#0d0d1a 100%);border:1px solid rgba(109,74,255,0.2);border-radius:16px;padding:25px}
.setting-card h3{color:#6d4aff;margin-bottom:15px;font-size:1.05em}
.toggle-item{display:flex;align-items:center;margin:10px 0;padding:12px 15px;background:#0a0a14;border-radius:10px;transition:all 0.2s}
.toggle-item:hover{background:#1a1a2e}
.toggle-item input{margin-right:14px;width:20px;height:20px;accent-color:#6d4aff;cursor:pointer}
.toggle-item label{flex:1;cursor:pointer;color:#ccc;font-size:0.92em}
.btn{background:#6d4aff;color:#fff;border:none;padding:12px 24px;border-radius:8px;font-size:0.95em;cursor:pointer;margin-top:15px;transition:all 0.2s;font-family:inherit}
.btn:hover{background:#5a3ae0}
.btn:active{transform:scale(0.98)}
.btn-danger{background:#dc2626}
.btn-danger:hover{background:#b91c1c}
.btn-secondary{background:#374151}
.btn-secondary:hover{background:#4b5563}
.dtc-table{width:100%;border-collapse:collapse;margin-top:15px}
.dtc-table th,.dtc-table td{padding:12px;border:1px solid rgba(109,74,255,0.2);text-align:left}
.dtc-table th{background:#111122;color:#6d4aff}
.dtc-table tr:nth-child(even){background:#0d0d1a}
.save-controls{display:flex;gap:10px;margin-top:15px;flex-wrap:wrap}
@media(max-width:768px){.gauge-grid{grid-template-columns:1fr}.stats-row{grid-template-columns:1fr}.header{flex-direction:column;gap:15px}}
</style>
</head>
<body>
<header class="header">
<div class="logo">Paradox<span>Sec</span></div>
<nav class="nav-tabs">
<button class="tab-btn active" onclick="showTab('gauges',this)">Gauges</button>
<button class="tab-btn" onclick="showTab('dtc',this)">DTC</button>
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
<div class="container" id="dtc-tab" style="display:none">
<div class="debug-container">
<div class="debug-section">
<h3>Diagnostic Trouble Codes</h3>
<table class="dtc-table">
<tr><th>Module</th><th>DTC Count</th><th>Status</th><th>Action</th></tr>
<tr><td>ECM</td><td id="ecm-dtc-count">--</td><td id="ecm-dtc-status">Not Scanned</td><td><button class="btn btn-danger" onclick="clearDTC('ecm')">Clear ECM</button></td></tr>
<tr><td>TCM</td><td id="tcm-dtc-count">--</td><td id="tcm-dtc-status">Not Scanned</td><td><button class="btn btn-danger" onclick="clearDTC('tcm')">Clear TCM</button></td></tr>
</table>
</div>
<div class="debug-section">
<button class="btn" onclick="scanDTC()">Scan All Modules</button>
</div>
</div>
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
<div class="save-controls">
<button class="btn btn-secondary" onclick="saveDebugLog()">Save Debug Log (.txt)</button>
<button class="btn btn-secondary" onclick="saveCanLog()">Save CAN Log (.txt)</button>
</div>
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
<button class="btn" onclick="saveSettings()">Save Settings</button>
</div>
</div>
</div>
<script>
var gaugeIdx=[0,17,2,1,25,3,8,9,13,21];
var gaugeNames=["RPM","SPEED","BOOST","COOLANT","OIL TEMP","INTAKE AIR","MISFIRES","FUEL PRESS","MAF","TORQUE"];
var gaugeUnits=["RPM","km/h","PSI","C","C","C","","bar","kg/h","Nm"];
var gaugeVis=[true,true,true,true,true,true,true,true,true,true];
function showTab(n,b){document.querySelectorAll(".tab-btn").forEach(function(x){x.classList.remove("active")});b.classList.add("active");document.getElementById("gauges-tab").style.display=n==="gauges"?"block":"none";document.getElementById("dtc-tab").style.display=n==="dtc"?"block":"none";document.getElementById("debug-tab").style.display=n==="debug"?"block":"none";document.getElementById("settings-tab").style.display=n==="settings"?"block":"none"}
function buildGaugeCards(){var h="";for(var i=0;i<gaugeNames.length;i++){h+='<div class="gauge-card'+(gaugeVis[i]?"":" hidden-gauge")+'" id="gauge-'+i+'"><div class="gauge-header"><span class="gauge-name">'+gaugeNames[i]+'</span><span class="gauge-status err" id="status-'+i+'">--</span></div><div class="gauge-value" id="val-'+i+'">---<span class="gauge-unit">'+gaugeUnits[i]+'</span></div><div class="gauge-bar"><div class="gauge-fill" id="fill-'+i+'"></div></div></div>'}document.getElementById("gauges").innerHTML=h}
function buildGaugeToggles(){var h="";for(var i=0;i<gaugeNames.length;i++){h+='<div class="toggle-item"><input type="checkbox" id="vis-'+i+'" '+(gaugeVis[i]?"checked":"")+'><label for="vis-'+i+'">Show '+gaugeNames[i]+'</label></div>'}document.getElementById("gauge-toggles").innerHTML=h}
function saveSettings(){var u="/settings?";for(var i=0;i<gaugeNames.length;i++){gaugeVis[i]=document.getElementById("vis-"+i).checked;u+="g"+i+"="+(gaugeVis[i]?"1":"0")+"&"}u+="lograw="+(document.getElementById("log-raw").checked?"1":"0")+"&logresp="+(document.getElementById("log-resp").checked?"1":"0")+"&logerr="+(document.getElementById("log-err").checked?"1":"0");fetch(u).then(function(){buildGaugeCards()})}
function saveDebugLog(){fetch("/data").then(function(r){return r.json()}).then(function(d){var b=new Blob([d.debug||""],{type:"text/plain"});var a=document.createElement("a");a.href=URL.createObjectURL(b);a.download="p2_debug_"+Date.now()+".txt";a.click()})}
function saveCanLog(){fetch("/data").then(function(r){return r.json()}).then(function(d){var t="CAN Log Export\n================\n\n";if(d.log&&d.log.length>0){for(var i=0;i<d.log.length;i++){var e=d.log[i];var s="";for(var j=0;j<e.dlc;j++){var h=e.data[j].toString(16);if(h.length<2)h="0"+h;s+=h+" "}var idH=e.id.toString(16).toUpperCase();while(idH.length<8)idH="0"+idH;t+=(e.extd?"EXT ":"STD ")+idH+" ["+e.dlc+"] "+s+"\n"}}else{t="No CAN traffic\n"}var b=new Blob([t],{type:"text/plain"});var a=document.createElement("a");a.href=URL.createObjectURL(b);a.download="p2_can_"+Date.now()+".txt";a.click()})}
function scanDTC(){fetch("/dtc?scan=1").then(function(){alert("DTC scan complete. Data will update shortly.")})}
function clearDTC(m){if(confirm("WARNING: Clear ALL "+m.toUpperCase()+" trouble codes?")){fetch("/dtc?clear="+m).then(function(){alert(m.toUpperCase()+" DTC clear sent.")})}}
function updateData(){
fetch("/data").then(function(r){return r.json()}).then(function(d){
document.getElementById("msg-count").textContent=d.msgs||0;
document.getElementById("debug-text").textContent=d.debug||"";
var lh="";
if(d.log&&d.log.length>0){for(var i=0;i<d.log.length;i++){var e=d.log[i];var s="";for(var j=0;j<e.dlc;j++){var h=e.data[j].toString(16);if(h.length<2)h="0"+h;s+=h+" "}var idH=e.id.toString(16).toUpperCase();while(idH.length<8)idH="0"+idH;lh+='<div class="log-entry"><span class="id">'+(e.extd?"EXT ":"STD ")+idH+'</span> ['+e.dlc+'] '+s+'</div>'}}else{lh="<div>No CAN traffic</div>"}
document.getElementById("can-log").innerHTML=lh;
var active=0,rpm=0,torque=0;
for(var i=0;i<gaugeNames.length;i++){
var idx=gaugeIdx[i];var p=d.params&&d.params[idx]?d.params[idx]:null;
if(p&&p.rdy){
active++;var val=p.value;
if(gaugeNames[i]==="BOOST"){
  // Value is already in hPa absolute (from formula /25.6)
  // Convert to PSI (hPa - 1000) * 0.014504
  val=(val-1000)*0.014504;
  if(val<0)val=0;
}
if(gaugeNames[i]==="RPM")rpm=val;
if(gaugeNames[i]==="TORQUE")torque=val;
var el=document.getElementById("val-"+i);
if(el)el.innerHTML=val.toFixed(1)+'<span class="gauge-unit">'+gaugeUnits[i]+'</span>';
var st=document.getElementById("status-"+i);if(st){st.textContent="OK";st.className="gauge-status ok"}
var mx=100;if(gaugeNames[i]==="RPM")mx=7000;if(gaugeNames[i]==="SPEED")mx=250;if(gaugeNames[i]==="BOOST")mx=30;if(gaugeNames[i]==="COOLANT")mx=120;if(gaugeNames[i]==="OIL TEMP")mx=150;if(gaugeNames[i]==="INTAKE AIR")mx=80;if(gaugeNames[i]==="FUEL PRESS")mx=5;if(gaugeNames[i]==="MAF")mx=300;if(gaugeNames[i]==="TORQUE")mx=400;
var pct=Math.min((val/mx)*100,100);var fl=document.getElementById("fill-"+i);if(fl)fl.style.width=pct+"%"
}else{
var st2=document.getElementById("status-"+i);if(st2){st2.textContent="--";st2.className="gauge-status err"}
}}
if(rpm>0&&torque>0)document.getElementById("hp-calc").textContent=Math.round((torque*rpm)/7121);
document.getElementById("active-count").textContent=active;
if(d.dtc){
if(d.dtc.ecmCount>=0)document.getElementById("ecm-dtc-count").textContent=d.dtc.ecmCount;
if(d.dtc.tcmCount>=0)document.getElementById("tcm-dtc-count").textContent=d.dtc.tcmCount;
document.getElementById("ecm-dtc-status").textContent=d.dtc.ecmCount>0?"Faults Present":"No Faults";
document.getElementById("tcm-dtc-status").textContent=d.dtc.tcmCount>0?"Faults Present":"No Faults";
}
}).catch(function(){})}
buildGaugeCards();buildGaugeToggles();setInterval(updateData,1500);updateData();
</script>
</body>
</html>
)=====";

// =================== HANDLERS ===================

void handleRoot() {
    server.send_P(200, "text/html", HTML);
}

void handleData() {
    String json;
    json.reserve(4096);

    json = "{\"msgs\":";
    json += String(msgCount);

    json += ",\"params\":[";
    for (int i = 0; i < TOTAL_PARAMS; i++) {
        if (i > 0) json += ",";
        json += "{\"n\":\"";
        json += req[i].text;
        json += "\",\"value\":";
        json += String(results[i].res, 1);
        json += ",\"rdy\":";
        json += results[i].rdy ? "1" : "0";
        json += "}";
    }
    json += "]";

    json += ",\"dtc\":{\"ecmCount\":";
    json += dtcReady[DTC_COUNT_ECM] ? String(dtcResults[DTC_COUNT_ECM]) : "-1";
    json += ",\"tcmCount\":";
    json += dtcReady[DTC_COUNT_TCM] ? String(dtcResults[DTC_COUNT_TCM]) : "-1";
    json += "}";

    json += ",\"debug\":\"";
    String dl = getDebugLog();
    dl = dl.substring(0, min((int)dl.length(), 1500));
    for (unsigned int i = 0; i < dl.length(); i++) {
        char c = dl.charAt(i);
        if (c == '"') json += "'";
        else if (c == '\\') json += "/";
        else if (c == '\n') json += "\\n";
        else if (c == '\r') {}
        else json += c;
    }
    json += "\"";

    json += ",\"log\":[";
    int cnt = min(logCount, 15);
    for (int i = 0; i < cnt; i++) {
        int idx = (logHead - cnt + i + LOG_SIZE) % LOG_SIZE;
        if (i > 0) json += ",";
        json += "{\"id\":";
        json += String(canLog[idx].id);
        json += ",\"extd\":";
        json += canLog[idx].extd ? "1" : "0";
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

void handleDtcCmd() {
    if (server.hasArg("scan")) {
        runDtCCycle();
        server.send(200, "text/plain", "OK");
    } else if (server.hasArg("clear")) {
        String m = server.arg("clear");
        if (m == "ecm") {
            sendDtcRequest(CLEAR_ECM);
        } else if (m == "tcm") {
            sendDtcRequest(CLEAR_TCM);
        }
        server.send(200, "text/plain", "OK");
    } else {
        server.send(400, "text/plain", "Bad Request");
    }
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
    for (int i = 0; i < TOTAL_DTC; i++) {
        dtcResults[i] = 0;
        dtcReady[i] = false;
    }

    dbg("========================================\n");
    dbg("Paradox Volvo P2 \n");
    dbg("High Speed Can : 500kbps\n");
    dbg("========================================\n");
    dbg("[INFO] %d params, %d DTC cmds\n", TOTAL_PARAMS, TOTAL_DTC);
    dbg("[INFO] Free heap: %lu\n", (unsigned long)ESP.getFreeHeap());

    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(CAN_TX, CAN_RX, TWAI_MODE_NORMAL);
    g_config.tx_queue_len = 10;
    g_config.rx_queue_len = 30;
    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    esp_err_t err = twai_driver_install(&g_config, &t_config, &f_config);
    if (err == ESP_OK) {
        err = twai_start();
        if (err == ESP_OK) {
            dbg("[OK] CAN started\n");
            canStarted = true;
            initDiagSession();
        } else {
            dbg("[ERR] CAN start: %s\n", esp_err_to_name(err));
        }
    } else {
        dbg("[ERR] CAN install: %s\n", esp_err_to_name(err));
    }

    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    IPAddress ip = WiFi.softAPIP();
    dbg("[OK] WiFi AP: %s\n", ip.toString().c_str());

    server.on("/", handleRoot);
    server.on("/data", handleData);
    server.on("/dtc", handleDtcCmd);
    server.on("/settings", handleSettings);
    server.begin();
    dbg("[OK] Web ready\n");
    dbg("========================================\n");
}

// =================== LOOP ===================

void loop() {
    if (!wifiConnected && WiFi.softAPgetStationNum() > 0) {
        wifiConnected = true;
        ledOn();
    } else if (wifiConnected && WiFi.softAPgetStationNum() == 0) {
        wifiConnected = false;
        ledOff();
    }

    if (canStarted) {
        processIncomingCAN();
    }

    static unsigned long lastPoll = 0;
    if (canStarted) {
        if (pollState == POLL_IDLE && (millis() - lastPoll >= POLL_MS)) {
            lastPoll = millis();
            pollTick();
        } else if (pollState != POLL_IDLE) {
            pollTick();
        }
    }

    server.handleClient();
    delay(1);
}
