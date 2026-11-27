#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClient.h>

const char* WIFI_SSID = "Adea_2.4GHz";
const char* WIFI_PASS = "kurdapya";
const String SERVER_BASE = "http://192.168.100.99/";   // PC running XAMPP, ends with /
const char* API_KEY = "change_this_secret";

#define WAKE_PIN 2   // GPIO2 -> Arduino D2 (needs 10k pull-up to 3.3V). LOW pulse = wake up

WiFiClient client;
unsigned long lastWifiTry = 0, lastPoll = 0, lastCmd = 0;
bool pollOk = true, firstPoll = true;

// What the Arduino reported last: 'A' = AUTO, 'M' = MAINTENANCE, 'S' = SLEEP
char curState = 'A';
bool napping = false;            // Arduino is asleep between two AUTO readings
unsigned long napWakeAt = 0;     // when to wake it for the next reading
int curBuz = 0, curAlm = 0;
String liveVals = "", chkVals = "";
bool liveNew = false, chkNew = false;

// What the website wants
String wantMode = "AUTO";
int wantBuz = 0, wantRead = 0, wantBeep = 0, seenRead = 0, seenBeep = 0, chkSeq = 0;
char wantSensor = 'A';
int curPwr = 7, wantPwr = 7;

// ---------- helpers ----------
int splitFields(String s, String out[], int maxN, char delim) {
  int n = 0, from = 0;
  while (n < maxN) {
    int idx = s.indexOf(delim, from);
    if (idx < 0) { out[n++] = s.substring(from); break; }
    out[n++] = s.substring(from, idx);
    from = idx + 1;
  }
  return n;
}

bool httpPost(const String& file, const String& body, String* resp = nullptr) {
  if (WiFi.status() != WL_CONNECTED) return false;   // fail fast
  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(client, SERVER_BASE + file)) return false;
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  int code = http.POST(body);
  bool ok = false;
  if (code == 200) {
    String r = http.getString();
    r.trim();
    if (resp) *resp = r;
    ok = r.startsWith("OK");
  }
  http.end();
  return ok;
}

void reply(bool ok, const String& ts) {
  Serial.print(ok ? "#OK," : "#FAIL,");
  Serial.println(ts);
}

// f[0]=timestamp, f[1..7]=pm1,pm25,pm10,eco2,tvoc,temp,hum
bool postLog(String f[]) {
  String ts = f[0];
  ts.replace(":", "%3A");
  String body = "key=" + String(API_KEY) + "&ts=" + ts +
                "&pm1="  + f[1] + "&pm25=" + f[2] + "&pm10=" + f[3] +
                "&eco2=" + f[4] + "&tvoc=" + f[5] +
                "&temp=" + f[6] + "&hum="  + f[7];
  return httpPost("insert.php", body);
}

void pulseWake() {
  digitalWrite(WAKE_PIN, LOW);
  delay(300);
  digitalWrite(WAKE_PIN, HIGH);
}

// ---------- lines coming from the Arduino ----------
//  $ts,pm1,...,hum          log record (store in MySQL, answer #OK / #FAIL)
//  ~A,buz,alm,pm1,...,hum   live reading (AUTO)
//  ~M,buz                   heartbeat (MAINTENANCE)
//  @C,pm1,...,hum           sensor check result
//  !A / !M / !S             mode confirmation (S = going to sleep)
void handleLine(String line) {
  line.trim();
  int p = -1;
  for (unsigned int i = 0; i < line.length(); i++) {
    char c = line[i];
    if (c == '$' || c == '~' || c == '@' || c == '!') { p = i; break; }
  }
  if (p < 0) return;
  char type = line[p];
  String b = line.substring(p + 1);
  if (!(type == '!' && b[0] == 'N')) napping = false;   // any other message means it is awake

  if (type == '$') {
    String f[8];
    if (splitFields(b, f, 8, ',') == 8 && f[0].length() == 19) reply(postLog(f), f[0]);
  } else if (type == '~') {
    char st = b[0];
    int c1 = b.indexOf(',');
    int c2 = b.indexOf(',', c1 + 1);
    int c3 = b.indexOf(',', c2 + 1);
    if (st == 'A' || st == 'M') curState = st;
    if (c1 > 0) curBuz = b.substring(c1 + 1, c2 > 0 ? c2 : b.length()).toInt();
    if (st == 'A' && c2 > 0 && c3 > 0) {
      curAlm = b.substring(c2 + 1, c3).toInt();
      liveVals = b.substring(c3 + 1);
      liveNew = true;
    }
    if (st == 'A') curPwr = 7;
    if (st == 'M') { curAlm = 0; if (c2 > 0) curPwr = b.substring(c2 + 1).toInt(); }
  } else if (type == '@') {
    if (b.length() > 2) { chkVals = b.substring(2); chkSeq = seenRead; chkNew = true; }
  } else if (type == '!') {
    char st = b[0];
    if (st == 'A' || st == 'M' || st == 'S') curState = st;
    if (st == 'A') curPwr = 7;
    if (st == 'S') { curBuz = 0; curAlm = 0; curPwr = 0; }
    if (st == 'N') {                 // "!N,<seconds>": sleeping until the next reading
      napWakeAt = millis() + (unsigned long)b.substring(2).toInt() * 1000UL;
      napping = true;
      curBuz = 0;
      curAlm = 0;
    }
  }
}

