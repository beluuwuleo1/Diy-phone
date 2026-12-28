#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <lvgl.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEHIDDevice.h>
#include <BLEUtils.h>
#include <esp_gap_bt_api.h>
#include "board_config.h"

static TFT_eSPI tft;
static SPIClass touchBus(VSPI);
static XPT2046_Touchscreen touch(CYD_TOUCH_CS, CYD_TOUCH_IRQ);
static Preferences prefs;
static WebServer webServer(80);
static bool webUiStarted = false;
static const char *SETUP_AP_SSID = "DIY-Phone-Setup";
static const char *SETUP_AP_PASS = "diyphone24";
static uint32_t remotePairPin = 0;
static uint32_t remoteSessionToken = 0;
static uint32_t remoteSessionAt = 0;
static uint8_t remotePairFailures = 0;
static uint32_t remotePairLockedUntil = 0;
static bool remoteSessionActive = false;
static uint8_t *mirrorFrame = nullptr;
static const uint16_t MIRROR_W = 160, MIRROR_H = 120;
static volatile bool remotePointerDown = false;
static volatile bool remotePointerActive = false;
static volatile uint16_t remotePointerX = 0, remotePointerY = 0;
static volatile uint32_t remotePointerAt = 0;
static volatile bool githubPollRunning = false;
static volatile int webAction = 0;
static volatile bool webRebootPending = false;
static volatile int webBrightness = -1;
static lv_disp_draw_buf_t drawBuf;
// A 12-row partial buffer leaves more internal DRAM for Wi-Fi, BLE and LVGL objects.
static lv_color_t drawPixels[SCREEN_W * 12];
static lv_obj_t *root, *body, *statusTime, *statusWifi, *statusBt;
static lv_obj_t *clockExtraLabel = nullptr;
static lv_obj_t *homeClockLabel = nullptr;
static lv_obj_t *homeDateLabel = nullptr;
static lv_obj_t *githubHomeLabel = nullptr;
static bool githubWidgetEnabled = true;
static char githubBuildLine[72] = "GITHUB · WAITING FOR WI-FI";
static char githubBuildDetail[112] = "Waiting for first GitHub refresh";
static char githubCommitLines[5][92] = {{0}};
static uint8_t githubCommitCount = 0;
static portMUX_TYPE githubMux = portMUX_INITIALIZER_UNLOCKED;
static lv_obj_t *keyboard = nullptr;
static String selectedSsid;
static char wifiSsidItems[20][33] = {{0}};
static volatile bool githubRefreshRequested = false;
static bool btEnabled = false;
static bool wifiScanPending = false;
static bool bleConnected = false;
static BLEHIDDevice *hid = nullptr;
static BLECharacteristic *keyReport = nullptr;
static BLECharacteristic *mouseReport = nullptr;
static BLECharacteristic *consumerReport = nullptr;
static uint8_t clockFace = 0;
static int manualHour = 12;
static int manualMinute = 0;
static char studyNotesBuffer[700] = {0};
static lv_obj_t *studyNotesArea = nullptr;
static uint32_t stopwatchStart = 0;
static bool stopwatchRunning = false;
static uint32_t timerSeconds = 0;
static uint32_t timerEpoch = 0;
static bool timerRunning = false;
static int mouseSensitivity = 3;
static bool companionLandscape = true;
static bool wifiYield = false;
static uint32_t timerDuration = 300;
static uint32_t accentColor = 0x3478F6;
static uint32_t wallpaperColor = 0x101827;
static bool animationsEnabled = true;
static uint8_t backlightLevel = 220;
static bool use24Hour = true;
static uint8_t homeFace = 0;
static uint8_t homeClockStyle = 0;
static uint8_t homeWidgetMode = 0;
static uint32_t homeFaceColor = 0xEAF3FF;
static bool monitorVisible = false;
static bool focusMode = false;
static bool screenUpsideDown = false;
static bool lastWifiState = false;
static bool lastBleState = false;
static char notificationItems[5][72] = {{0}};
static uint8_t notificationCount = 0;
static String aiApiKey = "";
static String aiModel = "openai/gpt-4o-mini";
static volatile bool aiBusy = false;
static volatile bool aiResultReady = false;
static char aiPromptBuffer[512] = {0};
static char aiAnswerBuffer[1200] = "Configure your OpenRouter key in the Web UI, then ask something.";
static char aiStatusBuffer[96] = "Ready";
static lv_obj_t *aiResponseLabel = nullptr;
static lv_obj_t *aiStatusLabel = nullptr;
static String weatherLocation = "Bangkok";
static double weatherLatitude = 13.7563;
static double weatherLongitude = 100.5018;

// Lotus Share: the CYD is a lightweight signaling rendezvous only.
// File bytes travel directly between browser peers over an encrypted WebRTC DataChannel.
static const uint8_t SHARE_PEER_CAPACITY = 6;
static const uint8_t SHARE_SIGNAL_CAPACITY = 8;
static const size_t SHARE_SIGNAL_DATA_CAPACITY = 4096;
struct SharePeer {
  char id[25];
  char name[32];
  uint32_t lastSeen;
  bool active;
};
struct ShareSignal {
  char from[25];
  char to[25];
  char type[12];
  char *data;
  uint32_t createdAt;
  bool used;
};
static SharePeer sharePeers[SHARE_PEER_CAPACITY] = {};
static ShareSignal shareSignals[SHARE_SIGNAL_CAPACITY] = {};

