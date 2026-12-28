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

static void calculatorRun(lv_event_t *e) {
  lv_obj_t *area=(lv_obj_t *)lv_event_get_user_data(e);
  const char *p=lv_textarea_get_text(area);
  char *end=nullptr; double a=strtod(p,&end);
  while(*end==' ') end++;
  char op=*end++;
  while(*end==' ') end++;
  double b=strtod(end,&end), result=0; bool ok=true;
  switch(op) { case '+':result=a+b;break; case '-':result=a-b;break; case '*':case 'x':result=a*b;break; case '/':if(b==0)ok=false;else result=a/b;break; default:ok=false; }
  char out[64]; if(ok) snprintf(out,sizeof(out),"= %.8g",result); else snprintf(out,sizeof(out),"Use: 12 + 3 (or -, *, /)");
  lv_obj_t *label=(lv_obj_t *)lv_event_get_user_data(e);
  (void)label;
  lv_obj_t *resultLabel=(lv_obj_t *)lv_event_get_user_data(e);
  (void)resultLabel;
  lv_obj_t *parent=lv_obj_get_parent(area);
  lv_obj_t *outLabel=(lv_obj_t *)lv_obj_get_child(parent,2);
  if(outLabel) lv_label_set_text(outLabel,out);
}

static void showCalculator() {
  clearBody(); styleMinimalPage();
  lv_obj_t *title=makeLabel(body,"Calculator",20,0xF3F6FC); lv_obj_set_pos(title,8,4);
  lv_obj_t *area=lv_textarea_create(body); lv_obj_set_pos(area,8,38); lv_obj_set_size(area,SCREEN_W-28,40);
  lv_textarea_set_one_line(area,true); lv_textarea_set_placeholder_text(area,"12 + 3");
  lv_obj_set_style_bg_color(area,lv_color_hex(0x172438),0); lv_obj_set_style_text_color(area,lv_color_hex(0xFFFFFF),0);
  lv_obj_t *result=makeLabel(body,"Enter an expression",14,0x8EE0BD); lv_obj_set_pos(result,8,88);
  lv_obj_t *calc=makeButton(body,"Calculate",[](lv_event_t *e) {
    lv_obj_t *area=(lv_obj_t *)lv_event_get_user_data(e);
    const char *p=lv_textarea_get_text(area); char *end=nullptr; double a=strtod(p,&end);
    while(*end==' ')end++; char op=*end++; while(*end==' ')end++; double b=strtod(end,&end),v=0; bool ok=true;
    switch(op){case '+':v=a+b;break;case '-':v=a-b;break;case '*':case 'x':v=a*b;break;case '/':if(b==0)ok=false;else v=a/b;break;default:ok=false;}
    char out[64]; if(ok)snprintf(out,sizeof(out),"= %.8g",v);else snprintf(out,sizeof(out),"Use: 12 + 3 (or -, *, /)");
    lv_label_set_text((lv_obj_t *)lv_event_get_user_data(e),out);
  },result,110,34);
  lv_obj_set_pos(calc,8,116); styleMinimalButton(calc);
  // Rebind the result label as the second event parameter through a small callback.
  lv_obj_add_event_cb(calc,[](lv_event_t *e) {
    lv_obj_t *btn=(lv_obj_t *)lv_event_get_target(e);
    lv_obj_t *area=(lv_obj_t *)lv_event_get_user_data(e);
    lv_obj_t *label=(lv_obj_t *)lv_obj_get_child(lv_obj_get_parent(btn),2);
    const char *p=lv_textarea_get_text(area); char *end=nullptr; double a=strtod(p,&end);
    while(*end==' ')end++; char op=*end++; while(*end==' ')end++; double b=strtod(end,&end),v=0; bool ok=true;
    switch(op){case '+':v=a+b;break;case '-':v=a-b;break;case '*':case 'x':v=a*b;break;case '/':if(b==0)ok=false;else v=a/b;break;default:ok=false;}
    char out[64]; if(ok)snprintf(out,sizeof(out),"= %.8g",v);else snprintf(out,sizeof(out),"Use: 12 + 3");
    lv_label_set_text(label,out);
  },LV_EVENT_CLICKED,area);
  lv_obj_t *back=makeButton(body,"Back to apps",[](lv_event_t *) { showAppLauncher(); },nullptr,110,30);
  lv_obj_set_pos(back,8,168); styleMinimalButton(back);
}

static void showMoreSettings() {
  clearBody();
  styleMinimalPage();

  // Use explicit coordinates instead of nested LVGL flex containers.
  // This keeps every control separated on the 320x240 CYD and allows
  // the page to scroll vertically when the full list is taller than the screen.
  lv_obj_set_scroll_dir(body, LV_DIR_VER);
  lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_pad_all(body, 8, 0);

  lv_obj_t *title = makeLabel(body, "Some more", 20);
  lv_obj_set_pos(title, 8, 5);

  lv_obj_t *accentTitle = makeLabel(body, "Accent color", 13, DIM);
  lv_obj_set_pos(accentTitle, 8, 34);
  const uint32_t colors[] = {0x3478F6, 0x13A889, 0xA45CE6, 0xE58B35, 0xE45D78, 0xE8EAF0};
  const char *names[] = {"Blue", "Mint", "Violet", "Amber", "Rose", "White"};
  for (uint8_t i = 0; i < 6; ++i) {
    lv_obj_t *b = makeButton(body, names[i], [](lv_event_t *e) {
      saveAccent((uint32_t)(uintptr_t)lv_event_get_user_data(e));
      showSettings();
    }, (void *)(uintptr_t)colors[i], 88, 28);
    lv_obj_set_pos(b, 8 + (i % 3) * 96, 54 + (i / 3) * 34);
  }

  lv_obj_t *wallTitle = makeLabel(body, "Background", 13, DIM);
  lv_obj_set_pos(wallTitle, 8, 128);
  const uint32_t walls[] = {0x101827, 0x111318, 0x18243A, 0x251A30, 0x102923};
  const char *wallNames[] = {"Midnight", "Charcoal", "Ocean", "Plum", "Forest"};
  for (uint8_t i = 0; i < 5; ++i) {
    lv_obj_t *b = makeButton(body, wallNames[i], [](lv_event_t *e) {
      saveWallpaper((uint32_t)(uintptr_t)lv_event_get_user_data(e));
      showSettings();
    }, (void *)(uintptr_t)walls[i], 88, 28);
    lv_obj_set_pos(b, 8 + (i % 3) * 96, 148 + (i / 3) * 34);
  }

  lv_obj_t *brightnessTitle = makeLabel(body, "Brightness", 13, DIM);
  lv_obj_set_pos(brightnessTitle, 8, 222);
  lv_obj_t *slider = lv_slider_create(body);
  lv_obj_set_pos(slider, 10, 244);
  lv_obj_set_size(slider, SCREEN_W - 38, 18);
  lv_slider_set_range(slider, 20, 255);
  lv_slider_set_value(slider, backlightLevel, LV_ANIM_OFF);
  lv_obj_add_event_cb(slider, [](lv_event_t *e) {
    backlightLevel = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
    ledcWrite(7, backlightLevel);
    prefs.begin("diy-phone", false);
    prefs.putUChar("bright", backlightLevel);
    prefs.end();
  }, LV_EVENT_VALUE_CHANGED, nullptr);

  lv_obj_t *anim = makeButton(body, animationsEnabled ? "Animations: ON" : "Animations: OFF",
    [](lv_event_t *) {
      animationsEnabled = !animationsEnabled;
      prefs.begin("diy-phone", false);
      prefs.putBool("anim", animationsEnabled);
      prefs.end();
      showSettings();
    }, nullptr, 138, 30);
  lv_obj_set_pos(anim, 8, 274);

  lv_obj_t *time = makeButton(body, use24Hour ? "24-hour time" : "12-hour time",
    [](lv_event_t *) {
      use24Hour = !use24Hour;
      prefs.begin("diy-phone", false);
      prefs.putBool("24h", use24Hour);
      prefs.end();
      showSettings();
    }, nullptr, 138, 30);
  lv_obj_set_pos(time, 154, 274);

  lv_obj_t *back = makeButton(body, "Back to home", [](lv_event_t *) {
    showHome();
  }, nullptr, 120, 30);
  lv_obj_set_pos(back, 8, 312);
}
static String weatherEncode(String value) {
  value.trim();
  value.replace(" ", "%20");
  value.replace(",", "%2C");
  return value;
}

static void weatherSearchEvent(lv_event_t *e) {
  lv_obj_t *ta = (lv_obj_t *)lv_event_get_user_data(e);
  String city = lv_textarea_get_text(ta);
  city.trim();
  if (!city.length()) return;
  clearBody();
  makeLabel(body, "Searching location...", 18);
  if(WiFi.isConnected()){if(!webUiStarted)startWebUi();webServer.handleClient();}
  handleWebActions();
  lv_timer_handler();

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  String url = "https://geocoding-api.open-meteo.com/v1/search?name=" + weatherEncode(city) + "&count=1&language=en&format=json";
  if (!http.begin(client, url)) {
    makeLabel(body, "Could not start location search.", 12, RED);
    makeButton(body, "Back", [](lv_event_t *) { showWeather(); }, nullptr, 90, 30);
    return;
  }
  int code = http.GET();
  String payload = code == HTTP_CODE_OK ? http.getString() : "";
  http.end();

  int results = payload.indexOf("\"results\"");
  int first = payload.indexOf('{', results);
  int last = payload.indexOf('}', first);
  if (payload.length() && results >= 0 && first >= 0 && last > first) {
    String item = payload.substring(first, last + 1);
    auto readValue = [&](const char *key) -> String {
      String marker = String("\"") + key + "\":";
      int p = item.indexOf(marker);
      if (p < 0) return "";
      p += marker.length();
      while (p < (int)item.length() && item[p] == ' ') ++p;
      if (item[p] == '"') {
        int q = item.indexOf('"', p + 1);
        return q > p ? item.substring(p + 1, q) : "";
      }
      int q = p;
      while (q < (int)item.length() && (isDigit(item[q]) || item[q] == '-' || item[q] == '.')) ++q;
      return item.substring(p, q);
    };
    String lat = readValue("latitude");
    String lon = readValue("longitude");
    String name = readValue("name");
    String country = readValue("country");
    if (lat.length() && lon.length() && name.length()) {
      weatherLatitude = lat.toDouble();
      weatherLongitude = lon.toDouble();
      weatherLocation = name + (country.length() ? ", " + country : "");
      prefs.begin("diy-phone", false);
      prefs.putString("weatherCity", weatherLocation);
      prefs.putDouble("weatherLat", weatherLatitude);
      prefs.putDouble("weatherLon", weatherLongitude);
      prefs.end();
      showWeather();
      return;
    }
  }
  makeLabel(body, "Location not found. Check spelling and try again.", 12, RED);
  makeButton(body, "Try again", [](lv_event_t *) { showWeather(); }, nullptr, 110, 30);
  makeButton(body, "Home", [](lv_event_t *) { showHome(); }, nullptr, 90, 30);
}

