#pragma once

// ======== ROLE SELECTION ========
// 1 = build as ROOT; 0 = build as LEAF
#ifndef MESH_IS_ROOT
#define MESH_IS_ROOT 0
#endif

// ======== MESH CREDENTIALS (routerless) ========
#define MESH_PREFIX     "MeshTemps"
#define MESH_PASSWORD   "mesh-pass-1234"   // >=8 chars
#define MESH_PORT       5555

// ======== LEAF SETTINGS ========
#ifndef ONEWIRE_PIN
#define ONEWIRE_PIN     4                  // DS18B20 bus GPIO on leaves
#endif
#ifndef SEND_PERIOD_MS
#define SEND_PERIOD_MS  5000
#endif

// ======== ROOT SETTINGS ========
#ifndef ROOT_ANNOUNCE_MS
#define ROOT_ANNOUNCE_MS 4000
#endif

// ======== JSON SIZES ========
#define JSON_DOC_SMALL   512
#define JSON_DOC_MEDIUM  1024
#define JSON_DOC_BIG     4096

// Addr helpers
inline String addrToHex(const uint8_t addr[8]) {
  static const char *hexd = "0123456789ABCDEF";
  char s[17] = {0};
  for (int i = 0; i < 8; ++i) { s[i*2] = hexd[(addr[i]>>4)&0xF]; s[i*2+1] = hexd[addr[i]&0xF]; }
  return String(s);
}