static bool shareValidId(const String &id) {
  if (id.length() < 6 || id.length() > 24) return false;
  for (size_t i = 0; i < id.length(); ++i) {
    const char c = id[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
  }
  return true;
}
static int shareFindPeer(const String &id) {
  for (uint8_t i = 0; i < SHARE_PEER_CAPACITY; ++i)
    if (sharePeers[i].active && id == sharePeers[i].id) return (int)i;
  return -1;
}
static void shareExpirePeers() {
  const uint32_t now = millis();
  for (uint8_t i = 0; i < SHARE_PEER_CAPACITY; ++i) {
    if (sharePeers[i].active && (uint32_t)(now - sharePeers[i].lastSeen) > 15000UL) {
      sharePeers[i].active = false;
      for (uint8_t j = 0; j < SHARE_SIGNAL_CAPACITY; ++j)
        if (shareSignals[j].used &&
            (!strcmp(shareSignals[j].from, sharePeers[i].id) ||
             !strcmp(shareSignals[j].to, sharePeers[i].id))) { free(shareSignals[j].data); shareSignals[j].data = nullptr; shareSignals[j].used = false; }
    }
  }
}


static const uint16_t BLACK = 0x0000;
static const uint16_t WHITE = 0xFFFF;
static const uint16_t DIM = 0x7BEF;
static const uint16_t GREEN = 0x07E0;
static const uint16_t BLUE = 0x051F;
static const uint16_t RED = 0xF800;

struct LabDevice { const char *name; const char *ip; const char *mac; bool blocked; };
// Replace these examples with devices you own and an HTTP endpoint on your router.
static LabDevice labDevices[] = {
  {"Lab device 1", "192.168.1.50", "AA:BB:CC:DD:EE:01", false},
  {"Lab device 2", "192.168.1.51", "AA:BB:CC:DD:EE:02", false}
};
// Router endpoint contract: POST to URL with {ip}, {mac}, and {action} placeholders.
// Configure ROUTER_CONTROL_URL and optional bearer token for your own router API.
static const char *ROUTER_CONTROL_URL = "";
static const char *ROUTER_BEARER_TOKEN = "";

static void showHome();
static void showSpeedTest();
static void showGithubLive();
static void githubPollTask(void *);
static void startWebUi();
static void handleWebActions();
static void showWifi();
static void showBluetooth();
static void showClock();
static void showManualTime();
static void showNetworkPause();
static void showCompanion();
static void showYTMusicRemote();
static void showControlCenter();
static void showSystemMonitor();
static void showSettings();
static void showWebUiInfo();
static void styleMinimalPage();
static void styleMinimalButton(lv_obj_t *b);
static void showMoreSettings();
static void showPomodoro();
static void showStudyNotes();
static void showCalculator();
static void showWeather();
static void showFacePicker();
static void showAppLauncher();
static void homeGestureEvent(lv_event_t *e);
static void showWidgetCustomizer(uint8_t widget);
static void showNotifications();
static void showAIApp();
static void showRemoteControlCode();
static void aiRequestTask(void *parameter);
static void pushNotification(const char *message);
static void setStatus();
static void saveAllSettings();
static void setBlackStyle(lv_obj_t *obj);

static void flushDisplay(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *colorMap) {
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  tft.startWrite();
  tft.setAddrWindow(area->x1, area->y1, w, h);
  tft.pushColors((uint16_t *)&colorMap->full, w * h, true);
  tft.endWrite();
  if (mirrorFrame) {
    for (uint32_t yy = 0; yy < h; ++yy) {
      const int sy = area->y1 + (int)yy;
      if ((sy & 1) || sy < 0 || sy >= SCREEN_H) continue;
      for (uint32_t xx = 0; xx < w; ++xx) {
        const int sx = area->x1 + (int)xx;
        if ((sx & 1) || sx < 0 || sx >= SCREEN_W) continue;
        const uint16_t px = colorMap[yy * w + xx].full;
        const uint8_t r = (px >> 11) & 0x1F, g = (px >> 5) & 0x3F, b = px & 0x1F;
        mirrorFrame[(sy / 2) * MIRROR_W + (sx / 2)] = (uint8_t)(((r >> 2) << 5) | ((g >> 3) << 2) | (b >> 3));
      }
    }
  }
  lv_disp_flush_ready(disp);
}

static void readTouch(lv_indev_drv_t *, lv_indev_data_t *data) {
  if (remotePointerActive && (uint32_t)(millis() - remotePointerAt) < 1500UL) {
    if (remotePointerDown) { data->state = LV_INDEV_STATE_PR; data->point.x = remotePointerX; data->point.y = remotePointerY; }
    else { data->state = LV_INDEV_STATE_REL; }
    return;
  }
  remotePointerActive = false;
  if (!touch.touched()) { data->state = LV_INDEV_STATE_REL; return; }
  TS_Point p = touch.getPoint();
  data->state = LV_INDEV_STATE_PR;
  data->point.x = constrain(map(p.x, 250, 3850, 0, SCREEN_W - 1), 0, SCREEN_W - 1);
  data->point.y = constrain(map(p.y, 250, 3850, 0, SCREEN_H - 1), 0, SCREEN_H - 1);
}

static lv_obj_t *makeLabel(lv_obj_t *parent, const char *txt, int size = 14, uint32_t color = WHITE) {
  lv_obj_t *l = lv_label_create(parent);
  lv_label_set_text(l, txt);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_obj_set_style_text_font(l, size >= 28 ? &lv_font_montserrat_28 : size >= 20 ? &lv_font_montserrat_20 : size >= 16 ? &lv_font_montserrat_16 : &lv_font_montserrat_14, 0);
  return l;
}

static lv_obj_t *makeButton(lv_obj_t *parent, const char *txt, lv_event_cb_t cb, void *user = nullptr, int width = 135, int height = 38) {
  lv_obj_t *b = lv_btn_create(parent);
  lv_obj_set_size(b, width, height);
  lv_obj_set_style_bg_color(b, lv_color_hex(accentColor == 0 ? 0x202B3D : accentColor), LV_STATE_DEFAULT);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x30435F), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(0x34435A), 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_radius(b, 10, 0);
  lv_obj_set_style_text_color(b, lv_color_hex(0xF3F6FC), 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  lv_obj_t *l = lv_label_create(b);
  lv_label_set_text(l, txt);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(l);
  return b;
}

static const char WEB_UI[] PROGMEM = R"DIYHTML(
<!doctype html><html><head><meta name="viewport" content="width=device-width,initial-scale=1"><title>DIY Phone</title><style>
:root{--accent:#3478f6}*{box-sizing:border-box}body{margin:0;background:#0b1220;color:#eaf1ff;font:14px system-ui}header{background:linear-gradient(110deg,#172e50,#245b99);padding:18px;position:sticky;top:0}main{padding:14px;max-width:980px;margin:auto}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(230px,1fr));gap:12px}.card{background:#141f30;border:1px solid #263750;border-radius:14px;padding:15px}.big{font-size:24px;font-weight:700}.muted{color:#9aabc2;font-size:12px}button{border:0;background:var(--accent);color:white;border-radius:9px;padding:10px 12px;margin:4px;cursor:pointer}input,select{width:100%;padding:9px;margin:5px 0;border-radius:8px;border:1px solid #40536c;background:#0b1524;color:#eaf1ff}.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}.row button{flex:1}.pill{display:inline-block;padding:5px 8px;background:#20334b;border-radius:20px;font-size:11px}pre{white-space:pre-wrap;overflow-wrap:anywhere;color:#c9d8eb;font-size:12px}.danger{background:#a83c48}.wide{width:100%}

.share-card{grid-column:1/-1}.share-head{display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap}.share-logo{font-size:20px;font-weight:800;letter-spacing:.2px}.share-tabs{display:flex;gap:8px;flex-wrap:wrap;margin:12px 0}.share-tabs button{flex:1;min-width:100px}.share-panel{background:#0d1726;border:1px solid #2b405c;border-radius:12px;padding:12px;margin-top:10px}.share-peer{display:flex;align-items:center;gap:10px;justify-content:space-between;border-bottom:1px solid #263750;padding:10px 0}.share-peer:last-child{border:0}.share-progress{height:9px;background:#263750;border-radius:99px;overflow:hidden;margin:10px 0}.share-progress>div{height:100%;width:0;background:#59d98b;transition:width .15s}.share-small{font-size:12px;color:#9aabc2;line-height:1.5}.share-state{padding:10px;border-radius:9px;background:#0b1524;border:1px solid #30435c;margin:8px 0;color:#c9d8eb}.share-file{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
</style></head><body><header><b>▣ DIY PHONE · REMOTE DASHBOARD</b><span style="float:right" id="wifi">Connecting…</span></header><nav class="row" style="max-width:980px;margin:8px auto;padding:0 14px"><button onclick="document.getElementById('deviceTop').scrollIntoView({behavior:'smooth'})">Dashboard</button><button onclick="document.getElementById('lotusShare').scrollIntoView({behavior:'smooth'})">Lotus Share</button><button onclick="document.getElementById('screenRemote').scrollIntoView({behavior:'smooth'})">Screen Mirror</button><button onclick="document.getElementById('backupTab').scrollIntoView({behavior:'smooth'})">Backup</button></nav><main>
<section class="card" id="screenRemote"><h3>📺 Screen Mirror & Control</h3><p class="muted">Live CYD screen preview with touch/mouse control. Connect directly to the CYD over your local Wi-Fi.</p><div class="row"><input id="remotePin" inputmode="numeric" maxlength="6" placeholder="6-digit code shown on CYD"><button onclick="remotePair()">Pair device</button></div><div class="muted" id="remoteStatus">Open Apps → Remote Control on the CYD to view its pairing code.</div><div style="margin-top:10px;background:#05080e;border:1px solid #30435c;border-radius:12px;overflow:hidden"><canvas id="remoteCanvas" width="160" height="120" style="width:100%;display:block;aspect-ratio:4/3;touch-action:none;image-rendering:pixelated"></canvas></div><div class="row"><button onclick="remoteDisconnect()" class="danger">Disconnect remote session</button><span class="pill" id="remoteFps">Not connected</span></div><p class="muted">The stream is 160×120 RGB332 to conserve ESP32 bandwidth and RAM. The browser scales it up. No internet relay is involved.</p></section>
<section class="card" id="backupTab"><h3>🗄️ Backup & Restore</h3><p class="muted">Export your DIY Phone settings to a JSON file, or import a backup to restore them. Wi-Fi passwords and AI API keys are not included.</p><div class="row"><button onclick="exportBackup()">Export backup</button><button onclick="document.getElementById('backupFile').click()">Choose backup file</button></div><input id="backupFile" type="file" accept=".json,application/json" style="display:none" onchange="importBackupFile(this)"><div class="muted" id="backupStatus">No backup selected.</div></section>
<div class="card" id="deviceTop"><b>Device dashboard</b><div class="muted">Local network control · <span id="url">http://…</span> · Port 80</div><div class="row"><span class="pill" id="bt">Bluetooth: —</span><span class="pill" id="weather">Weather: —</span></div></div><br>
<div class="grid">
<section class="card"><h3>Device status</h3><div class="big" id="heap">—</div><div class="muted">Free heap</div><p>Wi-Fi: <b id="ssid">—</b> · <b id="rssi">—</b></p><p>IP: <b id="ip">—</b></p><p>Uptime: <b id="uptime">—</b></p><p>Bluetooth: <b id="btDetail">—</b></p></section>
<section class="card"><h3>Quick controls</h3><div class="row"><button onclick="ctl('home')">Home</button><button onclick="ctl('wifi')">Wi-Fi</button><button onclick="ctl('bluetooth')">Bluetooth</button></div><div class="row"><button onclick="ctl('clock')">Clock</button><button onclick="ctl('companion')">Companion</button><button onclick="ctl('weather')">Weather</button></div><div class="row"><button onclick="ctl('monitor')">System monitor</button><button onclick="ctl('flipper')">Flipper Mode</button></div></section>
<section class="card"><h3>Display & appearance</h3><label>Brightness</label><input id="bright" type="range" min="20" max="255" value="220" oninput="ctl('brightness',this.value)"><label>Accent color</label><input id="accent" type="color" value="#3478f6"><label>Wallpaper color</label><input id="wallpaper" type="color" value="#101827"><button onclick="saveAppearance()">Apply appearance</button><p class="muted">Changes are stored in device preferences.</p></section>
<section class="card"><h3>Home widgets</h3><label>Home widget content</label><select id="widgetMode"><option value="0">Weather</option><option value="1">System status</option><option value="2">Date & calendar</option></select><label>GitHub widget</label><select id="ghWidget"><option value="1">Show</option><option value="0">Hide</option></select><button onclick="saveWidgets()">Save widgets</button></section>
<section class="card"><h3>Weather location</h3><input id="city" placeholder="City or town"><button onclick="saveCity()">Search & save location</button><div class="muted" id="cityMsg">Current location is shown above.</div></section>
<section class="card"><h3>📶 Wi-Fi setup</h3><p class="muted">Connect your phone to <b>DIY-Phone-Setup</b> (password: <b>diyphone24</b>), then open <b>http://192.168.4.1</b>. This private setup hotspot stays on while the CYD joins your home network.</p><button onclick="scanWifi()">Scan nearby networks</button><div id="wifiResults" class="muted">Press scan to find networks, then select one to connect.</div><label>Network name (SSID)</label><input id="wifiSsid" maxlength="32" placeholder="Choose a network above or type its name"><label>Wi-Fi password</label><input id="wifiPassword" type="password" maxlength="63" placeholder="Password for selected network"><button class="wide" onclick="joinWifi()">Connect CYD to Wi-Fi</button><div id="wifiSetupStatus" class="muted">Setup hotspot: http://192.168.4.1</div></section>
<section class="card"><h3>AI Assistant · OpenRouter</h3><label>OpenRouter API key</label><input id="aiKey" type="password" placeholder="sk-or-v1-…" autocomplete="new-password"><div class="muted" id="aiKeyState">Checking configuration…</div><label>Model ID</label><input id="aiModel" value="openai/gpt-4o-mini" placeholder="provider/model"><div class="row"><button onclick="saveAI()">Save AI settings</button><button class="danger" onclick="clearAI()">Forget key</button></div><p class="muted">The key is stored in CYD Preferences and is never sent back to this page. API usage may cost money; use an account with a spending limit. This Web UI has no login and uses local HTTP, so only configure a key on a trusted private network.</p></section>
<section class="card"><h3>GitHub LIVE</h3><div id="ghStatus" class="big">Loading…</div><div id="ghDetail" class="muted"></div><pre id="commits">Fetching recent commits…</pre><button onclick="loadGithub()">Refresh GitHub</button></section>
<section class="card"><h3>Saved settings viewer</h3><button onclick="loadSaved()">View saved settings</button><pre id="saved">Not loaded.</pre></section>
<section class="card"><h3>Internet speed test</h3><p>Ping <b id="ping">—</b> · Download <b id="down">—</b> · Upload <b id="up">—</b></p><button onclick="speed()">Run test</button><p class="muted" id="msg">Runs from the browser using Cloudflare endpoints.</p></section>
<section class="card"><h3>Device maintenance</h3><button class="danger wide" onclick="reboot()">Restart CYD</button><p class="muted">The device will disconnect briefly and restart. This board has no software power-off mode.</p></section>
</div>
<section class="card share-card" id="lotusShare">
 <div class="share-head"><div><div class="share-logo">🌸 Lotus Share</div><div class="muted">Private, direct device-to-device file sharing</div></div><span class="pill" id="shareState">Starting…</span></div>
 <div class="share-tabs"><button type="button" onclick="shareRefreshPeers()">Refresh devices</button><button type="button" class="danger" onclick="shareDisconnect()">Disconnect</button></div>
 <div class="share-panel">
  <label>Your device name</label><div class="row"><input id="shareName" maxlength="31" placeholder="My device"><button type="button" onclick="shareRegister()">Set name</button></div>
  <div class="share-small">Devices using Lotus Share on the same Wi-Fi network appear below. The CYD only coordinates pairing; file contents never pass through it.</div>
  <div id="shareCapability" class="share-state">Checking browser peer-to-peer support…</div>
 </div>
 <div class="share-panel"><b>Nearby devices</b><div id="sharePeers" class="share-small">Looking for other devices…</div></div>
 <div class="share-panel" id="shareTransferPanel">
  <b id="sharePeerTitle">No peer connected</b>
  <div class="share-small" id="shareTransferHint">Connect to a device to send files directly.</div>
  <div class="share-file"><input id="shareFiles" type="file" multiple style="max-width:100%"><button type="button" id="shareSendButton" onclick="shareSendFiles()" disabled>Send selected files</button></div>
  <div class="share-progress"><div id="shareProgressBar"></div></div>
  <div class="share-small" id="shareProgressText">Waiting for a transfer.</div>
 </div>
 <div class="share-panel" id="shareIncomingPanel" hidden>
  <b>Incoming file</b><div id="shareIncomingInfo" class="share-small"></div>
  <div class="row"><button type="button" onclick="shareAcceptIncoming()">Accept</button><button type="button" class="danger" onclick="shareRejectIncoming()">Reject</button></div>
 </div>
 <div class="share-small" style="margin-top:10px">Transfers use encrypted WebRTC DataChannels. The signaling queue contains only short pairing messages. Direct connections require compatible browsers and network settings; no cloud file relay is used.</div>
</section>

<p class="muted">Security note: this dashboard currently has no login. Use only on a trusted private Wi-Fi network; anyone on that network may control the device.</p>
</main><script>
const $=id=>document.getElementById(id);

let remoteToken='',remoteFrameTimer=0,remoteBusy=false,remoteFrames=0,remoteLastFps=performance.now();
function remoteStatus(s){$('remoteStatus').textContent=s}
async function remotePair(){try{const pin=$('remotePin').value.trim();const d=await api('/api/remote/pair',{method:'POST',body:new URLSearchParams({pin})});remoteToken=d.token;remoteStatus('Paired. Loading live screen…');remoteFrameTimer=setInterval(remoteFetchFrame,220);remoteFetchFrame()}catch(e){remoteStatus('Pair failed: '+e.message)}}
async function remoteFetchFrame(){if(!remoteToken||remoteBusy)return;remoteBusy=true;try{const r=await fetch('/api/remote/frame?token='+encodeURIComponent(remoteToken),{cache:'no-store'});if(!r.ok)throw Error('HTTP '+r.status);const bytes=new Uint8Array(await r.arrayBuffer());if(bytes.length!==160*120)throw Error('Invalid frame size');const ctx=$('remoteCanvas').getContext('2d');const img=ctx.createImageData(160,120);for(let i=0,j=0;i<bytes.length;i++,j+=4){const p=bytes[i];img.data[j]=((p>>5)&7)*255/7;img.data[j+1]=((p>>2)&7)*255/7;img.data[j+2]=(p&3)*255/3;img.data[j+3]=255}ctx.putImageData(img,0,0);remoteFrames++;const now=performance.now();if(now-remoteLastFps>=1000){$('remoteFps').textContent=remoteFrames+' frames/s';remoteFrames=0;remoteLastFps=now}}catch(e){remoteStatus('Mirror paused: '+e.message)}finally{remoteBusy=false}}
async function remoteInput(e,down){if(!remoteToken)return;const r=$('remoteCanvas').getBoundingClientRect();const x=Math.max(0,Math.min(319,Math.round((e.clientX-r.left)/r.width*320)));const y=Math.max(0,Math.min(239,Math.round((e.clientY-r.top)/r.height*240)));try{await fetch('/api/remote/input',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({token:remoteToken,x,y,down:down?'1':'0'})})}catch(e){}}
const remoteCanvas=$('remoteCanvas');remoteCanvas.addEventListener('pointerdown',e=>{e.preventDefault();remoteCanvas.setPointerCapture(e.pointerId);remoteInput(e,true)});remoteCanvas.addEventListener('pointermove',e=>{if(e.buttons)remoteInput(e,true)});remoteCanvas.addEventListener('pointerup',e=>remoteInput(e,false));remoteCanvas.addEventListener('pointercancel',e=>remoteInput(e,false));
async function remoteDisconnect(){if(remoteFrameTimer)clearInterval(remoteFrameTimer);remoteFrameTimer=0;const old=remoteToken;remoteToken='';if(old){try{await fetch('/api/remote/disconnect',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({token:old})})}catch(e){}}$('remoteFps').textContent='Not connected';remoteStatus('Remote session disconnected.')}
window.addEventListener('beforeunload',()=>{if(remoteToken)navigator.sendBeacon('/api/remote/disconnect',new URLSearchParams({token:remoteToken}))});

async function api(path,opts){let r=await fetch(path,opts||{});if(!r.ok)throw Error('HTTP '+r.status);return r.json()}
async function ctl(action,value=''){try{await api('/api/control',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'action='+encodeURIComponent(action)+'&value='+encodeURIComponent(value)})}catch(e){alert('Command failed: '+e)}}
async function refresh(){try{let d=await api('/api/status');$('url').textContent='http://'+d.ip+':80';$('ip').textContent=d.ip;$('heap').textContent=d.heap+' KB';$('rssi').textContent=d.rssi+' dBm';$('ssid').textContent=d.ssid||'Offline';$('uptime').textContent=d.uptime;$('wifi').textContent=d.wifi?'Wi-Fi connected':'Wi-Fi offline';$('bt').textContent='Bluetooth: '+(d.bt?'ON':'OFF');$('btDetail').textContent=d.bt?(d.bleConnected?'Phone connected':'Enabled · not connected'):'Off';$('weather').textContent='Weather: '+d.city;$('bright').value=d.brightness;$('accent').value='#'+d.accent.toString(16).padStart(6,'0');$('wallpaper').value='#'+d.wallpaper.toString(16).padStart(6,'0');$('widgetMode').value=d.widgetMode;$('ghWidget').value=d.ghWidget?'1':'0';$('city').placeholder=d.city}catch(e){$('wifi').textContent='Offline'}}
async function saveAppearance(){let body=new URLSearchParams({accent:$('accent').value.slice(1),wallpaper:$('wallpaper').value.slice(1)});await api('/api/settings',{method:'POST',body});alert('Appearance saved')}
async function saveWidgets(){let body=new URLSearchParams({widgetMode:$('widgetMode').value,ghWidget:$('ghWidget').value});await api('/api/settings',{method:'POST',body});alert('Widgets saved')}
async function saveCity(){let body=new URLSearchParams({city:$('city').value});$('cityMsg').textContent='Searching…';try{let d=await api('/api/weather',{method:'POST',body});$('cityMsg').textContent=d.message;refresh()}catch(e){$('cityMsg').textContent='Could not find that location.'}}
async function scanWifi(){let el=$('wifiResults');el.textContent='Scanning…';try{await api('/api/wifi/scan',{method:'POST'});let d;for(let i=0;i<18;i++){await new Promise(r=>setTimeout(r,700));d=await api('/api/wifi/results');if(d.done)break}if(!d||!d.networks.length){el.textContent='No networks found. Try again closer to your router.';return}el.innerHTML='';d.networks.forEach(n=>{let b=document.createElement('button');b.className='wide';b.style.textAlign='left';b.textContent=(n.ssid||'(hidden network)')+' · '+n.rssi+' dBm · '+(n.secure?'secured':'open');b.onclick=()=>{$('wifiSsid').value=n.ssid||'';$('wifiSetupStatus').textContent='Selected '+(n.ssid||'hidden network')+'. Enter its password and connect.'};el.appendChild(b)})}catch(e){el.textContent='Could not scan: '+e.message}}\nasync function joinWifi(){const ssid=$('wifiSsid').value.trim(),password=$('wifiPassword').value;if(!ssid){$('wifiSetupStatus').textContent='Choose or enter a network name first.';return}const status=$('wifiSetupStatus');status.textContent='Connecting…';try{const d=await api('/api/wifi/connect',{method:'POST',body:new URLSearchParams({ssid,password})});status.textContent=d.message+' Keep the setup hotspot connected while the CYD joins.';$('wifiPassword').value=''}catch(e){status.textContent='Could not start connection: '+e.message}}
function esc(s){return String(s).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]))}
async function loadAI(){try{let d=await api("/api/ai/config");$("aiModel").value=d.model||"openai/gpt-4o-mini";$("aiKeyState").textContent=d.enabled?"OpenRouter key saved · hidden":"No API key saved"}catch(e){$("aiKeyState").textContent="AI settings unavailable"}}
async function saveAI(){let body=new URLSearchParams({apiKey:$("aiKey").value,model:$("aiModel").value});try{let d=await api("/api/ai/config",{method:"POST",body});$("aiKey").value="";$("aiKeyState").textContent=d.enabled?"Saved · key hidden":"Model saved · API key not configured";}catch(e){alert("Could not save AI settings: "+e)}}
async function clearAI(){if(!confirm("Forget the saved OpenRouter API key on this CYD?"))return;try{await api("/api/ai/config",{method:"POST",body:new URLSearchParams({clear:"1"})});$("aiKey").value="";loadAI()}catch(e){alert("Could not clear key: "+e)}}
async function loadGithub(){try{let d=await api('/api/github');$('ghStatus').textContent=d.status;$('ghDetail').textContent=d.detail;$('commits').textContent=d.commits.join('\n')||'No recent commits cached'}catch(e){$('ghStatus').textContent='Unavailable'}}
async function loadSaved(){try{$('saved').textContent=JSON.stringify(await api('/api/saved'),null,2)}catch(e){$('saved').textContent='Could not read saved settings'}}
async function exportBackup(){const status=$('backupStatus');status.textContent='Preparing backup…';try{const data=await api('/api/backup');const blob=new Blob([JSON.stringify(data,null,2)],{type:'application/json'});const url=URL.createObjectURL(blob);const a=document.createElement('a');a.href=url;a.download='diy-phone-backup-'+new Date().toISOString().slice(0,10)+'.json';document.body.appendChild(a);a.click();a.remove();URL.revokeObjectURL(url);status.textContent='Backup exported successfully.'}catch(e){status.textContent='Export failed: '+e}}
async function importBackupFile(input){const status=$('backupStatus');const file=input.files&&input.files[0];if(!file)return;try{const backup=JSON.parse(await file.text());if(backup.format!=='diy-phone-backup'||backup.version!==1||!backup.settings)throw Error('Unsupported backup format');if(!confirm('Import these settings? Current saved settings will be replaced, then the device will restart.'))return;status.textContent='Importing settings…';await api('/api/backup',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(backup)});status.textContent='Imported. The device is restarting; reconnect in a moment.'}catch(e){status.textContent='Import failed: '+e}finally{input.value=''}}
async function reboot(){if(!confirm('Restart the DIY Phone now?'))return;await ctl('reboot');$('msg').textContent='Restart requested. Reconnect after the device boots.'}
async function speed(){ $('msg').textContent='Testing…';try{let t=performance.now();await fetch('https://speed.cloudflare.com/__down?bytes=0',{cache:'no-store'});$('ping').textContent=Math.round(performance.now()-t)+' ms';let n=3000000;t=performance.now();let r=await fetch('https://speed.cloudflare.com/__down?bytes='+n,{cache:'no-store'});let b=await r.blob();$('down').textContent=(b.size*8/((performance.now()-t)/1000)/1e6).toFixed(1)+' Mbps';let u=new Blob([new Uint8Array(300000)]);t=performance.now();await fetch('https://speed.cloudflare.com/__up',{method:'POST',body:u});$('up').textContent=(u.size*8/((performance.now()-t)/1000)/1e6).toFixed(1)+' Mbps';$('msg').textContent='Test complete'}catch(e){$('msg').textContent='Speed test endpoint unavailable'}}