static void showWeatherLocationEditor() {
  clearBody();
  makeLabel(body, "Change weather location", 18);
  makeLabel(body, "Enter a city or town name", 12, DIM);
  lv_obj_t *ta = lv_textarea_create(body);
  lv_obj_set_width(ta, SCREEN_W - 20);
  lv_obj_set_height(ta, 38);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_placeholder_text(ta, "e.g. Chiang Mai");
  lv_obj_align(ta, LV_ALIGN_TOP_MID, 0, 38);
  keyboard = lv_keyboard_create(body);
  lv_obj_set_size(keyboard, SCREEN_W - 12, 112);
  lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, -4);
  lv_keyboard_set_textarea(keyboard, ta);
  makeButton(body, "Search & save", weatherSearchEvent, ta, 128, 30);
  makeButton(body, "Cancel", [](lv_event_t *) { showWeather(); }, nullptr, 82, 30);
}

static void showWeather() {
  clearBody();
  makeLabel(body, "Weather", 20);
  makeLabel(body, weatherLocation.c_str(), 13, DIM);
  makeButton(body, "Change location", [](lv_event_t *) { showWeatherLocationEditor(); }, nullptr, 145, 30);
  if (!WiFi.isConnected()) {
    makeLabel(body, "Connect to Wi-Fi to load weather.", 13, DIM);
    makeButton(body, "Open Wi-Fi", [](lv_event_t *) { showWifi(); }, nullptr, 110, 32);
    makeButton(body, "Back", [](lv_event_t *) { showHome(); }, nullptr, 90, 30);
    return;
  }
  makeLabel(body, "Loading current conditions...", 13, DIM);
  lv_timer_handler();
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(weatherLatitude, 4) +
    "&longitude=" + String(weatherLongitude, 4) +
    "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m&timezone=auto";
  if (http.begin(client, url)) {
    int code = http.GET();
    String payload = code == HTTP_CODE_OK ? http.getString() : "";
    http.end();
    if (payload.length()) {
      int p = payload.indexOf("\"current\":");
      String current = p >= 0 ? payload.substring(p) : payload;
      auto readNum = [&](const char *key) -> String {
        String k = String("\"") + key + "\":";
        int i = current.indexOf(k); if (i < 0) return "--";
        i += k.length(); int e = i;
        while (e < (int)current.length() && (isDigit(current[e]) || current[e]=='-' || current[e]=='.')) ++e;
        return current.substring(i,e);
      };
      String temp = readNum("temperature_2m");
      String humidity = readNum("relative_humidity_2m");
      String wind = readNum("wind_speed_10m");
      String codeText = readNum("weather_code");
      makeLabel(body, (temp + " C").c_str(), 28, WHITE);
      makeLabel(body, (String("Humidity: ") + humidity + "%").c_str(), 14, DIM);
      makeLabel(body, (String("Wind: ") + wind + " km/h").c_str(), 14, DIM);
      makeLabel(body, (String("Weather code: ") + codeText).c_str(), 12, DIM);
    } else makeLabel(body, "Weather request failed. Try again.", 13, RED);
  } else makeLabel(body, "Could not start weather request.", 13, RED);
  makeButton(body, "Refresh", [](lv_event_t *) { showWeather(); }, nullptr, 100, 30);
  makeButton(body, "Back", [](lv_event_t *) { showHome(); }, nullptr, 90, 30);
}
static void nextClockEvent(lv_event_t *) {
  clockFace = (clockFace + 1) % 3;
  prefs.begin("diy-phone", false); prefs.putUChar("face", clockFace); prefs.end();
  showClock();
}

static void clockTick(lv_timer_t *) {
  if (!body) return;
  setStatus();
}

static void adjustManualTime(lv_event_t *e) {
  const intptr_t delta = (intptr_t)lv_event_get_user_data(e);
  if (delta >= 100) manualMinute = (manualMinute + (int)(delta - 100) + 60) % 60;
  else if (delta <= -100) manualMinute = (manualMinute - (int)(-delta - 100) + 60) % 60;
  else manualHour = (manualHour + (int)delta + 24) % 24;
  showManualTime();
}

static void applyManualTime(lv_event_t *) {
  struct tm ti = {};
  if (!getLocalTime(&ti, 5)) { ti.tm_year = 126; ti.tm_mon = 0; ti.tm_mday = 1; }
  ti.tm_hour = manualHour;
  ti.tm_min = manualMinute;
  ti.tm_sec = 0;
  ti.tm_isdst = -1;
  const time_t epoch = mktime(&ti);
  struct timeval tv = { epoch, 0 };
  settimeofday(&tv, nullptr);
  prefs.begin("diy-phone", false);
  prefs.putLong64("manualEpoch", (int64_t)epoch);
  prefs.end();
  showClock();
}

