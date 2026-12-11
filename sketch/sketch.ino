#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <DHT.h>
#include <time.h>
#include <Preferences.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ArduinoJson.h>

// ====================================================================
//  DIEM DANH SINH VIEN BANG RFID - ESP32 + RC522
//
//  Tren BOARD THAT khong can sua code roi nap lai nua. Dung nut BOOT:
//   - BAM NHANH  -> che do dang ky the, quet the moi la luu.
//   - GIU 3 GIAY -> board phat WiFi "DiemDanh-Setup", vao bang dien
//                   thoai de chon WiFi cho board.
//  Ca hai deu luu vao bo nho trong cua ESP32 (NVS), mat dien khong mat.
// ====================================================================

// ---------- Cau hinh chan ----------
#define SS_PIN      5
#define RST_PIN     4
#define BUZZER_PIN  15
#define LED_GREEN   2
#define LED_RED     14
#define DHT_PIN     13
#define DHT_TYPE    DHT22
#define BOOT_BTN    0     // Nut BOOT co san tren board ESP32 DevKit

MFRC522 rfid(SS_PIN, RST_PIN);
DHT dht(DHT_PIN, DHT_TYPE);

// Module LCD I2C ngoai thi truong co 2 loai chip: PCF8574 (dia chi 0x27)
// va PCF8574A (dia chi 0x3F). Code tu do xem board cua ban la loai nao,
// khoi phai sua tay.
LiquidCrystal_I2C* lcd = nullptr;
Preferences prefs;
WebServer server(80);
DNSServer dnsServer;

// ---------- WiFi mac dinh (dung khi bo nho chua luu gi) ----------
// De nguyen "Wokwi-GUEST" thi ban mo phong tren Wokwi chay duoc ngay.
// Tren board that ten nay khong ton tai -> board tu mo trang cau hinh WiFi.
const char* DEFAULT_SSID     = "Wokwi-GUEST";
const char* DEFAULT_PASSWORD = "";

// Ten WiFi do chinh board phat ra khi vao che do cau hinh
const char* AP_SSID     = "DiemDanh-Setup";
const char* AP_PASSWORD = "12345678";

const unsigned long WIFI_TIMEOUT        = 15000;  // cho ket noi lan dau
const unsigned long WIFI_RETRY_INTERVAL = 10000;  // mat mang thi 10s thu lai 1 lan

// ---------- Dong bo gio tu Internet (NTP) ----------
// Co gio that thi ban ghi bi dang cho (do mat mang) van luu dung gio luc quet the.
const long  GMT_OFFSET_SEC      = 7 * 3600;   // Viet Nam = GMT+7
const int   DAYLIGHT_OFFSET_SEC = 0;
const char* NTP_SERVER_1        = "pool.ntp.org";
const char* NTP_SERVER_2        = "time.google.com";

// ---------- Firebase Realtime Database ----------
// Host: Firebase Console > Realtime Database (KHONG co "https://", KHONG co "/" o cuoi)
// Auth: Project Settings > Service accounts > Database secrets
// -> Phai TRUNG voi host/secret trong dashboard.html thi giao dien moi thay du lieu.
// Host/secret nam trong sketch/secrets.h (KHONG dua len git).
// Lan dau: copy sketch/secrets.example.h -> sketch/secrets.h roi dien gia tri that.
#include "secrets.h"
const char* firebaseHost = FIREBASE_HOST;
const char* firebaseAuth = FIREBASE_AUTH;

// ---------- Thong bao Telegram ----------
// Token bot (tao bang @BotFather) + chat ID nhan tin. Dat mac dinh trong secrets.h,
// hoac nhap tren dashboard (tab Cai dat > Thong bao Telegram) - khong can nap lai code.
// secrets.h cu chua co 3 dong nay van build duoc (mac dinh = chua cau hinh).
#ifndef TELEGRAM_BOT_TOKEN
#define TELEGRAM_BOT_TOKEN ""
#endif
#ifndef TELEGRAM_CHAT_ID
#define TELEGRAM_CHAT_ID ""
#endif
// Mang chan api.telegram.org -> doi sang host trung gian (proxy) chuyen tiep Bot API
#ifndef TELEGRAM_API_HOST
#define TELEGRAM_API_HOST "api.telegram.org"
#endif

// Loai thong bao (bat/tat tung loai tren dashboard)
const uint8_t TG_ATTEND  = 1;    // diem danh thanh cong
const uint8_t TG_WRONG   = 2;    // quet sai lop
const uint8_t TG_INVALID = 4;    // the la chua dang ky
const uint8_t TG_ENV     = 8;    // canh bao nhiet do / do am / loi cam bien
const uint8_t TG_DEVICE  = 16;   // board khoi dong / co mang lai
const uint8_t TG_DUP     = 32;   // SV quet lai khi da diem danh hom nay
const uint8_t TG_ALL     = 63;
const uint8_t TG_TEST    = 0;    // tin gui thu / tra loi lenh bot - luon gui neu da cau hinh

// Cau hinh hien hanh (doc/ghi khi LOCK). tgToken/tgChat rong = dung gia tri trong secrets.h
String  tgToken  = "";
String  tgChat   = "";
bool    tgOn     = true;
uint8_t tgMask   = TG_ALL;

struct TgMsg {
  String  text;
  uint8_t kind;
  String  chat;     // "" = chat da cau hinh; khac = tra loi nguoi la (bao chat_id cua ho)
};
const unsigned long TG_POLL_INTERVAL = 3000;   // hoi lenh moi tu bot (/status, /vang ...)
const int TG_QUEUE_SIZE = 8;
TgMsg tgQueue[TG_QUEUE_SIZE];
int   tgCount = 0;                  // doc/ghi khi LOCK()
const unsigned long TG_MIN_GAP = 1100;   // Telegram gioi han ~1 tin/giay cho moi chat

const unsigned long HEARTBEAT_INTERVAL   = 20000;   // bao cho dashboard biet board con song
const unsigned long ROSTER_SYNC_INTERVAL = 3000;    // tai lai danh sach sinh vien tu Firebase (xoa SV tren web co hieu luc sau <= 3s)

// ---------- Danh sach sinh vien ----------
// Luu trong bo nho trong (NVS) va dong bo 2 chieu voi Firebase:
//   - Dang ky the tren board  -> day len Firebase
//   - Doi ten tren dashboard  -> board tai ve
const int MAX_STUDENTS = 40;

struct Student {
  String uid;    // dang KHONG dau cach, vi du "A32B1C4D" (dung lam key tren Firebase)
  String name;
};

Student roster[MAX_STUDENTS];
int rosterCount = 0;

// ---- Lop dang diem danh (chon tren dashboard, node "session") ----
// sessionClass rong = khong gioi han lop. Lop cua tung SV lay tu node "studentClass".
String sessionClass = "";
String sessionClassName = "";
String stuClassUID[MAX_STUDENTS];
String stuClassId[MAX_STUDENTS];
int    stuClassCount = 0;

// Quet sai lop -> gui canh bao len "classAlerts" (dashboard hien thong bao)
struct ClassAlert {
  String uid, name, cls, session;
  time_t at;
};
const int CLASS_ALERT_SIZE = 10;
ClassAlert classAlerts[CLASS_ALERT_SIZE];
int classAlertCount = 0;

// Lan dau cam dien se nap san 3 sinh vien mau cho ban mo phong Wokwi.
// Tren board that cu xoa di tren dashboard roi dang ky the that.
const char* SEED_UIDS[]  = {"A32B1C4D", "5F6E7D8C", "11223344"};
const char* SEED_NAMES[] = {"Nguyen Van A", "Tran Thi B", "Le Van C"};
const int   SEED_COUNT   = 3;

String attendedUIDs[MAX_STUDENTS];
int attendedCount = 0;      // attendedUIDs/attendedCount: chi doc/ghi khi LOCK()
volatile uint32_t attendSendVer = 0;   // tang moi lan gui 1 ban diem danh thanh cong
const unsigned long ATTEND_SYNC_INTERVAL = 10000;   // dong bo "da diem danh hom nay" tu Firebase
int attendedDay   = -1;   // ngay (theo gio VN) cua danh sach tren; sang ngay moi thi xoa

// ---------- Hang doi gui lai khi mat mang ----------
struct PendingRecord {
  String uid;          // dang co dau cach, de hien thi cho de doc
  String name;
  float  temperature;
  float  humidity;
  time_t capturedAt;   // gio that luc quet the (0 = chua dong bo duoc NTP)
  uint32_t id;         // so thu tu, de task mang xoa dung ban ghi da gui
};

const int QUEUE_SIZE = 10;
PendingRecord pendingQueue[QUEUE_SIZE];
int pendingCount = 0;

// The vua dang ky luc khong co mang -> cho day len Firebase
String pendingStudents[QUEUE_SIZE];
String pendingStudentClass[QUEUE_SIZE];   // id lop gui kem tu dashboard ("" = chua xep lop)
int pendingStudentCount = 0;

// ---------- Cam bien DHT22 ----------
float temperature = NAN;
float humidity = NAN;
unsigned long lastDHTRead = 0;
const unsigned long DHT_INTERVAL = 2500; // DHT22 can toi thieu ~2s giua 2 lan doc
float heatIndex = NAN;     // nhiet do cam nhan (tinh tu nhiet do + do am)
bool  dhtOk  = false;      // co so lieu hop le gan day
bool  dhtErr = false;      // da bao loi cam bien (doc hong DHT_FAIL_LIMIT lan lien tiep)
int   dhtFails = 0;
const int DHT_FAIL_LIMIT = 3;   // ~7.5s khong doc duoc -> coi la loi, khong dung so cu nua

// ---------- Canh bao moi truong ----------
// Nguong mac dinh theo QCVN 26:2016/BYT (vi khi hau noi lam viec):
//   nhiet do 18-32 C, do am 40-80 %. Sua tren dashboard (node "envConfig"),
//   board tu tai ve va luu vao NVS.
struct EnvConfig {
  float tMin, tMax, hMin, hMax;
  bool  alarm;               // true = coi + LED do nhap nhay khi vuot nguong
};
EnvConfig envCfg = {18, 32, 40, 80, true};   // doc/ghi khi LOCK()
const float T_HYST = 0.5;    // tre (hysteresis) de canh bao khong bat/tat lien tuc
const float H_HYST = 2.0;
int tState = 0;              // -1 qua lanh, 0 binh thuong, 1 qua nong
int hState = 0;              // -1 qua kho,  0 binh thuong, 1 qua am
bool redBlinkOn = false;

// Su kien canh bao cho task mang gui len Firebase (node "envAlerts")
struct EnvEvent {
  const char* kind;          // "hot" "cold" "humid" "dry" "sensor"
  bool  start;               // true = bat dau, false = het canh bao
  float t, h;
  time_t at;
};
const int ENV_EVT_SIZE = 8;
EnvEvent envEvents[ENV_EVT_SIZE];
int envEventCount = 0;       // doc/ghi khi LOCK()

const unsigned long ENV_LOG_INTERVAL    = 300000;   // 5 phut luu 1 diem vao "envLog" (ve bieu do)
const unsigned long ENV_CFG_INTERVAL    = 10000;    // 10s tai lai nguong tu dashboard
const unsigned long ENV_PRUNE_INTERVAL  = 3600000;  // 1 gio don "envLog" 1 lan
const long          ENV_KEEP_SEC        = 7L * 24 * 3600;   // giu lich su 7 ngay

// ---------- Man hinh cho ----------
bool showingSensorScreen = false;
unsigned long lastScreenSwitch = 0;
const unsigned long SCREEN_INTERVAL = 3000;

// ---------- Trang thai ----------
unsigned long lastWifiRetry = 0;
volatile bool timeSynced = false;
bool wasConnected = false;
unsigned long wifiLostAt = 0;   // millis() luc mat WiFi (0 = dang co mang / chua tung mat)

bool enrollMode = false;
unsigned long enrollStarted = 0;
const unsigned long ENROLL_TIMEOUT = 60000;   // khong quet the thi tu thoat sau 60s

// Dang ky the tu dashboard (qua Firebase node "command"):
//  dashboard ghi command/enroll = {"name":"Ho ten"}  -> ESP vao che do dang ky,
//  quet 1 the -> luu voi ten do -> ghi ket qua vao command/enrollResult -> thoat.
//  dashboard ghi command/enroll = {"stop":true}       -> huy.
volatile bool remoteEnrollReq  = false;   // task mang bao loop() vao che do dang ky
volatile bool remoteEnrollStop = false;   // task mang bao loop() huy
bool   remoteEnrollOnce = false;          // dang ky 1 the roi tu thoat (loop)
String remoteEnrollName = "";             // ten dashboard gui kem (giu khi LOCK)
String remoteEnrollClass = "";            // id lop dashboard gui kem (giu khi LOCK)
bool   enrollResultReady = false;         // co ket qua cho task mang gui (giu khi LOCK)
String enrollResultJson  = "";
const unsigned long COMMAND_POLL_INTERVAL = 1500;
const unsigned long LONG_PRESS_MS  = 3000;    // giu BOOT bao lau thi mo cau hinh WiFi

String scanResultsHTML = "";

// ---------- Tu kiem tra RC522 ----------
bool rfidOk = false;
unsigned long lastRfidCheck = 0;
const unsigned long RFID_CHECK_INTERVAL = 1000;  // 1s kiem tra lai 1 lan
uint32_t rfidResets = 0;                          // so lan phat hien RC522 tu reset
// Chip RC522 clone doi khi "diec" (anten van bat, thanh ghi van dung nhung khong
// nghe thay the) sau khi sut nguon -> khong co the nao trong 10s thi khoi tao lai.
unsigned long lastCardActivity = 0;
const unsigned long RFID_REINIT_IDLE = 10000;
byte rfidVersion = 0;

// Theo doi the dang nam tren dau doc (xem loop)
String        lastCardUid  = "";
unsigned long lastCardSeen = 0;
const unsigned long CARD_GONE_MS = 1000;   // the roi dau doc >= 1s moi tinh lan quet moi

// Ket qua lan gui Firebase gan nhat (chi task mang dung)
int    lastFbCode = 0;
String lastFbKey  = "";

// ====================================================================
//  CHIA VIEC CHO 2 NHAN CPU
//  - Nhan 1 (loop): doc the, LCD, nut BOOT, buzzer, LED  -> KHONG BAO GIO bi chan
//  - Nhan 0 (netTask): moi viec gui/nhan voi Firebase (moi lan mat 1-8 giay)
//  Hai ben trao doi qua hang doi pendingQueue / pendingStudents, khoa bang dataLock.
// ====================================================================
SemaphoreHandle_t dataLock = nullptr;
#define LOCK()   xSemaphoreTakeRecursive(dataLock, portMAX_DELAY)
#define UNLOCK() xSemaphoreGiveRecursive(dataLock)

volatile bool     netKick       = false;  // vua co WiFi -> task mang lam viec ngay
volatile bool     sendKick      = false;  // vua quet / dang ky the -> task mang gui ngay
volatile uint32_t rosterVersion = 0;      // tang moi khi danh sach doi tren board
uint32_t          nextRecordId  = 1;

// Hien ket qua quet tren LCD / LED ma khong dung delay()
unsigned long holdUntil = 0;
unsigned long ledOffAt  = 0;

// Buzzer khong chan
bool buzzerReady = false;
bool buzzerLow   = false;  // true = module coi kich muc THAP (xem buzzerInit)
uint8_t buzzerMode = 0;    // cach phat tieng, chon cai to nhat bang lenh BUZTEST / BUZMODE n
uint8_t buzzerVol  = 100;  // am luong 0..100 (0 = tat tieng), chinh tren dashboard (node "buzzer")
volatile bool buzzerPreview = false;   // dashboard bam "Thu coi" -> loop() keu 2 tieng
// Che do 1 (coi chu dong): bam o 25 kHz (tai khong nghe) -> do rong xung = am luong
const uint32_t BUZZER_MODE_FREQ[4] = { 2000, 25000, 2700, 4000 };
const char*    BUZZER_MODE_NAME[4] = { "2 kHz", "lien tuc (coi chu dong)", "2.7 kHz", "4 kHz" };
int  beepLeft = 0;
int  beepDur  = 0;
bool beepOn   = false;
unsigned long beepNext = 0;

void netTask(void* arg);
bool   tgNotify(uint8_t kind, const String& text);
bool   tgNotify(uint8_t kind, const String& text, const String& chat);
String fmtEpoch(time_t sec);
String htmlEscape(String s);