const share = {id:null,name:'Lotus device',pc:null,dc:null,remote:null,pollBusy:false,pendingAccept:null,incoming:null,parts:[],writer:null,writeChain:Promise.resolve(),received:0,sendBusy:false};
function shareRandomId(){const a=new Uint8Array(12);if(window.crypto&&crypto.getRandomValues)crypto.getRandomValues(a);else for(let i=0;i<a.length;i++)a[i]=Math.floor(Math.random()*256);return Array.from(a).map(x=>x.toString(16).padStart(2,'0')).join('')}
function shareFmt(n){if(n<1024)return n+' B';const u=['KB','MB','GB','TB'];let i=-1;do{n/=1024;i++}while(n>=1024&&i<u.length-1);return n.toFixed(1)+' '+u[i]}
function shareState(s){$('shareState').textContent=s}
function shareStatus(s){$('shareCapability').textContent=s}
async function shareApi(path,body){const opts=body?{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams(body)}:{};const r=await fetch(path,opts);if(!r.ok)throw Error('HTTP '+r.status);return r.json()}
async function shareRegister(){try{if(!window.RTCPeerConnection){shareStatus('This browser does not expose WebRTC here. Open Lotus Share in a browser context that supports secure WebRTC.');return}share.name=($('shareName').value||'Lotus device').trim().slice(0,31)||'Lotus device';if(!share.id)share.id=localStorage.getItem('lotusShareId')||shareRandomId();localStorage.setItem('lotusShareId',share.id);await shareApi('/api/share/join',{id:share.id,name:share.name});shareState('Discoverable');shareStatus('Ready. File data will travel directly between peers; this CYD only relays pairing details.');await shareRefreshPeers()}catch(e){shareState('Offline');shareStatus('Could not register: '+e.message)}}
async function shareRefreshPeers(){try{if(!share.id)await shareRegister();const d=await shareApi('/api/share/peers');const box=$('sharePeers');box.textContent='';const peers=(d.peers||[]).filter(p=>p.id!==share.id);if(!peers.length){box.textContent='No other Lotus Share devices found yet. Open this page on another device using the same Wi-Fi.';return}peers.forEach(p=>{const row=document.createElement('div');row.className='share-peer';const label=document.createElement('span');label.textContent=p.name+' · nearby';const btn=document.createElement('button');btn.textContent='Connect';btn.disabled=!!share.pc;btn.onclick=()=>shareConnect(p);row.append(label,btn);box.appendChild(row)})}catch(e){$('sharePeers').textContent='Discovery unavailable: '+e.message}}
async function shareSignal(to,type,data){await shareApi('/api/share/signal',{from:share.id,to:to,type:type,data:data})}
function shareWaitIce(pc){return new Promise(resolve=>{if(pc.iceGatheringState==='complete')return resolve();let done=false;const finish=()=>{if(done)return;done=true;pc.removeEventListener('icegatheringstatechange',check);resolve()};const check=()=>{if(pc.iceGatheringState==='complete')finish()};pc.addEventListener('icegatheringstatechange',check);setTimeout(finish,9000)})}
function shareMakePeer(isOfferer){const pc=new RTCPeerConnection({iceServers:[{urls:'stun:stun.l.google.com:19302'}]});share.pc=pc;pc.onconnectionstatechange=()=>{shareState(pc.connectionState);if(pc.connectionState==='failed'||pc.connectionState==='closed'||pc.connectionState==='disconnected')$('shareTransferHint').textContent='Connection '+pc.connectionState+'. Reconnect if needed.'};pc.ondatachannel=e=>shareAttachChannel(e.channel);if(isOfferer){const dc=pc.createDataChannel('lotus-share',{ordered:true});shareAttachChannel(dc)}return pc}
function shareAttachChannel(dc){share.dc=dc;dc.binaryType='arraybuffer';dc.bufferedAmountLowThreshold=262144;dc.onopen=()=>{$('sharePeerTitle').textContent='Connected to '+(share.remote?share.remote.name:'peer');$('shareTransferHint').textContent='Direct encrypted peer connection ready.';$('shareSendButton').disabled=false;shareState('P2P connected')};dc.onclose=()=>{$('shareSendButton').disabled=true;shareState('Disconnected')};dc.onerror=()=>shareState('Transfer channel error');dc.onmessage=e=>shareMessage(e.data)}
async function shareConnect(peer){if(share.pc){shareStatus('Disconnect the current peer before connecting to another.');return}try{share.remote=peer;const pc=shareMakePeer(true);const offer=await pc.createOffer();await pc.setLocalDescription(offer);shareState('Pairing…');await shareWaitIce(pc);await shareSignal(peer.id,'offer',JSON.stringify(pc.localDescription));$('sharePeerTitle').textContent='Connecting to '+peer.name;$('shareTransferHint').textContent='Waiting for the other device to answer…'}catch(e){shareStatus('Could not start peer connection: '+e.message);shareDisconnect()}}
async function shareHandleSignal(m){try{if(m.type==='offer'){if(share.pc)return;const d=await shareApi('/api/share/peers');const p=(d.peers||[]).find(x=>x.id===m.from);share.remote=p||{id:m.from,name:'Lotus peer'};const pc=shareMakePeer(false);await pc.setRemoteDescription(JSON.parse(m.data));const answer=await pc.createAnswer();await pc.setLocalDescription(answer);await shareWaitIce(pc);await shareSignal(m.from,'answer',JSON.stringify(pc.localDescription));shareState('Answer sent…')}else if(m.type==='answer'&&share.pc&&share.remote&&m.from===share.remote.id){await share.pc.setRemoteDescription(JSON.parse(m.data));shareState('Connecting…')}}catch(e){shareStatus('Pairing error: '+e.message);shareDisconnect()}}
async function sharePoll(){if(!share.id||share.pollBusy)return;share.pollBusy=true;try{await shareApi('/api/share/ping',{id:share.id});const d=await fetch('/api/share/poll?id='+encodeURIComponent(share.id)).then(r=>{if(!r.ok)throw Error('HTTP '+r.status);return r.json()});for(const m of (d.messages||[]))await shareHandleSignal(m)}catch(e){}finally{share.pollBusy=false}}
function shareDisconnect(){if(share.dc){try{share.dc.close()}catch(e){}}if(share.pc){try{share.pc.close()}catch(e){}}share.dc=null;share.pc=null;share.remote=null;share.incoming=null;share.parts=[];share.writer=null;$('shareIncomingPanel').hidden=true;$('shareSendButton').disabled=true;$('sharePeerTitle').textContent='No peer connected';$('shareTransferHint').textContent='Connect to a device to send files directly.';shareState('Discoverable')}
function shareWaitBuffered(){const dc=share.dc;if(!dc||dc.readyState!=='open')return Promise.reject(Error('Peer disconnected'));if(dc.bufferedAmount<262144)return Promise.resolve();return new Promise((resolve,reject)=>{const done=()=>{dc.removeEventListener('bufferedamountlow',check);dc.removeEventListener('close',closed);resolve()};const check=()=>{if(dc.bufferedAmount<262144)done()};const closed=()=>{dc.removeEventListener('bufferedamountlow',check);reject(Error('Peer disconnected'))};dc.addEventListener('bufferedamountlow',check);dc.addEventListener('close',closed);check()})}
function shareSendJson(obj){if(!share.dc||share.dc.readyState!=='open')throw Error('Peer is not connected');share.dc.send(JSON.stringify(obj))}
async function shareSendFiles(){if(share.sendBusy||!share.dc||share.dc.readyState!=='open')return;const files=Array.from($('shareFiles').files||[]);if(!files.length)return;share.sendBusy=true;$('shareSendButton').disabled=true;try{for(const file of files)await shareSendOne(file);$('shareProgressText').textContent='All selected files sent.'}catch(e){$('shareProgressText').textContent='Transfer stopped: '+e.message}finally{share.sendBusy=false;$('shareSendButton').disabled=!share.dc||share.dc.readyState!=='open'}}
async function shareSendOne(file){const id=shareRandomId();$('shareProgressText').textContent='Waiting for receiver approval: '+file.name;shareSendJson({type:'file-meta',id:id,name:file.name,size:file.size,mime:file.type||'application/octet-stream',modified:file.lastModified||0});const accepted=await new Promise((resolve,reject)=>{const timer=setTimeout(()=>reject(Error('Receiver did not respond')),60000);share.pendingAccept={id:id,resolve:v=>{clearTimeout(timer);resolve(v)}}});if(!accepted)throw Error('Receiver rejected '+file.name);let offset=0;const chunkSize=65536;while(offset<file.size){await shareWaitBuffered();const chunk=await file.slice(offset,Math.min(offset+chunkSize,file.size)).arrayBuffer();if(!share.dc||share.dc.readyState!=='open')throw Error('Connection lost');share.dc.send(chunk);offset+=chunk.byteLength;const pct=file.size?offset/file.size*100:100;$('shareProgressBar').style.width=pct+'%';$('shareProgressText').textContent='Sending '+file.name+' · '+shareFmt(offset)+' / '+shareFmt(file.size)+' · '+pct.toFixed(1)+'%'}shareSendJson({type:'file-end',id:id,size:file.size});$('shareProgressText').textContent='Sent '+file.name+' · '+shareFmt(file.size)}
async function shareMessage(data){if(typeof data!=='string'){if(!share.incoming)return;try{if(share.writer){const writer=share.writer;share.writeChain=share.writeChain.then(()=>writer.write(data));await share.writeChain}else share.parts.push(data);share.received+=data.byteLength;$('shareProgressBar').style.width=(share.incoming.size?Math.min(100,share.received/share.incoming.size*100):100)+'%';$('shareProgressText').textContent='Receiving '+share.incoming.name+' · '+shareFmt(share.received)+' / '+shareFmt(share.incoming.size)}catch(e){$('shareProgressText').textContent='Write failed: '+e.message;shareRejectIncoming()}return}let m;try{m=JSON.parse(data)}catch(e){return}if(m.type==='file-meta'){if(share.incoming){shareSendJson({type:'file-reject',id:m.id});return}share.incoming=m;share.received=0;share.parts=[];share.writer=null;$('shareIncomingInfo').textContent=m.name+' · '+shareFmt(m.size)+' · from '+(share.remote?share.remote.name:'peer');$('shareIncomingPanel').hidden=false;$('shareProgressText').textContent='Incoming transfer awaiting approval.'}else if(m.type==='file-accept'||m.type==='file-reject'){if(share.pendingAccept&&share.pendingAccept.id===m.id)share.pendingAccept.resolve(m.type==='file-accept')}else if(m.type==='file-end'&&share.incoming&&share.incoming.id===m.id){if(share.received!==share.incoming.size||m.size!==share.incoming.size){if(share.writer){try{await share.writeChain;await share.writer.abort()}catch(e){}share.writer=null}share.incoming=null;share.parts=[];$('shareProgressText').textContent='Transfer incomplete: received byte count did not match the advertised file size.';return}if(share.writer){await share.writeChain;await share.writer.close();share.writer=null}else{const blob=new Blob(share.parts,{type:share.incoming.mime||'application/octet-stream'});const url=URL.createObjectURL(blob);const a=document.createElement('a');a.href=url;a.download=share.incoming.name||'shared-file';a.textContent='Download '+a.download;a.style.display='block';$('shareProgressText').appendChild(document.createElement('br'));$('shareProgressText').appendChild(a);setTimeout(()=>URL.revokeObjectURL(url),60000)}$('shareIncomingPanel').hidden=true;$('shareProgressText').textContent='Received '+share.incoming.name+' · '+shareFmt(share.received)+' · complete';share.incoming=null;share.parts=[]}}
async function shareAcceptIncoming(){if(!share.incoming)return;try{if('showSaveFilePicker' in window){const handle=await window.showSaveFilePicker({suggestedName:share.incoming.name});share.writer=await handle.createWritable();share.writeChain=Promise.resolve()}else{share.parts=[];share.writeChain=Promise.resolve()}shareSendJson({type:'file-accept',id:share.incoming.id});$('shareIncomingPanel').hidden=true;$('shareProgressText').textContent='Receiving '+share.incoming.name+'…'}catch(e){if(e.name!=='AbortError')$('shareProgressText').textContent='Could not prepare destination: '+e.message;shareRejectIncoming()}}
function shareRejectIncoming(){if(share.incoming&&share.dc&&share.dc.readyState==='open')shareSendJson({type:'file-reject',id:share.incoming.id});share.incoming=null;share.parts=[];share.writer=null;$('shareIncomingPanel').hidden=true;$('shareProgressText').textContent='Incoming transfer rejected.'}
if(!window.RTCPeerConnection){shareStatus('WebRTC is unavailable in this browser context. A secure browser context may be required.');shareState('Unsupported')}else{shareStatus('WebRTC supported. Register this browser to discover nearby peers.');shareRegister()}
setInterval(sharePoll,1200);setInterval(shareRefreshPeers,5000);
window.addEventListener('beforeunload',()=>{if(share.id){try{navigator.sendBeacon('/api/share/leave',new URLSearchParams({id:share.id}))}catch(e){}}});