static void showManualTime() {
  clearBody();
  styleMinimalPage();
  lv_obj_t *title = makeLabel(body, "Set time manually", 20, 0xF3F6FC);
  lv_obj_set_pos(title, 8, 6);
  char value[16];
  snprintf(value, sizeof(value), "%02d:%02d", manualHour, manualMinute);
  lv_obj_t *clock = makeLabel(body, value, 32, 0xFFFFFF);
  lv_obj_set_width(clock, SCREEN_W - 24);
  lv_obj_set_style_text_align(clock, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(clock, 12, 48);
  lv_obj_t *hourLabel = makeLabel(body, "HOUR", 11, DIM);
  lv_obj_set_pos(hourLabel, 48, 84);
  lv_obj_t *hourMinus = makeButton(body, "-", adjustManualTime, (void *)(intptr_t)-1, 54, 38);
  lv_obj_set_pos(hourMinus, 34, 102); styleMinimalButton(hourMinus);
  lv_obj_t *hourPlus = makeButton(body, "+", adjustManualTime, (void *)(intptr_t)1, 54, 38);
  lv_obj_set_pos(hourPlus, 94, 102); styleMinimalButton(hourPlus);
  lv_obj_t *minLabel = makeLabel(body, "MINUTE", 11, DIM);
  lv_obj_set_pos(minLabel, 190, 84);
  lv_obj_t *minMinus = makeButton(body, "-", adjustManualTime, (void *)(intptr_t)-101, 54, 38);
  lv_obj_set_pos(minMinus, 176, 102); styleMinimalButton(minMinus);
  lv_obj_t *minPlus = makeButton(body, "+", adjustManualTime, (void *)(intptr_t)101, 54, 38);
  lv_obj_set_pos(minPlus, 236, 102); styleMinimalButton(minPlus);
  lv_obj_t *apply = makeButton(body, "Apply time", applyManualTime, nullptr, 132, 38);
  lv_obj_set_pos(apply, (SCREEN_W - 132) / 2, 154); styleMinimalButton(apply);
  lv_obj_t *back = makeButton(body, "Cancel", [](lv_event_t *) { showClock(); }, nullptr, 100, 32);
  lv_obj_set_pos(back, (SCREEN_W - 100) / 2, 198); styleMinimalButton(back);
}

static void showClock() {
  clearBody();
  styleMinimalPage();
  struct tm ti;
  char timeBuf[16] = "--:--:--", dateBuf[32] = "Waiting for time...";
  if (getLocalTime(&ti, 10)) {
    strftime(timeBuf, sizeof(timeBuf), use24Hour ? "%H:%M:%S" : "%I:%M:%S %p", &ti);
    strftime(dateBuf, sizeof(dateBuf), "%a, %d %b %Y", &ti);
  }
  lv_obj_t *clock = makeLabel(body, timeBuf, 28, 0xFFFFFF);
  lv_obj_set_width(clock, SCREEN_W - 20);
  lv_obj_set_style_text_align(clock, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(clock, 10, 12);
  lv_obj_t *date = makeLabel(body, dateBuf, 13, DIM);
  lv_obj_set_width(date, SCREEN_W - 20);
  lv_obj_set_style_text_align(date, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(date, 10, 52);
  lv_obj_t *manual = makeButton(body, "Set time manually", [](lv_event_t *) {
    struct tm now;
    if (getLocalTime(&now, 5)) { manualHour = now.tm_hour; manualMinute = now.tm_min; }
    showManualTime();
  }, nullptr, SCREEN_W - 32, 36);
  lv_obj_set_pos(manual, 8, 82); styleMinimalButton(manual);
  lv_obj_t *face = makeButton(body, "Change face", nextClockEvent, nullptr, 88, 32);
  lv_obj_set_pos(face, 8, 128); styleMinimalButton(face);
  lv_obj_t *timer = makeButton(body, "Start 5-min timer", [](lv_event_t *) {
    timerDuration = 300; timerEpoch = millis()/1000; timerRunning = true; showClock();
  }, nullptr, 128, 32);
  lv_obj_set_pos(timer, 104, 128); styleMinimalButton(timer);
  lv_obj_t *stop = makeButton(body, "Stop timer", [](lv_event_t *) { timerRunning = false; showClock(); }, nullptr, 88, 32);
  lv_obj_set_pos(stop, 8, 168); styleMinimalButton(stop);
  lv_obj_t *watch = makeButton(body, stopwatchRunning ? "Stop stopwatch" : "Start stopwatch", [](lv_event_t *) {
    if (!stopwatchRunning) { stopwatchStart = millis(); stopwatchRunning = true; }
    else stopwatchRunning = false;
    showClock();
  }, nullptr, 150, 32);
  lv_obj_set_pos(watch, 104, 168); styleMinimalButton(watch);
  if (stopwatchRunning || timerRunning) {
    clockExtraLabel = makeLabel(body, stopwatchRunning ? "Stopwatch running" : "Timer running", 12, GREEN);
    lv_obj_set_pos(clockExtraLabel, 8, 208);
  }
}

static bool callRouter(LabDevice &d, bool block) {
  if (!ROUTER_CONTROL_URL[0]) return false;
  String url = ROUTER_CONTROL_URL;
  url.replace("{ip}", d.ip); url.replace("{mac}", d.mac);
  url.replace("{action}", block ? "block" : "unblock");
  HTTPClient http;
  http.setTimeout(3500);
  if (!http.begin(url)) return false;
  http.addHeader("Content-Type", "application/json");
  if (ROUTER_BEARER_TOKEN[0]) http.addHeader("Authorization", String("Bearer ") + ROUTER_BEARER_TOKEN);
  String bodyJson = String("{\"ip\":\"") + d.ip + "\",\"mac\":\"" + d.mac + "\",\"action\":\"" + (block ? "block" : "unblock") + "\"}";
  int code = http.POST(bodyJson);
  http.end();
  return code >= 200 && code < 300;
}

static void deviceToggleEvent(lv_event_t *e) {
  LabDevice *d = (LabDevice *)lv_event_get_user_data(e);
  bool desired = !d->blocked;
  if (callRouter(*d, desired)) d->blocked = desired;
  showNetworkPause();
}

static void showNetworkPause() {
  clearBody();
  makeLabel(body, "Network device pause", 18);
  makeLabel(body, "Configured lab devices only", 12, DIM);
  for (auto &d : labDevices) {
    String label = String(d.name) + "  " + d.ip + (d.blocked ? "  [BLOCKED]" : "  [ALLOWED]");
    makeLabel(body, label.c_str(), 12, d.blocked ? RED : WHITE);
    makeButton(body, d.blocked ? "Unblock device" : "Pause internet", deviceToggleEvent, &d, 170, 32);
  }
  if (!ROUTER_CONTROL_URL[0]) makeLabel(body, "Set ROUTER_CONTROL_URL in src/main.cpp to your router's documented API endpoint. No device is changed until configured.", 11, DIM);
}

static void mediaButton(lv_event_t *e) {
  uint16_t usage = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
  sendConsumer(usage);
}
static void mouseLeft(lv_event_t *) { sendMouse(0,0,1); sendMouse(0,0,0); }
static void mouseRight(lv_event_t *) { sendMouse(0,0,2); sendMouse(0,0,0); }

static void showCompanion() {
  clearBody();
  makeLabel(body, "DIY Phone • Companion", 18);
  makeButton(body, "Media", [](lv_event_t *) { showCompanion(); }, nullptr, 90, 30);
  makeButton(body, "Trackpad", [](lv_event_t *) {
    clearBody(); makeLabel(body, "Trackpad", 18);
    makeLabel(body, "Drag on the screen to move pointer. Tap to click.", 12, DIM);
    makeButton(body, "Left click", mouseLeft, nullptr, 120, 34);
    makeButton(body, "Right click", mouseRight, nullptr, 120, 34);
    makeButton(body, "Sensitivity -", [](lv_event_t *) { mouseSensitivity = max(1, mouseSensitivity-1); }, nullptr, 100, 30);
    makeButton(body, "Sensitivity +", [](lv_event_t *) { mouseSensitivity = min(10, mouseSensitivity+1); }, nullptr, 100, 30);
    makeButton(body, "Back", [](lv_event_t *) { showCompanion(); }, nullptr, 80, 28);
  }, nullptr, 90, 30);
  makeButton(body, "Keyboard", [](lv_event_t *) {
    clearBody(); makeLabel(body, "Keyboard", 18);
    lv_obj_t *ta = lv_textarea_create(body); lv_obj_set_width(ta, SCREEN_W-20); lv_obj_align(ta, LV_ALIGN_TOP_MID, 0, 30);
    keyboard = lv_keyboard_create(body); lv_obj_set_size(keyboard, SCREEN_W-12, 135); lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_keyboard_set_textarea(keyboard, ta);
    lv_obj_add_event_cb(keyboard, [](lv_event_t *ev) {
      if (lv_event_get_code(ev) != LV_EVENT_VALUE_CHANGED) return;
      uint16_t key = lv_btnmatrix_get_selected_btn(lv_event_get_target(ev));
      const char *txt = lv_btnmatrix_get_btn_text(lv_event_get_target(ev), key);
      if (txt && strlen(txt) == 1) {
        char c = txt[0];
        uint8_t code = (c >= 'a' && c <= 'z') ? (uint8_t)(c - 'a' + 4) : (c >= '1' && c <= '9') ? (uint8_t)(c - '1' + 30) : c == '0' ? 39 : 0;
        if (code) sendKey(code);
      }
    }, LV_EVENT_VALUE_CHANGED, nullptr);
  }, nullptr, 90, 30);
  makeLabel(body, "NTP clock", 12, DIM);
  struct tm ti; char b[16] = "--:--";
  if (getLocalTime(&ti, 10)) strftime(b, sizeof(b), "%H:%M", &ti);
  makeLabel(body, b, 28);
  makeButton(body, "Play / Pause", mediaButton, (void *)0x00CD, 90, 38);
  makeButton(body, "Previous", mediaButton, (void *)0x00B6, 90, 38);
  makeButton(body, "Next", mediaButton, (void *)0x00B5, 90, 38);
  makeButton(body, "Volume +", mediaButton, (void *)0x00E9, 90, 34);
  makeButton(body, "Volume -", mediaButton, (void *)0x00EA, 90, 34);
  makeButton(body, "Mute", mediaButton, (void *)0x00E2, 90, 34);
  makeButton(body, wifiYield ? "Resume Wi-Fi" : "Yield Wi-Fi", [](lv_event_t *) {
    wifiYield = !wifiYield;
    if (wifiYield) WiFi.setSleep(true);
    else WiFi.setSleep(false);
    showCompanion();
  }, nullptr, 120, 30);
}

static void animateTile(lv_obj_t *tile, uint32_t delayMs) {
  lv_obj_set_style_opa(tile, 0, 0);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, tile);
  lv_anim_set_values(&a, 0, 255);
  lv_anim_set_time(&a, 260);
  lv_anim_set_delay(&a, delayMs);
  lv_anim_set_exec_cb(&a, [](void *obj, int32_t value) {
    lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)value, 0);
  });
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

static void showFeatureDock() {
  makeButton(body, "Quick controls", [](lv_event_t *) { showControlCenter(); }, nullptr, 110, 28);
  makeButton(body, "Settings", [](lv_event_t *) { showSettings(); }, nullptr, 90, 28);
  makeButton(body, "Weather", [](lv_event_t *) { showWeather(); }, nullptr, 90, 28);
}

static void showFacePicker() {
  clearBody();
  makeLabel(body, "Choose a face", 20);
  const char *names[] = {"Modular", "Digital", "Weather", "Minimal"};
  for (uint8_t i=0; i<4; ++i) {
    makeButton(body, names[i], [](lv_event_t *e) {
      homeFace = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
      prefs.begin("diy-phone", false); prefs.putUChar("homeFace", homeFace); prefs.end();
      showHome();
    }, (void *)(uintptr_t)i, 132, 34);
  }
  makeLabel(body, "Dashboard profiles", 13, 0xF2D35C);
  makeButton(body, "Default", [](lv_event_t *) {
    homeFace=0; homeWidgetMode=0; githubWidgetEnabled=true; focusMode=false; homeClockStyle=0;
    saveAllSettings(); showHome();
  }, nullptr, 132, 30);
  makeButton(body, "Developer", [](lv_event_t *) {
    homeFace=0; homeWidgetMode=1; githubWidgetEnabled=true; focusMode=false; homeClockStyle=1;
    saveAllSettings(); showHome();
  }, nullptr, 132, 30);
  makeButton(body, "Media", [](lv_event_t *) {
    homeFace=1; homeWidgetMode=0; githubWidgetEnabled=false; focusMode=false; homeClockStyle=0;
    saveAllSettings(); showHome();
  }, nullptr, 132, 30);
  makeButton(body, "Focus", [](lv_event_t *) {
    homeFace=3; homeWidgetMode=2; githubWidgetEnabled=false; focusMode=true; homeClockStyle=1;
    saveAllSettings(); showHome();
  }, nullptr, 132, 30);
  makeLabel(body, "Swipe left / right to switch faces", 11, DIM);
  makeButton(body, "Done", [](lv_event_t *) { showHome(); }, nullptr, 90, 28);
}
static void showWidgetCustomizer(uint8_t widget) {
  clearBody();
  makeLabel(body, widget==0?"Clock widget":widget==1?"Weather widget":widget==3?"GitHub LIVE widget":"Info widget", 18);
  if (widget == 3) {
    makeLabel(body, "Show recent commits and Actions status on your modular clock face.", 11, DIM);
    makeButton(body, githubWidgetEnabled ? "Hide GitHub widget" : "Show GitHub widget", [](lv_event_t *) {
      githubWidgetEnabled = !githubWidgetEnabled;
      prefs.begin("diy-phone", false); prefs.putBool("ghWidget", githubWidgetEnabled); prefs.end();
      showHome();
    }, nullptr, 190, 32);
    makeButton(body, "Open GitHub LIVE details", [](lv_event_t *) { showGithubLive(); }, nullptr, 190, 32);
    makeButton(body, "Refresh now", [](lv_event_t *) {
      githubRefreshRequested = true;
      makeLabel(body, "Refresh requested", 11, GREEN);
    }, nullptr, 130, 30);
  } else if (widget == 0) {
    makeLabel(body, "Clock style", 12, DIM);
    makeButton(body, "Digital", [](lv_event_t *) { homeClockStyle=0; showHome(); }, nullptr, 90, 30);
    makeButton(body, "Minimal", [](lv_event_t *) { homeClockStyle=1; showHome(); }, nullptr, 90, 30);
    makeButton(body, "Analog-style", [](lv_event_t *) { homeClockStyle=2; showHome(); }, nullptr, 110, 30);
  } else {
    makeLabel(body, "Widget content", 12, DIM);
    makeButton(body, "Weather", [](lv_event_t *) { homeWidgetMode=0; showHome(); }, nullptr, 90, 30);
    makeButton(body, "System status", [](lv_event_t *) { homeWidgetMode=1; showHome(); }, nullptr, 110, 30);
    makeButton(body, "Date", [](lv_event_t *) { homeWidgetMode=2; showHome(); }, nullptr, 90, 30);
  }
  makeLabel(body, "Widget color", 12, DIM);
  const uint32_t colors[] = {0xEAF3FF,0xF2D35C,0x85C8FF,0x8EE0BD,0xD6A6FF,0xFF9EAA};
  const char *names[] = {"White","Gold","Blue","Mint","Violet","Rose"};
  for (uint8_t i=0;i<6;i++) makeButton(body,names[i],[](lv_event_t *e){
    homeFaceColor=(uint32_t)(uintptr_t)lv_event_get_user_data(e);
    prefs.begin("diy-phone",false); prefs.putUInt("faceColor",homeFaceColor); prefs.end(); showHome();
  },(void *)(uintptr_t)colors[i],82,28);
  makeButton(body, "Done", [](lv_event_t *) { showHome(); }, nullptr, 90, 28);
}
static void homeGestureEvent(lv_event_t *e) {
  if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) { showFacePicker(); return; }
  if (lv_event_get_code(e) != LV_EVENT_GESTURE) return;
  lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_get_act());
  if (dir == LV_DIR_LEFT) { homeFace=(homeFace+1)%4; showHome(); }
  else if (dir == LV_DIR_RIGHT) { homeFace=(homeFace+3)%4; showHome(); }
  else if (dir == LV_DIR_TOP) showAppLauncher();
  else if (dir == LV_DIR_BOTTOM) showControlCenter();
}