// ====================================================================
//  SETUP
// ====================================================================
void setup() {
  Serial.begin(115200);
  dataLock = xSemaphoreCreateRecursiveMutex();

  // Doc cai dat coi truoc tien, de coi im ngay tu luc khoi dong
  prefs.begin("diemdanh", false);
  buzzerLow = prefs.getBool("bzlow", false);
  buzzerMode = prefs.getUChar("bzmode", 1);   // 1 = lien tuc: board that dung coi CHU DONG (bam song thi gan nhu im)
  if (buzzerMode > 3) buzzerMode = 1;
  buzzerVol = prefs.getUChar("bzvol", 100);
  if (buzzerVol > 100) buzzerVol = 100;
  buzzerInit();
  loadEnvConfig();
  loadTelegramConfig();

  pinMode(BOOT_BTN, INPUT_PULLUP);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);

  SPI.begin();
  rfidInit();

  Wire.begin();
  lcd = new LiquidCrystal_I2C(detectLcdAddress(), 16, 2);
  lcd->init();
  lcd->backlight();

  dht.begin();

  rfidOk = checkRfid(true);

  loadRoster();

  connectWiFi();

  readDHT();
  showReadyScreen();
  emitStatus();

  // Task mang chay tren nhan 0 (Arduino loop chay tren nhan 1)
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);
}

// ====================================================================
//  LOOP (nhan 1) - chi lam viec nhanh, khong goi mang
// ====================================================================
void loop() {
  unsigned long now = millis();

  checkButton();
  checkSerialCommand();
  if (buzzerPreview) { buzzerPreview = false; beep(2, 300); }
  ensureWiFi();
  serviceBeep();

  // Kiem tra RC522 moi giay:
  //  - VersionReg 0x00/0xFF  -> mat giao tiep SPI (day long)
  //  - cau hinh bi mat (anten tat, timer ve mac dinh) -> RC522 vua TU RESET do sut
  //    nguon / nhieu chan RST. VersionReg luc nay van doc binh thuong nen phai
  //    kiem tra them thanh ghi cau hinh. Phat hien la khoi tao lai ngay.
  if (rfidOk && now - lastCardActivity >= RFID_REINIT_IDLE) {
    lastCardActivity = now;
    rfidInit();
  }

  if (now - lastRfidCheck >= RFID_CHECK_INTERVAL) {
    lastRfidCheck = now;
    bool ok = checkRfid(false);
    bool cfgLost = ok && !rfidConfigOk();
    if (!ok || cfgLost) {
      rfidInit();
      ok = checkRfid(false) && rfidConfigOk();
      if (cfgLost) {
        rfidResets++;
        logln("RC522 bi reset (lan " + String(rfidResets) + ") - da khoi tao lai. Kiem tra nguon 3.3V/GND va day RST (G4)!");
        ev("{\"t\":\"rfidreset\",\"n\":" + String(rfidResets) + "}");
      }
    }
    if (ok != rfidOk) {
      rfidOk = ok;
      logln(ok ? "RC522: da ket noi lai" : "RC522: MAT KET NOI - kiem tra day");
      ev("{\"t\":\"rfid\",\"ok\":" + String(ok ? "true" : "false") + ",\"ver\":\"" + String(rfidVersion, HEX) + "\"}");
      if (!enrollMode && !holdUntil) showReadyScreen();
    }
  }

  if (now - lastDHTRead >= DHT_INTERVAL) {
    lastDHTRead = now;
    readDHT();
    evaluateEnv();
  }

  // Dang canh bao moi truong -> LED do chop ngan moi 2s (khi khong hien ket qua quet the)
  if (!holdUntil && !enrollMode) {
    bool want = envAlarmActive() && (now % 2000) < 150;
    if (want != redBlinkOn) {
      redBlinkOn = want;
      digitalWrite(LED_RED, want ? HIGH : LOW);
    }
  }

  // Tat LED sau khi hien ket qua
  if (ledOffAt && now >= ledOffAt) {
    ledOffAt = 0;
    digitalWrite(LED_GREEN, LOW);
    digitalWrite(LED_RED, LOW);
  }

  // Het thoi gian hien ket qua -> quay ve man hinh cho
  if (holdUntil && now >= holdUntil) {
    holdUntil = 0;
    showingSensorScreen = false;
    lastScreenSwitch = now;
    if (enrollMode) showEnrollScreen(); else showReadyScreen();
  }

  // Lenh dang ky / huy tu dashboard (task mang dat co)
  if (remoteEnrollReq) {
    remoteEnrollReq = false;
    remoteEnrollOnce = true;
    setEnrollMode(true);
  }
  if (remoteEnrollStop) {
    remoteEnrollStop = false;
    if (enrollMode) setEnrollMode(false);      // setEnrollMode bao "cancel" ve dashboard
  }

  // Che do dang ky the: khong quet gi trong 60s thi tu thoat
  if (enrollMode && now - enrollStarted >= ENROLL_TIMEOUT) {
    if (remoteEnrollOnce) {
      reportEnrollResult("", "", "timeout");
      remoteEnrollOnce = false;
      LOCK(); remoteEnrollName = ""; remoteEnrollClass = ""; UNLOCK();
    }
    setEnrollMode(false);
  }

  // Man hinh cho: doi qua lai 2 man hinh (che do dang ky thi giu nguyen)
  if (!enrollMode && !holdUntil && now - lastScreenSwitch >= SCREEN_INTERVAL) {
    lastScreenSwitch = now;
    showingSensorScreen = !showingSensorScreen;
    if (showingSensorScreen) showSensorScreen(); else showReadyScreen();
  }

  // Hoi the bang WUPA (PICC_WakeupA) thay vi REQA (PICC_IsNewCardPresent):
  // doc xong the bi cho "ngu" (HaltA); the dang ngu KHONG tra loi REQA cho toi khi
  // ra han khoi vung song -> nhac the len 1 chut roi ap lai se khong nhan.
  // WUPA danh thuc ca the dang ngu, con viec "1 lan ap = 1 lan quet" do code tu
  // theo doi: the phai roi dau doc >= CARD_GONE_MS moi tinh la lan quet moi.
  byte atqa[2];
  byte atqaLen = sizeof(atqa);
  if (rfid.PICC_WakeupA(atqa, &atqaLen) != MFRC522::STATUS_OK || !rfid.PICC_ReadCardSerial()) {
    return;
  }

  String uidSpaced = getUIDString(rfid);
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
  lastCardActivity = millis();     // dang co the -> khong khoi tao lai giua chung

  unsigned long seenAt = millis();
  bool stillThere = (uidSpaced == lastCardUid) && (seenAt - lastCardSeen < CARD_GONE_MS);
  lastCardUid  = uidSpaced;
  lastCardSeen = seenAt;
  if (stillThere) return;          // van la lan ap the cu, the chua roi dau doc

  logln("UID quet duoc: " + uidSpaced);
  ev("{\"t\":\"scan\",\"uid\":\"" + uidKey(uidSpaced) + "\",\"mode\":\"" + String(enrollMode ? "enroll" : "attend") + "\"}");

  if (enrollMode) {
    handleEnroll(uidSpaced);
  } else {
    handleAttendance(uidSpaced);
  }
}

// Giu ket qua tren LCD/LED trong ms mili giay, trong luc do van doc the tiep
void showResult(unsigned long ms) {
  redBlinkOn = false;
  holdUntil = millis() + ms;
  ledOffAt  = holdUntil;
}

// ====================================================================
//  DIEM DANH
// ====================================================================
void handleAttendance(String uidSpaced) {
  String key = uidKey(uidSpaced);

  LOCK();
  int idx = findStudent(key);
  String name = (idx >= 0) ? roster[idx].name : "";
  UNLOCK();

  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);
  lcd->clear();

  if (idx < 0) {
    ev("{\"t\":\"attend\",\"uid\":\"" + key + "\",\"res\":\"invalid\"}");
    lcd->setCursor(0, 0);
    lcd->print("The khong hop le");
    lcd->setCursor(0, 1);
    lcd->print("Bam BOOT de them");
    digitalWrite(LED_RED, HIGH);
    beep(2, 150);
    showResult(1500);
    // Cung 1 the la quet lien tuc -> chi bao Telegram 1 lan moi phut
    static String lastBadUid = "";
    static unsigned long lastBadAt = 0;
    if (key != lastBadUid || millis() - lastBadAt >= 60000) {
      lastBadUid = key;
      lastBadAt = millis();
      tgNotify(TG_INVALID, "❌ <b>Thẻ lạ chưa đăng ký</b>\n"
                           "🏷 UID: <code>" + uidSpaced + "</code>\n"
                           "🕒 " + fmtEpoch(currentEpoch()));
    }
    return;
  }

  // Dashboard dang chon 1 lop -> SV lop khac (hoac chua xep lop) khong duoc tinh diem danh
  LOCK();
  String sess = sessionClass;
  String sessName = sessionClassName;
  String myClass = classOfStudent(key);
  UNLOCK();
  if (sess.length() && myClass != sess) {
    ev("{\"t\":\"attend\",\"uid\":\"" + key + "\",\"name\":\"" + jsonEscape(name) + "\",\"res\":\"wrongClass\",\"cls\":\"" +
       jsonEscape(myClass) + "\",\"session\":\"" + jsonEscape(sess) + "\"}");
    lcd->setCursor(0, 0);
    lcd->print(name.substring(0, 16));
    lcd->setCursor(0, 1);
    lcd->print(myClass.length() ? "SAI LOP!" : "Chua xep lop!");
    digitalWrite(LED_RED, HIGH);
    beep(3, 120);
    queueClassAlert(key, name, myClass, sess);
    logln("Quet sai lop: " + name + " (lop " + (myClass.length() ? myClass : String("?")) + ") - dang diem danh " +
          (sessName.length() ? sessName : sess));
    tgNotify(TG_WRONG, "⚠️ <b>Quét sai lớp</b>\n"
                       "👤 " + htmlEscape(name) + "\n"
                       "🏫 Đang điểm danh lớp: " + htmlEscape(sessName.length() ? sessName : sess) + "\n"
                       "📌 " + String(myClass.length() ? "Sinh viên thuộc lớp khác" : "Sinh viên chưa được xếp lớp") + "\n"
                       "🕒 " + fmtEpoch(currentEpoch()));
    showResult(2000);
    return;
  }

  LOCK();
  bool dup = alreadyAttended(key);
  if (!dup && attendedCount < MAX_STUDENTS) attendedUIDs[attendedCount++] = key;
  UNLOCK();

  if (dup) {
    ev("{\"t\":\"attend\",\"uid\":\"" + key + "\",\"name\":\"" + jsonEscape(name) + "\",\"res\":\"dup\"}");
    lcd->setCursor(0, 0);
    lcd->print(name.substring(0, 16));
    lcd->setCursor(0, 1);
    lcd->print("Da diem danh roi");
    beep(1, 400);
    showResult(1200);
    // Bao Telegram "da diem danh roi"; cung 1 the quet lien tuc -> chi bao 1 lan moi phut
    static String lastDupUid = "";
    static unsigned long lastDupAt = 0;
    if (key != lastDupUid || millis() - lastDupAt >= 60000) {
      lastDupUid = key;
      lastDupAt = millis();
      LOCK();
      String myCls = classOfStudent(key);
      String clsName = (myCls.length() && myCls == sessionClass) ? sessionClassName : "";
      UNLOCK();
      String msg = "ℹ️ <b>Đã điểm danh rồi</b>\n"
                   "👤 " + htmlEscape(name) + "\n";
      if (clsName.length()) msg += "🏫 Lớp: " + htmlEscape(clsName) + "\n";
      msg += "🏷 UID: <code>" + uidSpaced + "</code>\n"
             "📌 Sinh viên đã điểm danh hôm nay, lượt quét này không được tính thêm\n"
             "🕒 " + fmtEpoch(currentEpoch());
      tgNotify(TG_DUP, msg);
    }
    return;
  }

  lcd->setCursor(0, 0);
  lcd->print(name.substring(0, 16));
  lcd->setCursor(0, 1);
  lcd->print("Diem danh OK");

  digitalWrite(LED_GREEN, HIGH);
  beep(1, 150);
  recordAttendance(name, uidSpaced);
  showResult(1200);
}

// Goi khi da LOCK()
String classOfStudent(const String& key) {
  for (int i = 0; i < stuClassCount; i++) if (stuClassUID[i] == key) return stuClassId[i];
  return "";
}

void queueClassAlert(String uid, String name, String cls, String sess) {
  LOCK();
  if (classAlertCount >= CLASS_ALERT_SIZE) {       // day -> bo canh bao cu nhat
    for (int i = 1; i < CLASS_ALERT_SIZE; i++) classAlerts[i - 1] = classAlerts[i];
    classAlertCount = CLASS_ALERT_SIZE - 1;
  }
  classAlerts[classAlertCount++] = { uid, name, cls, sess, currentEpoch() };
  sendKick = true;
  UNLOCK();
}

// (task mang) Gui cac canh bao quet sai lop. Tra ve false neu gap loi.
bool flushClassAlerts() {
  while (true) {
    LOCK();
    if (classAlertCount == 0) { UNLOCK(); return true; }
    ClassAlert a = classAlerts[0];
    UNLOCK();

    String payload = "{\"uid\":\"" + a.uid + "\",\"name\":\"" + jsonEscape(a.name) + "\",\"cls\":\"" + jsonEscape(a.cls) +
                     "\",\"session\":\"" + jsonEscape(a.session) + "\",\"ts\":" +
                     (a.at > 0 ? epochMillisString(a.at) : String("{\".sv\":\"timestamp\"}")) + "}";
    HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/classAlerts.json?auth=" + String(firebaseAuth));
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(5000);
    int code = http.POST(payload);
    if (fbRetryable(code)) code = http.POST(payload);
    http.end();
    if (code < 200 || code >= 300) return false;

    LOCK();
    if (classAlertCount > 0 && classAlerts[0].uid == a.uid && classAlerts[0].at == a.at) {
      for (int i = 1; i < classAlertCount; i++) classAlerts[i - 1] = classAlerts[i];
      classAlertCount--;
    }
    UNLOCK();
  }
}

// (task mang) Am luong coi tu dashboard: buzzer = {volume: 0..100, testAt: <ms>}
// testAt doi -> keu thu 2 tieng (nut "Thu coi"). Firebase chua co -> day muc dang dung len.
void syncBuzzerFromCloud() {
  static double lastTestAt = -1;
  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/buzzer.json?auth=" + String(firebaseAuth));
  http.setTimeout(5000);
  int code = http.GET();
  String body = (code == 200) ? http.getString() : "";
  http.end();
  if (code != 200) return;
  body.trim();

  if (body == "null" || body.length() == 0) {
    HTTPClient& put = fbBegin("https://" + String(firebaseHost) + "/buzzer.json?auth=" + String(firebaseAuth));
    put.addHeader("Content-Type", "application/json");
    put.setTimeout(5000);
    put.PUT("{\"volume\":" + String(buzzerVol) + "}");
    put.end();
    lastTestAt = 0;
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) return;
  int v = doc["volume"] | (int)buzzerVol;
  double testAt = doc["testAt"] | 0.0;
  if (v < 0) v = 0;
  if (v > 100) v = 100;

  if (v != buzzerVol) {
    buzzerVol = v;
    LOCK(); prefs.putUChar("bzvol", v); UNLOCK();
    logln("Dashboard: am luong coi " + String(v) + "%");
  }
  // Lan doc dau tien chi ghi nho, khong keu (khoi dong lai khong keu bat ngo)
  if (lastTestAt >= 0 && testAt != lastTestAt) buzzerPreview = true;
  lastTestAt = testAt;
}