refresh();loadGithub();loadAI();setInterval(refresh,3000);setInterval(loadGithub,30000);
</script></body></html>
)DIYHTML";;

static void setBlackStyle(lv_obj_t *obj) {
  lv_obj_set_style_bg_color(obj, lv_color_hex(0xF3F6FC), 0);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(obj, lv_color_hex(0xFFFFFF), 0);
}

static void clearBody() {
  if (keyboard) { lv_obj_del(keyboard); keyboard = nullptr; }
  if (body) lv_obj_del(body);
  githubHomeLabel = nullptr;
  clockExtraLabel = nullptr;
  homeClockLabel = nullptr;
  homeDateLabel = nullptr;
  aiResponseLabel = nullptr;
  aiStatusLabel = nullptr;
  body = lv_obj_create(root);
  lv_obj_set_size(body, SCREEN_W, SCREEN_H - 27);
  lv_obj_set_pos(body, 0, 27);
  lv_obj_set_style_bg_color(body, lv_color_hex(0x0B111D), 0);
  lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(body, 0, 0);
  lv_obj_set_style_text_color(body, lv_color_hex(0xF3F6FC), 0);
  lv_obj_set_style_pad_all(body, 8, 0);
  lv_obj_set_scroll_dir(body, LV_DIR_VER);
  lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
}