static void aiRequestTask(void *parameter) {
  char *prompt = (char *)parameter;
  String question(prompt ? prompt : "");
  free(prompt);
  String key = aiApiKey;
  String model = aiModel;
  String answer;
  if (!WiFi.isConnected()) {
    answer = "Connect the CYD to Wi-Fi before using AI.";
  } else if (!key.length()) {
    answer = "No OpenRouter API key is saved. Open the Web UI and configure AI.";
  } else {
    WiFiClientSecure client;
    client.setInsecure(); // OpenRouter HTTPS; certificate validation is not enabled in this firmware.
    HTTPClient http;
    http.setTimeout(25000);
    if (http.begin(client, "https://openrouter.ai/api/v1/chat/completions")) {
      http.addHeader("Authorization", "Bearer " + key);
      http.addHeader("Content-Type", "application/json");
      http.addHeader("HTTP-Referer", "https://beluuwuleo1.github.io/Diy-phone/");
      http.addHeader("X-Title", "DIY Phone CYD");
      DynamicJsonDocument requestDoc(2048);
      requestDoc["model"] = model;
      requestDoc["max_tokens"] = 350;
      JsonArray messages = requestDoc.createNestedArray("messages");
      JsonObject systemMessage = messages.createNestedObject();
      systemMessage["role"] = "system";
      systemMessage["content"] = "You are the helpful assistant built into DIY Phone. Keep answers concise and clear for a small screen.";
      JsonObject userMessage = messages.createNestedObject();
      userMessage["role"] = "user";
      userMessage["content"] = question;
      String requestBody;
      serializeJson(requestDoc, requestBody);
      int code = http.POST(requestBody);
      String payload = http.getString();
      if (code == HTTP_CODE_OK) {
        DynamicJsonDocument responseDoc(12000);
        if (deserializeJson(responseDoc, payload) == DeserializationError::Ok) {
          const char *content = responseDoc["choices"][0]["message"]["content"] | "";
          answer = content;
          if (!answer.length()) answer = "The model returned an empty response.";
        } else answer = "Could not read the OpenRouter response.";
      } else {
        DynamicJsonDocument errorDoc(2048);
        String detail = "OpenRouter HTTP " + String(code);
        if (deserializeJson(errorDoc, payload) == DeserializationError::Ok) {
          const char *message = errorDoc["error"]["message"] | "";
          if (message[0]) detail += ": " + String(message);
        }
        answer = detail;
      }
      http.end();
    } else answer = "Could not start secure OpenRouter connection.";
  }
  portENTER_CRITICAL(&githubMux);
  strncpy(aiAnswerBuffer, answer.c_str(), sizeof(aiAnswerBuffer)-1);
  aiAnswerBuffer[sizeof(aiAnswerBuffer)-1] = 0;
  strncpy(aiStatusBuffer, "Response received", sizeof(aiStatusBuffer)-1);
  aiStatusBuffer[sizeof(aiStatusBuffer)-1] = 0;
  aiBusy = false;
  aiResultReady = true;
  portEXIT_CRITICAL(&githubMux);
  vTaskDelete(nullptr);
}

static void aiSendEvent(lv_event_t *event) {
  lv_obj_t *textarea = (lv_obj_t *)lv_event_get_user_data(event);
  if (aiBusy) return;
  const char *typed = textarea ? lv_textarea_get_text(textarea) : "";
  if (!typed || !typed[0]) return;
  char *prompt = (char *)malloc(512);
  if (!prompt) return;
  strncpy(prompt, typed, 511); prompt[511] = 0;
  portENTER_CRITICAL(&githubMux);
  strncpy(aiPromptBuffer, prompt, sizeof(aiPromptBuffer)-1);
  aiPromptBuffer[sizeof(aiPromptBuffer)-1] = 0;
  strncpy(aiStatusBuffer, "Thinking…", sizeof(aiStatusBuffer)-1);
  aiStatusBuffer[sizeof(aiStatusBuffer)-1] = 0;
  aiBusy = true; aiResultReady = false;
  portEXIT_CRITICAL(&githubMux);
  if (xTaskCreate(aiRequestTask, "openrouterAI", 8192, prompt, 1, nullptr) != pdPASS) {
    free(prompt);
    aiBusy = false;
    strncpy(aiStatusBuffer, "Could not start AI task", sizeof(aiStatusBuffer)-1);
  }
}

static void showAIApp() {
  clearBody();
  lv_obj_t *title = makeLabel(body, "OpenRouter AI", 19); lv_obj_set_pos(title, 8, 2);
  lv_obj_t *modelLabel = makeLabel(body, aiApiKey.length() ? aiModel.c_str() : "Configure API key in Web UI", 10, aiApiKey.length() ? GREEN : 0xF2D35C); lv_obj_set_pos(modelLabel, 8, 25);
  aiStatusLabel = makeLabel(body, aiStatusBuffer, 10, DIM); lv_obj_set_pos(aiStatusLabel, 8, 43);
  aiResponseLabel = makeLabel(body, aiAnswerBuffer, 12, WHITE);
  lv_obj_set_pos(aiResponseLabel, 8, 61);
  lv_obj_set_width(aiResponseLabel, SCREEN_W-20);
  lv_label_set_long_mode(aiResponseLabel, LV_LABEL_LONG_WRAP);
  lv_obj_set_height(aiResponseLabel, 48);
  lv_obj_set_style_text_line_space(aiResponseLabel, 1, 0);
  lv_obj_t *question = lv_textarea_create(body);
  lv_obj_set_size(question, SCREEN_W-104, 34);
  lv_obj_set_pos(question, 8, 112);
  lv_textarea_set_one_line(question, true);
  lv_textarea_set_max_length(question, 500);
  lv_textarea_set_placeholder_text(question, "Ask AI…");
  keyboard = lv_keyboard_create(body);
  lv_obj_set_size(keyboard, SCREEN_W-12, 66);
  lv_obj_set_pos(keyboard, 6, 145);
  lv_keyboard_set_textarea(keyboard, question);
  lv_obj_t *send = makeButton(body, "Send", aiSendEvent, question, 78, 32); lv_obj_set_pos(send, SCREEN_W-88, 112);
}

static void showYTMusicRemote() {
  clearBody();
  makeLabel(body, "YT Music Remote", 19);
  makeLabel(body, bleConnected ? "Phone connected via Companion" : "Connect phone in Bluetooth / Companion", 11, bleConnected ? GREEN : DIM);
  makeLabel(body, "Playback controls", 12, DIM);
  makeButton(body, "|◀ Previous", mediaButton, (void *)0x00B6, 145, 34);
  makeButton(body, "▶ / Ⅱ  Play / Pause", mediaButton, (void *)0x00CD, 170, 38);
  makeButton(body, "Next ▶|", mediaButton, (void *)0x00B5, 145, 34);
  makeLabel(body, "Volume", 12, DIM);
  makeButton(body, "Volume +", mediaButton, (void *)0x00E9, 100, 30);
  makeButton(body, "Volume -", mediaButton, (void *)0x00EA, 100, 30);
  makeButton(body, "Mute", mediaButton, (void *)0x00E2, 80, 30);
  makeLabel(body, "Open YouTube Music on your phone first.", 10, DIM);
  makeLabel(body, "Pair your Bluetooth speaker with your PHONE.", 10, 0xF2D35C);
  makeLabel(body, "Ad-free playback requires YouTube Premium.", 10, DIM);
  makeButton(body, "Open Companion", [](lv_event_t *) { showCompanion(); }, nullptr, 145, 30);
  makeButton(body, "Back to Apps", [](lv_event_t *) { showAppLauncher(); }, nullptr, 110, 28);
}