// (task mang) Tai lop dang diem danh + lop cua tung SV
void syncSessionFromCloud() {
  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/session.json?auth=" + String(firebaseAuth));
  http.setTimeout(5000);
  int code = http.GET();
  String body = (code == 200) ? http.getString() : "";
  http.end();
  if (code != 200) return;

  String cls = "", clsName = "";
  body.trim();
  if (body != "null" && body.length()) {
    JsonDocument doc;
    if (deserializeJson(doc, body)) return;
    cls = doc["classId"] | "";
    clsName = doc["className"] | "";
  }

  HTTPClient& h2 = fbBegin("https://" + String(firebaseHost) + "/studentClass.json?auth=" + String(firebaseAuth));
  h2.setTimeout(5000);
  code = h2.GET();
  String body2 = (code == 200) ? h2.getString() : "";
  h2.end();
  if (code != 200) return;

  JsonDocument doc2;
  if (deserializeJson(doc2, body2)) return;
  static String fu[MAX_STUDENTS], fc[MAX_STUDENTS];
  int n = 0;
  if (doc2.is<JsonObject>()) {
    for (JsonPair kv : doc2.as<JsonObject>()) {
      if (n >= MAX_STUDENTS) break;
      fu[n] = String(kv.key().c_str());
      fc[n] = kv.value().as<String>();
      n++;
    }
  }

  LOCK();
  bool changed = (cls != sessionClass);
  sessionClass = cls;
  sessionClassName = clsName;
  for (int i = 0; i < n; i++) { stuClassUID[i] = fu[i]; stuClassId[i] = fc[i]; }
  stuClassCount = n;
  UNLOCK();
  if (changed) logln(cls.length() ? "Dashboard: dang diem danh lop " + (clsName.length() ? clsName : cls)
                                  : String("Dashboard: diem danh khong gioi han lop"));
}

// Chi xep vao hang doi - task mang se gui len Firebase ngay sau do
void recordAttendance(String name, String uidSpaced) {
  PendingRecord rec;
  rec.uid = uidSpaced;
  rec.name = name;
  rec.temperature = temperature;
  rec.humidity = humidity;
  rec.capturedAt = currentEpoch();

  LOCK();
  rec.id = nextRecordId++;
  enqueue(rec);
  int n = pendingCount;
  UNLOCK();

  bool online = WiFi.status() == WL_CONNECTED;
  if (!online) logln("Chua co mang - da cat vao hang doi (" + String(n) + " ban ghi dang cho)");
  ev("{\"t\":\"attend\",\"uid\":\"" + uidKey(uidSpaced) + "\",\"name\":\"" + jsonEscape(name) +
     "\",\"res\":\"queued\",\"wifi\":" + String(online ? "true" : "false") + ",\"pending\":" + String(n) + "}");
}

// Goi khi da LOCK()
void enqueue(PendingRecord rec) {
  if (pendingCount >= QUEUE_SIZE) {
    // Hang doi day: bo ban ghi cu nhat de con cho cho ban ghi moi
    logln("Hang doi day - bo ban ghi cu nhat: " + pendingQueue[0].name);
    for (int i = 1; i < QUEUE_SIZE; i++) pendingQueue[i - 1] = pendingQueue[i];
    pendingCount = QUEUE_SIZE - 1;
  }
  pendingQueue[pendingCount++] = rec;
  sendKick = true;
}

// (task mang) Gui het hang doi diem danh. Tra ve false neu gap loi.
bool flushQueue() {
  while (true) {
    LOCK();
    if (pendingCount == 0) { UNLOCK(); return true; }
    PendingRecord rec = pendingQueue[0];
    UNLOCK();

    String uid = uidKey(rec.uid);

    // Kiem tra SV con tren Firebase khong (co the vua bi xoa tren web trong luc cho gui)
    int exists = studentExistsInCloud(uid);
    if (exists < 0) {               // loi mang -> thu lai sau
      ev("{\"t\":\"sendfail\",\"uid\":\"" + uid + "\",\"code\":" + String(lastFbCode) + "}");
      return false;
    }
    if (exists == 0) {
      LOCK();
      bool waitingPush = false;     // the vua dang ky, chua day len kip -> giu lai, cho
      for (int i = 0; i < pendingStudentCount; i++) if (pendingStudents[i] == uid) waitingPush = true;
      if (!waitingPush) {
        if (pendingCount > 0 && pendingQueue[0].id == rec.id) {
          for (int i = 1; i < pendingCount; i++) pendingQueue[i - 1] = pendingQueue[i];
          pendingCount--;
        }
        int idx = findStudent(uid);
        if (idx >= 0) {             // xoa khoi danh sach tren board ngay
          for (int i = idx + 1; i < rosterCount; i++) roster[i - 1] = roster[i];
          rosterCount--;
          rosterVersion++;
          saveRoster();
        }
      }
      UNLOCK();
      if (waitingPush) return false;
      logln("Bo ban ghi diem danh: SV " + uid + " da bi xoa tren Firebase");
      ev("{\"t\":\"dropped\",\"uid\":\"" + uid + "\",\"reason\":\"deleted\"}");
      continue;
    }

    bool ok = sendRecord(rec);     // mat 1-8 giay, KHONG giu khoa
    if (ok) attendSendVer++;

    if (!ok) {
      ev("{\"t\":\"sendfail\",\"uid\":\"" + uid + "\",\"code\":" + String(lastFbCode) + "}");
      return false;
    }

    LOCK();
    if (pendingCount > 0 && pendingQueue[0].id == rec.id) {
      for (int i = 1; i < pendingCount; i++) pendingQueue[i - 1] = pendingQueue[i];
      pendingCount--;
    }
    int left = pendingCount;
    String sess = sessionClass, sessName = sessionClassName;
    bool inSession = sess.length() && classOfStudent(uid) == sess;
    UNLOCK();

    // Ban ghi da len Firebase -> bao Telegram (ban gui bu sau khi mat mang co ghi chu)
    time_t nowSec = currentEpoch();
    bool late = rec.capturedAt > 0 && nowSec > 0 && nowSec - rec.capturedAt > 60;
    String msg = "✅ <b>Điểm danh thành công</b>\n👤 " + htmlEscape(rec.name) + "\n";
    if (inSession) msg += "🏫 Lớp: " + htmlEscape(sessName.length() ? sessName : sess) + "\n";
    msg += "🏷 UID: <code>" + rec.uid + "</code>\n";
    msg += "🕒 " + fmtEpoch(rec.capturedAt > 0 ? rec.capturedAt : nowSec);
    if (!isnan(rec.temperature)) msg += "\n🌡 " + String(rec.temperature, 1) + " °C · 💧 " + floatOrNull(rec.humidity) + " %";
    if (late) msg += "\n<i>(gửi bù sau khi board mất mạng)</i>";
    tgNotify(TG_ATTEND, msg);

    ev("{\"t\":\"flush\",\"uid\":\"" + uid + "\",\"code\":" + String(lastFbCode) +
       ",\"key\":\"" + lastFbKey + "\",\"pending\":" + String(left) + "}");
  }
}

// ====================================================================
//  DANG KY THE MOI (nut BOOT)
// ====================================================================
// Mot nut BOOT lam 2 viec:
//   bam nhanh      -> bat/tat che do dang ky the
//   giu 3 giay     -> mo trang cau hinh WiFi
//
// Luu y: KHONG dung cach "giu BOOT luc cam dien", vi GPIO0 keo xuong luc
// khoi dong se dua ESP32 vao che do nap firmware, chuong trinh khong chay.
void checkButton() {
  static bool lastState = HIGH;
  static unsigned long pressStart = 0;
  static bool longFired = false;

  bool state = digitalRead(BOOT_BTN);

  if (lastState == HIGH && state == LOW) {          // vua bam xuong
    lastState = LOW;
    pressStart = millis();
    longFired = false;
    return;
  }

  if (lastState == LOW && state == LOW) {           // dang giu
    if (!longFired && millis() - pressStart >= LONG_PRESS_MS) {
      longFired = true;
      startConfigPortal();                          // khong bao gio tra ve
    }
    return;
  }

  if (lastState == LOW && state == HIGH) {          // vua tha ra
    lastState = HIGH;
    if (!longFired && millis() - pressStart >= 50) setEnrollMode(!enrollMode);
  }
}

void setEnrollMode(bool on) {
  // Thoat giua chung 1 lan dang ky tu dashboard (bam BOOT / huy tren web)
  if (!on && remoteEnrollOnce) {
    reportEnrollResult("", "", "cancel");
    remoteEnrollOnce = false;
    LOCK(); remoteEnrollName = ""; remoteEnrollClass = ""; UNLOCK();
  }
  // Vao che do dang ky bang nut BOOT / Serial -> khong dung ten cu cua dashboard
  if (on && !remoteEnrollReq && !remoteEnrollOnce) { LOCK(); remoteEnrollName = ""; remoteEnrollClass = ""; UNLOCK(); }
  enrollMode = on;
  enrollStarted = millis();
  holdUntil = 0;

  lcd->clear();
  if (on) {
    logln("=> Vao che do DANG KY THE");
    beep(2, 80);
    showEnrollScreen();
  } else {
    logln("=> Thoat che do dang ky");
    beep(1, 80);
    showReadyScreen();
  }
}

void handleEnroll(String uidSpaced) {
  String key = uidKey(uidSpaced);
  enrollStarted = millis();

  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);
  lcd->clear();

  LOCK();
  int idx = findStudent(key);
  String oldName = (idx >= 0) ? roster[idx].name : "";
  bool full = rosterCount >= MAX_STUDENTS;
  String name = remoteEnrollName.length() ? remoteEnrollName
                                           : "SV " + String(rosterCount + 1);   // ten tam, doi lai tren dashboard
  bool nvsOk = false;
  if (idx < 0 && !full) {
    roster[rosterCount].uid = key;
    roster[rosterCount].name = name;
    rosterCount++;
    rosterVersion++;
    nvsOk = saveRoster();
    queueStudent(key, remoteEnrollClass);            // task mang se day len Firebase (kem lop)
  }
  UNLOCK();

  if (idx >= 0) {
    ev("{\"t\":\"enroll\",\"uid\":\"" + key + "\",\"name\":\"" + jsonEscape(oldName) + "\",\"res\":\"exists\"}");
    lcd->setCursor(0, 0);
    lcd->print("The da co roi");
    lcd->setCursor(0, 1);
    lcd->print(oldName.substring(0, 16));
    beep(1, 400);
    finishRemoteEnroll(key, oldName, "exists");
    showResult(1500);
    return;
  }

  if (full) {
    ev("{\"t\":\"enroll\",\"uid\":\"" + key + "\",\"res\":\"full\"}");
    lcd->setCursor(0, 0);
    lcd->print("Danh sach day");
    beep(2, 150);
    finishRemoteEnroll(key, "", "full");
    showResult(1500);
    return;
  }

  logln("Da dang ky the moi: " + uidSpaced + " -> " + name);
  ev("{\"t\":\"enroll\",\"uid\":\"" + key + "\",\"name\":\"" + jsonEscape(name) + "\",\"res\":\"added\",\"nvs\":" +
     String(nvsOk ? "true" : "false") + ",\"wifi\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false") + "}");

  lcd->setCursor(0, 0);
  lcd->print("Da dang ky!");
  lcd->setCursor(0, 1);
  lcd->print(remoteEnrollName.length() ? name.substring(0, 16) : name + " - doi ten");
  digitalWrite(LED_GREEN, HIGH);
  beep(1, 150);
  finishRemoteEnroll(key, name, "added");
  showResult(1800);
}

// Gui ket qua dang ky ve dashboard (task mang se ghi vao command/enrollResult)
void reportEnrollResult(String key, String name, String res) {
  LOCK();
  enrollResultJson = "{\"uid\":\"" + key + "\",\"name\":\"" + jsonEscape(name) + "\",\"res\":\"" + res +
                     "\",\"at\":{\".sv\":\"timestamp\"}}";
  enrollResultReady = true;
  UNLOCK();
}

// Dang ky tu dashboard: chi 1 the, xong thi thoat che do dang ky
void finishRemoteEnroll(String key, String name, String res) {
  if (!remoteEnrollOnce) return;
  reportEnrollResult(key, name, res);
  remoteEnrollOnce = false;
  LOCK(); remoteEnrollName = ""; remoteEnrollClass = ""; UNLOCK();
  enrollMode = false;                 // showResult() xong se ve man hinh cho
}

// Goi khi da LOCK()
void queueStudent(String key, String cls) {
  if (pendingStudentCount >= QUEUE_SIZE) return;
  pendingStudentClass[pendingStudentCount] = cls;
  pendingStudents[pendingStudentCount++] = key;
  sendKick = true;
}

// (task mang) Day cac the moi dang ky len Firebase. Tra ve false neu gap loi.
bool flushStudentQueue() {
  while (true) {
    LOCK();
    if (pendingStudentCount == 0) { UNLOCK(); return true; }
    String key = pendingStudents[0];
    String cls = pendingStudentClass[0];
    int idx = findStudent(key);
    String name = (idx >= 0) ? roster[idx].name : "";
    UNLOCK();

    bool ok = true;
    if (idx >= 0) {
      ok = pushStudent(key, name, cls);
      ev("{\"t\":\"student\",\"uid\":\"" + key + "\",\"ok\":" + String(ok ? "true" : "false") +
         ",\"code\":" + String(lastFbCode) + "}");
    }
    if (!ok) return false;

    LOCK();
    if (pendingStudentCount > 0 && pendingStudents[0] == key) {
      for (int i = 1; i < pendingStudentCount; i++) {
        pendingStudents[i - 1] = pendingStudents[i];
        pendingStudentClass[i - 1] = pendingStudentClass[i];
      }
      pendingStudentCount--;
    }
    UNLOCK();
  }
}

// ====================================================================
//  KET NOI FIREBASE DUNG CHUNG (chi goi tu task mang)
//  Truoc day moi request tao 1 HTTPClient moi -> moi lan bat tay TLS lai
//  (~1-2 giay/request), 1 vong task mang co 3-5 request nen diem danh / them SV
//  phai cho rat lau moi len Firebase. Gio giu 1 ket noi keep-alive dung lai.
// ====================================================================
WiFiClientSecure fbTls;
HTTPClient       fbHttp;

HTTPClient& fbBegin(const String& url) {
  static bool init = false;
  if (!init) {
    fbTls.setInsecure();
    init = true;
  }
  fbHttp.begin(fbTls, url);
  fbHttp.setReuse(true);
  return fbHttp;
}

// Ket noi keep-alive co the da bi Firebase dong trong luc nghi:
// loi gui (chua toi server) -> mo ket noi moi va thu lai ngay 1 lan
bool fbRetryable(int code) {
  return code == HTTPC_ERROR_CONNECTION_REFUSED || code == HTTPC_ERROR_SEND_HEADER_FAILED ||
         code == HTTPC_ERROR_SEND_PAYLOAD_FAILED || code == HTTPC_ERROR_NOT_CONNECTED;
}