static void homeEvent(lv_event_t *) { showHome(); }

static void setStatus() {
  if (!statusTime) return;
  struct tm ti;
  char buf[12] = "--:--";
  if (getLocalTime(&ti, 10)) strftime(buf, sizeof(buf), "%H:%M", &ti);
  lv_label_set_text(statusTime, buf);
  String w = WiFi.isConnected() ? String("WiFi ") + String(WiFi.RSSI()) : "WiFi --";
  lv_label_set_text(statusWifi, w.c_str());
  lv_label_set_text(statusBt, btEnabled ? (bleConnected ? "BT +" : "BT ON") : "BT OFF");
}

static void makeShell() {
  root = lv_scr_act();
  lv_obj_set_style_bg_color(root, lv_color_hex(0x0B111D), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  lv_obj_t *bar = lv_obj_create(root);
  lv_obj_set_size(bar, SCREEN_W, 26);
  lv_obj_set_pos(bar, 0, 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0x0B101B), 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_pad_all(bar, 3, 0);
  statusTime = makeLabel(bar, "--:--", 14);
  lv_obj_align(statusTime, LV_ALIGN_LEFT_MID, 3, 0);
  statusWifi = makeLabel(bar, "WiFi --", 12, DIM);
  lv_obj_align(statusWifi, LV_ALIGN_CENTER, -5, 0);
  statusBt = makeLabel(bar, "BT OFF", 12, DIM);
  lv_obj_align(statusBt, LV_ALIGN_RIGHT_MID, -42, 0);
  lv_obj_t *quick = lv_btn_create(bar);
  lv_obj_set_size(quick, 28, 22);
  lv_obj_align(quick, LV_ALIGN_RIGHT_MID, -34, 0);
  lv_obj_set_style_bg_color(quick, lv_color_hex(0x202B3D), 0);
  lv_obj_add_event_cb(quick, [](lv_event_t *) { showControlCenter(); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *ql = lv_label_create(quick); lv_label_set_text(ql, LV_SYMBOL_SETTINGS); lv_obj_center(ql);
  lv_obj_t *home = lv_btn_create(bar);
  lv_obj_set_size(home, 32, 22);
  lv_obj_align(home, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_style_bg_color(home, lv_color_hex(0x202020), 0);
  lv_obj_add_event_cb(home, homeEvent, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *hl = lv_label_create(home); lv_label_set_text(hl, LV_SYMBOL_HOME); lv_obj_center(hl);
  clearBody();
  setStatus();
}

static void connectSavedWifi() {
  prefs.begin("diy-phone", true);
  String ssid = prefs.getString("ssid", "");
  String pass = prefs.getString("pass", "");
  prefs.end();
  if (ssid.length()) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(ssid.c_str(), pass.c_str());
  }
}

static void wifiConnectTask(void *) {
  // Wi-Fi connect is asynchronous; the LVGL loop remains responsive.
  vTaskDelete(nullptr);
}

static void wifiConnectedEvent(lv_event_t *e) {
  lv_obj_t *ta = (lv_obj_t *)lv_event_get_user_data(e);
  const char *pass = lv_textarea_get_text(ta);
  prefs.begin("diy-phone", false);
  prefs.putString("ssid", selectedSsid);
  prefs.putString("pass", pass);
  prefs.end();
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(selectedSsid.c_str(), pass);
  clearBody();
  makeLabel(body, "Connecting...", 20);
  makeLabel(body, selectedSsid.c_str(), 14, DIM);
  makeButton(body, "Back", [](lv_event_t *) { showWifi(); }, nullptr, 90, 32);
}

static void openPassword(lv_event_t *e) {
  selectedSsid = (const char *)lv_event_get_user_data(e);
  clearBody();
  makeLabel(body, selectedSsid.c_str(), 18);
  lv_obj_t *ta = lv_textarea_create(body);
  lv_obj_set_width(ta, SCREEN_W - 24);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_password_mode(ta, true);
  lv_textarea_set_placeholder_text(ta, "Wi-Fi password");
  lv_obj_align(ta, LV_ALIGN_TOP_MID, 0, 34);
  keyboard = lv_keyboard_create(body);
  lv_obj_set_size(keyboard, SCREEN_W - 12, 125);
  lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, -44);
  lv_keyboard_set_textarea(keyboard, ta);
  makeButton(body, "Connect", wifiConnectedEvent, ta, 110, 34);
  makeButton(body, "Cancel", [](lv_event_t *) { showWifi(); }, nullptr, 90, 34);
}

static void scanWifiEvent(lv_event_t *) {
  wifiScanPending = true;
  clearBody();
  makeLabel(body, "Scanning Wi-Fi...", 18);
  WiFi.mode(WIFI_AP_STA);
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true);
}

static void showWifi() {
  clearBody();
  styleMinimalPage();
  lv_obj_t *title = makeLabel(body, "Wi-Fi setup", 22, 0xF3F6FC);
  lv_obj_set_pos(title, 8, 4);

  String apLine = String("Setup AP: ") + SETUP_AP_SSID + "  /  " + SETUP_AP_PASS;
  lv_obj_t *ap = makeLabel(body, apLine.c_str(), 10, 0x9AABC2);
  lv_obj_set_pos(ap, 8, 34);

  lv_obj_t *scan = makeButton(body, "Scan nearby networks", scanWifiEvent, nullptr, SCREEN_W - 24, 34);
  lv_obj_set_pos(scan, 8, 54);
  styleMinimalButton(scan);

  String state = WiFi.isConnected()
      ? String("Connected: ") + WiFi.SSID() + "  " + WiFi.localIP().toString()
      : String("Not connected · setup page: http://192.168.4.1");
  lv_obj_t *status = makeLabel(body, state.c_str(), 11, WiFi.isConnected() ? 0x62D99A : 0xF3C76A);
  lv_obj_set_pos(status, 8, 94);

  lv_obj_t *listTitle = makeLabel(body, "AVAILABLE NETWORKS · TAP TO JOIN", 10, 0x9AABC2);
  lv_obj_set_pos(listTitle, 8, 116);
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    lv_obj_t *wait = makeLabel(body, "Scanning…", 13, 0xF3F6FC);
    lv_obj_set_pos(wait, 8, 142);
    return;
  }
  if (n < 0) {
    lv_obj_t *hint = makeLabel(body, "Tap Scan to search for Wi-Fi networks.", 11, 0x9AABC2);
    lv_obj_set_pos(hint, 8, 142);
    return;
  }
  if (n == 0) {
    lv_obj_t *none = makeLabel(body, "No networks found. Try scanning again.", 11, 0x9AABC2);
    lv_obj_set_pos(none, 8, 142);
  }
  const int shown = min(n, 20);
  for (int i = 0; i < shown; ++i) {
    String ssid = WiFi.SSID(i);
    if (!ssid.length()) ssid = "(Hidden network)";
    strlcpy(wifiSsidItems[i], ssid.c_str(), sizeof(wifiSsidItems[i]));
    String row = ssid + "   " + String(WiFi.RSSI(i)) + " dBm";
    lv_obj_t *item = makeButton(body, row.c_str(), openPassword, wifiSsidItems[i], SCREEN_W - 24, 32);
    lv_obj_set_pos(item, 8, 140 + i * 37);
    styleMinimalButton(item);
  }
  if (n > shown) {
    lv_obj_t *more = makeLabel(body, "Showing first 20 networks.", 10, 0x9AABC2);
    lv_obj_set_pos(more, 8, 140 + shown * 37);
  }
  WiFi.scanDelete();
}

class PhoneServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *) override { bleConnected = true; }
  void onDisconnect(BLEServer *server) override { bleConnected = false; server->startAdvertising(); }
};