static void startWebUi() {
  if (webUiStarted) return;
  webServer.on("/", HTTP_GET, [](){ webServer.send_P(200,"text/html; charset=utf-8",WEB_UI); });
  webServer.on("/api/remote/pair", HTTP_POST, [](){
    String pin = webServer.arg("pin");
    if ((int32_t)(millis() - remotePairLockedUntil) < 0) { webServer.send(429,"application/json","{\"ok\":false,\"message\":\"Pairing temporarily locked; try again later\"}"); return; }
    if (!remotePairPin || pin != String(remotePairPin)) {
      if (++remotePairFailures >= 5) { remotePairFailures = 0; remotePairLockedUntil = millis() + 60000UL; }
      webServer.send(403,"application/json","{\"ok\":false,\"message\":\"Pairing code incorrect\"}"); return;
    }
    remotePairFailures = 0;
    if (!mirrorFrame) mirrorFrame = (uint8_t *)calloc(MIRROR_W * MIRROR_H, 1);
    if (!mirrorFrame) { webServer.send(503,"application/json","{\"ok\":false,\"message\":\"Not enough free RAM for screen mirror\"}"); return; }
    remoteSessionToken = esp_random(); if (!remoteSessionToken) remoteSessionToken = 1;
    remoteSessionActive = true; remoteSessionAt = millis();
    lv_obj_invalidate(lv_scr_act());
    DynamicJsonDocument doc(128); doc["token"] = String(remoteSessionToken, HEX);
    String json; serializeJson(doc,json); webServer.send(200,"application/json",json);
  });
  webServer.on("/api/remote/frame", HTTP_GET, [](){
    if (!remoteSessionActive || webServer.arg("token") != String(remoteSessionToken, HEX) || !mirrorFrame) { webServer.send(403,"text/plain","Not paired"); return; }
    if ((uint32_t)(millis() - remoteSessionAt) > 300000UL) { remoteSessionActive=false; remoteSessionToken=0; remotePointerActive=false; free(mirrorFrame); mirrorFrame=nullptr; webServer.send(403,"text/plain","Remote session expired"); return; }
    remoteSessionAt = millis();
    WiFiClient client = webServer.client();
    client.printf("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: %u\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",(unsigned)(MIRROR_W*MIRROR_H));
    client.write(mirrorFrame, MIRROR_W * MIRROR_H);
  });
  webServer.on("/api/remote/input", HTTP_POST, [](){
    if (!remoteSessionActive || webServer.arg("token") != String(remoteSessionToken, HEX)) { webServer.send(403,"application/json","{\"ok\":false}"); return; }
    remotePointerX = constrain(webServer.arg("x").toInt(),0,SCREEN_W-1);
    remotePointerY = constrain(webServer.arg("y").toInt(),0,SCREEN_H-1);
    remotePointerDown = webServer.arg("down") == "1";
    remotePointerAt = millis(); remotePointerActive = remotePointerDown; remoteSessionAt = millis();
    webServer.send(200,"application/json","{\"ok\":true}");
  });
  webServer.on("/api/remote/disconnect", HTTP_POST, [](){
    if (webServer.arg("token") == String(remoteSessionToken, HEX)) {
      remoteSessionActive = false; remoteSessionToken = 0; remoteSessionAt = 0; remotePointerActive = false;
      if (mirrorFrame) { free(mirrorFrame); mirrorFrame = nullptr; }
    }
    webServer.send(200,"application/json","{\"ok\":true}");
  });
  webServer.on("/api/ai/config", HTTP_GET, [](){
    DynamicJsonDocument doc(256); doc["enabled"] = aiApiKey.length() > 0; doc["model"] = aiModel;
    String json; serializeJson(doc,json); webServer.send(200,"application/json",json);
  });
  webServer.on("/api/ai/config", HTTP_POST, [](){
    String key = webServer.arg("apiKey"); String model = webServer.arg("model"); model.trim();
    if (webServer.arg("clear") == "1") aiApiKey = "";
    else if (key.length()) { if (key.length() > 256) { webServer.send(400,"application/json","{\"ok\":false,\"message\":\"API key too long\"}"); return; } aiApiKey = key; }
    if (model.length()) { if (model.length() > 100 || model.indexOf(' ') >= 0) { webServer.send(400,"application/json","{\"ok\":false,\"message\":\"Invalid model ID\"}"); return; } aiModel = model; }
    prefs.begin("diy-phone",false); prefs.putString("aiKey",aiApiKey); prefs.putString("aiModel",aiModel); prefs.end();
    webServer.send(200,"application/json","{\"ok\":true,\"enabled\":" + String(aiApiKey.length() ? "true" : "false") + "}");
  });
  webServer.on("/api/status", HTTP_GET, [](){
    DynamicJsonDocument d(1024);
    d["ip"]=WiFi.isConnected()?WiFi.localIP().toString():"0.0.0.0"; d["wifi"]=WiFi.isConnected(); d["setupAp"]="DIY-Phone-Setup"; d["setupIp"]=WiFi.softAPIP().toString();
    d["ssid"]=WiFi.isConnected()?WiFi.SSID():""; d["rssi"]=WiFi.isConnected()?WiFi.RSSI():0;
    d["heap"]=ESP.getFreeHeap()/1024; uint32_t sec=millis()/1000;
    d["uptime"]=String(sec/3600)+"h "+String((sec/60)%60)+"m"; d["bt"]=btEnabled; d["bleConnected"]=bleConnected;
    d["city"]=weatherLocation; d["brightness"]=backlightLevel; d["accent"]=accentColor; d["wallpaper"]=wallpaperColor;
    d["widgetMode"]=homeWidgetMode; d["ghWidget"]=githubWidgetEnabled;
    String json; serializeJson(d,json); webServer.send(200,"application/json",json);
  });
  webServer.on("/api/ai/chat", HTTP_POST, [](){
    if (!aiApiKey.length()) { webServer.send(400,"application/json","{\"ok\":false,\"message\":\"Configure OpenRouter in Web UI first\"}"); return; }
    String question=webServer.arg("message"); question.trim();
    if (!question.length() || question.length()>500) { webServer.send(400,"application/json","{\"ok\":false,\"message\":\"Message must be 1–500 characters\"}"); return; }
    if (aiBusy) { webServer.send(409,"application/json","{\"ok\":false,\"message\":\"AI is busy\"}"); return; }
    char *prompt=(char*)malloc(512); if(!prompt){webServer.send(503,"application/json","{\"ok\":false}");return;}
    strncpy(prompt,question.c_str(),511);prompt[511]=0;
    aiBusy=true; aiResultReady=false;
    if(xTaskCreate(aiRequestTask,"openrouterAI",8192,prompt,1,nullptr)!=pdPASS){free(prompt);aiBusy=false;webServer.send(503,"application/json","{\"ok\":false}");return;}
    webServer.send(202,"application/json","{\"ok\":true,\"message\":\"Request started\"}");
  });
  webServer.on("/api/ai/status", HTTP_GET, [](){
    DynamicJsonDocument doc(3072); char answer[1200], status[96];
    portENTER_CRITICAL(&githubMux); strncpy(answer,aiAnswerBuffer,sizeof(answer)-1); answer[sizeof(answer)-1]=0; strncpy(status,aiStatusBuffer,sizeof(status)-1); status[sizeof(status)-1]=0; doc["busy"]=aiBusy; doc["status"]=status; doc["answer"]=answer; portEXIT_CRITICAL(&githubMux);
    String json; serializeJson(doc,json); webServer.send(200,"application/json",json);
  });
  webServer.on("/api/control", HTTP_POST, [](){
    String a=webServer.arg("action");
    if(a=="brightness") webBrightness=constrain(webServer.arg("value").toInt(),20,255);
    else if(a=="home") webAction=1; else if(a=="wifi") webAction=2; else if(a=="bluetooth") webAction=3;
    else if(a=="clock") webAction=4; else if(a=="companion") webAction=5; else if(a=="weather") webAction=6;
    else if(a=="monitor") webAction=7; else if(a=="reboot") webRebootPending=true;
    else if(a=="flipper") { webServer.send(501,"application/json","{\"ok\":false,\"message\":\"Flipper Mode is not in this firmware build yet\"}"); return; }
    webServer.send(200,"application/json","{\"ok\":true}");
  });
  webServer.on("/api/settings", HTTP_POST, [](){
    if(webServer.hasArg("accent")) accentColor=strtoul(webServer.arg("accent").c_str(),nullptr,16)&0xFFFFFF;
    if(webServer.hasArg("wallpaper")) wallpaperColor=strtoul(webServer.arg("wallpaper").c_str(),nullptr,16)&0xFFFFFF;
    if(webServer.hasArg("widgetMode")) homeWidgetMode=constrain(webServer.arg("widgetMode").toInt(),0,2);
    if(webServer.hasArg("ghWidget")) githubWidgetEnabled=(webServer.arg("ghWidget")=="1");
    saveAllSettings(); webServer.send(200,"application/json","{\"ok\":true}");
  });
  webServer.on("/api/weather", HTTP_POST, [](){
    String city=webServer.arg("city"); city.trim();
    if(!city.length() || !WiFi.isConnected()){webServer.send(400,"application/json","{\"message\":\"Enter a city and connect Wi-Fi first\"}");return;}
    WiFiClientSecure client; client.setInsecure(); HTTPClient http;
    String url="https://geocoding-api.open-meteo.com/v1/search?name="+weatherEncode(city)+"&count=1&language=en&format=json";
    if(!http.begin(client,url)){webServer.send(502,"application/json","{\"message\":\"Geocoding unavailable\"}");return;}
    int code=http.GET(); String payload=code==HTTP_CODE_OK?http.getString():""; http.end();
    DynamicJsonDocument doc(4096);
    if(deserializeJson(doc,payload) || !doc["results"].is<JsonArray>() || doc["results"].size()==0){webServer.send(404,"application/json","{\"message\":\"Location not found\"}");return;}
    JsonObject hit=doc["results"][0]; weatherLatitude=hit["latitude"]|0.0; weatherLongitude=hit["longitude"]|0.0;
    weatherLocation=String((const char*)(hit["name"]|""))+(hit["country"].is<const char*>()?String(", ")+String((const char*)hit["country"]):"");
    saveAllSettings(); webServer.send(200,"application/json","{\"message\":\"Weather location saved\"}");
  });
  webServer.on("/api/wifi/connect", HTTP_POST, [](){
    String ssid = webServer.arg("ssid"); String pass = webServer.arg("password");
    ssid.trim();
    if (!ssid.length() || ssid.length() > 32 || pass.length() > 63) {
      webServer.send(400, "application/json", "{\"ok\":false,\"message\":\"Enter a valid network name and password\"}");
      return;
    }
    prefs.begin("diy-phone", false);
    prefs.putString("ssid", ssid); prefs.putString("pass", pass);
    prefs.end();
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(ssid.c_str(), pass.c_str());
    webServer.send(202, "application/json", "{\"ok\":true,\"message\":\"Joining Wi-Fi. The setup hotspot will stay available.\"}");
  });
  webServer.on("/api/wifi/scan", HTTP_POST, [](){
    if(WiFi.scanComplete()==WIFI_SCAN_RUNNING){webServer.send(409,"application/json","{\"ok\":false}");return;}
    WiFi.scanDelete(); WiFi.scanNetworks(true,true); webServer.send(200,"application/json","{\"ok\":true}");
  });
  webServer.on("/api/wifi/results", HTTP_GET, [](){
    int n=WiFi.scanComplete(); DynamicJsonDocument doc(4096); JsonArray arr=doc.createNestedArray("networks");
    if(n>=0){for(int i=0;i<n && i<25;i++){JsonObject o=arr.createNestedObject();o["ssid"]=WiFi.SSID(i);o["rssi"]=WiFi.RSSI(i);o["secure"]=WiFi.encryptionType(i)!=WIFI_AUTH_OPEN;}WiFi.scanDelete();}
    doc["done"] = n != WIFI_SCAN_RUNNING;
    String json;serializeJson(doc,json);webServer.send(n==WIFI_SCAN_RUNNING?202:200,"application/json",json);
  });
  webServer.on("/api/github", HTTP_GET, [](){
    if (!githubPollRunning && WiFi.isConnected()) githubRefreshRequested = true;
    DynamicJsonDocument doc(1024); char status[72],detail[112];
    portENTER_CRITICAL(&githubMux);strncpy(status,githubBuildLine,sizeof(status)-1);status[sizeof(status)-1]=0;strncpy(detail,githubBuildDetail,sizeof(detail)-1);detail[sizeof(detail)-1]=0;
    doc["status"]=status;doc["detail"]=detail;JsonArray commits=doc.createNestedArray("commits");for(uint8_t i=0;i<githubCommitCount;i++)commits.add(githubCommitLines[i]);portEXIT_CRITICAL(&githubMux);
    String json;serializeJson(doc,json);webServer.send(200,"application/json",json);
  });
  webServer.on("/api/saved", HTTP_GET, [](){
    DynamicJsonDocument doc(1024);prefs.begin("diy-phone",true);
    doc["clockFace"]=prefs.getUChar("face",0);doc["homeFace"]=prefs.getUChar("homeFace",0);doc["widgetMode"]=prefs.getUChar("widgetMode",0);
    doc["githubWidget"]=prefs.getBool("ghWidget",true);doc["brightness"]=prefs.getUChar("bright",220);doc["accent"]=prefs.getUInt("accent",0x3478F6);
    doc["wallpaper"]=prefs.getUInt("wallpaper",0x101827);doc["use24Hour"]=prefs.getBool("24h",true);doc["animations"]=prefs.getBool("anim",true);
    doc["weatherCity"]=prefs.getString("weatherCity","Bangkok");doc["wifiSSID"]=prefs.getString("ssid","");prefs.end();
    String json;serializeJson(doc,json);webServer.send(200,"application/json",json);
  });
  webServer.on("/api/backup", HTTP_GET, [](){
    DynamicJsonDocument doc(2048);
    JsonObject settings = doc.createNestedObject("settings");
    prefs.begin("diy-phone", true);
    settings["clockFace"] = prefs.getUChar("face", 0);
    settings["homeFace"] = prefs.getUChar("homeFace", 0);
    settings["homeFaceColor"] = prefs.getUInt("faceColor", 0xEAF3FF);
    settings["githubWidget"] = prefs.getBool("ghWidget", true);
    settings["weatherCity"] = prefs.getString("weatherCity", "Bangkok");
    settings["weatherLatitude"] = prefs.getDouble("weatherLat", 13.7563);
    settings["weatherLongitude"] = prefs.getDouble("weatherLon", 100.5018);
    settings["widgetMode"] = prefs.getUChar("widgetMode", 0);
    settings["clockStyle"] = prefs.getUChar("clockStyle", 0);
    settings["mouseSensitivity"] = prefs.getInt("mouseSens", 3);
    settings["companionLandscape"] = prefs.getBool("compLand", true);
    settings["wifiYield"] = prefs.getBool("wifiYield", false);
    settings["timerDuration"] = prefs.getUInt("timerDur", 300);
    settings["monitorVisible"] = prefs.getBool("monitor", false);
    settings["focusMode"] = prefs.getBool("focus", false);
    settings["brightness"] = prefs.getUChar("bright", 220);
    settings["accent"] = prefs.getUInt("accent", 0x3478F6);
    settings["wallpaper"] = prefs.getUInt("wallpaper", 0x101827);
    settings["use24Hour"] = prefs.getBool("24h", true);
    settings["animations"] = prefs.getBool("anim", true);
    settings["screenUpsideDown"] = prefs.getBool("screenFlip", false);
    prefs.end();
    doc["format"] = "diy-phone-backup";
    doc["version"] = 1;
    doc["createdAt"] = (uint32_t)time(nullptr);
    String json; serializeJson(doc, json);
    webServer.send(200, "application/json", json);
  });
  webServer.on("/api/backup", HTTP_POST, [](){
    DynamicJsonDocument doc(2048);
    DeserializationError error = deserializeJson(doc, webServer.arg("plain"));
    if (error || doc["format"] != "diy-phone-backup" || (doc["version"] | 0) != 1 || !doc["settings"].is<JsonObject>()) {
      webServer.send(400, "application/json", "{\"ok\":false,\"message\":\"Invalid or unsupported backup file\"}");
      return;
    }
    JsonObject settings = doc["settings"].as<JsonObject>();
    prefs.begin("diy-phone", false);
    if (settings.containsKey("clockFace")) prefs.putUChar("face", constrain((int)settings["clockFace"], 0, 3));
    if (settings.containsKey("homeFace")) prefs.putUChar("homeFace", constrain((int)settings["homeFace"], 0, 3));
    if (settings.containsKey("homeFaceColor")) prefs.putUInt("faceColor", (uint32_t)settings["homeFaceColor"]);
    if (settings.containsKey("githubWidget")) prefs.putBool("ghWidget", settings["githubWidget"].as<bool>());
    if (settings.containsKey("weatherCity")) prefs.putString("weatherCity", settings["weatherCity"].as<String>().substring(0, 64));
    if (settings.containsKey("weatherLatitude")) prefs.putDouble("weatherLat", constrain((double)settings["weatherLatitude"], -90.0, 90.0));
    if (settings.containsKey("weatherLongitude")) prefs.putDouble("weatherLon", constrain((double)settings["weatherLongitude"], -180.0, 180.0));
    if (settings.containsKey("widgetMode")) prefs.putUChar("widgetMode", constrain((int)settings["widgetMode"], 0, 2));
    if (settings.containsKey("clockStyle")) prefs.putUChar("clockStyle", constrain((int)settings["clockStyle"], 0, 3));
    if (settings.containsKey("mouseSensitivity")) prefs.putInt("mouseSens", constrain((int)settings["mouseSensitivity"], 1, 10));
    if (settings.containsKey("companionLandscape")) prefs.putBool("compLand", settings["companionLandscape"].as<bool>());
    if (settings.containsKey("wifiYield")) prefs.putBool("wifiYield", settings["wifiYield"].as<bool>());
    if (settings.containsKey("timerDuration")) prefs.putUInt("timerDur", constrain((uint32_t)settings["timerDuration"], 1UL, 86400UL));
    if (settings.containsKey("monitorVisible")) prefs.putBool("monitor", settings["monitorVisible"].as<bool>());
    if (settings.containsKey("focusMode")) prefs.putBool("focus", settings["focusMode"].as<bool>());
    if (settings.containsKey("brightness")) prefs.putUChar("bright", constrain((int)settings["brightness"], 20, 255));
    if (settings.containsKey("accent")) prefs.putUInt("accent", (uint32_t)settings["accent"] & 0xFFFFFF);
    if (settings.containsKey("wallpaper")) prefs.putUInt("wallpaper", (uint32_t)settings["wallpaper"] & 0xFFFFFF);
    if (settings.containsKey("use24Hour")) prefs.putBool("24h", settings["use24Hour"].as<bool>());
    if (settings.containsKey("animations")) prefs.putBool("anim", settings["animations"].as<bool>());
    if (settings.containsKey("screenUpsideDown")) prefs.putBool("screenFlip", settings["screenUpsideDown"].as<bool>());
    prefs.end();
    webServer.send(200, "application/json", "{\"ok\":true,\"message\":\"Settings imported. Restarting to apply all settings.\"}");
    webRebootPending = true;
  });

  // Lotus Share rendezvous endpoints. These exchange only SDP pairing data; file bytes
  // are carried directly by the browsers' encrypted WebRTC DataChannel.
  webServer.on("/api/share/peers", HTTP_GET, [](){
    shareExpirePeers();
    DynamicJsonDocument doc(1024);
    JsonArray peers = doc.createNestedArray("peers");
    for (uint8_t i = 0; i < SHARE_PEER_CAPACITY; ++i) {
      if (!sharePeers[i].active) continue;
      JsonObject p = peers.createNestedObject();
      p["id"] = sharePeers[i].id;
      p["name"] = sharePeers[i].name;
    }
    String json; serializeJson(doc, json); webServer.send(200, "application/json", json);
  });
  webServer.on("/api/share/join", HTTP_POST, [](){
    String id = webServer.arg("id"); String name = webServer.arg("name"); name.trim();
    if (!shareValidId(id) || !name.length()) {
      webServer.send(400, "application/json", "{\"ok\":false,\"message\":\"Invalid peer ID or name\"}"); return;
    }
    shareExpirePeers();
    int slot = shareFindPeer(id);
    if (slot < 0) {
      for (uint8_t i = 0; i < SHARE_PEER_CAPACITY; ++i) if (!sharePeers[i].active) { slot = i; break; }
    }
    if (slot < 0) { webServer.send(503, "application/json", "{\"ok\":false,\"message\":\"Peer list is full\"}"); return; }
    strlcpy(sharePeers[slot].id, id.c_str(), sizeof(sharePeers[slot].id));
    strlcpy(sharePeers[slot].name, name.substring(0, 31).c_str(), sizeof(sharePeers[slot].name));
    sharePeers[slot].lastSeen = millis(); sharePeers[slot].active = true;
    webServer.send(200, "application/json", "{\"ok\":true}");
  });
  webServer.on("/api/share/ping", HTTP_POST, [](){
    String id = webServer.arg("id"); int slot = shareFindPeer(id);
    if (slot < 0) { webServer.send(404, "application/json", "{\"ok\":false}"); return; }
    sharePeers[slot].lastSeen = millis(); webServer.send(200, "application/json", "{\"ok\":true}");
  });
  webServer.on("/api/share/leave", HTTP_POST, [](){
    String id = webServer.arg("id"); int slot = shareFindPeer(id);
    if (slot >= 0) sharePeers[slot].active = false;
    for (uint8_t i = 0; i < SHARE_SIGNAL_CAPACITY; ++i)
      if (shareSignals[i].used && (id == shareSignals[i].from || id == shareSignals[i].to)) { free(shareSignals[i].data); shareSignals[i].data = nullptr; shareSignals[i].used = false; }
    webServer.send(200, "application/json", "{\"ok\":true}");
  });
  webServer.on("/api/share/signal", HTTP_POST, [](){
    String from = webServer.arg("from"), to = webServer.arg("to");
    String type = webServer.arg("type"), data = webServer.arg("data");
    if (shareFindPeer(from) < 0 || shareFindPeer(to) < 0 ||
        (type != "offer" && type != "answer") || !data.length() ||
        data.length() >= SHARE_SIGNAL_DATA_CAPACITY) {
      webServer.send(400, "application/json", "{\"ok\":false,\"message\":\"Invalid or oversized pairing message\"}"); return;
    }
    int slot = -1;
    for (uint8_t i = 0; i < SHARE_SIGNAL_CAPACITY; ++i) {
      if (shareSignals[i].used && (uint32_t)(millis() - shareSignals[i].createdAt) > 20000UL) { free(shareSignals[i].data); shareSignals[i].data = nullptr; shareSignals[i].used = false; }
      if (!shareSignals[i].used && slot < 0) slot = i;
    }
    if (slot < 0) { webServer.send(503, "application/json", "{\"ok\":false,\"message\":\"Pairing queue busy; retry\"}"); return; }
    strlcpy(shareSignals[slot].from, from.c_str(), sizeof(shareSignals[slot].from));
    strlcpy(shareSignals[slot].to, to.c_str(), sizeof(shareSignals[slot].to));
    char *signalCopy = (char *)malloc(data.length() + 1);
    if (!signalCopy) { webServer.send(503, "application/json", "{\"ok\":false,\"message\":\"Not enough memory for pairing message\"}"); return; }
    memcpy(signalCopy, data.c_str(), data.length() + 1);
    strlcpy(shareSignals[slot].type, type.c_str(), sizeof(shareSignals[slot].type));
    shareSignals[slot].data = signalCopy;
    shareSignals[slot].createdAt = millis(); shareSignals[slot].used = true;
    webServer.send(200, "application/json", "{\"ok\":true}");
  });
  webServer.on("/api/share/poll", HTTP_GET, [](){
    String id = webServer.arg("id");
    if (shareFindPeer(id) < 0) { webServer.send(404, "application/json", "{\"messages\":[]}"); return; }
    DynamicJsonDocument doc(28672); JsonArray messages = doc.createNestedArray("messages");
    for (uint8_t i = 0; i < SHARE_SIGNAL_CAPACITY; ++i) {
      if (!shareSignals[i].used || id != shareSignals[i].to) continue;
      JsonObject m = messages.createNestedObject();
      m["from"] = shareSignals[i].from; m["type"] = shareSignals[i].type; m["data"] = (const char *)shareSignals[i].data;
      free(shareSignals[i].data); shareSignals[i].data = nullptr; shareSignals[i].used = false;
    }
    String json; serializeJson(doc, json); webServer.send(200, "application/json", json);
  });

  webServer.begin(); webUiStarted=true;
  Serial.printf("DIY Phone Web UI: http://%s:80\\n",WiFi.localIP().toString().c_str());
}
static void handleWebActions(){
  if(webBrightness>=0){backlightLevel=webBrightness;webBrightness=-1;ledcWrite(7,backlightLevel);saveAllSettings();}
  int a=webAction;webAction=0;
  switch(a){case 1:showHome();break;case 2:showWifi();break;case 3:showBluetooth();break;case 4:showClock();break;case 5:showCompanion();break;case 6:showWeather();break;case 7:showSystemMonitor();break;}
  if(webRebootPending){webRebootPending=false;delay(250);ESP.restart();}
}
static bool githubGet(const String &url, String &payload) {
  WiFiClientSecure client;
  client.setInsecure(); // Public repository metadata only; no credentials are sent.
  HTTPClient http;
  http.setTimeout(7000);
  if (!http.begin(client, url)) return false;
  http.addHeader("Accept", "application/vnd.github+json");
  http.addHeader("User-Agent", "DIY-Phone-CYD");
  int code = http.GET();
  bool ok = code == HTTP_CODE_OK;
  if (ok) payload = http.getString();
  http.end();
  return ok;
}
static void githubPollTask(void *parameter) {
  (void)parameter;
    // Clear before doing work so a refresh requested during the poll is not lost.
    githubRefreshRequested = false;
    if (WiFi.isConnected()) {
      String commitsJson, runsJson;
      char nextLines[5][92] = {{0}};
      uint8_t nextCount = 0;
      char buildLine[72] = "GITHUB · API UNAVAILABLE";
      char buildDetail[112] = "Could not load repository status";
      if (githubGet("https://api.github.com/repos/beluuwuleo1/Diy-phone/commits?per_page=5", commitsJson)) {
        DynamicJsonDocument commitsDoc(18000);
        if (deserializeJson(commitsDoc, commitsJson) == DeserializationError::Ok && commitsDoc.is<JsonArray>()) {
          for (JsonObject item : commitsDoc.as<JsonArray>()) {
            if (nextCount >= 5) break;
            const char *message = item["commit"]["message"] | "Commit";
            const char *sha = item["sha"] | "";
            String firstLine(message); int nl=firstLine.indexOf('\n'); if(nl>=0) firstLine=firstLine.substring(0,nl);
            String line=firstLine;
            if(strlen(sha)>=7) line += " · " + String(sha).substring(0,7);
            strncpy(nextLines[nextCount],line.c_str(),sizeof(nextLines[nextCount])-1);
            nextCount++;
          }
        }
      }
      if (githubGet("https://api.github.com/repos/beluuwuleo1/Diy-phone/actions/runs?per_page=5", runsJson)) {
        DynamicJsonDocument runsDoc(18000);
        if (deserializeJson(runsDoc, runsJson) == DeserializationError::Ok) {
          JsonArray runs=runsDoc["workflow_runs"].as<JsonArray>();
          if (!runs.isNull() && runs.size()) {
            JsonObject run=runs[0];
            uint32_t runId=run["id"] | 0;
            const char *status=run["status"] | "unknown";
            const char *conclusion=run["conclusion"] | "";
            const char *name=run["name"] | "Workflow";
            String state=status;
            String step="Waiting for job details";
            String jobName="";
            if (String(status)=="completed") {
              state=String(conclusion).length()?String(conclusion):"completed";
              step=state=="success"?"All steps passed":state=="failure"?"A workflow step failed":state;
            }
            if (runId && (String(status)!="completed" || state=="failure")) {
              String jobsJson;
              if (githubGet("https://api.github.com/repos/beluuwuleo1/Diy-phone/actions/runs/"+String(runId)+"/jobs?per_page=20",jobsJson)) {
                DynamicJsonDocument jobsDoc(18000);
                if (deserializeJson(jobsDoc,jobsJson)==DeserializationError::Ok) {
                  JsonArray jobs=jobsDoc["jobs"].as<JsonArray>();
                  for(JsonObject job:jobs) {
                    const char *jobStatus=job["status"] | "";
                    const char *jobConclusion=job["conclusion"] | "";
                    if(String(jobStatus)=="in_progress") {
                      jobName=job["name"] | "Build job";
                      JsonArray steps=job["steps"].as<JsonArray>();
                      for(JsonObject st:steps) if(String((const char *)(st["status"] | ""))=="in_progress") { step=st["name"] | "Running step"; break; }
                      break;
                    }
                    if(String(jobConclusion)=="failure" && jobName.length()==0) {
                      jobName=job["name"] | "Failed job";
                      JsonArray steps=job["steps"].as<JsonArray>();
                      for(JsonObject st:steps) if(String((const char *)(st["conclusion"] | ""))=="failure") { step=String("Failed: ")+(const char *)(st["name"] | "step"); break; }
                      state="failure";
                    }
                  }
                }
              }
            }
            String upper=state; upper.toUpperCase();
            String line="GITHUB · "+upper;
            if(jobName.length()) line += " · "+jobName;
            String detail=String(name)+" · "+step;
            strncpy(buildLine,line.c_str(),sizeof(buildLine)-1);
            strncpy(buildDetail,detail.c_str(),sizeof(buildDetail)-1);
          } else {
            strncpy(buildLine,"GITHUB · NO WORKFLOWS",sizeof(buildLine)-1);
            strncpy(buildDetail,"No GitHub Actions runs found",sizeof(buildDetail)-1);
          }
        }
      }
      portENTER_CRITICAL(&githubMux);
      strncpy(githubBuildLine,buildLine,sizeof(githubBuildLine)-1); githubBuildLine[sizeof(githubBuildLine)-1]=0;
      strncpy(githubBuildDetail,buildDetail,sizeof(githubBuildDetail)-1); githubBuildDetail[sizeof(githubBuildDetail)-1]=0;
      githubCommitCount=nextCount;
      for(uint8_t i=0;i<5;i++){strncpy(githubCommitLines[i],nextLines[i],sizeof(githubCommitLines[i])-1);githubCommitLines[i][sizeof(githubCommitLines[i])-1]=0;}
      portEXIT_CRITICAL(&githubMux);
    } else {
      portENTER_CRITICAL(&githubMux);
      strncpy(githubBuildLine,"GITHUB · WIFI OFFLINE",sizeof(githubBuildLine)-1);
      strncpy(githubBuildDetail,"Connect Wi-Fi to load GitHub updates",sizeof(githubBuildDetail)-1);
      portEXIT_CRITICAL(&githubMux);
    }
    githubPollRunning = false;
    vTaskDelete(nullptr);
}
static void showGithubLive() {
  githubRefreshRequested = true;
  clearBody();
  makeLabel(body,"GitHub LIVE",19);
  char status[72],detail[112],commits[5][92]; uint8_t count;
  portENTER_CRITICAL(&githubMux);
  strncpy(status,githubBuildLine,sizeof(status)-1); status[sizeof(status)-1]=0;
  strncpy(detail,githubBuildDetail,sizeof(detail)-1); detail[sizeof(detail)-1]=0;
  count=githubCommitCount;
  for(uint8_t i=0;i<5;i++){strncpy(commits[i],githubCommitLines[i],sizeof(commits[i])-1);commits[i][sizeof(commits[i])-1]=0;}
  portEXIT_CRITICAL(&githubMux);
  uint32_t statusColor = strstr(status,"FAIL") ? RED : strstr(status,"SUCCESS") ? GREEN : 0xF2D35C;
  makeLabel(body,status,13,statusColor);
  makeLabel(body,detail,11,DIM);
  makeLabel(body,"Recent commits · beluuwuleo1/Diy-phone",11,0xF2D35C);
  if(!count) makeLabel(body,"Waiting for commit data...",10,DIM);
  for(uint8_t i=0;i<count;i++) makeLabel(body,commits[i],10,WHITE);
  makeButton(body,"Refresh",[](lv_event_t *){githubRefreshRequested=true;},nullptr,90,28);
  makeButton(body,"Back",[](lv_event_t *){showHome();},nullptr,75,28);
}
static void showSpeedTest(){
  clearBody();makeLabel(body,"Internet Speed Test",19);
  makeLabel(body,"Open the hosted Web UI on your phone to run the browser-based internet test.",12,DIM);
  String address=WiFi.isConnected()?"http://"+WiFi.localIP().toString()+":80":"Connect Wi-Fi first";
  makeLabel(body,address.c_str(),13,GREEN);
  makeButton(body,"Back",[](lv_event_t*){showAppLauncher();},nullptr,90,30);
}