// ====================================================================
//  TASK MANG (nhan 0)
// ====================================================================
void netTask(void* arg) {
  unsigned long lastHb = 0, lastSync = 0, lastNtp = 0, lastFail = 0, lastCmd = 0, lastAtt = 0;
  unsigned long lastEnvLog = 0, lastEnvCfg = 0, lastPrune = 0, lastTgPoll = 0;
  bool envLogged = false, pruned = false;
  bool failed = false;

  for (;;) {
    if (WiFi.status() == WL_CONNECTED) {
      bool kick = netKick;
      netKick = false;
      unsigned long now = millis();

      if (!timeSynced && (kick || now - lastNtp >= 30000)) {
        lastNtp = now;
        syncTime();
      }

      // Gui loi thi 5s sau moi thu lai, khong spam Firebase
      if (kick || !failed || millis() - lastFail >= 5000) {
        bool okStudents = flushStudentQueue();
        bool okRecords  = flushQueue();          // van gui diem danh du the moi bi loi
        bool okAlerts   = flushClassAlerts();
        failed = !okStudents || !okRecords || !okAlerts;
        if (failed) lastFail = millis();
      }

      // Vua quet the / dang ky -> gui ngay, khong cho het vong dong bo ben duoi
      #define FLUSH_IF_KICKED() if (sendKick) { sendKick = false; bool okS = flushStudentQueue(); bool okR = flushQueue(); bool okA = flushClassAlerts(); failed = !okS || !okR || !okA; if (failed) lastFail = millis(); }

      FLUSH_IF_KICKED();
      if (timeSynced && (kick || lastAtt == 0 || millis() - lastAtt >= ATTEND_SYNC_INTERVAL)) {
        lastAtt = millis();
        syncAttendedFromCloud();
      }

      FLUSH_IF_KICKED();
      if (kick || millis() - lastCmd >= COMMAND_POLL_INTERVAL) {
        lastCmd = millis();
        pollCommands();
      }

      FLUSH_IF_KICKED();
      if (kick || millis() - lastSync >= ROSTER_SYNC_INTERVAL) {
        lastSync = millis();
        syncRosterFromCloud();
        syncSessionFromCloud();
        syncBuzzerFromCloud();
      }

      FLUSH_IF_KICKED();
      if (kick || millis() - lastHb >= HEARTBEAT_INTERVAL) {
        lastHb = millis();
        sendHeartbeat();
      }

      FLUSH_IF_KICKED();
      // ---- Moi truong: nguong, su kien canh bao, lich su ----
      if (kick || lastEnvCfg == 0 || millis() - lastEnvCfg >= ENV_CFG_INTERVAL) {
        lastEnvCfg = millis();
        syncEnvConfig();
        syncTelegramFromCloud();
      }
      flushEnvEvents();
      flushTelegram();
      FLUSH_IF_KICKED();
      if (millis() - lastTgPoll >= TG_POLL_INTERVAL) {
        lastTgPoll = millis();
        pollTelegram();
      }
      // Diem dau tien ngay khi co gio NTP + so lieu, sau do 5 phut 1 diem
      // (gui loi thi 30s sau thu lai)
      if (timeSynced && dhtOk && (!envLogged || millis() - lastEnvLog >= ENV_LOG_INTERVAL)) {
        bool ok = sendEnvLog();
        envLogged = true;
        lastEnvLog = ok ? millis() : millis() - ENV_LOG_INTERVAL + 30000;
      }
      if (timeSynced && (!pruned || millis() - lastPrune >= ENV_PRUNE_INTERVAL)) {
        pruned = true;
        lastPrune = millis();
        pruneEnvLog();
      }
    }
    // Nghi toi da 50ms, nhung tinh day ngay khi co the moi quet
    for (int i = 0; i < 5 && !sendKick; i++) vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ====================================================================
//  DANH SACH SINH VIEN: bo nho trong (NVS) <-> Firebase
// ====================================================================
void loadRoster() {
  if (!prefs.isKey("n")) {
    // Lan dau cam dien: nap san danh sach mau va day len Firebase
    for (int i = 0; i < SEED_COUNT; i++) {
      roster[i].uid = SEED_UIDS[i];
      roster[i].name = SEED_NAMES[i];
      queueStudent(SEED_UIDS[i], "");
    }
    rosterCount = SEED_COUNT;
    saveRoster();
    logln("Da nap danh sach sinh vien mau");
    return;
  }

  rosterCount = prefs.getInt("n", 0);
  if (rosterCount > MAX_STUDENTS) rosterCount = MAX_STUDENTS;

  for (int i = 0; i < rosterCount; i++) {
    roster[i].uid  = prefs.getString(("u" + String(i)).c_str(), "");
    roster[i].name = prefs.getString(("m" + String(i)).c_str(), "");
  }
  logln("Da doc " + String(rosterCount) + " sinh vien tu bo nho");
}

// Tra ve false neu ghi NVS that bai (bo nho day / loi flash)
bool saveRoster() {
  bool ok = prefs.putInt("n", rosterCount) > 0;
  for (int i = 0; i < rosterCount; i++) {
    if (prefs.putString(("u" + String(i)).c_str(), roster[i].uid) == 0) ok = false;
    if (prefs.putString(("m" + String(i)).c_str(), roster[i].name) == 0) ok = false;
  }
  return ok;
}

int findStudent(String key) {
  for (int i = 0; i < rosterCount; i++) {
    if (roster[i].uid == key) return i;
  }
  return -1;
}

// Tai danh sach tu Firebase ve, de doi ten tren dashboard co hieu luc o board
// (task mang) Chay song song voi viec dang ky the o nhan 1, nen:
//  - ghi nho rosterVersion truoc khi tai; neu trong luc tai board vua dang ky
//    them the thi bo ket qua tai ve (lan sau tai lai), khong de mat the moi
//  - chi ghi NVS khi danh sach thuc su thay doi (do mon flash)
// Key cua Firebase push() bat dau bang 8 ky tu ma hoa thoi diem tao (ms).
// Tao tien to cho 1 thoi diem -> loc "cac ban ghi tao tu luc do" bang orderBy="$key".
String pushKeyPrefix(uint64_t ms) {
  const char* chars = "-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz";
  char out[9];
  for (int i = 7; i >= 0; i--) { out[i] = chars[ms % 64]; ms /= 64; }
  out[8] = 0;
  return String(out);
}

// (task mang) Danh sach "da diem danh hom nay" lay theo Firebase:
// xoa ban ghi / xoa lich su tren dashboard thi board cung quen luot do,
// SV quet lai se duoc ghi binh thuong thay vi bao "Da diem danh roi".
void syncAttendedFromCloud() {
  struct tm t;
  if (currentEpoch() == 0 || !getLocalTime(&t, 0)) return;
  int today = (t.tm_year + 1900) * 1000 + t.tm_yday;
  t.tm_hour = 0; t.tm_min = 0; t.tm_sec = 0;
  time_t start = mktime(&t);                 // 0h hom nay (gio VN)
  if (start <= 0) return;
  uint64_t startMs = (uint64_t)start * 1000ULL;

  uint32_t ver = attendSendVer;
  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/attendance.json?orderBy=%22%24key%22&startAt=%22" +
             pushKeyPrefix(startMs) + "%22&auth=" + String(firebaseAuth));
  http.setTimeout(8000);
  int code = http.GET();
  if (code != 200) { http.end(); return; }
  String body = http.getString();
  http.end();

  JsonDocument doc;
  if (deserializeJson(doc, body)) return;

  static String fresh[MAX_STUDENTS];
  int n = 0;
  if (!doc.isNull()) {
    for (JsonPair kv : doc.as<JsonObject>()) {
      JsonObject r = kv.value().as<JsonObject>();
      uint64_t ts = r["timestamp"] | (uint64_t)0;
      if (ts < startMs) continue;            // ban ghi gui bu cua hom truoc
      String uid = r["uid"] | "";
      uid.replace(" ", "");
      uid.toUpperCase();
      if (!uid.length()) continue;
      bool seen = false;
      for (int i = 0; i < n; i++) if (fresh[i] == uid) { seen = true; break; }
      if (!seen && n < MAX_STUDENTS) fresh[n++] = uid;
    }
  }

  LOCK();
  // Trong luc tai co ban ghi vua gui xong -> ket qua co the thieu, de lan sau
  if (attendSendVer != ver) { UNLOCK(); return; }
  // Giu cac lan quet chua gui len (con trong hang doi)
  for (int q = 0; q < pendingCount; q++) {
    String uid = uidKey(pendingQueue[q].uid);
    bool seen = false;
    for (int i = 0; i < n; i++) if (fresh[i] == uid) { seen = true; break; }
    if (!seen && n < MAX_STUDENTS) fresh[n++] = uid;
  }
  if (n < attendedCount) logln("Dong bo diem danh: " + String(attendedCount - n) + " luot da bi xoa tren Firebase");
  for (int i = 0; i < n; i++) attendedUIDs[i] = fresh[i];
  attendedCount = n;
  attendedDay = today;
  UNLOCK();
}

// (task mang) Doc lenh tu dashboard + gui ket qua dang ky
void pollCommands() {
  LOCK();
  bool hasResult = enrollResultReady;
  String result = enrollResultJson;
  UNLOCK();
  if (hasResult) {
    HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/command/enrollResult.json?auth=" + String(firebaseAuth));
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(5000);
    int code = http.PUT(result);
    http.end();
    if (code == 200) { LOCK(); if (enrollResultJson == result) enrollResultReady = false; UNLOCK(); }
  }

  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/command/enroll.json?auth=" + String(firebaseAuth));
  http.setTimeout(5000);
  int code = http.GET();
  if (code != 200) { http.end(); return; }
  String body = http.getString();
  http.end();
  body.trim();
  if (body == "null" || body.length() == 0) return;

  // Xoa lenh truoc khi lam, tranh lam lai 2 lan
  HTTPClient& del = fbBegin("https://" + String(firebaseHost) + "/command/enroll.json?auth=" + String(firebaseAuth));
  del.setTimeout(5000);
  int dcode = del.sendRequest("DELETE");
  del.end();
  if (dcode != 200) return;

  JsonDocument doc;
  if (deserializeJson(doc, body)) return;
  if (doc["stop"] | false) {
    logln("Dashboard: huy dang ky the");
    remoteEnrollStop = true;
    return;
  }
  String name = doc["name"] | "";
  name.trim();
  String cls = doc["class"] | "";
  cls.trim();
  LOCK(); remoteEnrollName = name; remoteEnrollClass = cls; UNLOCK();
  logln("Dashboard: vao che do dang ky the" + (name.length() ? " cho \"" + name + "\"" : ""));
  ev("{\"t\":\"remoteEnroll\",\"name\":\"" + jsonEscape(name) + "\"}");
  remoteEnrollReq = true;
}

void syncRosterFromCloud() {
  LOCK();
  bool busy = pendingStudentCount > 0;   // day the moi dang ky len truoc da
  uint32_t ver = rosterVersion;
  UNLOCK();
  if (busy) return;

  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/students.json?auth=" + String(firebaseAuth));
  http.setTimeout(8000);

  int code = http.GET();
  if (code != 200) {
    http.end();
    return;
  }

  String body = http.getString();
  http.end();

  JsonDocument doc;
  if (deserializeJson(doc, body)) return;     // JSON hong thi giu nguyen danh sach cu

  static Student fresh[MAX_STUDENTS];
  int n = 0;
  if (body != "null") {                        // "null" = tren Firebase chua co sinh vien nao
    JsonObject obj = doc.as<JsonObject>();
    if (obj.isNull()) return;
    for (JsonPair kv : obj) {
      if (n >= MAX_STUDENTS) break;
      fresh[n].uid = String(kv.key().c_str());
      fresh[n].name = kv.value().as<String>();
      n++;
    }
  }

  LOCK();
  if (rosterVersion != ver || pendingStudentCount > 0) { UNLOCK(); return; }

  bool changed = (n != rosterCount);
  for (int i = 0; i < n && !changed; i++) {
    if (fresh[i].uid != roster[i].uid || fresh[i].name != roster[i].name) changed = true;
  }
  if (changed) {
    for (int i = 0; i < n; i++) roster[i] = fresh[i];
    rosterCount = n;
    saveRoster();
  }
  UNLOCK();

  if (changed) {
    logln("Da cap nhat danh sach tu Firebase: " + String(n) + " sinh vien");
    emitStatus();
  }
}

// Co lop -> ghi ten + lop trong 1 lenh PATCH nhieu duong dan (Firebase ghi ca hai
// cung luc), dashboard khong bao gio thay SV moi ma "chua xep lop".
bool pushStudent(String key, String name, String cls) {
  int code;
  if (cls.length()) {
    HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/.json?auth=" + String(firebaseAuth));
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(8000);
    code = http.PATCH("{\"students/" + key + "\":\"" + jsonEscape(name) + "\",\"studentClass/" + key + "\":\"" +
                      jsonEscape(cls) + "\"}");
    http.end();
  } else {
    HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/students/" + key + ".json?auth=" + String(firebaseAuth));
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(8000);
    code = http.PUT("\"" + jsonEscape(name) + "\"");
    http.end();
  }

  lastFbCode = code;
  return code >= 200 && code < 300;
}

// ====================================================================
//  WIFI
// ====================================================================
void connectWiFi() {
  String ssid = prefs.getString("ssid", DEFAULT_SSID);
  String pass = prefs.getString("pass", DEFAULT_PASSWORD);

  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Dang ket noi");
  lcd->setCursor(0, 1);
  lcd->print(ssid.substring(0, 16));

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT) {
    delay(300);
    Serial.print(".");
  }
  logln("");

  if (WiFi.status() == WL_CONNECTED) {
    onWiFiConnected();
    return;
  }

  logln("Khong ket noi duoc WiFi: " + ssid);

  // Chua tung luu WiFi nao (board that moi nap code) -> mo thang trang cau hinh
  if (!prefs.isKey("ssid")) {
    startConfigPortal();   // khong bao gio tra ve
  }

  // Da tung luu WiFi roi: chay offline va tu thu lai, khong chan viec diem danh
  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Khong co WiFi");
  lcd->setCursor(0, 1);
  lcd->print("Chay offline");
  delay(1500);
}

void ensureWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!wasConnected) onWiFiConnected();
    return;
  }

  if (wasConnected) {
    wasConnected = false;
    wifiLostAt = millis();
    logln("Mat ket noi WiFi - se tu thu lai");
  }

  if (millis() - lastWifiRetry < WIFI_RETRY_INTERVAL) return;
  lastWifiRetry = millis();

  logln("Dang thu ket noi lai WiFi...");
  LOCK();
  String ssid = prefs.getString("ssid", DEFAULT_SSID);
  String pass = prefs.getString("pass", DEFAULT_PASSWORD);
  UNLOCK();
  WiFi.disconnect();
  WiFi.begin(ssid.c_str(), pass.c_str());
}

void onWiFiConnected() {
  static bool firstTime = true;
  wasConnected = true;
  logln("WiFi da ket noi: " + WiFi.localIP().toString());
  logln("Cuong do song (RSSI): " + String(WiFi.RSSI()) + " dBm");

  String net = "📶 WiFi: " + htmlEscape(WiFi.SSID()) + " · " + WiFi.localIP().toString() + " · " + String(WiFi.RSSI()) + " dBm";
  if (firstTime) {
    tgNotify(TG_DEVICE, "🟢 <b>Máy điểm danh đã khởi động</b>\n" + net + "\n👥 " + String(rosterCount) + " sinh viên trong danh sách");
  } else {
    String off = "";
    if (wifiLostAt) {
      unsigned long sec = (millis() - wifiLostAt) / 1000;
      off = "\n⏱ Mất mạng " + (sec >= 60 ? String(sec / 60) + " phút " : String("")) + String(sec % 60) + " giây";
    }
    tgNotify(TG_DEVICE, "🔄 <b>Máy điểm danh có mạng trở lại</b>\n" + net + off);
  }
  firstTime = false;
  wifiLostAt = 0;

  netKick = true;       // task mang: dong bo gio, gui bu, heartbeat, tai danh sach ngay
  emitStatus();
}

// (task mang) co the mat toi 5 giay
void syncTime() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER_1, NTP_SERVER_2);

  struct tm timeInfo;
  if (getLocalTime(&timeInfo, 5000)) {
    timeSynced = true;
    char buf[32];
    strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M:%S", &timeInfo);
    logln("Da dong bo gio: " + String(buf));
    ev("{\"t\":\"ntp\",\"ok\":true}");
  } else {
    logln("Chua lay duoc gio NTP - 30s sau thu lai, tam dung gio server cua Firebase");
  }
}

// Tra ve epoch (giay, UTC) neu da dong bo duoc gio that, nguoc lai tra ve 0
time_t currentEpoch() {
  if (!timeSynced) return 0;
  time_t now = time(nullptr);
  return (now > 1700000000) ? now : 0;   // < nam 2023 nghia la dong ho chua dung
}

// ====================================================================
//  TRANG CAU HINH WIFI (board tu phat WiFi rieng)
// ====================================================================
void startConfigPortal() {
  logln("=> Vao che do cau hinh WiFi");

  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP_STA);

  scanResultsHTML = buildNetworkOptions();

  WiFi.softAP(AP_SSID, AP_PASSWORD);
  delay(300);

  IPAddress ip = WiFi.softAPIP();
  logln("Ten WiFi: " + String(AP_SSID) + " / mat khau: " + String(AP_PASSWORD));
  logln("Mo trinh duyet vao: http://" + ip.toString());

  dnsServer.start(53, "*", ip);
  server.on("/", HTTP_GET, handlePortalRoot);
  server.on("/save", HTTP_POST, handlePortalSave);
  server.onNotFound(handlePortalRoot);     // bat moi dia chi -> tu bat trang cau hinh
  server.begin();

  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Cau hinh WiFi");
  lcd->setCursor(0, 1);
  lcd->print(AP_SSID);

  beepWait(3, 100);

  while (true) {
    dnsServer.processNextRequest();
    server.handleClient();
    delay(5);
  }
}

String buildNetworkOptions() {
  logln("Dang quet cac mang WiFi xung quanh...");
  int n = WiFi.scanNetworks();

  String html = "";
  for (int i = 0; i < n; i++) {
    // ESP32 chi bat duoc 2.4GHz nen danh sach quet duoc da la mang dung bang tan
    html += "<option value=\"" + htmlEscape(WiFi.SSID(i)) + "\">";
    html += htmlEscape(WiFi.SSID(i)) + " (" + String(WiFi.RSSI(i)) + " dBm)";
    html += "</option>";
  }
  if (n == 0) html = "<option value=\"\">Khong thay mang nao</option>";

  logln("Tim thay " + String(n) + " mang");
  return html;
}