static const uint8_t hidReportMap[] = {
  0x05,0x01,0x09,0x06,0xA1,0x01,0x85,0x01,0x05,0x07,0x19,0xE0,0x29,0xE7,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x08,0x81,0x02,
  0x95,0x01,0x75,0x08,0x81,0x01,0x95,0x06,0x75,0x08,0x15,0x00,0x25,0x65,0x05,0x07,0x19,0x00,0x29,0x65,0x81,0x00,0xC0,
  0x05,0x01,0x09,0x02,0xA1,0x01,0x85,0x02,0x09,0x01,0xA1,0x00,0x05,0x09,0x19,0x01,0x29,0x03,0x15,0x00,0x25,0x01,0x95,0x03,0x75,0x01,0x81,0x02,
  0x95,0x01,0x75,0x05,0x81,0x01,0x05,0x01,0x09,0x30,0x09,0x31,0x15,0x81,0x25,0x7F,0x75,0x08,0x95,0x02,0x81,0x06,0xC0,0xC0,
  0x05,0x0C,0x09,0x01,0xA1,0x01,0x85,0x03,0x15,0x00,0x26,0xFF,0x03,0x19,0x00,0x2A,0xFF,0x03,0x75,0x10,0x95,0x01,0x81,0x00,0xC0
};

static void startHidPeripheral() {
  if (hid) return;
  BLEDevice::init("DIY Phone Remote");
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new PhoneServerCallbacks());
  hid = new BLEHIDDevice(server);
  hid->manufacturer()->setValue("DIY Phone");
  hid->pnp(0x02, 0x1234, 0x5678, 0x0110);
  hid->hidInfo(0x00, 0x01);
  hid->reportMap((uint8_t *)hidReportMap, sizeof(hidReportMap));
  keyReport = hid->inputReport(1);
  mouseReport = hid->inputReport(2);
  consumerReport = hid->inputReport(3);
  hid->startServices();
  BLEAdvertising *adv = server->getAdvertising();
  adv->setAppearance(HID_KEYBOARD);
  adv->addServiceUUID(hid->hidService()->getUUID());
  adv->start();
  btEnabled = true;
}

static void sendConsumer(uint16_t usage) {
  if (!bleConnected || !consumerReport) return;
  uint8_t r[2] = {(uint8_t)(usage & 0xff), (uint8_t)(usage >> 8)};
  consumerReport->setValue(r, sizeof(r)); consumerReport->notify();
  delay(15);
  r[0] = 0; r[1] = 0; consumerReport->setValue(r, sizeof(r)); consumerReport->notify();
}

static void sendKey(uint8_t key, uint8_t modifiers = 0) {
  if (!bleConnected || !keyReport) return;
  uint8_t r[8] = {modifiers,0,key,0,0,0,0,0};
  keyReport->setValue(r, sizeof(r)); keyReport->notify();
  delay(12);
  memset(r, 0, sizeof(r)); keyReport->setValue(r, sizeof(r)); keyReport->notify();
}

static void sendMouse(int8_t dx, int8_t dy, uint8_t buttons = 0) {
  if (!bleConnected || !mouseReport) return;
  uint8_t r[4] = {buttons, (uint8_t)dx, (uint8_t)dy, 0};
  mouseReport->setValue(r, sizeof(r)); mouseReport->notify();
  delay(8);
  r[1] = 0; r[2] = 0; mouseReport->setValue(r, sizeof(r)); mouseReport->notify();
}

static void classicGapCallback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param) {
  if (event == ESP_BT_GAP_DISC_RES_EVT) {
    // Classic inquiry is enabled from the Bluetooth settings screen.
    char name[ESP_BT_GAP_MAX_BDNAME_LEN + 1] = {0};
    uint8_t len = 0;
    for (int i = 0; i < param->disc_res.num_prop; ++i) {
      if (param->disc_res.prop[i].type == ESP_BT_GAP_DEV_PROP_BDNAME) {
        len = param->disc_res.prop[i].len;
        memcpy(name, param->disc_res.prop[i].val, min((int)len, ESP_BT_GAP_MAX_BDNAME_LEN));
      }
    }
    if (len) Serial.printf("Classic device: %s\n", name);
  }
}

static void classicScanEvent(lv_event_t *) {
  if (!btEnabled) startHidPeripheral();
  esp_bt_gap_register_callback(classicGapCallback);
  esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 8, 0);
}

static void btToggleEvent(lv_event_t *) {
  if (!btEnabled) startHidPeripheral();
  else { BLEDevice::deinit(true); hid = nullptr; keyReport = mouseReport = consumerReport = nullptr; btEnabled = false; bleConnected = false; }
  setStatus();
}

static void showBluetooth() {
  clearBody();
  styleMinimalPage();
  lv_obj_t *title = makeLabel(body, "Bluetooth paused", 20, 0xF3F6FC);
  lv_obj_set_pos(title, 8, 8);
  lv_obj_t *info = makeLabel(body, "Bluetooth is disabled for stability. This build focuses on offline study tools.", 13, DIM);
  lv_obj_set_width(info, SCREEN_W - 28);
  lv_label_set_long_mode(info, LV_LABEL_LONG_WRAP);
  lv_obj_set_pos(info, 8, 46);
  lv_obj_t *back = makeButton(body, "Back to settings", [](lv_event_t *) { showSettings(); }, nullptr, 150, 34);
  lv_obj_set_pos(back, 8, 110);
  styleMinimalButton(back);
}

static void pushNotification(const char *message) {
  if (focusMode || !message || !message[0]) return;
  for (int i=4; i>0; --i) memcpy(notificationItems[i], notificationItems[i-1], sizeof(notificationItems[i]));
  strncpy(notificationItems[0], message, sizeof(notificationItems[0])-1);
  notificationItems[0][sizeof(notificationItems[0])-1] = 0;
  if (notificationCount < 5) notificationCount++;
}

static void showNotifications() {
  clearBody();
  makeLabel(body, "Notifications", 20);
  if (!notificationCount) makeLabel(body, focusMode ? "Focus mode is on · alerts paused" : "All caught up", 13, DIM);
  for (uint8_t i=0; i<notificationCount; ++i) {
    lv_obj_t *card=lv_obj_create(body); lv_obj_set_size(card, SCREEN_W-24, 28);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x172438), 0); lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_t *label=makeLabel(card, notificationItems[i], 10, WHITE); lv_obj_center(label);
  }
  makeButton(body, "Clear all", [](lv_event_t *) { notificationCount=0; memset(notificationItems,0,sizeof(notificationItems)); showNotifications(); }, nullptr, 100, 28);
  makeButton(body, "Back", [](lv_event_t *) { showControlCenter(); }, nullptr, 90, 28);
}

static void setScreenUpsideDown(bool upsideDown) {
  screenUpsideDown = upsideDown;
  const uint8_t rotation = (SCREEN_ROTATION + (screenUpsideDown ? 2 : 0)) % 4;
  // Rotate both the TFT and XPT2046 touch coordinate system together.
  tft.setRotation(rotation);
  touch.setRotation(rotation);
  prefs.begin("diy-phone", false);
  prefs.putBool("screenFlip", screenUpsideDown);
  prefs.end();
}

static void showControlCenter() {
  clearBody();
  styleMinimalPage();
  lv_obj_t *title = makeLabel(body, "Quick controls", 20);
  lv_obj_set_pos(title, 8, 4);
  lv_obj_t *flip = makeButton(body, screenUpsideDown ? "Screen: Upside down" : "Screen: Normal", [](lv_event_t *) {
    setScreenUpsideDown(!screenUpsideDown); showControlCenter();
  }, nullptr, SCREEN_W - 28, 32);
  lv_obj_set_pos(flip, 8, 36); styleMinimalButton(flip);
  String wifiText = WiFi.isConnected() ? "Wi-Fi: connected" : "Wi-Fi: offline";
  lv_obj_t *wifi = makeLabel(body, wifiText.c_str(), 13, WiFi.isConnected() ? GREEN : DIM);
  lv_obj_set_pos(wifi, 8, 78);
  lv_obj_t *brightnessTitle = makeLabel(body, "Brightness", 13, DIM);
  lv_obj_set_pos(brightnessTitle, 8, 104);
  lv_obj_t *slider = lv_slider_create(body);
  lv_obj_set_pos(slider, 10, 128); lv_obj_set_width(slider, SCREEN_W - 38);
  lv_slider_set_range(slider, 20, 255); lv_slider_set_value(slider, backlightLevel, LV_ANIM_OFF);
  lv_obj_add_event_cb(slider, [](lv_event_t *e) {
    backlightLevel = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
    ledcWrite(7, backlightLevel);
    prefs.begin("diy-phone", false); prefs.putUChar("bright", backlightLevel); prefs.end();
  }, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_t *focus = makeButton(body, focusMode ? "Focus mode: ON" : "Focus mode: OFF", [](lv_event_t *) {
    focusMode=!focusMode; prefs.begin("diy-phone",false); prefs.putBool("focus",focusMode); prefs.end(); showControlCenter();
  }, nullptr, 140, 32);
  lv_obj_set_pos(focus, 8, 158); styleMinimalButton(focus);
  lv_obj_t *home = makeButton(body, "Home", [](lv_event_t *) { showHome(); }, nullptr, 90, 32);
  lv_obj_set_pos(home, 8, 198); styleMinimalButton(home);
}

static void showSystemMonitor() {
  clearBody();
  makeLabel(body, "System monitor", 20);
  if(WiFi.isConnected()){String web="Web UI: "+WiFi.localIP().toString()+":80";makeLabel(body,web.c_str(),12,GREEN);}
  char line[80];
  snprintf(line, sizeof(line), "Free heap: %u KB", ESP.getFreeHeap() / 1024);
  makeLabel(body, line, 14, GREEN);
  snprintf(line, sizeof(line), "Minimum heap: %u KB", ESP.getMinFreeHeap() / 1024);
  makeLabel(body, line, 13, DIM);
  snprintf(line, sizeof(line), "Chip cores: %u   CPU: %u MHz", ESP.getChipCores(), ESP.getCpuFreqMHz());
  makeLabel(body, line, 12, DIM);
  uint32_t seconds = millis() / 1000;
  snprintf(line, sizeof(line), "Uptime: %02lu:%02lu:%02lu", (unsigned long)(seconds/3600), (unsigned long)((seconds/60)%60), (unsigned long)(seconds%60));
  makeLabel(body, line, 13);
  snprintf(line, sizeof(line), "Wi-Fi RSSI: %d dBm", WiFi.isConnected() ? WiFi.RSSI() : 0);
  makeLabel(body, WiFi.isConnected() ? line : "Wi-Fi: offline", 13, DIM);
  makeLabel(body, String("Flash: " + String(ESP.getFlashChipSize()/1024/1024) + " MB").c_str(), 13, DIM);
  makeButton(body, "Refresh", [](lv_event_t *) { showSystemMonitor(); }, nullptr, 100, 30);
  makeButton(body, "Back", [](lv_event_t *) { showControlCenter(); }, nullptr, 90, 30);
}

static void saveWallpaper(uint32_t color) {
  wallpaperColor = color;
  prefs.begin("diy-phone", false); prefs.putUInt("wallpaper", wallpaperColor); prefs.end();
}

static void saveAccent(uint32_t color) {
  accentColor = color;
  prefs.begin("diy-phone", false); prefs.putUInt("accent", accentColor); prefs.end();
}

static void showWebUiInfo() {
  clearBody();
  styleMinimalPage();
  makeLabel(body, "Web UI", 26, 0xF3F6FC);
  if (WiFi.isConnected()) {
    if (!webUiStarted) startWebUi();
    String address = "http://" + WiFi.localIP().toString() + "/";
    lv_obj_t *ready = makeLabel(body, "Open this address on a device on the same Wi-Fi:", 12, 0xF3F6FC);
    lv_obj_set_pos(ready, 8, 48);
    lv_obj_t *url = makeLabel(body, address.c_str(), 16, 0xF3F6FC);
    lv_obj_set_pos(url, 8, 82);
    makeLabel(body, "Web server: running on port 80", 12, 0x23834B);
  } else {
    makeLabel(body, "Connect to Wi-Fi first to start the Web UI.", 14, 0xF3F6FC);
    lv_obj_t *wifi = makeButton(body, "Open Wi-Fi settings", [](lv_event_t *) { showWifi(); }, nullptr, 160, 34);
    styleMinimalButton(wifi);
  }
  lv_obj_t *back = makeButton(body, "Back to Settings", [](lv_event_t *) { showSettings(); }, nullptr, 140, 30);
  lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -2);
  styleMinimalButton(back);
}