static const char *flipperAuthName(wifi_auth_mode_t auth) {
  switch (auth) {
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2 Enterprise";
    default: return "Protected / other";
  }
}

static void showFlipper0();

static void flipperWifiScan() {
  clearBody();
  makeLabel(body, "flipper0 / Wi-Fi scanner", 17);
  makeLabel(body, "Scanning nearby access points...", 11, DIM);
  lv_timer_handler();
  int count = WiFi.scanNetworks(false, true);
  clearBody();
  makeLabel(body, "Wi-Fi Scanner + Analyzer", 17);
  if (count <= 0) {
    makeLabel(body, count == 0 ? "No networks found." : "Scan failed.", 12, DIM);
  } else {
    const int shown = min(count, 20);
    for (int i = 0; i < shown; ++i) {
      String ssid = WiFi.SSID(i);
      if (!ssid.length()) ssid = "(hidden network)";
      String line = ssid + "  " + String(WiFi.RSSI(i)) + "dBm";
      line += "  CH " + String(WiFi.channel(i));
      line += "  " + String(flipperAuthName(WiFi.encryptionType(i)));
      makeLabel(body, line.c_str(), 10, WiFi.RSSI(i) > -65 ? GREEN : DIM);
    }
    if (count > shown) makeLabel(body, "Showing first 20 networks.", 10, DIM);
    makeLabel(body, "Signal guide: closer to 0 dBm = stronger.", 10, DIM);
  }
  WiFi.scanDelete();
  makeButton(body, "Rescan", [](lv_event_t *) { flipperWifiScan(); }, nullptr, 90, 28);
  makeButton(body, "Back", [](lv_event_t *) { showFlipper0(); }, nullptr, 80, 28);
}