void handlePortalRoot() {
  String html =
    "<!DOCTYPE html><html lang=\"vi\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>Cau hinh WiFi</title><style>"
    "body{font-family:system-ui,-apple-system,sans-serif;background:#f8f9fa;color:#212529;"
    "margin:0;padding:24px;line-height:1.6}"
    ".box{max-width:420px;margin:0 auto;background:#fff;border:1px solid #dee2e6;"
    "border-radius:12px;padding:20px}"
    "h1{font-size:20px;margin:0 0 4px}p.s{color:#868e96;margin:0 0 20px;font-size:14px}"
    "label{display:block;font-size:13px;font-weight:600;margin:14px 0 4px}"
    "select,input{width:100%;padding:10px;font-size:16px;border:1px solid #ced4da;"
    "border-radius:8px;box-sizing:border-box}"
    "button{width:100%;margin-top:18px;padding:12px;font-size:16px;font-weight:600;"
    "background:#1971c2;color:#fff;border:none;border-radius:8px}"
    ".n{background:#fff4e6;border:1px solid #ffd8a8;border-radius:8px;padding:10px 14px;"
    "font-size:13px;margin-top:16px}"
    "</style></head><body><div class=\"box\">"
    "<h1>Diem danh RFID</h1><p class=\"s\">Chon WiFi cho board ESP32</p>"
    "<form method=\"POST\" action=\"/save\">"
    "<label>Ten WiFi</label><select name=\"ssid\">" + scanResultsHTML + "</select>"
    "<label>Mat khau</label><input type=\"password\" name=\"pass\" placeholder=\"De trong neu WiFi mo\">"
    "<button type=\"submit\">Luu va khoi dong lai</button></form>"
    "<div class=\"n\">Board chi bat duoc WiFi 2.4GHz. WiFi co trang dang nhap "
    "(quan ca phe, truong hoc) se khong dung duoc - hay dung hotspot dien thoai.</div>"
    "</div></body></html>";

  server.send(200, "text/html; charset=utf-8", html);
}

void handlePortalSave() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");

  if (ssid.length() == 0) {
    server.send(200, "text/html; charset=utf-8",
                "<meta charset=\"utf-8\"><p>Chua chon ten WiFi. <a href=\"/\">Quay lai</a></p>");
    return;
  }

  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);

  logln("Da luu WiFi: " + ssid);

  server.send(200, "text/html; charset=utf-8",
    "<!DOCTYPE html><meta charset=\"utf-8\">"
    "<body style=\"font-family:system-ui;padding:24px;line-height:1.6\">"
    "<h2>Da luu</h2><p>Board dang khoi dong lai va ket noi vao <b>" + htmlEscape(ssid) + "</b>.</p>"
    "<p>Xem man hinh LCD tren board de biet da ket noi duoc chua.</p></body>");

  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Da luu WiFi");
  lcd->setCursor(0, 1);
  lcd->print("Khoi dong lai...");

  delay(1500);
  ESP.restart();
}

// ====================================================================
//  GUI LEN FIREBASE
// ====================================================================
// 1 = SV co tren Firebase, 0 = khong co (da bi xoa), -1 = loi mang
int studentExistsInCloud(String key) {
  if (WiFi.status() != WL_CONNECTED) return -1;
  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/students/" + key + ".json?auth=" + String(firebaseAuth));
  http.setTimeout(5000);
  int code = http.GET();
  if (fbRetryable(code)) code = http.GET();      // ket noi cu da dong -> mo lai
  lastFbCode = code;
  if (code != 200) { http.end(); return -1; }
  String body = http.getString();
  http.end();
  body.trim();
  return (body == "null") ? 0 : 1;
}

bool sendRecord(PendingRecord rec) {
  if (WiFi.status() != WL_CONNECTED) return false;

    // POST vao node ".json" khien Firebase tu sinh key duy nhat cho moi lan diem danh
  // (giong push() cua Firebase SDK), tranh ghi de du lieu cu
  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/attendance.json?auth=" + String(firebaseAuth));
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);

  String payload = "{";
  payload += "\"uid\":\"" + rec.uid + "\",";
  payload += "\"name\":\"" + jsonEscape(rec.name) + "\",";
  payload += "\"temperature\":" + floatOrNull(rec.temperature) + ",";
  payload += "\"humidity\":" + floatOrNull(rec.humidity) + ",";
  if (rec.capturedAt > 0) {
    // Co gio NTP -> luu dung thoi diem quet the (ke ca ban ghi gui bu sau khi mat mang)
    payload += "\"timestamp\":" + epochMillisString(rec.capturedAt);
  } else {
    payload += "\"timestamp\":{\".sv\":\"timestamp\"}";   // Firebase tu dien gio server (ms)
  }
  payload += "}";

  int code = http.POST(payload);
  if (fbRetryable(code)) code = http.POST(payload);   // chua toi server -> gui lai khong bi trung
  String resp = (code > 0) ? http.getString() : "";
  logln("Firebase response code: " + String(code));
  if (code > 0) logln("Firebase response: " + resp);
  http.end();

  // Firebase tra ve {"name":"-Nxxxx"} = key cua ban ghi vua tao
  lastFbCode = code;
  lastFbKey = "";
  JsonDocument doc;
  if (code >= 200 && code < 300 && !deserializeJson(doc, resp)) {
    lastFbKey = doc["name"] | "";
  }

  return code >= 200 && code < 300;
}

// Bao cho dashboard biet ESP32 dang online, kem IP / song WiFi / cam bien hien tai
void sendHeartbeat() {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/device.json?auth=" + String(firebaseAuth));
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);

  String payload = "{";
  payload += "\"lastSeen\":{\".sv\":\"timestamp\"},";
  payload += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  payload += "\"ssid\":\"" + jsonEscape(WiFi.SSID()) + "\",";
  payload += "\"rssi\":" + String(WiFi.RSSI()) + ",";
  payload += "\"temperature\":" + floatOrNull(temperature) + ",";
  payload += "\"humidity\":" + floatOrNull(humidity) + ",";
  payload += "\"heatIndex\":" + floatOrNull(heatIndex) + ",";
  payload += "\"dhtOk\":" + String(dhtOk ? "true" : "false") + ",";
  payload += "\"tState\":" + String(tState) + ",";
  payload += "\"hState\":" + String(hState) + ",";
  payload += "\"pending\":" + String(pendingCount) + ",";
  payload += "\"enroll\":" + String(enrollMode ? "true" : "false");
  payload += "}";

  http.PUT(payload);
  http.end();
}

// ====================================================================
//  MAN HINH LCD
// ====================================================================
// Quet bus I2C tim module LCD, va in ket qua ra Serial de de chan doan
// khi man hinh sang den nen nhung khong hien chu.
uint8_t detectLcdAddress() {
  uint8_t known = 0;       // 0x27 (PCF8574) hoac 0x3F (PCF8574A)
  uint8_t firstSeen = 0;

  logln("Dang quet bus I2C (SDA=21, SCL=22)...");
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() != 0) continue;

    logln("  Thay thiet bi I2C o dia chi 0x" + String(addr, HEX));
    if (firstSeen == 0) firstSeen = addr;
    if (addr == 0x27 || addr == 0x3F) known = addr;
  }

  if (known != 0) {
    logln("=> Dung LCD o dia chi 0x" + String(known, HEX));
    return known;
  }
  if (firstSeen != 0) {
    logln("=> Khong thay dia chi LCD quen thuoc, thu dung 0x" + String(firstSeen, HEX));
    return firstSeen;
  }

  logln("=> KHONG thay thiet bi I2C nao!");
  logln("   Kiem tra: day SDA vao GPIO21, SCL vao GPIO22, VCC cua LCD vao 5V, GND chung.");
  return 0x27;
}

// Doc thanh ghi VersionReg cua RC522 qua SPI.
//   0x91 / 0x92 = chip that, 0x88 / 0xB2 / 0x12 ... = chip clone (van dung duoc)
//   0x00 / 0xFF = ESP32 KHONG noi chuyen duoc voi RC522 (loi day / nguon)
// Lenh "RSTTEST": kiem tra day RST cua RC522 co thuc su noi vao G4 khong.
// G4 = LOW -> chip vao che do tat (power-down), khong tra loi SPI (doc ra 0x00/0xFF).
// Van doc duoc 0x82 khi G4 = LOW -> day RST KHONG noi vao G4.
void rstTest() {
  logln("=== KIEM TRA DAY RST (G" + String(RST_PIN) + ") ===");
  byte before = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  pinMode(RST_PIN, OUTPUT);
  digitalWrite(RST_PIN, LOW);
  delay(20);
  byte low1 = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  delay(200);
  byte low2 = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  digitalWrite(RST_PIN, HIGH);
  delay(50);
  rfidInit();
  byte after = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  logln("VersionReg: truoc 0x" + String(before, HEX) + " | G4=LOW 0x" + String(low1, HEX) + ", 0x" + String(low2, HEX) +
        " | sau 0x" + String(after, HEX));
  bool wired = (low1 == 0x00 || low1 == 0xFF) && (low2 == 0x00 || low2 == 0xFF);
  logln(wired ? "=> Day RST NOI DUNG vao G4" : "=> Day RST KHONG noi vao G4 (hoac chip bo qua RST) - kiem tra lai day!");
  ev("{\"t\":\"rsttest\",\"wired\":" + String(wired ? "true" : "false") + ",\"low\":\"" + String(low1, HEX) + "\"}");
}

// Khoi tao RC522 + giu chan RST o muc HIGH bang ESP32.
// Thu vien de RST la INPUT (chi nho dien tro keo len yeu tren module) -> day RST
// tren breadboard bat nhieu (PWM coi, I2C LCD) la keo xuong -> chip reset lien tuc.
void rfidInit() {
  pinMode(RST_PIN, OUTPUT);
  digitalWrite(RST_PIN, LOW);      // reset cung sach se
  delayMicroseconds(200);
  digitalWrite(RST_PIN, HIGH);
  delay(50);                       // cho bo dao dong cua chip on dinh
  rfid.PCD_Init();
  pinMode(RST_PIN, OUTPUT);        // PCD_Init co the tra chan ve INPUT -> giu lai HIGH
  digitalWrite(RST_PIN, HIGH);
  rfid.PCD_SetAntennaGain(rfid.RxGain_max);   // chip clone doc the xa hon
}

// PCD_Init() dat: anten bat (TxControlReg bit0-1), TxASKReg = 0x40, TModeReg = 0x80.
// Sau khi RC522 tu reset, cac thanh ghi nay ve mac dinh (0x80 / 0x00 / 0x00).
bool rfidConfigOk() {
  byte tx   = rfid.PCD_ReadRegister(MFRC522::TxControlReg);
  byte ask  = rfid.PCD_ReadRegister(MFRC522::TxASKReg);
  byte tmod = rfid.PCD_ReadRegister(MFRC522::TModeReg);
  return (tx & 0x03) == 0x03 && ask == 0x40 && tmod == 0x80;
}

bool checkRfid(bool verbose) {
  byte v = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  rfidVersion = v;
  bool ok = (v != 0x00 && v != 0xFF);
  if (!verbose) return ok;

  logln("RC522 VersionReg = 0x" + String(v, HEX));
  if (ok) {
    logln("=> RC522 OK" + String((v == 0x91 || v == 0x92) ? "" : " (chip clone, van dung duoc)"));
    return true;
  }

  logln("=> KHONG giao tiep duoc voi RC522!");
  if (v == 0x00) {
    logln("   0x00: MISO khong co tin hieu / RC522 khong co nguon.");
    logln("   Kiem tra: 3.3V va GND cua RC522, MISO -> GPIO19, RST -> GPIO4.");
  } else {
    logln("   0xFF: MISO bi keo len / chan SDA(SS) sai.");
    logln("   Kiem tra: SDA(SS) -> GPIO5, SCK -> GPIO18, MOSI -> GPIO23, MISO -> GPIO19.");
  }
  logln("   Header RC522 chua han / han ho cung gay loi nay.");

  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Loi RC522: 0x");
  lcd->print(String(v, HEX));
  lcd->setCursor(0, 1);
  lcd->print("Kiem tra day!");
  beepWait(3, 300);
  delay(3000);
  return false;
}

void showReadyScreen() {
  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print(rfidOk ? "Quet the RFID" : "LOI RC522-day?");

  // Goc phai hang tren: dau hieu trang thai mang
  lcd->setCursor(15, 0);
  lcd->print(WiFi.status() == WL_CONNECTED ? "*" : "!");

  lcd->setCursor(0, 1);
  if (pendingCount > 0) {
    lcd->print("Cho gui: ");
    lcd->print(pendingCount);
  } else if (WiFi.status() == WL_CONNECTED) {
    lcd->print("WiFi da ket noi");
  } else {
    lcd->print("WiFi mat ket noi");
  }
}

void showEnrollScreen() {
  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("CHE DO DANG KY");
  lcd->setCursor(0, 1);
  lcd->print("Quet the moi...");
}

void showSensorScreen() {
  lcd->clear();
  lcd->setCursor(0, 0);
  if (!dhtOk) {
    lcd->print("CAM BIEN DHT22");
    lcd->setCursor(0, 1);
    lcd->print(dhtErr ? "LOI-kiem tra day" : "Dang doc...");
    return;
  }

  char buf[17];
  snprintf(buf, sizeof(buf), "T:%.1fC H:%.0f%%", temperature, humidity);
  lcd->print(buf);

  lcd->setCursor(0, 1);
  if      (tState ==  1) lcd->print("!! QUA NONG !!");
  else if (tState == -1) lcd->print("!! QUA LANH !!");
  else if (hState ==  1) lcd->print("!! DO AM CAO !!");
  else if (hState == -1) lcd->print("!!KHONG KHI KHO");
  else {
    snprintf(buf, sizeof(buf), "Cam nhan: %.1fC", isnan(heatIndex) ? temperature : heatIndex);
    lcd->print(buf);
  }
}

// ====================================================================
//  BAO CAO CHO TRANG KIEM TRA (kiem_tra_quet_the.html) QUA SERIAL
// ====================================================================
// Moi dong bat dau bang "@EV " la 1 su kien dang JSON, trang web doc qua USB.
// In ca dong bang 1 lan ghi -> 2 nhan cung in cung luc khong bi tron chu vao nhau
// ====================================================================
//  THONG BAO TELEGRAM
//  - loop() / task mang goi tgNotify() -> chi xep tin vao hang doi, khong cho mang
//  - task mang: flushTelegram() gui tung tin (<= 1 tin/giay), pollTelegram() nhan lenh
//  - cau hinh tren dashboard: node "telegram" = {enabled, token, chatId, events{...}, testAt}
//    ket qua gui gan nhat:    node "telegramStatus" = {ok, code, err, at, fwToken, fwChat}
//  Goi thang Bot API bang HTTPClient (khong can thu vien UniversalTelegramBot).
// ====================================================================
WiFiClientSecure tgTls;
HTTPClient       tgHttp;
int    tgLastCode = 0;      // chi task mang dung
String tgLastErr  = "";
long   tgOffset   = 0;      // update_id ke tiep can lay tu getUpdates
// Khong toi duoc Telegram (mang chan / mat Internet) -> tam nghi, de 1 lan bat tay TLS
// that bai (toi 8s) khong lap lai lien tuc va lam cham viec gui diem danh len Firebase.
unsigned long tgDownUntil = 0;
const unsigned long TG_DOWN_BACKOFF = 30000;
bool tgIsDown() { return tgDownUntil && (long)(millis() - tgDownUntil) < 0; }

// Goi khi da LOCK(): token / chat ID dang dung (dashboard ghi de secrets.h)
String tgEffToken() { return tgToken.length() ? tgToken : String(TELEGRAM_BOT_TOKEN); }
String tgEffChat()  { return tgChat.length()  ? tgChat  : String(TELEGRAM_CHAT_ID); }

void loadTelegramConfig() {
  tgToken = prefs.getString("tgtok", "");
  tgChat  = prefs.getString("tgchat", "");
  tgOn    = prefs.getBool("tgon", true);
  tgMask  = prefs.getUChar("tgmask", TG_ALL);
}

