#include <Arduino.h>
#include <painlessMesh.h>
#include <ArduinoJson.h>
#include "Config.h"

Scheduler     userScheduler;
painlessMesh  mesh;

// ---------- Common ----------
static void logConnections() {
  // Optional: print connection count
  // Serial.printf("connections: %u\n", mesh.getNodeList().size());
}

#if MESH_IS_ROOT
// ================================
// ROOT BUILD
// ================================
#include <Preferences.h>
Preferences prefs;

DynamicJsonDocument lastSeen(JSON_DOC_BIG);  // { nodes: { "<id>": { last, busGpio, sensors:{ "<addr>":{tC,last} } } } }
DynamicJsonDocument labels(JSON_DOC_BIG);    // { nodes:{ "<id>":"Kitchen" }, sensors:{ "<addr>":"Return" } }

Task taskAnnounce(TASK_IMMEDIATE, TASK_FOREVER, [](){
  StaticJsonDocument<JSON_DOC_SMALL> d;
  d["type"]   = "root_announce";
  d["rootId"] = mesh.getNodeId();
  String m; serializeJson(d, m);
  mesh.sendBroadcast(m);
  taskAnnounce.delay(ROOT_ANNOUNCE_MS);
});

static void ensureDocs() {
  if (!lastSeen.containsKey("nodes")) lastSeen.createNestedObject("nodes");
  if (!labels.containsKey("nodes"))   labels.createNestedObject("nodes");
  if (!labels.containsKey("sensors")) labels.createNestedObject("sensors");
}
static void loadLabels() {
  ensureDocs();
  prefs.begin("meshroot", true);
  String s = prefs.getString("labels", "");
  prefs.end();
  if (s.length()) {
    DeserializationError e = deserializeJson(labels, s);
    if (e) { labels.clear(); ensureDocs(); }
  }
}
static void saveLabels() {
  ensureDocs();
  String s; serializeJson(labels, s);
  prefs.begin("meshroot", false);
  prefs.putString("labels", s);
  prefs.end();
}
static void eraseLabels() { labels.clear(); ensureDocs(); saveLabels(); }

static String findUniqueAddrPrefix(const String& prefix) {
  ensureDocs();
  JsonObject nodes = lastSeen["nodes"].as<JsonObject>();
  String found;
  for (JsonPair kv : nodes) {
    JsonObject sn = kv.value()["sensors"].as<JsonObject>();
    for (JsonPair sv : sn) {
      String addr = sv.key().c_str();
      if (addr.startsWith(prefix)) {
        if (found.length() && found != addr) return String(); // ambiguous
        found = addr;
      }
    }
  }
  return found;
}

void onReceive(uint32_t from, String &msg) {
  StaticJsonDocument<JSON_DOC_MEDIUM> d;
  if (deserializeJson(d, msg)) return;
  const char* type = d["type"] | "temps";
  if (strcmp(type, "temps") != 0) return;

  ensureDocs();
  uint32_t nodeId = d["nodeId"] | from;
  int      gpio   = d["busGpio"] | -1;
  JsonObject node = lastSeen["nodes"][String(nodeId)];
  node["busGpio"] = gpio;
  node["last"]    = (uint32_t)millis();

  JsonArray arr = d["sensors"].as<JsonArray>();
  JsonObject sn = node["sensors"];
  if (sn.isNull()) sn = node.createNestedObject("sensors");
  for (JsonObject s : arr) {
    const char* a = s["addr"] | "";
    if (!a || strlen(a) != 16) continue;
    JsonObject r = sn[a];
    if (s.containsKey("tC")) r["tC"] = s["tC"].as<float>();
    r["last"] = (uint32_t)millis();
  }

  String loc = labels["nodes"][String(nodeId)] | "";
  Serial.printf("[RX] nodeId=%u%s (%d)\n", nodeId, loc.length()? (" \""+loc+"\"").c_str() : "", arr.size());
  for (JsonObject s : arr) {
    const char* a = s["addr"]; float t = s["tC"] | NAN;
    const char* nm = labels["sensors"][a] | "";
    Serial.printf("  %s%s : %s\n", a, (nm&&strlen(nm))? (String(" \"")+nm+"\"").c_str() : "", isnan(t)?"NaN":String(t,2).c_str());
  }
}

void onChangedConnections() { logConnections(); }