static void flipperNetworkInfo() {
  clearBody();
  makeLabel(body, "Wi-Fi Network Info", 18);
  if (!WiFi.isConnected()) {
    makeLabel(body, "Not connected to Wi-Fi.", 12, DIM);
  } else {
    String line = "SSID: " + WiFi.SSID(); makeLabel(body, line.c_str(), 12);
    line = "IP: " + WiFi.localIP().toString(); makeLabel(body, line.c_str(), 12, GREEN);
    line = "Gateway: " + WiFi.gatewayIP().toString(); makeLabel(body, line.c_str(), 12);
    line = "DNS 1: " + WiFi.dnsIP(0).toString(); makeLabel(body, line.c_str(), 12);
    line = "DNS 2: " + WiFi.dnsIP(1).toString(); makeLabel(body, line.c_str(), 12);
    line = "Signal: " + String(WiFi.RSSI()) + " dBm"; makeLabel(body, line.c_str(), 12);
  }
  makeButton(body, "Refresh", [](lv_event_t *) { flipperNetworkInfo(); }, nullptr, 90, 28);
  makeButton(body, "Back", [](lv_event_t *) { showFlipper0(); }, nullptr, 80, 28);
}

static void flipperEvilTwinCheck() {
  clearBody();
  makeLabel(body, "Duplicate AP Check", 17);
  makeLabel(body, "Passive scan · heuristic only", 10, DIM);
  lv_timer_handler();
  int count = WiFi.scanNetworks(false, true);
  if (count <= 0) {
    makeLabel(body, "No scan results available.", 12, DIM);
  } else {
    bool found = false;
    const int shown = min(count, 20);
    for (int i = 0; i < shown; ++i) {
      String name = WiFi.SSID(i);
      if (!name.length()) continue;
      for (int j = i + 1; j < shown; ++j) {
        if (name == WiFi.SSID(j)) {
          found = true;
          String line = "Same SSID: " + name;
          makeLabel(body, line.c_str(), 11, 0xF2D35C);
          line = "CH " + String(WiFi.channel(i)) + " / " + String(WiFi.channel(j));
          makeLabel(body, line.c_str(), 10, DIM);
          bool mismatch = WiFi.encryptionType(i) != WiFi.encryptionType(j);
          makeLabel(body, mismatch ? "WARNING: security differs" : "Multiple APs; may be normal mesh",
                    10, mismatch ? RED : DIM);
        }
      }
    }
    if (!found) makeLabel(body, "No duplicate SSIDs seen.", 12, GREEN);
    if (count > shown) makeLabel(body, "Analysis limited to first 20 networks.", 10, DIM);
    makeLabel(body, "A duplicate SSID is not proof of an evil twin. Verify the BSSID and router.", 10, DIM);
  }
  WiFi.scanDelete();
  makeButton(body, "Scan again", [](lv_event_t *) { flipperEvilTwinCheck(); }, nullptr, 105, 28);
  makeButton(body, "Back", [](lv_event_t *) { showFlipper0(); }, nullptr, 80, 28);
}