static void showSettings() {
  clearBody(); styleMinimalPage();
  lv_obj_t *title = makeLabel(body, "Settings", 22, 0xF3F6FC); lv_obj_set_pos(title, 8, 5);
  const char *names[] = {"Wi-Fi setup", "Web UI", "Bluetooth (paused)", "More settings", "Clock / set time"};
  lv_event_cb_t cb[] = {
    [](lv_event_t *) { showWifi(); },
    [](lv_event_t *) { showWebUiInfo(); },
    [](lv_event_t *) { showBluetooth(); },
    [](lv_event_t *) { showMoreSettings(); },
    [](lv_event_t *) { showClock(); }
  };
  for (uint8_t i=0;i<5;i++) {
    lv_obj_t *b=makeButton(body,names[i],cb[i],nullptr,SCREEN_W-28,34);
    lv_obj_set_pos(b,8,38+i*40); styleMinimalButton(b);
  }
}

static void changePomodoroDuration(lv_event_t *e) {
  int delta=(int)(intptr_t)lv_event_get_user_data(e);
  int minutes=(int)(timerDuration/60)+delta;
  if(minutes<1) minutes=1; if(minutes>180) minutes=180;
  timerDuration=(uint32_t)minutes*60;
  prefs.begin("diy-phone",false); prefs.putUInt("timerDur",timerDuration); prefs.end();
  showPomodoro();
}

static void setPomodoroPreset(lv_event_t *e) {
  timerDuration=(uint32_t)(intptr_t)lv_event_get_user_data(e)*60;
  prefs.begin("diy-phone",false); prefs.putUInt("timerDur",timerDuration); prefs.end();
  showPomodoro();
}

static void showPomodoro() {
  clearBody(); styleMinimalPage();
  lv_obj_t *title=makeLabel(body,"Focus timer",20,0xF3F6FC); lv_obj_set_pos(title,8,4);
  char buf[24]; snprintf(buf,sizeof(buf),"%02lu:%02lu",(unsigned long)(timerDuration/60),(unsigned long)(timerDuration%60));
  lv_obj_t *duration=makeLabel(body,timerRunning?"Timer running":buf,26,0xFFFFFF);
  lv_obj_set_width(duration,SCREEN_W-20); lv_obj_set_style_text_align(duration,LV_TEXT_ALIGN_CENTER,0); lv_obj_set_pos(duration,10,34);
  clockExtraLabel=duration;
  if(!timerRunning) {
    lv_obj_t *minus=makeButton(body,"- 1 min",changePomodoroDuration,(void *)(intptr_t)-1,86,32);
    lv_obj_set_pos(minus,12,78); styleMinimalButton(minus);
    lv_obj_t *plus=makeButton(body,"+ 1 min",changePomodoroDuration,(void *)(intptr_t)1,86,32);
    lv_obj_set_pos(plus,SCREEN_W-98,78); styleMinimalButton(plus);
    const int presets[]={5,10,15,25,30,45,60};
    for(uint8_t i=0;i<7;i++) {
      char label[8]; snprintf(label,sizeof(label),"%d",presets[i]);
      lv_obj_t *b=makeButton(body,label,setPomodoroPreset,(void *)(intptr_t)presets[i],38,28);
      lv_obj_set_pos(b,8+(i%7)*43,120); styleMinimalButton(b);
    }
    lv_obj_t *start=makeButton(body,"Start focus session",[](lv_event_t *) {
      timerEpoch=millis()/1000; timerRunning=true; showPomodoro();
    },nullptr,SCREEN_W-32,34);
    lv_obj_set_pos(start,8,160); styleMinimalButton(start);
  } else {
    lv_obj_t *stop=makeButton(body,"Stop timer",[](lv_event_t *) { timerRunning=false; showPomodoro(); },nullptr,130,34);
    lv_obj_set_pos(stop,(SCREEN_W-130)/2,112); styleMinimalButton(stop);
  }
  lv_obj_t *back=makeButton(body,"Back to apps",[](lv_event_t *) { showAppLauncher(); },nullptr,110,30);
  lv_obj_set_pos(back,8,204); styleMinimalButton(back);
}

static void saveStudyNotes(lv_event_t *) {
  if(studyNotesArea) {
    strncpy(studyNotesBuffer,lv_textarea_get_text(studyNotesArea),sizeof(studyNotesBuffer)-1);
    studyNotesBuffer[sizeof(studyNotesBuffer)-1]=0;
    prefs.begin("diy-phone",false); prefs.putString("studyNotes",studyNotesBuffer); prefs.end();
  }
  showStudyNotes();
}

static void showStudyNotes() {
  clearBody(); styleMinimalPage();
  lv_obj_t *title=makeLabel(body,"Study notes",20,0xF3F6FC); lv_obj_set_pos(title,8,4);
  prefs.begin("diy-phone",true);
  String saved=prefs.getString("studyNotes","");
  prefs.end();
  strncpy(studyNotesBuffer,saved.c_str(),sizeof(studyNotesBuffer)-1);
  studyNotesArea=lv_textarea_create(body);
  lv_obj_set_pos(studyNotesArea,8,34); lv_obj_set_size(studyNotesArea,SCREEN_W-28,126);
  lv_textarea_set_text(studyNotesArea,studyNotesBuffer);
  lv_textarea_set_placeholder_text(studyNotesArea,"Write or revise your notes...");
  lv_textarea_set_max_length(studyNotesArea,sizeof(studyNotesBuffer)-1);
  lv_textarea_set_one_line(studyNotesArea,false);
  lv_obj_set_style_bg_color(studyNotesArea,lv_color_hex(0x172438),0);
  lv_obj_set_style_text_color(studyNotesArea,lv_color_hex(0xFFFFFF),0);
  lv_obj_t *keyboardObj=lv_keyboard_create(body);
  lv_obj_set_size(keyboardObj,SCREEN_W-16,92); lv_obj_set_pos(keyboardObj,8,164);
  lv_keyboard_set_textarea(keyboardObj,studyNotesArea);
  lv_obj_t *save=makeButton(body,"Save notes",saveStudyNotes,nullptr,100,28);
  lv_obj_set_pos(save,SCREEN_W-112,4); styleMinimalButton(save);
}

static lv_obj_t *calculatorResultLabel = nullptr;

static void calculateExpression(lv_event_t *e) {
  lv_obj_t *area=(lv_obj_t *)lv_event_get_user_data(e);
  const char *p=lv_textarea_get_text(area);
  char *end=nullptr; double left=strtod(p,&end);
  while(*end==' ')end++;
  char op=*end++;
  while(*end==' ')end++;
  double right=strtod(end,&end), value=0; bool ok=true;
  switch(op) {
    case '+': value=left+right; break;
    case '-': value=left-right; break;
    case '*': case 'x': value=left*right; break;
    case '/': if(right==0)ok=false;else value=left/right; break;
    default: ok=false;
  }
  char output[64];
  if(ok)snprintf(output,sizeof(output),"= %.8g",value);
  else snprintf(output,sizeof(output),"Format: 12 + 3   (+ - * /)");
  if(calculatorResultLabel)lv_label_set_text(calculatorResultLabel,output);
}