// Xep 1 tin vao hang doi. Tra ve false neu chua cau hinh / dang tat / loai tin bi tat.
bool tgNotify(uint8_t kind, const String& text, const String& chat) {
  LOCK();
  bool want = (kind == TG_TEST) || (tgOn && (tgMask & kind));
  bool ok = want && tgEffToken().length() && (chat.length() || tgEffChat().length());
  if (ok) {
    if (tgCount >= TG_QUEUE_SIZE) {               // day -> bo tin cu nhat
      for (int i = 1; i < TG_QUEUE_SIZE; i++) tgQueue[i - 1] = tgQueue[i];
      tgCount = TG_QUEUE_SIZE - 1;
    }
    tgQueue[tgCount].text = text;
    tgQueue[tgCount].kind = kind;
    tgQueue[tgCount].chat = chat;
    tgCount++;
  }
  UNLOCK();
  return ok;
}
bool tgNotify(uint8_t kind, const String& text) { return tgNotify(kind, text, ""); }

// Chuoi JSON giu xuong dong (jsonEscape bo ky tu dieu khien, Telegram can "\n")
String tgJsonText(const String& s) {
  String out = "";
  out.reserve(s.length() + 16);
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c >= 0 && c < 0x20) continue;
    else out += c;
  }
  return out;
}

String fmtEpoch(time_t sec) {
  if (sec <= 0) return "(chưa có giờ)";
  struct tm t;
  localtime_r(&sec, &t);                 // configTime() da dat mui gio GMT+7
  char buf[24];
  strftime(buf, sizeof(buf), "%H:%M:%S %d/%m/%Y", &t);
  return String(buf);
}

// (task mang) Goi 1 ham Bot API. Tra ve HTTP code (<= 0 = loi mang / TLS).
int tgApi(const String& token, const String& method, const String& payload, String& resp) {
  static bool init = false;
  if (!init) {
    tgTls.setInsecure();                 // giong Firebase; dung duoc ca khi qua proxy
    tgTls.setHandshakeTimeout(8);        // mac dinh 120s -> treo task mang qua lau
    init = true;
  }
  if (tgIsDown()) return HTTPC_ERROR_CONNECTION_REFUSED;
  tgHttp.begin(tgTls, "https://" + String(TELEGRAM_API_HOST) + "/bot" + token + "/" + method);
  tgHttp.setReuse(true);
  tgHttp.addHeader("Content-Type", "application/json");
  tgHttp.setTimeout(8000);
  int code = tgHttp.POST(payload);
  if (fbRetryable(code)) code = tgHttp.POST(payload);    // ket noi keep-alive cu da dong
  resp = (code > 0) ? tgHttp.getString() : "";
  tgHttp.end();
  if (code <= 0) { tgTls.stop(); tgDownUntil = millis() + TG_DOWN_BACKOFF; }
  else tgDownUntil = 0;
  return code;
}

// (task mang) Ghi ket qua gui gan nhat cho dashboard hien thi
void tgWriteStatus() {
  bool ok = tgLastCode >= 200 && tgLastCode < 300;
  String p = "{\"ok\":" + String(ok ? "true" : "false") + ",\"code\":" + String(tgLastCode) +
             ",\"err\":\"" + jsonEscape(tgLastErr) + "\",\"at\":{\".sv\":\"timestamp\"}" +
             ",\"fwToken\":" + String(strlen(TELEGRAM_BOT_TOKEN) ? "true" : "false") +
             ",\"fwChat\":\"" + jsonEscape(TELEGRAM_CHAT_ID) + "\"}";
  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/telegramStatus.json?auth=" + String(firebaseAuth));
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(5000);
  http.PUT(p);
  http.end();
}

// (task mang) Gui tin dau hang doi. Moi lan goi gui toi da 1 tin de khong lam cham Firebase.
void flushTelegram() {
  static unsigned long nextAt = 0;
  if (tgIsDown() || (nextAt && (long)(millis() - nextAt) < 0)) return;

  LOCK();
  if (tgCount == 0) { UNLOCK(); return; }
  TgMsg m = tgQueue[0];
  String token = tgEffToken();
  String chat  = m.chat.length() ? m.chat : tgEffChat();
  UNLOCK();

  String payload = "{\"chat_id\":\"" + jsonEscape(chat) + "\",\"text\":\"" + tgJsonText(m.text) +
                   "\",\"parse_mode\":\"HTML\",\"disable_web_page_preview\":true}";
  String resp;
  int code = token.length() ? tgApi(token, "sendMessage", payload, resp) : 401;

  String desc = "";
  long retryAfter = 0;
  if (resp.length()) {
    JsonDocument doc;
    if (!deserializeJson(doc, resp)) {
      desc = doc["description"] | "";
      retryAfter = doc["parameters"]["retry_after"] | 0;
    }
  }

  // 2xx: xong. 4xx (sai token / sai chat ID / bot bi chan): bo tin, khong ket hang doi.
  // 429 (gui qua nhanh), 5xx, loi mang: giu lai, thu lai sau.
  bool drop = (code >= 200 && code < 300) || (code >= 400 && code < 500 && code != 429);
  if (code == 429)      nextAt = millis() + (retryAfter > 0 ? retryAfter * 1000UL : 5000UL);
  else if (code <= 0)   nextAt = 0;                 // tgDownUntil da dat thoi gian nghi
  else if (code >= 500) nextAt = millis() + 10000;
  else                  nextAt = millis() + TG_MIN_GAP;

  if (drop) {
    LOCK();
    if (tgCount > 0 && tgQueue[0].text == m.text) {
      for (int i = 1; i < tgCount; i++) tgQueue[i - 1] = tgQueue[i];
      tgCount--;
    }
    UNLOCK();
  }

  if (code <= 0) desc = "Không kết nối được " + String(TELEGRAM_API_HOST) + " (mạng chặn hoặc mất mạng)";
  else if (code == 401 && !desc.length()) desc = "Sai bot token";
  if (code >= 200 && code < 300) desc = "";
  else logln("Telegram: gui loi " + String(code) + (desc.length() ? " - " + desc : String("")));

  bool changed = code != tgLastCode || desc != tgLastErr;
  tgLastCode = code;
  tgLastErr  = desc;
  if (changed || m.kind == TG_TEST) tgWriteStatus();
  // Giu ket noi keep-alive: pollTelegram() hoi moi 3s, mo TLS lai moi lan mat 1-2s
}

// (task mang) Tai cau hinh Telegram tu dashboard; Firebase chua co -> day cau hinh dang dung len.
void syncTelegramFromCloud() {
  static double lastTestAt = -1;
  static bool statusSent = false;

  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/telegram.json?auth=" + String(firebaseAuth));
  http.setTimeout(5000);
  int code = http.GET();
  String body = (code == 200) ? http.getString() : "";
  http.end();
  if (code != 200) return;
  body.trim();

  if (!statusSent) { statusSent = true; tgWriteStatus(); }   // dashboard biet firmware co token chua

  LOCK(); bool on = tgOn; uint8_t mask = tgMask; UNLOCK();
  if (body == "null" || body.length() == 0) {
    String p = "{\"enabled\":" + String(on ? "true" : "false") + ",\"token\":\"\",\"chatId\":\"\",\"events\":{" +
               "\"attend\":"     + String(mask & TG_ATTEND  ? "true" : "false") +
               ",\"wrongClass\":" + String(mask & TG_WRONG   ? "true" : "false") +
               ",\"invalid\":"    + String(mask & TG_INVALID ? "true" : "false") +
               ",\"env\":"        + String(mask & TG_ENV     ? "true" : "false") +
               ",\"device\":"     + String(mask & TG_DEVICE  ? "true" : "false") +
               ",\"dup\":"        + String(mask & TG_DUP     ? "true" : "false") + "}}";
    HTTPClient& put = fbBegin("https://" + String(firebaseHost) + "/telegram.json?auth=" + String(firebaseAuth));
    put.addHeader("Content-Type", "application/json");
    put.setTimeout(5000);
    put.PUT(p);
    put.end();
    lastTestAt = 0;
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) return;
  bool    nOn  = doc["enabled"] | on;
  String  nTok = doc["token"]  | "";
  String  nChat = doc["chatId"].is<long long>() ? String((long long)doc["chatId"].as<long long>())
                                                : String((const char*)(doc["chatId"] | ""));
  nTok.trim();
  nChat.trim();
  JsonVariant e = doc["events"];
  uint8_t nMask = 0;
  if (e["attend"]     | true) nMask |= TG_ATTEND;
  if (e["wrongClass"] | true) nMask |= TG_WRONG;
  if (e["invalid"]    | true) nMask |= TG_INVALID;
  if (e["env"]        | true) nMask |= TG_ENV;
  if (e["device"]     | true) nMask |= TG_DEVICE;
  if (e["dup"]        | true) nMask |= TG_DUP;
  double testAt = doc["testAt"] | 0.0;

  LOCK();
  bool changed = nOn != tgOn || nTok != tgToken || nChat != tgChat || nMask != tgMask;
  if (changed) {
    if (nTok != tgToken) tgOffset = 0;            // bot khac -> dem lai update_id
    tgOn = nOn; tgToken = nTok; tgChat = nChat; tgMask = nMask;
    prefs.putBool("tgon", nOn);
    prefs.putString("tgtok", nTok);
    prefs.putString("tgchat", nChat);
    prefs.putUChar("tgmask", nMask);
  }
  bool ready = tgEffToken().length() && tgEffChat().length();
  UNLOCK();
  if (changed) logln(String("Dashboard: Telegram ") + (nOn ? "BAT" : "TAT") + (ready ? "" : " (chua co token / chat ID)"));

  // Lan doc dau chi ghi nho (khoi dong lai khong gui tin thu bat ngo)
  if (lastTestAt >= 0 && testAt != lastTestAt) {
    String msg = "🔔 <b>Tin nhắn thử</b> từ máy điểm danh\n"
                 "📶 " + htmlEscape(WiFi.SSID()) + " · " + WiFi.localIP().toString() + "\n"
                 "🕒 " + fmtEpoch(currentEpoch()) + "\n"
                 "Gửi /start để xem các lệnh của bot.";
    if (!tgNotify(TG_TEST, msg)) {
      tgLastCode = 0;
      tgLastErr = "Chưa có bot token hoặc chat ID";
      tgWriteStatus();
    }
  }
  lastTestAt = testAt;
}

// ---------- Lenh cua bot (tham khao Bai1_MultiLED_Telegram) ----------
String tgHelpText() {
  return "🤖 <b>Bot máy điểm danh RFID</b>\n"
         "/status – trạng thái máy, WiFi, hàng đợi\n"
         "/homnay – sinh viên đã điểm danh hôm nay\n"
         "/vang – sinh viên chưa điểm danh\n"
         "/moitruong – nhiệt độ, độ ẩm phòng học\n"
         "/id – xem chat ID của cuộc trò chuyện này";
}

// Goi khi da LOCK(): SV co thuoc lop dang diem danh khong (khong chon lop = tat ca)
bool tgInSession(const String& key) {
  return !sessionClass.length() || classOfStudent(key) == sessionClass;
}

String tgCmdStatus() {
  LOCK();
  String s = "📟 <b>Trạng thái máy điểm danh</b>\n";
  s += "📶 WiFi: " + htmlEscape(WiFi.SSID()) + " · " + WiFi.localIP().toString() + " · " + String(WiFi.RSSI()) + " dBm\n";
  s += "🏷 Đầu đọc RFID: " + String(rfidOk ? "OK" : "LỖI – kiểm tra dây") + "\n";
  s += "🏫 Lớp đang điểm danh: " + (sessionClass.length() ? htmlEscape(sessionClassName.length() ? sessionClassName : sessionClass)
                                                          : String("không giới hạn")) + "\n";
  s += "👥 Đã điểm danh: " + String(attendedCount) + " / " + String(rosterCount) + " SV\n";
  s += "📤 Chờ gửi Firebase: " + String(pendingCount) + "\n";
  s += "⏱ Chạy được: " + String(millis() / 60000) + " phút\n";
  s += "🕒 " + fmtEpoch(currentEpoch());
  UNLOCK();
  return s;
}

String tgCmdList(bool present) {
  LOCK();
  String s = present ? "✅ <b>Đã điểm danh hôm nay</b>" : "⛔ <b>Chưa điểm danh</b>";
  if (sessionClass.length()) s += " – lớp " + htmlEscape(sessionClassName.length() ? sessionClassName : sessionClass);
  s += "\n";
  int n = 0, total = 0;
  for (int i = 0; i < rosterCount; i++) {
    if (!tgInSession(roster[i].uid)) continue;
    total++;
    if (alreadyAttended(roster[i].uid) != present) continue;
    n++;
    if (s.length() < 3500) s += String(n) + ". " + htmlEscape(roster[i].name) + "\n";   // Telegram toi da 4096 ky tu
  }
  UNLOCK();
  if (n == 0) s += present ? "(chưa có ai)\n" : "(đủ cả lớp 🎉)\n";
  s += "Tổng: " + String(n) + " / " + String(total) + " SV";
  return s;
}

String tgCmdEnv() {
  LOCK(); EnvConfig c = envCfg; UNLOCK();
  if (!dhtOk) return "🛠 Cảm biến DHT22 đang lỗi – chưa có số liệu.";
  String s = "🌡 <b>Môi trường phòng học</b>\n";
  s += "Nhiệt độ: " + floatOrNull(temperature) + " °C" + (tState > 0 ? " 🔥 quá nóng" : tState < 0 ? " ❄️ quá lạnh" : "") + "\n";
  s += "Độ ẩm: " + floatOrNull(humidity) + " %" + (hState > 0 ? " 💦 quá cao" : hState < 0 ? " 🏜 quá thấp" : "") + "\n";
  s += "Cảm nhận: " + floatOrNull(heatIndex) + " °C\n";
  s += "Ngưỡng: " + String(c.tMin, 1) + "–" + String(c.tMax, 1) + " °C, " + String(c.hMin, 0) + "–" + String(c.hMax, 0) + " %";
  return s;
}

// (task mang) Dang ky menu lenh "/" cua Telegram (1 lan moi lan khoi dong / doi token)
void tgSetCommands(const String& token) {
  String p = "{\"commands\":["
             "{\"command\":\"start\",\"description\":\"Huong dan su dung\"},"
             "{\"command\":\"status\",\"description\":\"Trang thai may diem danh\"},"
             "{\"command\":\"homnay\",\"description\":\"Sinh vien da diem danh hom nay\"},"
             "{\"command\":\"vang\",\"description\":\"Sinh vien chua diem danh\"},"
             "{\"command\":\"moitruong\",\"description\":\"Nhiet do, do am phong hoc\"},"
             "{\"command\":\"id\",\"description\":\"Xem chat ID\"}]}";
  String resp;
  int code = tgApi(token, "setMyCommands", p, resp);
  logln("Telegram: dang ky menu lenh -> " + String(code));
}

// (task mang) Hoi lenh moi gui toi bot. Chi tra loi dung chat ID da cau hinh.
void pollTelegram() {
  static String cmdsFor = "";               // token da dang ky menu lenh
  LOCK();
  String token = tgEffToken(), chat = tgEffChat();
  long offset = tgOffset;
  UNLOCK();
  if (!token.length() || !chat.length() || tgIsDown()) return;

  if (cmdsFor != token) { cmdsFor = token; tgSetCommands(token); }

  String resp;
  String p = "{\"offset\":" + String(offset) + ",\"limit\":5,\"timeout\":0,\"allowed_updates\":[\"message\"]}";
  int code = tgApi(token, "getUpdates", p, resp);
  if (code != 200) return;                  // loi da duoc flushTelegram() bao len dashboard

  JsonDocument doc;
  if (deserializeJson(doc, resp) || !(doc["ok"] | false)) return;
  time_t now = currentEpoch();

  for (JsonVariant u : doc["result"].as<JsonArray>()) {
    long id = u["update_id"] | 0L;
    if (id >= offset) offset = id + 1;
    JsonVariant msg = u["message"];
    if (msg.isNull()) continue;
    String from = msg["chat"]["id"].is<long long>() ? String((long long)msg["chat"]["id"].as<long long>()) : String("");
    String text = msg["text"] | "";
    long   date = msg["date"] | 0L;
    text.trim();
    int at = text.indexOf('@');             // "/status@ten_bot" trong nhom
    if (at > 0) text = text.substring(0, at);
    text.toLowerCase();
    if (!from.length() || !text.startsWith("/")) continue;
    if (now > 0 && date > 0 && now - date > 120) continue;   // lenh cu gui luc board tat -> bo qua

    logln("Telegram: lenh " + text + " tu chat " + from);
    if (text == "/id") { tgNotify(TG_TEST, "🆔 Chat ID: <code>" + from + "</code>", from); continue; }
    if (from != chat) {
      tgNotify(TG_TEST, "⛔ Bạn không có quyền dùng bot này.\nChat ID của bạn: <code>" + from +
                        "</code>\n(nhập vào dashboard nếu muốn nhận thông báo)", from);
      continue;
    }
    if      (text == "/status")    tgNotify(TG_TEST, tgCmdStatus());
    else if (text == "/homnay")    tgNotify(TG_TEST, tgCmdList(true));
    else if (text == "/vang")      tgNotify(TG_TEST, tgCmdList(false));
    else if (text == "/moitruong") tgNotify(TG_TEST, tgCmdEnv());
    else                           tgNotify(TG_TEST, tgHelpText());
  }

  LOCK(); if (tgEffToken() == token) tgOffset = offset; UNLOCK();
}