static void flipperBleScan() {
  clearBody();
  makeLabel(body, "BLE Scanner / Explorer", 17);
  makeLabel(body, "Scanning nearby advertisements...", 10, DIM);
  lv_timer_handler();
  if (!btEnabled) startHidPeripheral();
  BLEScan *scan = BLEDevice::getScan();
  scan->setActiveScan(true);
  BLEScanResults results = scan->start(4, false);
  clearBody();
  makeLabel(body, "BLE Scanner / Explorer", 17);
  int count = results.getCount();
  if (!count) makeLabel(body, "No BLE devices found.", 12, DIM);
  for (int i = 0; i < count && i < 10; ++i) {
    BLEAdvertisedDevice d = results.getDevice(i);
    String name = d.haveName() ? String(d.getName().c_str()) : String("(unnamed)");
    String line = name + "  " + String(d.getRSSI()) + "dBm";
    makeLabel(body, line.c_str(), 11, WHITE);
    line = String(d.getAddress().toString().c_str());
    if (d.haveServiceUUID()) line += "  UUID: " + String(d.getServiceUUID().toString().c_str());
    else line += "  No service UUID in advertisement";
    makeLabel(body, line.c_str(), 9, DIM);
  }
  scan->clearResults();
  makeLabel(body, "Only advertised data is shown; private services may not be visible.", 9, DIM);
  makeButton(body, "Rescan", [](lv_event_t *) { flipperBleScan(); }, nullptr, 90, 28);
  makeButton(body, "Back", [](lv_event_t *) { showFlipper0(); }, nullptr, 80, 28);
}

static void showFlipper0() {
  clearBody();
  makeLabel(body, "flipper0", 22, 0x8EE0BD);
  makeLabel(body, "Wireless diagnostics · passive tools", 11, DIM);
  makeButton(body, "Wi-Fi Scanner + Analyzer", [](lv_event_t *) { flipperWifiScan(); }, nullptr, 205, 31);
  makeButton(body, "Wi-Fi Network Info", [](lv_event_t *) { flipperNetworkInfo(); }, nullptr, 205, 31);
  makeButton(body, "BLE Scanner / Explorer", [](lv_event_t *) { flipperBleScan(); }, nullptr, 205, 31);
  makeButton(body, "Duplicate AP Detector", [](lv_event_t *) { flipperEvilTwinCheck(); }, nullptr, 205, 31);
  makeLabel(body, "Deauth + BLE spam are not included: they disrupt other devices.", 10, 0xF2D35C);
  makeLabel(body, "CYD has Wi-Fi + BLE built in; no extra radio module needed.", 10, DIM);
  makeButton(body, "Back to Apps", [](lv_event_t *) { showAppLauncher(); }, nullptr, 110, 28);
}

static void showRemoteControlCode() {
  clearBody();
  char pin[8]; snprintf(pin,sizeof(pin),"%06lu",(unsigned long)remotePairPin);
  makeLabel(body,"Remote screen pairing",18);
  makeLabel(body,"Enter this code in the Web UI:",12,DIM);
  makeLabel(body,pin,32,0x8EE0BD);
  makeLabel(body,"Keep this code private. It grants live screen viewing and touch control.",10,0xF2D35C);
  makeButton(body,"Back to Apps",[](lv_event_t *){showAppLauncher();},nullptr,120,30);
}

static void styleMinimalPage() {
  lv_obj_set_style_bg_color(body, lv_color_hex(0x0B111D), 0);
  lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(body, lv_color_hex(0xF3F6FC), 0);
  lv_obj_set_style_pad_all(body, 8, 0);
  lv_obj_set_scroll_dir(body, LV_DIR_VER);
  lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
}

static void styleMinimalButton(lv_obj_t *b) {
  lv_obj_set_style_bg_color(b, lv_color_hex(0x182437), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(0x34435A), 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_style_text_color(b, lv_color_hex(0xF3F6FC), 0);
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