// ---------- talk to the server ----------
bool pollServer() {
  String st = (curState == 'S') ? "SLEEP" : (curState == 'M' ? "MAINTENANCE" : "AUTO");
  String body = "key=" + String(API_KEY) + "&st=" + st + "&buz=" + curBuz + "&alm=" + curAlm + "&pwr=" + curPwr;
  if (liveNew) body += "&live=" + liveVals;
  if (chkNew)  body += "&chk=" + chkVals + "&seq=" + chkSeq;

  String r;
  if (!httpPost("device.php", body, &r)) return false;
  liveNew = false;
  chkNew = false;

  String p[7];                       // OK;mode;buz;read;beep;sensor;pwr
  int n = splitFields(r, p, 7, ';');
  if (n < 5) return true;
  wantMode = p[1];
  wantBuz = p[2].toInt();
  wantRead = p[3].toInt();
  wantBeep = p[4].toInt();
  wantSensor = (n >= 6 && p[5].length() > 0) ? p[5][0] : 'A';
  wantPwr = (n >= 7) ? p[6].toInt() : curPwr;
  if (firstPoll) {                   // ignore old requests after an ESP reboot
    seenRead = wantRead;
    seenBeep = wantBeep;
    firstPoll = false;
  }
  return true;
}

void applyCommands() {
  unsigned long now = millis();
  char want = (wantMode == "SLEEP") ? 'S' : (wantMode == "MAINTENANCE" ? 'M' : 'A');

  // Arduino asleep and the website wants it awake: pulse the wake pin
  if (curState == 'S' && want != 'S') {
    if (now - lastCmd > 5000) { pulseWake(); lastCmd = now; }
    return;
  }
  // Arduino napping between two AUTO readings: wake it early only if the website wants another mode
  if (napping) {
    if (want == 'S') {               // already asleep: just record it as SLEEP
      curState = 'S'; napping = false; curBuz = 0; curAlm = 0; curPwr = 0;
    } else if (want != 'A' && now - lastCmd > 5000) {
      pulseWake(); lastCmd = now;
    }
    return;
  }
  // Mode change
  if (want != curState) {
    if (now - lastCmd > 2500) { Serial.print('>'); Serial.println(want); lastCmd = now; }
    return;
  }
  // Counters are consumed even when the Arduino is not in MAINTENANCE
  bool doRead = (wantRead != seenRead);
  bool doBeep = (wantBeep != seenBeep);
  seenRead = wantRead;
  seenBeep = wantBeep;

  if (curState == 'M') {
    if (wantBuz != curBuz && now - lastCmd > 1500) {
      Serial.print(">B"); Serial.println(wantBuz);
      lastCmd = now;
    }
    if (wantPwr != curPwr && now - lastCmd > 1500) {
      Serial.print(">W"); Serial.println(wantPwr);
      lastCmd = now;
    }
    if (doRead) { Serial.print(">R"); Serial.println(wantSensor); }
    if (doBeep) Serial.println(">T");
  }
}

void setup() {
  pinMode(WAKE_PIN, OUTPUT);
  digitalWrite(WAKE_PIN, HIGH);
  Serial.setRxBufferSize(512);
  Serial.begin(9600);              // to/from Arduino
  Serial.setTimeout(200);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  lastWifiTry = millis();
  pulseWake();                     // if only the ESP rebooted, make sure the Arduino is not left asleep
}

void loop() {
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiTry > 20000UL) {
    lastWifiTry = millis();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }

  while (Serial.available()) handleLine(Serial.readStringUntil('\n'));

  unsigned long now = millis();

  // Time for the next reading: wake the Arduino (works even if the server is unreachable,
  // so offline readings still go to its SD card). Repeats every 5 s until it answers.
  if (napping && (long)(now - napWakeAt) >= 0 && now - lastCmd > 5000) {
    pulseWake();
    lastCmd = now;
  }
  if (now - lastPoll >= (pollOk ? 2000UL : 10000UL)) {
    lastPoll = now;
    pollOk = pollServer();
    if (pollOk) applyCommands();
  }
}