void logln(const String& s) {
  Serial.print(s + "\r\n");
}

void ev(const String& json) {
  logln("@EV " + json);
}

void emitStatus() {
  LOCK();
  String s = "{\"t\":\"status\"";
  s += ",\"rfid\":" + String(rfidOk ? "true" : "false");
  s += ",\"ver\":\"" + String(rfidVersion, HEX) + "\"";
  s += ",\"wifi\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false");
  s += ",\"ssid\":\"" + jsonEscape(WiFi.status() == WL_CONNECTED ? WiFi.SSID() : prefs.getString("ssid", "")) + "\"";
  s += ",\"ip\":\"" + WiFi.localIP().toString() + "\"";
  s += ",\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0);
  s += ",\"ntp\":" + String(timeSynced ? "true" : "false");
  s += ",\"students\":" + String(rosterCount);
  s += ",\"attended\":" + String(attendedCount);
  s += ",\"pending\":" + String(pendingCount);
  s += ",\"enroll\":" + String(enrollMode ? "true" : "false");
  s += ",\"bzlow\":" + String(buzzerLow ? "true" : "false");
  s += ",\"bzmode\":" + String(buzzerMode);
  s += ",\"bzvol\":" + String(buzzerVol);
  s += ",\"rfidResets\":" + String(rfidResets);
  s += ",\"temp\":" + floatOrNull(temperature);
  s += ",\"hum\":" + floatOrNull(humidity);
  s += ",\"dhtOk\":" + String(dhtOk ? "true" : "false");
  s += ",\"envCfg\":" + envConfigJson(envCfg);
  s += ",\"host\":\"" + String(firebaseHost) + "\"";
  s += ",\"roster\":[";
  for (int i = 0; i < rosterCount; i++) {
    if (i) s += ",";
    s += "[\"" + roster[i].uid + "\",\"" + jsonEscape(roster[i].name) + "\"]";
  }
  s += "]}";
  UNLOCK();
  ev(s);
}

// Lenh tu trang kiem tra: "STATUS" -> bao trang thai, "ENROLL" -> bat/tat che do dang ky
void checkSerialCommand() {
  static String line = "";
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (line.length() < 32) line += c;
      continue;
    }
    line.trim();
    if (line == "STATUS")      emitStatus();
    else if (line == "ENROLL") { setEnrollMode(!enrollMode); emitStatus(); }
    else if (line == "TEST")   selfTest();
    else if (line == "FIND")   findPins();
    else if (line == "RFID")   rfidDiag();
    else if (line == "RSTTEST") rstTest();
    else if (line == "BUZTEST") buzzerTest();
    else if (line == "TGTEST") {
      if (!tgNotify(TG_TEST, "🔔 <b>Tin nhắn thử</b> từ máy điểm danh (lệnh Serial TGTEST)"))
        logln("Telegram: chua cau hinh token / chat ID, hoac dang tat");
    }
    else if (line.startsWith("BUZVOL ")) {
      int v = line.substring(7).toInt();
      if (v >= 0 && v <= 100) {
        buzzerVol = v;
        LOCK(); prefs.putUChar("bzvol", v); UNLOCK();
        logln("Coi: am luong " + String(v) + "%");
        emitStatus();
        beep(2, 300);
      }
    }
    else if (line.startsWith("BUZMODE ")) {
      int m = line.substring(8).toInt();
      if (m >= 0 && m <= 3) {
        buzzerSetMode(m);
        LOCK(); prefs.putUChar("bzmode", m); UNLOCK();
        logln("Coi: da luu che do " + String(m) + " (" + BUZZER_MODE_NAME[m] + ")");
        emitStatus();
        beep(2, 300);
      }
    }
    else if (line == "BUZLOW") {
      buzzerLow = !buzzerLow;
      LOCK(); prefs.putBool("bzlow", buzzerLow); UNLOCK();
      ledcOutputInvert(BUZZER_PIN, buzzerLow);
      buzzerOff();
      logln(String("Coi: kich muc ") + (buzzerLow ? "THAP (LOW = keu)" : "CAO (HIGH = keu)"));
      emitStatus();
      beep(2, 150);
    }
    line = "";
  }
}

// ====================================================================
//  HAM PHU
// ====================================================================
void readDHT() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();
  // DHT22 do duoc -40..80 C, 0..100 %; ngoai khoang = doc sai (nhieu day)
  bool valid = !isnan(h) && !isnan(t) && h >= 0 && h <= 100 && t >= -40 && t <= 80;

  if (valid) {
    dhtFails = 0;
    humidity = h;
    temperature = t;
    heatIndex = dht.computeHeatIndex(t, h, false);
    dhtOk = true;
    if (dhtErr) {
      dhtErr = false;
      logln("DHT22: doc lai duoc");
      pushEnvEvent("sensor", false);
    }
    return;
  }

  if (++dhtFails < DHT_FAIL_LIMIT) return;     // hong 1-2 lan le te: giu so cu
  // Hong lien tiep -> KHONG dung so cu nua (tranh ghi so lieu gia vao ban diem danh)
  dhtOk = false;
  temperature = humidity = heatIndex = NAN;
  if (!dhtErr) {
    dhtErr = true;
    logln("DHT22: KHONG doc duoc - kiem tra day DATA (G13), nguon va dien tro 4.7k");
    pushEnvEvent("sensor", true);
  }
}

// ====================================================================
//  MOI TRUONG: NGUONG, CANH BAO, LICH SU
// ====================================================================
// Muc moi: -1 duoi nguong, 0 binh thuong, 1 tren nguong. Co tre (hyst) de
// gia tri dao dong quanh nguong khong lam canh bao bat/tat lien tuc.
int levelState(int cur, float v, float lo, float hi, float hyst) {
  if (isnan(v)) return 0;
  if (v > hi) return 1;
  if (v < lo) return -1;
  if (cur ==  1 && v > hi - hyst) return 1;
  if (cur == -1 && v < lo + hyst) return -1;
  return 0;
}

// (loop) Sau moi lan doc DHT: so voi nguong, bao dong khi vua vuot nguong
void evaluateEnv() {
  LOCK(); EnvConfig c = envCfg; UNLOCK();

  int nt = dhtOk ? levelState(tState, temperature, c.tMin, c.tMax, T_HYST) : 0;
  int nh = dhtOk ? levelState(hState, humidity,    c.hMin, c.hMax, H_HYST) : 0;
  bool newAlert = false;

  if (nt != tState) {
    if (tState) pushEnvEvent(tState > 0 ? "hot" : "cold", false);
    if (nt)   { pushEnvEvent(nt > 0 ? "hot" : "cold", true); newAlert = true; }
    tState = nt;
  }
  if (nh != hState) {
    if (hState) pushEnvEvent(hState > 0 ? "humid" : "dry", false);
    if (nh)   { pushEnvEvent(nh > 0 ? "humid" : "dry", true); newAlert = true; }
    hState = nh;
  }
  if (dhtErr && dhtFails == DHT_FAIL_LIMIT) newAlert = true;   // vua bao loi cam bien

  if (newAlert) {
    logln("CANH BAO moi truong: T=" + floatOrNull(temperature) + "C H=" + floatOrNull(humidity) + "%");
    ev("{\"t\":\"env\",\"temp\":" + floatOrNull(temperature) + ",\"hum\":" + floatOrNull(humidity) +
       ",\"tState\":" + String(tState) + ",\"hState\":" + String(hState) +
       ",\"dhtOk\":" + String(dhtOk ? "true" : "false") + "}");
    if (c.alarm && !holdUntil) beep(3, 80);
    // Dang o man hinh cho -> hien ngay man hinh canh bao
    if (!enrollMode && !holdUntil) {
      showingSensorScreen = true;
      lastScreenSwitch = millis();
      showSensorScreen();
    }
  } else if (showingSensorScreen && !enrollMode && !holdUntil) {
    showSensorScreen();      // cap nhat so lieu tren man hinh dang hien
  }
}

bool envAlarmActive() {
  LOCK(); bool alarm = envCfg.alarm; UNLOCK();
  return alarm && (tState != 0 || hState != 0 || dhtErr);
}

void pushEnvEvent(const char* kind, bool start) {
  EnvEvent e = { kind, start, temperature, humidity, currentEpoch() };
  LOCK();
  if (envEventCount >= ENV_EVT_SIZE) {          // day: bo su kien cu nhat
    for (int i = 1; i < ENV_EVT_SIZE; i++) envEvents[i - 1] = envEvents[i];
    envEventCount = ENV_EVT_SIZE - 1;
  }
  envEvents[envEventCount++] = e;
  EnvConfig c = envCfg;
  UNLOCK();

  String k = kind, msg;
  String tRange = "(ngưỡng " + String(c.tMin, 1) + "–" + String(c.tMax, 1) + " °C)";
  String hRange = "(ngưỡng " + String(c.hMin, 0) + "–" + String(c.hMax, 0) + " %)";
  if (k == "sensor") {
    msg = start ? "🛠 <b>Lỗi cảm biến DHT22</b>\nKhông đọc được nhiệt độ/độ ẩm — kiểm tra dây DATA (G13) và nguồn."
                : "✅ <b>Cảm biến DHT22 hoạt động lại</b>";
  } else if (k == "hot" || k == "cold") {
    if (start) msg = String(k == "hot" ? "🔥 <b>Phòng quá nóng</b>" : "❄️ <b>Phòng quá lạnh</b>") +
                     "\n🌡 " + floatOrNull(e.t) + " °C " + tRange;
    else       msg = "✅ <b>Nhiệt độ đã về mức bình thường</b>\n🌡 " + floatOrNull(e.t) + " °C";
  } else {
    if (start) msg = String(k == "humid" ? "💦 <b>Độ ẩm quá cao</b>" : "🏜 <b>Độ ẩm quá thấp</b>") +
                     "\n💧 " + floatOrNull(e.h) + " % " + hRange;
    else       msg = "✅ <b>Độ ẩm đã về mức bình thường</b>\n💧 " + floatOrNull(e.h) + " %";
  }
  tgNotify(TG_ENV, msg + "\n🕒 " + fmtEpoch(e.at));
}

void loadEnvConfig() {
  envCfg.tMin  = prefs.getFloat("tMin", envCfg.tMin);
  envCfg.tMax  = prefs.getFloat("tMax", envCfg.tMax);
  envCfg.hMin  = prefs.getFloat("hMin", envCfg.hMin);
  envCfg.hMax  = prefs.getFloat("hMax", envCfg.hMax);
  envCfg.alarm = prefs.getBool("envAlarm", envCfg.alarm);
}

String envConfigJson(const EnvConfig& c) {
  return "{\"tMin\":" + String(c.tMin, 1) + ",\"tMax\":" + String(c.tMax, 1) +
         ",\"hMin\":" + String(c.hMin, 1) + ",\"hMax\":" + String(c.hMax, 1) +
         ",\"alarm\":" + String(c.alarm ? "true" : "false") + "}";
}

// (task mang) Tai nguong tu dashboard. Firebase chua co -> day nguong dang dung len.
void syncEnvConfig() {
  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/envConfig.json?auth=" + String(firebaseAuth));
  http.setTimeout(5000);
  int code = http.GET();
  String body = (code == 200) ? http.getString() : "";
  http.end();
  if (code != 200) return;
  body.trim();

  LOCK(); EnvConfig cur = envCfg; UNLOCK();

  if (body == "null" || body.length() == 0) {
    HTTPClient& put = fbBegin("https://" + String(firebaseHost) + "/envConfig.json?auth=" + String(firebaseAuth));
    put.addHeader("Content-Type", "application/json");
    put.setTimeout(5000);
    put.PUT(envConfigJson(cur));
    put.end();
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) return;
  EnvConfig n;
  n.tMin  = doc["tMin"]  | cur.tMin;
  n.tMax  = doc["tMax"]  | cur.tMax;
  n.hMin  = doc["hMin"]  | cur.hMin;
  n.hMax  = doc["hMax"]  | cur.hMax;
  n.alarm = doc["alarm"] | cur.alarm;
  if (!(n.tMin < n.tMax) || !(n.hMin < n.hMax)) return;      // nguong vo ly -> bo qua

  if (n.tMin == cur.tMin && n.tMax == cur.tMax && n.hMin == cur.hMin &&
      n.hMax == cur.hMax && n.alarm == cur.alarm) return;

  LOCK();
  envCfg = n;
  prefs.putFloat("tMin", n.tMin);
  prefs.putFloat("tMax", n.tMax);
  prefs.putFloat("hMin", n.hMin);
  prefs.putFloat("hMax", n.hMax);
  prefs.putBool("envAlarm", n.alarm);
  UNLOCK();
  logln("Nguong moi tu dashboard: " + envConfigJson(n));
}

// (task mang) Gui cac su kien canh bao dang cho len "envAlerts"
void flushEnvEvents() {
  static unsigned long lastFailAt = 0;
  if (lastFailAt && millis() - lastFailAt < 5000) return;

  while (true) {
    LOCK();
    if (envEventCount == 0) { UNLOCK(); return; }
    EnvEvent e = envEvents[0];
    UNLOCK();

    String payload = "{\"kind\":\"" + String(e.kind) + "\",";
    payload += "\"state\":\"" + String(e.start ? "start" : "end") + "\",";
    payload += "\"t\":" + floatOrNull(e.t) + ",\"h\":" + floatOrNull(e.h) + ",";
    payload += "\"ts\":" + (e.at > 0 ? epochMillisString(e.at) : String("{\".sv\":\"timestamp\"}")) + "}";

    HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/envAlerts.json?auth=" + String(firebaseAuth));
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(5000);
    int code = http.POST(payload);
    http.end();
    if (code < 200 || code >= 300) { lastFailAt = millis(); return; }
    lastFailAt = 0;

    LOCK();
    // So sanh ca thoi diem: trong luc gui, hang doi co the da bi day va dich di
    if (envEventCount > 0 && envEvents[0].kind == e.kind && envEvents[0].at == e.at &&
        envEvents[0].start == e.start) {
      for (int i = 1; i < envEventCount; i++) envEvents[i - 1] = envEvents[i];
      envEventCount--;
    }
    UNLOCK();
  }
}

// (task mang) Luu 1 diem lich su: envLog/<epoch giay> = {t, h, hi}
// Key la so giay 10 chu so -> sap xep theo key = theo thoi gian, dashboard loc duoc.
bool sendEnvLog() {
  time_t now = currentEpoch();
  if (now == 0 || !dhtOk) return false;
  float t = temperature, h = humidity, hi = heatIndex;

  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/envLog/" + String((unsigned long)now) +
             ".json?auth=" + String(firebaseAuth));
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(5000);
  int code = http.PUT("{\"t\":" + floatOrNull(t) + ",\"h\":" + floatOrNull(h) + ",\"hi\":" + floatOrNull(hi) + "}");
  http.end();
  return code == 200;
}

// (task mang) Xoa diem lich su cu hon ENV_KEEP_SEC (moi lan toi da 200 diem)
void pruneEnvLog() {
  time_t now = currentEpoch();
  if (now == 0) return;
  String cutoff = String((unsigned long)(now - ENV_KEEP_SEC));

  HTTPClient& http = fbBegin("https://" + String(firebaseHost) + "/envLog.json?auth=" + String(firebaseAuth) +
             "&orderBy=%22%24key%22&endAt=%22" + cutoff + "%22&limitToFirst=200");
  http.setTimeout(8000);
  int code = http.GET();
  String body = (code == 200) ? http.getString() : "";
  http.end();
  if (code != 200) return;

  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc.is<JsonObject>()) return;
  JsonObject old = doc.as<JsonObject>();
  if (old.size() == 0) return;

  String patch = "{";
  int n = 0;
  for (JsonPair kv : old) {
    if (n++) patch += ",";
    patch += "\"" + String(kv.key().c_str()) + "\":null";
  }
  patch += "}";

  HTTPClient& del = fbBegin("https://" + String(firebaseHost) + "/envLog.json?auth=" + String(firebaseAuth));
  del.addHeader("Content-Type", "application/json");
  del.setTimeout(8000);
  int dcode = del.sendRequest("PATCH", patch);
  del.end();
  if (dcode == 200) logln("Da xoa " + String(n) + " diem lich su moi truong cu hon 7 ngay");
}