static void showCalculator() {
  clearBody(); styleMinimalPage();
  lv_obj_t *title=makeLabel(body,"Calculator",20,0xF3F6FC); lv_obj_set_pos(title,8,4);
  lv_obj_t *area=lv_textarea_create(body);
  lv_obj_set_pos(area,8,34); lv_obj_set_size(area,SCREEN_W-28,38);
  lv_textarea_set_one_line(area,true); lv_textarea_set_placeholder_text(area,"12 + 3");
  lv_obj_set_style_bg_color(area,lv_color_hex(0x172438),0);
  lv_obj_set_style_text_color(area,lv_color_hex(0xFFFFFF),0);
  calculatorResultLabel=makeLabel(body,"Enter an expression",14,0x8EE0BD);
  lv_obj_set_pos(calculatorResultLabel,8,78);
  lv_obj_t *calc=makeButton(body,"Calculate",calculateExpression,area,110,34);
  lv_obj_set_pos(calc,8,108); styleMinimalButton(calc);
  lv_obj_t *back=makeButton(body,"Back to apps",[](lv_event_t *) { showAppLauncher(); },nullptr,110,30);
  lv_obj_set_pos(back,8,154); styleMinimalButton(back);
  lv_obj_t *keyboardObj=lv_keyboard_create(body);
  lv_obj_set_size(keyboardObj,SCREEN_W-16,100); lv_obj_set_pos(keyboardObj,8,190);
  lv_keyboard_set_textarea(keyboardObj,area);
  lv_obj_add_flag(keyboardObj,LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(area,[](lv_event_t *e) {
    lv_obj_t *kb=(lv_obj_t *)lv_event_get_user_data(e);
    lv_obj_clear_flag(kb,LV_OBJ_FLAG_HIDDEN);
  },LV_EVENT_FOCUSED,keyboardObj);
}
static void showAppLauncher() {
  clearBody(); styleMinimalPage();
  lv_obj_t *title=makeLabel(body,"Study tools",22,0xF3F6FC); lv_obj_set_pos(title,8,4);
  const char *names[]={"Pomodoro","Calculator","Study notes","Clock","System monitor","Wi-Fi setup"};
  lv_event_cb_t callbacks[]={
    [](lv_event_t *) { showPomodoro(); },
    [](lv_event_t *) { showCalculator(); },
    [](lv_event_t *) { showStudyNotes(); },
    [](lv_event_t *) { showClock(); },
    [](lv_event_t *) { showSystemMonitor(); },
    [](lv_event_t *) { showWifi(); }
  };
  for(uint8_t i=0;i<6;i++) {
    lv_obj_t *b=makeButton(body,names[i],callbacks[i],nullptr,SCREEN_W-28,32);
    lv_obj_set_pos(b,8,36+i*35); styleMinimalButton(b);
  }
}

static void showHome() {
  clearBody();
  styleMinimalPage();
  // Minimal home layout inspired by the supplied mockup.
  struct tm ti;
  char timeBuf[16] = "--:--";
  if (getLocalTime(&ti, 10)) strftime(timeBuf, sizeof(timeBuf), use24Hour ? "%H:%M" : "%I:%M%p", &ti);
  lv_obj_t *wifi = makeLabel(body, WiFi.isConnected() ? "Wi-Fi" : "Wi-Fi off", 14, 0xF3F6FC);
  lv_obj_set_pos(wifi, 8, 4);
  lv_obj_t *bt = makeLabel(body, "Offline mode", 14, 0xF3F6FC);
  lv_obj_set_pos(bt, 78, 4);

  lv_obj_t *clock = makeLabel(body, timeBuf, 28, 0xF3F6FC);
  lv_obj_set_width(clock, 190);
  lv_obj_set_style_text_align(clock, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(clock, LV_ALIGN_CENTER, -22, -5);
  homeClockLabel = clock;

  lv_obj_t *apps = makeButton(body, "Apps", [](lv_event_t *) { showAppLauncher(); }, nullptr, 76, 54);
  lv_obj_set_pos(apps, SCREEN_W - 88, 40);
  styleMinimalButton(apps);
  lv_obj_t *appIcon = lv_obj_get_child(apps, 0);
  lv_label_set_text(appIcon, LV_SYMBOL_LIST "\nApps");
  lv_obj_set_style_text_font(appIcon, &lv_font_montserrat_16, 0);

  lv_obj_t *settings = makeButton(body, LV_SYMBOL_SETTINGS "\nSetting", [](lv_event_t *) { showSettings(); }, nullptr, 76, 54);
  lv_obj_set_pos(settings, SCREEN_W - 88, 124);
  styleMinimalButton(settings);
  lv_obj_set_style_text_font(lv_obj_get_child(settings, 0), &lv_font_montserrat_16, 0);

  lv_obj_add_event_cb(body, homeGestureEvent, LV_EVENT_GESTURE, nullptr);
}
static void appTick(lv_timer_t *) {
  setStatus();
  bool wifiNow=WiFi.isConnected();
  if (wifiNow != lastWifiState) { pushNotification(wifiNow ? "Wi-Fi connected" : "Wi-Fi disconnected"); lastWifiState=wifiNow; }
  if (homeClockLabel || homeDateLabel) {
    struct tm nowTime; char tb[16]="--:--", db[24]="Waiting for time";
    if (getLocalTime(&nowTime, 5)) { strftime(tb,sizeof(tb),use24Hour?"%H:%M":"%I:%M %p",&nowTime); strftime(db,sizeof(db),"%a, %d %b",&nowTime); }
    if (homeClockLabel) lv_label_set_text(homeClockLabel,tb);
    if (homeDateLabel) lv_label_set_text(homeDateLabel,db);
  }
  if (aiResultReady) {
    char answer[1200], status[96];
    portENTER_CRITICAL(&githubMux); strncpy(answer,aiAnswerBuffer,sizeof(answer)-1); answer[sizeof(answer)-1]=0; strncpy(status,aiStatusBuffer,sizeof(status)-1); status[sizeof(status)-1]=0; aiResultReady=false; portEXIT_CRITICAL(&githubMux);
    if (aiResponseLabel) lv_label_set_text(aiResponseLabel,answer);
    if (aiStatusLabel) lv_label_set_text(aiStatusLabel,status);
  }
  if (aiBusy && aiStatusLabel) lv_label_set_text(aiStatusLabel,"Thinking…");
  if (githubHomeLabel) {
    char line[72];
    portENTER_CRITICAL(&githubMux); strncpy(line,githubBuildLine,sizeof(line)-1); line[sizeof(line)-1]=0; portEXIT_CRITICAL(&githubMux);
    lv_label_set_text(githubHomeLabel,line);
  }
  if (clockExtraLabel) {
    char line[40];
    if (stopwatchRunning) {
      snprintf(line, sizeof(line), "Stopwatch: %lu sec", (unsigned long)((millis()-stopwatchStart)/1000));
      lv_label_set_text(clockExtraLabel, line);
    } else if (timerRunning) {
      uint32_t elapsed = millis()/1000 - timerEpoch;
      uint32_t left = elapsed >= timerDuration ? 0 : timerDuration-elapsed;
      snprintf(line, sizeof(line), "Timer: %02lu:%02lu", (unsigned long)(left/60), (unsigned long)(left%60));
      lv_label_set_text(clockExtraLabel, line);
      if (!left) { timerRunning = false; pushNotification("Timer finished"); lv_obj_set_style_text_color(clockExtraLabel, lv_color_hex(RED), 0); }
    }
  }
  int scan = WiFi.scanComplete();
  if (wifiScanPending && scan >= 0) { wifiScanPending = false; showWifi(); }
}

void setup() {
  Serial.begin(115200);
  // Load orientation before initializing either display or touch controller.
  prefs.begin("diy-phone", true);
  screenUpsideDown = prefs.getBool("screenFlip", false);
  prefs.end();
  pinMode(CYD_TFT_BL, OUTPUT); digitalWrite(CYD_TFT_BL, HIGH);
  tft.begin(); tft.setRotation((SCREEN_ROTATION + (screenUpsideDown ? 2 : 0)) % 4); tft.fillScreen(TFT_BLACK);
  touchBus.begin(CYD_TOUCH_SCK, CYD_TOUCH_MISO, CYD_TOUCH_MOSI, CYD_TOUCH_CS);
  touch.begin(touchBus); touch.setRotation((SCREEN_ROTATION + (screenUpsideDown ? 2 : 0)) % 4);
  lv_init();
  lv_disp_draw_buf_init(&drawBuf, drawPixels, nullptr, SCREEN_W * 12);
  static lv_disp_drv_t disp; lv_disp_drv_init(&disp);
  disp.hor_res = SCREEN_W; disp.ver_res = SCREEN_H; disp.flush_cb = flushDisplay; disp.draw_buf = &drawBuf;
  lv_disp_drv_register(&disp);
  static lv_indev_drv_t indev; lv_indev_drv_init(&indev); indev.type = LV_INDEV_TYPE_POINTER; indev.read_cb = readTouch; lv_indev_drv_register(&indev);
  prefs.begin("diy-phone", true);
  aiApiKey = prefs.getString("aiKey", ""); aiModel = prefs.getString("aiModel", "openai/gpt-4o-mini");
  focusMode = prefs.getBool("focus", false);
  clockFace = prefs.getUChar("face", 0); homeFace = prefs.getUChar("homeFace", 0); homeFaceColor = prefs.getUInt("faceColor", 0xEAF3FF); githubWidgetEnabled = prefs.getBool("ghWidget", true);
  weatherLocation = prefs.getString("weatherCity", "Bangkok"); weatherLatitude = prefs.getDouble("weatherLat", 13.7563); weatherLongitude = prefs.getDouble("weatherLon", 100.5018);
  homeWidgetMode = prefs.getUChar("widgetMode", 0); homeClockStyle = prefs.getUChar("clockStyle", 0); mouseSensitivity = prefs.getInt("mouseSens", 3);
  companionLandscape = prefs.getBool("compLand", true); wifiYield = prefs.getBool("wifiYield", false); timerDuration = prefs.getUInt("timerDur", 300); monitorVisible = prefs.getBool("monitor", false);
  backlightLevel = prefs.getUChar("bright", 220); accentColor = prefs.getUInt("accent", 0x3478F6); wallpaperColor = prefs.getUInt("wallpaper", 0x101827); use24Hour = prefs.getBool("24h", true); animationsEnabled = prefs.getBool("anim", true);
  prefs.end();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(SETUP_AP_SSID, SETUP_AP_PASS);
  connectSavedWifi();
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  setenv("TZ", "ICT-7", 1); tzset();
  makeShell();
  startWebUi();
  showHome();
  ledcSetup(7, 5000, 8); ledcAttachPin(CYD_TFT_BL, 7);
  ledcWrite(7, backlightLevel);
  lv_timer_create(appTick, 1000, nullptr);
  githubRefreshRequested = true;
}

static void saveAllSettings() {
  // Save a complete persistent configuration snapshot to ESP32 NVS.
  prefs.begin("diy-phone", false);
  prefs.putUChar("face", clockFace);
  prefs.putUChar("homeFace", homeFace);
  prefs.putUInt("faceColor", homeFaceColor);
  prefs.putBool("ghWidget", githubWidgetEnabled);
  prefs.putString("weatherCity", weatherLocation);
  prefs.putDouble("weatherLat", weatherLatitude);
  prefs.putDouble("weatherLon", weatherLongitude);
  prefs.putUChar("widgetMode", homeWidgetMode);
  prefs.putUChar("clockStyle", homeClockStyle);
  prefs.putInt("mouseSens", mouseSensitivity);
  prefs.putBool("compLand", companionLandscape);
  prefs.putBool("wifiYield", wifiYield);
  prefs.putUInt("timerDur", timerDuration);
  prefs.putBool("monitor", monitorVisible);
  prefs.putBool("focus", focusMode);
  prefs.putUChar("bright", backlightLevel);
  prefs.putUInt("accent", accentColor);
  prefs.putUInt("wallpaper", wallpaperColor);
  prefs.putBool("24h", use24Hour);
  prefs.putBool("anim", animationsEnabled);
  prefs.putBool("screenFlip", screenUpsideDown);
  prefs.end();
}

void loop() {
  static uint32_t last = millis();
  static uint32_t lastSettingsSave = 0;
  uint32_t now = millis();
  if ((uint32_t)(now - lastSettingsSave) >= 60000UL) { saveAllSettings(); lastSettingsSave = now; }
  lv_tick_inc(now - last); last = now;
  lv_timer_handler();
  if (webUiStarted) webServer.handleClient();
  handleWebActions();
  if (githubRefreshRequested && !githubPollRunning && WiFi.isConnected()) {
    githubRefreshRequested = false; githubPollRunning = true;
    if (xTaskCreate(githubPollTask, "githubPoll", 8192, nullptr, 1, nullptr) != pdPASS) githubPollRunning = false;
  }
  delay(5);
}