static void processConsole() {
  static String line;
  while (Serial.available()) {
    char c = (char)Serial.read(); if (c=='\r') continue;
    if (c!='\n') { line += c; if (line.length()>256) line.remove(0,line.length()-256); continue; }
    line.trim(); if (!line.length()) { Serial.println("ok"); line=""; continue; }

    // split
    std::vector<String> t; int s=0;
    for (int i=0;i<(int)line.length();++i) if (isspace((unsigned char)line[i])) { if (i>s) t.push_back(line.substring(s,i)); s=i+1; }
    if (s<(int)line.length()) t.push_back(line.substring(s));

    auto help=[&](){
      Serial.println(F("Commands:"));
      Serial.println(F("  ls"));
      Serial.println(F("  name <addrPrefix> <name>"));
      Serial.println(F("  node <nodeId> <location>"));
      Serial.println(F("  save | load | erase"));
    };

    if (t[0]=="help"||t[0]=="?") help();
    else if (t[0]=="ls") {
      ensureDocs();
      JsonObject nodes = lastSeen["nodes"].as<JsonObject>();
      for (JsonPair kv : nodes) {
        String id = kv.key().c_str();
        JsonObject n = kv.value();
        String loc = labels["nodes"][id] | "";
        Serial.printf("node %s%s:\n", id.c_str(), loc.length()? (" \""+loc+"\"").c_str() : "");
        JsonObject sn = n["sensors"].as<JsonObject>();
        for (JsonPair sv : sn) {
          String a = sv.key().c_str();
          float  v = sv.value()["tC"] | NAN;
          String nm= labels["sensors"][a] | "";
          Serial.printf("  %s%s : %s\n", a.c_str(), nm.length()? (" \""+nm+"\"").c_str():"", isnan(v)?"NaN":String(v,2).c_str());
        }
      }
    }
    else if (t[0]=="name" && t.size()>=3) {
      String pref=t[1], nm=t[2]; String full=findUniqueAddrPrefix(pref);
      if (!full.length()) Serial.println(F("ERR: not found/ambiguous"));
      else { labels["sensors"][full]=nm; saveLabels(); Serial.printf("OK: %s -> \"%s\"\n", full.c_str(), nm.c_str()); }
    }
    else if (t[0]=="node" && t.size()>=3) {
      labels["nodes"][t[1]] = t[2]; saveLabels(); Serial.printf("OK: node %s -> \"%s\"\n", t[1].c_str(), t[2].c_str());
    }
    else if (t[0]=="save") { saveLabels(); Serial.println(F("saved")); }
    else if (t[0]=="load") { loadLabels(); Serial.println(F("loaded")); }
    else if (t[0]=="erase"){ eraseLabels(); Serial.println(F("erased")); }
    else { Serial.println(F("ERR: unknown. 'help'")); }
    line="";
  }
}

void setup() {
  Serial.begin(115200); delay(200);
  labels.clear(); lastSeen.clear(); ensureDocs(); loadLabels();

  mesh.setDebugMsgTypes(ERROR | STARTUP);
  mesh.init(MESH_PREFIX, MESH_PASSWORD, &userScheduler, MESH_PORT);
  mesh.setRoot(true);
  mesh.setContainsRoot(true);
  mesh.onReceive(&onReceive);
  mesh.onChangedConnections(&onChangedConnections);

  userScheduler.addTask(taskAnnounce);
  taskAnnounce.enable();

  Serial.println(F("ROOT ready. Type 'help'."));
}

void loop() {
  mesh.update();
  processConsole();
}

#else
// ================================
// LEAF BUILD
// ================================
#include <OneWire.h>
#include <DallasTemperature.h>
#include <vector>

OneWire oneWire(ONEWIRE_PIN);
DallasTemperature ds(&oneWire);

std::vector<DeviceAddress> devs;
uint32_t g_rootId = 0;
uint32_t g_rootLastSeenMs = 0;

Task taskSend(TASK_IMMEDIATE, TASK_FOREVER, [](){
  ds.requestTemperatures();

  DynamicJsonDocument doc(JSON_DOC_MEDIUM + devs.size()*96);
  doc["type"]     = "temps";
  doc["nodeId"]   = mesh.getNodeId();
  doc["busGpio"]  = ONEWIRE_PIN;
  doc["uptimeMs"] = (uint32_t)millis();
  JsonArray arr = doc.createNestedArray("sensors");
  for (auto &a : devs) {
    float t = ds.getTempC(a);
    JsonObject s = arr.createNestedObject();
    s["addr"] = addrToHex(a);
    if (!isnan(t)) s["tC"] = t;
  }
  String msg; serializeJson(doc, msg);

  if (g_rootId != 0 && (millis() - g_rootLastSeenMs) < 15000) mesh.sendSingle(g_rootId, msg);
  else mesh.sendBroadcast(msg);

  taskSend.delay(SEND_PERIOD_MS);
});

void onReceive(uint32_t from, String &msg) {
  StaticJsonDocument<JSON_DOC_SMALL> d;
  if (deserializeJson(d, msg)) return;
  const char* type = d["type"] | "";
  if (strcmp(type, "root_announce") == 0) {
    uint32_t rid = d["rootId"] | 0;
    if (rid) { g_rootId = rid; g_rootLastSeenMs = millis(); }
  }
}

void onChangedConnections() { logConnections(); }

static void scanSensors() {
  devs.clear();
  ds.begin();
  DeviceAddress a;
  int n = ds.getDeviceCount();
  for (int i=0;i<n;++i) if (ds.getAddress(a, i)) { devs.push_back(DeviceAddress()); memcpy(devs.back(), a, 8); }
}

void setup() {
  Serial.begin(115200); delay(200);
  scanSensors();

  mesh.setDebugMsgTypes(ERROR | STARTUP);
  mesh.init(MESH_PREFIX, MESH_PASSWORD, &userScheduler, MESH_PORT);
  mesh.setContainsRoot(true);
  mesh.onReceive(&onReceive);
  mesh.onChangedConnections(&onChangedConnections);

  userScheduler.addTask(taskSend);
  taskSend.enable();
}

void loop() {
  mesh.update();
}

#endif