String getUIDString(MFRC522 &reader) {
  String uid = "";
  for (byte i = 0; i < reader.uid.size; i++) {
    if (reader.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(reader.uid.uidByte[i], HEX);
    if (i < reader.uid.size - 1) uid += " ";
  }
  uid.toUpperCase();
  return uid;
}

// "A3 2B 1C 4D" -> "A32B1C4D" (Firebase khong cho dau cach trong ten key)
String uidKey(String uidSpaced) {
  String key = "";
  for (unsigned int i = 0; i < uidSpaced.length(); i++) {
    if (uidSpaced[i] != ' ') key += uidSpaced[i];
  }
  return key;
}

// Ngay hien tai dang so (nam*1000 + ngay trong nam), -1 neu chua co gio NTP
int todayNumber() {
  if (currentEpoch() == 0) return -1;
  struct tm t;
  if (!getLocalTime(&t, 0)) return -1;
  return (t.tm_year + 1900) * 1000 + t.tm_yday;
}

// Chong diem danh trung TRONG NGAY: sang ngay moi (theo gio NTP) thi xoa danh sach,
// de board chay lien tuc nhieu ngay van diem danh duoc
void resetAttendedIfNewDay() {
  int today = todayNumber();
  if (today < 0) return;                       // chua co gio that -> giu nguyen
  if (attendedDay < 0) { attendedDay = today; return; }   // vua co gio: giu cac lan quet truoc do
  if (attendedDay != today) {
    if (attendedDay >= 0 && attendedCount > 0) logln("Sang ngay moi - xoa danh sach da diem danh");
    attendedCount = 0;
    attendedDay = today;
  }
}

bool alreadyAttended(String key) {
  resetAttendedIfNewDay();
  for (int i = 0; i < attendedCount; i++) {
    if (attendedUIDs[i] == key) return true;
  }
  return false;
}

// Phat song vuong 2kHz thay vi chi keo chan len HIGH:
//  - coi CHU DONG (active, co mach dao dong ben trong): van keu binh thuong
//  - coi THU DONG (passive, chi la mang loa): HIGH thuong chi nghe "tach" 1 cai,
//    phai co song vuong moi keu -> phat song vuong 2kHz thi loai nao cung keu
//
// Module coi 3 chan (VCC / I/O / GND) co 2 loai:
//  - kich muc CAO (high-level trigger): I/O = HIGH thi keu  -> buzzerLow = false (mac dinh)
//  - kich muc THAP (low-level trigger, transistor PNP): I/O = LOW thi keu
//    -> neu cam vao ma coi KEU LIEN TUC thi gui lenh "BUZLOW" (hoac bam nut tren
//       trang kiem tra) de dao, cai dat luu trong NVS, khong can nap lai.
//
// KHONG dung tone()/noTone(): noTone() chi xep lenh vao hang doi cho 1 task khac
// tat sau, trong khi code goi digitalWrite() ngay -> 2 ben gianh chan G15, chan
// co the ket o muc "keu" -> coi keu mai. O day gan chan vao bo PWM (LEDC) 1 lan
// duy nhat luc khoi dong, bat/tat chi bang ledcWrite() -> dong bo, tuc thi.
// Kich muc thap thi dao dau ra bang phan cung (ledcOutputInvert).
const uint32_t BUZZER_FREQ = 2000;
const uint8_t  BUZZER_RES  = 8;            // duty 0..255

// Che do phat tieng (am luong phu thuoc loai coi):
//  0 = song vuong 2 kHz (mac dinh cu, loai nao cung keu)
//  1 = cap dien LIEN TUC -> to nhat voi coi CHU DONG (co mach dao dong ben trong);
//      bam song 2 kHz lam coi chu dong keu nho / re
//  2 = song vuong 2.7 kHz -> cong huong cua da so coi THU DONG 12 mm (to hon 2 kHz)
//  3 = song vuong 4 kHz   -> cong huong cua coi thu dong loai nho / chip

void buzzerInit() {
  ledcAttach(BUZZER_PIN, BUZZER_MODE_FREQ[buzzerMode], BUZZER_RES);
  ledcOutputInvert(BUZZER_PIN, buzzerLow);
  ledcWrite(BUZZER_PIN, 0);
  buzzerReady = true;
}
void buzzerSetMode(uint8_t m) {
  if (m > 3) return;
  buzzerMode = m;
  if (buzzerReady) {
    ledcWrite(BUZZER_PIN, 0);
    ledcChangeFrequency(BUZZER_PIN, BUZZER_MODE_FREQ[m], BUZZER_RES);
  }
}
// Am luong -> do rong xung:
//  - coi chu dong (che do 1): 100 = cap dien lien tuc (to nhat); nho hon = bam 25 kHz,
//    coi chi duoc cap dien 1 phan thoi gian -> keu nho hon. Duoi ~35% coi thuong im
//    han nen thang am luong 1..99 duoc doi sang khoang 35%..95%.
//  - coi thu dong (che do 0/2/3): 50% la to nhat, giam do rong xung -> nho dan.
uint32_t buzzerDuty() {
  if (buzzerVol == 0) return 0;
  if (buzzerMode == 1) {
    if (buzzerVol >= 100) return 255;
    return 90 + (uint32_t)buzzerVol * 153 / 100;      // ~35%..95%
  }
  return 8 + (uint32_t)buzzerVol * 120 / 100;          // ~3%..50%
}
void buzzerOn() {
  if (buzzerReady) ledcWrite(BUZZER_PIN, buzzerDuty());
}

// Lenh BUZTEST: phat lan luot 4 che do (moi che do 2 tieng), nghe xem cai nao to nhat
// roi gui "BUZMODE <so>" de luu. Xong tra lai che do dang dung.
void buzzerTest() {
  uint8_t saved = buzzerMode;
  for (uint8_t m = 0; m < 4; m++) {
    buzzerSetMode(m);
    logln("Coi - che do " + String(m) + ": " + BUZZER_MODE_NAME[m]);
    ev("{\"t\":\"buztest\",\"mode\":" + String(m) + "}");
    beepWait(2, 400);
    delay(1200);
  }
  buzzerSetMode(saved);
  logln("Xong. Gui BUZMODE <0-3> de chon che do to nhat (dang dung: " + String(saved) + ")");
}
void buzzerOff() {
  if (buzzerReady) ledcWrite(BUZZER_PIN, 0);     // dau ra co dinh o muc "im lang"
}

// Tu thu tung linh kien (lenh "TEST" tu trang kiem tra / Serial)
void selfTest() {
  logln("=== TU THU LINH KIEN ===");
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);
  buzzerOff();

  ev("{\"t\":\"test\",\"step\":\"green\",\"pin\":" + String(LED_GREEN) + "}");
  logln("1) LED XANH (GPIO" + String(LED_GREEN) + ") sang 2 giay");
  digitalWrite(LED_GREEN, HIGH); delay(2000); digitalWrite(LED_GREEN, LOW); delay(300);

  ev("{\"t\":\"test\",\"step\":\"red\",\"pin\":" + String(LED_RED) + "}");
  logln("2) LED DO (GPIO" + String(LED_RED) + ") sang 2 giay");
  digitalWrite(LED_RED, HIGH); delay(2000); digitalWrite(LED_RED, LOW); delay(300);

  ev("{\"t\":\"test\",\"step\":\"buzzer\",\"pin\":" + String(BUZZER_PIN) + "}");
  logln("3) COI (GPIO" + String(BUZZER_PIN) + ") keu 3 tieng");
  beepWait(3, 300);

  ev("{\"t\":\"test\",\"step\":\"done\"}");
  logln("=== XONG ===");
  holdUntil = millis();          // ve lai man hinh cho
}

// Chan doan RC522 (lenh "RFID"): doc thanh ghi anten, tu kiem tra chip,
// roi trong 15 giay hoi the lien tuc va dem ket qua -> biet loi o anten/nguon hay o the.
// Dem so lan the tra loi trong 'ms' mili giay (dung cho chan doan)
void rfidPollCount(unsigned long ms, int& nOk, int& nTimeout, int& nOther) {
  nOk = nTimeout = nOther = 0;
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    byte atqa[2]; byte len = sizeof(atqa);
    MFRC522::StatusCode r = rfid.PICC_WakeupA(atqa, &len);
    if (r == MFRC522::STATUS_OK) {
      nOk++;
      if (rfid.PICC_ReadCardSerial()) logln("  Thay the: " + getUIDString(rfid));
      rfid.PICC_HaltA();
      rfid.PCD_StopCrypto1();
    } else if (r == MFRC522::STATUS_TIMEOUT) {
      nTimeout++;
    } else {
      nOther++;
    }
    delay(50);
  }
}

String rfidRegs() {
  return "Status1=0x" + String(rfid.PCD_ReadRegister(MFRC522::Status1Reg), HEX) +
         " Status2=0x" + String(rfid.PCD_ReadRegister(MFRC522::Status2Reg), HEX) +
         " Tx=0x" + String(rfid.PCD_ReadRegister(MFRC522::TxControlReg), HEX) +
         " TxASK=0x" + String(rfid.PCD_ReadRegister(MFRC522::TxASKReg), HEX) +
         " RFCfg=0x" + String(rfid.PCD_ReadRegister(MFRC522::RFCfgReg), HEX) +
         " Mode=0x" + String(rfid.PCD_ReadRegister(MFRC522::ModeReg), HEX) +
         " TMode=0x" + String(rfid.PCD_ReadRegister(MFRC522::TModeReg), HEX) +
         " Err=0x" + String(rfid.PCD_ReadRegister(MFRC522::ErrorReg), HEX);
}

// Chan doan RC522 (lenh "RFID"), 2 pha, moi pha 12 giay, giu the tren dau doc:
//  Pha A: giu NGUYEN trang thai hien tai cua chip (nhu luc dang chay binh thuong)
//  Pha B: tu kiem tra + khoi tao lai chip roi do lai
//  A = 0, B > 0  -> chip bi "ket" trong luc chay -> loi phan mem / nhieu nguon lam chip reset
//  A = 0, B = 0  -> phan cung: nguon, anten, the
//  A > 0         -> dau doc tot
void rfidDiag() {
  int aOk, aTo, aErr, bOk, bTo, bErr;
  logln("=== CHAN DOAN RC522 ===");
  logln("Thanh ghi hien tai: " + rfidRegs());
  lcd->clear();
  lcd->setCursor(0, 0); lcd->print("Chan doan A");
  lcd->setCursor(0, 1); lcd->print("Ap the 12 giay");
  logln(">> Pha A (khong khoi tao lai): ap the 12 giay <<");
  ev("{\"t\":\"rfiddiag\",\"phase\":\"A\"}");
  rfidPollCount(12000, aOk, aTo, aErr);
  logln("Pha A: the tra loi " + String(aOk) + ", khong co the " + String(aTo) + ", loi " + String(aErr));

  bool st = rfid.PCD_PerformSelfTest();
  rfidInit();
  logln(String("Tu kiem tra chip: ") + (st ? "DAT" : "KHONG DAT (chip clone hay bi)"));
  logln("Sau khoi tao lai: " + rfidRegs());

  lcd->clear();
  lcd->setCursor(0, 0); lcd->print("Chan doan B");
  lcd->setCursor(0, 1); lcd->print("Ap the 12 giay");
  logln(">> Pha B (da khoi tao lai): ap the 12 giay <<");
  ev("{\"t\":\"rfiddiag\",\"phase\":\"B\"}");
  rfidPollCount(12000, bOk, bTo, bErr);
  logln("Pha B: the tra loi " + String(bOk) + ", khong co the " + String(bTo) + ", loi " + String(bErr));
  logln("Thanh ghi cuoi pha B: " + rfidRegs() + (rfidConfigOk() ? "  (cau hinh con nguyen)" : "  (RC522 LAI BI RESET trong luc do!)"));

  ev("{\"t\":\"rfidscan\",\"ok\":" + String(aOk + bOk) + ",\"aOk\":" + String(aOk) + ",\"bOk\":" + String(bOk) +
     ",\"timeout\":" + String(aTo + bTo) + ",\"err\":" + String(aErr + bErr) + "}");
  logln("=== XONG CHAN DOAN ===");
  lastCardUid = "";
  holdUntil = millis();
}

// Do chan (lenh "FIND"): lan luot phat song 2kHz ra tung chan GPIO con trong,
// LCD hien so chan dang bat. LED sang / coi keu luc LCD hien chan nao thi
// day cua linh kien do dang cam vao chan do.
// Bo qua: chan dang dung (RC522 5/18/19/23/4, LCD 21/22, DHT 13, BOOT 0),
// chan flash 6-11, chan UART 1/3, chan chi-doc 34-39.
void findPins() {
  const int pins[] = {2, 12, 14, 15, 16, 17, 25, 26, 27, 32, 33};
  const int n = sizeof(pins) / sizeof(pins[0]);

  logln("=== DO CHAN: nhin LED / nghe coi, doi chieu so chan tren LCD ===");
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);
  buzzerOff();

  for (int i = 0; i < n; i++) {
    int p = pins[i];
    lcd->clear();
    lcd->setCursor(0, 0);
    lcd->print("Do chan: G");
    lcd->print(p);
    lcd->setCursor(0, 1);
    lcd->print(String(i + 1) + "/" + String(n) + " - nhin LED");
    ev("{\"t\":\"find\",\"pin\":" + String(p) + ",\"i\":" + String(i + 1) + ",\"n\":" + String(n) + "}");
    logln("  -> dang bat G" + String(p));

    if (p == BUZZER_PIN) {    // chan coi da gan LEDC san
      buzzerOn();
      delay(2500);
      buzzerOff();
    } else {                  // LED sang (hoi mo) / coi cam nham chan nay se keu
      ledcAttach(p, BUZZER_FREQ, BUZZER_RES);
      ledcWrite(p, 128);
      delay(2500);
      ledcWrite(p, 0);
      ledcDetach(p);
      pinMode(p, OUTPUT);
      digitalWrite(p, LOW);
    }
    delay(500);
  }

  // Tra lai trang thai ban dau cho cac chan cua du an
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);
  buzzerOff();

  ev("{\"t\":\"find\",\"done\":true}");
  logln("=== XONG DO CHAN ===");
  holdUntil = millis();       // ve lai man hinh cho
}

// Buzzer KHONG chan: chi dat lich, loop() goi serviceBeep() de bat/tat
void beep(int times, int duration) {
  buzzerOff();
  beepLeft = times;
  beepDur  = duration;
  beepOn   = false;
  beepNext = 0;
  serviceBeep();
}

void serviceBeep() {
  if (beepLeft <= 0 && !beepOn) return;
  unsigned long now = millis();
  if (beepNext && now < beepNext) return;
  if (beepOn) {
    buzzerOff();
    beepOn = false;
    beepLeft--;
    beepNext = now + 100;
  } else if (beepLeft > 0) {
    buzzerOn();
    beepOn = true;
    beepNext = now + beepDur;
  }
}

// Buzzer co chan - chi dung luc khoi dong / trang cau hinh WiFi
void beepWait(int times, int duration) {
  for (int i = 0; i < times; i++) {
    buzzerOn();
    delay(duration);
    buzzerOff();
    delay(100);
  }
}

String floatOrNull(float v) {
  if (isnan(v)) return "null";
  return String(v, 1);
}

String epochMillisString(time_t sec) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%llu", (unsigned long long)sec * 1000ULL);
  return String(buf);
}

String jsonEscape(String s) {
  String out = "";
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') out += '\\';
    if (c >= 0 && c < 0x20) continue;         // bo ky tu dieu khien
    out += c;
  }
  return out;
}

String htmlEscape(String s) {
  String out = "";
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '<')      out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '&') out += "&amp;";
    else if (c == '"') out += "&quot;";
    else               out += c;
  }
  return out;
}
