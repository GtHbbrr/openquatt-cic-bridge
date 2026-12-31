#pragma once

#include <ArduinoJson.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/inet.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include "esphome/components/md5/md5.h"
#include <mdns.h>
#include <string>

namespace oq_cic {

struct UnitSnapshot {
  bool valid{false};
  int64_t fetched_us{0};
  uint16_t r[40]{};
  uint16_t r1999{0}, r2006{0}, r2010{0}, r2015{0}, r3999{0};
};

struct BridgeConfig {
  uint32_t generation{0};
  char host[64]{"openquatt.local"};
  bool duo{false};
  char oq_user[33]{""};
  char oq_pass[65]{""};
};

struct BridgeStatus {
  char hp1_text[96]{"Wacht op gegevens"};
  char hp2_text[96]{"Uitgeschakeld (Single)"};
  int64_t last_cic_req_us[2]{0, 0};
  uint16_t last_cic_reg[2]{0, 0};
};

static portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
static UnitSnapshot g_units[2]{};
static BridgeConfig g_cfg{};
static BridgeStatus g_status{};
static bool g_task_started = false;

inline bool is_valid_host_input(const std::string& raw, std::string& cleaned) {
  size_t s = 0, e = raw.size();
  while (s < e && (raw[s] == ' ' || raw[s] == '\t')) s++;
  while (e > s && (raw[e - 1] == ' ' || raw[e - 1] == '\t')) e--;
  cleaned = raw.substr(s, e - s);
  if (cleaned.empty() || cleaned.size() > 63) return false;
  for (char c : cleaned) {
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) return false;
  }
  if (cleaned.front() == '.' || cleaned.front() == '-' || cleaned.back() == '.' || cleaned.back() == '-') return false;
  in_addr addr{};
  if (inet_aton(cleaned.c_str(), &addr) != 0) {
    uint32_t ip = ntohl(addr.s_addr);
    uint8_t a = (ip >> 24) & 0xFF, d = ip & 0xFF;
    if (a == 0 || a == 127 || a >= 224 || d == 0 || d == 255) return false;
  }
  return true;
}

inline void update_config(const std::string& host_raw, bool duo, const char* user, const char* pass) {
  std::string clean;
  if (!is_valid_host_input(host_raw, clean)) return;
  portENTER_CRITICAL(&g_mux);
  if (std::strncmp(g_cfg.host, clean.c_str(), sizeof(g_cfg.host)) != 0 || g_cfg.duo != duo) {
    g_cfg.generation++;
    std::strncpy(g_cfg.host, clean.c_str(), sizeof(g_cfg.host) - 1);
    g_cfg.duo = duo;
    g_units[0] = UnitSnapshot{};
    g_units[1] = UnitSnapshot{};
    std::snprintf(g_status.hp1_text, sizeof(g_status.hp1_text), "Wacht op gegevens (%s)", g_cfg.host);
    std::snprintf(g_status.hp2_text, sizeof(g_status.hp2_text), duo ? "Wacht op gegevens (%s)" : "Uitgeschakeld (Single)", g_cfg.host);
  }
  if (user) std::strncpy(g_cfg.oq_user, user, sizeof(g_cfg.oq_user) - 1);
  if (pass) std::strncpy(g_cfg.oq_pass, pass, sizeof(g_cfg.oq_pass) - 1);
  portEXIT_CRITICAL(&g_mux);
}

inline bool is_duo_enabled() {
  portENTER_CRITICAL(&g_mux);
  bool d = g_cfg.duo;
  portEXIT_CRITICAL(&g_mux);
  return d;
}

inline bool read_register(uint8_t idx, uint16_t addr, uint16_t& val) {
  if (idx > 1 || (idx == 1 && !is_duo_enabled())) return false;
  int64_t now = esp_timer_get_time();
  portENTER_CRITICAL(&g_mux);
  g_status.last_cic_req_us[idx] = now;
  g_status.last_cic_reg[idx] = addr;
  UnitSnapshot s = g_units[idx];
  portEXIT_CRITICAL(&g_mux);

  if (addr == 2106 || addr == 2109 || addr == 2114 || addr == 2136 || addr == 11006) { val = 0; return true; }
  if ((addr >= 11160 && addr <= 11179) || (addr >= 11219 && addr <= 11238)) { val = 0xFFFF; return true; }
  if (!s.valid || (now - s.fetched_us) > 15000000LL) return false;

  if (addr >= 2099 && addr <= 2138) {
    int off = addr - 2099;
    if (off == 7 || off == 10 || off == 15 || off == 16 || (off >= 20 && off <= 31)) return false;
    val = s.r[off];
    return true;
  }
  if (addr == 1999) { val = s.r1999; return true; }
  if (addr == 2006) { val = s.r2006; return true; }
  if (addr == 2010) { val = s.r2010; return true; }
  if (addr == 2015) { val = s.r2015; return true; }
  if (addr == 3999) { val = s.r3999; return true; }
  return false;
}

inline std::string get_status_string(uint8_t idx) {
  int64_t now = esp_timer_get_time();
  char buf[140], base[96], cic[48]{"geen CiC-poll"};
  portENTER_CRITICAL(&g_mux);
  if (idx == 1 && !g_cfg.duo) { portEXIT_CRITICAL(&g_mux); return "Uitgeschakeld (Single)"; }
  UnitSnapshot s = g_units[idx];
  std::strncpy(base, idx == 0 ? g_status.hp1_text : g_status.hp2_text, sizeof(base));
  int64_t cu = g_status.last_cic_req_us[idx];
  uint16_t cr = g_status.last_cic_reg[idx];
  portEXIT_CRITICAL(&g_mux);
  if (cu > 0) std::snprintf(cic, sizeof(cic), "CiC R%u (%lds)", cr, (long)((now - cu) / 1000000LL));
  if (s.valid) {
    long age = (long)((now - s.fetched_us) / 1000000LL);
    std::snprintf(buf, sizeof(buf), "%s | %lds oud%s | %s", base, age, age > 15 ? " (VERLOPEN)" : "", cic);
  } else {
    std::snprintf(buf, sizeof(buf), "%s | %s", base, cic);
  }
  return std::string(buf);
}
inline void md5_hex(const std::string& input, char out_hex[33]) {
  esphome::md5::MD5Digest md5;
  md5.init();
  md5.add(input.data(), input.size());
  md5.calculate();
  md5.get_hex(out_hex);
}

inline std::string extract_digest_param(const std::string& h, const char* key) {
  std::string pat = std::string(key) + "=";
  size_t p = h.find(pat);
  if (p == std::string::npos) return "";
  p += pat.size();
  if (p < h.size() && h[p] == '"') {
    size_t e = h.find('"', p + 1);
    return e == std::string::npos ? "" : h.substr(p + 1, e - p - 1);
  }
  size_t e = h.find_first_of(", \r\n", p);
  return h.substr(p, e == std::string::npos ? std::string::npos : e - p);
}

inline bool parse_num(JsonVariantConst v, float& out) {
  if (v.is<float>() || v.is<double>() || v.is<int>() || v.is<long>()) { out = v.as<float>(); return std::isfinite(out); }
  if (v.is<const char*>()) {
    const char* s = v.as<const char*>();
    if (!s || !*s) return false;
    char* end = nullptr;
    float f = std::strtof(s, &end);
    while (end && (*end == ' ' || *end == '\t')) end++;
    if (end && *end == '\0' && std::isfinite(f)) { out = f; return true; }
  }
  return false;
}

inline bool parse_flag(JsonVariantConst v, bool& out) {
  if (v.is<bool>()) { out = v.as<bool>(); return true; }
  if (v.is<const char*>()) {
    const char* s = v.as<const char*>();
    if (!s) return false;
    if (strcasecmp(s, "true") == 0 || strcasecmp(s, "on") == 0 || std::strcmp(s, "1") == 0) { out = true; return true; }
    if (strcasecmp(s, "false") == 0 || strcasecmp(s, "off") == 0 || std::strcmp(s, "0") == 0) { out = false; return true; }
  }
  return false;
}

inline bool to_u16(float v, uint16_t& out) {
  if (!std::isfinite(v)) return false;
  long r = lroundf(v);
  if (r < 0 || r > 65535L) return false;
  out = static_cast<uint16_t>(r);
  return true;
}

inline bool to_temp(float c, uint16_t& out) {
  if (!std::isfinite(c) || c < -30.0f || c > 200.0f) return false;
  return to_u16(c * 100.0f + 3000.0f, out);
}

inline const char* form_part1(uint8_t hp) {
  return hp == 1
    ? "detail=state&entities=h1k00%09select%09HP1+-+Set+Compressor+Level%0Ah1k01%09select%09HP1+-+Silent+Mode%0Ah1k02%09select%09HP1+-+Set+Pump+Mode%0Ah1k03%09number%09HP1+-+Set+Pump+Speed%0Ah1k04%09sensor%09HP1+-+Working+Mode%0Ah1k05%09sensor%09HP1+-+AC+voltage%0Ah1k06%09sensor%09HP1+-+AC+current%0Ah1k07%09sensor%09HP1+-+Compressor+frequency+demand%0Ah1k08%09sensor%09HP1+-+Compressor+frequency%0Ah1k09%09sensor%09HP1+-+Fan+speed+max%0Ah1k10%09sensor%09HP1+-+Fan+speed%0Ah1k11%09sensor%09HP1+-+EEV+steps%0Ah1k12%09binary_sensor%09HP1+-+Fan+Low+Speed+Mode%0Ah1k13%09binary_sensor%09HP1+-+Bottom+plate+heater%0Ah1k14%09binary_sensor%09HP1+-+Crankcase+heater%0Ah1k15%09binary_sensor%09HP1+-+Fan+Defrost+Mode%0Ah1k16%09binary_sensor%09HP1+-+Fan+High+Speed+Mode%0Ah1k17%09binary_sensor%09HP1+-+4-Way+valve%0Ah1k18%09binary_sensor%09HP1+-+DC+Pump+Relay%0Ah1k19%09sensor%09HP1+-+Outside+temperature"
    : "detail=state&entities=h2k00%09select%09HP2+-+Set+Compressor+Level%0Ah2k01%09select%09HP2+-+Silent+Mode%0Ah2k02%09select%09HP2+-+Set+Pump+Mode%0Ah2k03%09number%09HP2+-+Set+Pump+Speed%0Ah2k04%09sensor%09HP2+-+Working+Mode%0Ah2k05%09sensor%09HP2+-+AC+voltage%0Ah2k06%09sensor%09HP2+-+AC+current%0Ah2k07%09sensor%09HP2+-+Compressor+frequency+demand%0Ah2k08%09sensor%09HP2+-+Compressor+frequency%0Ah2k09%09sensor%09HP2+-+Fan+speed+max%0Ah2k10%09sensor%09HP2+-+Fan+speed%0Ah2k11%09sensor%09HP2+-+EEV+steps%0Ah2k12%09binary_sensor%09HP2+-+Fan+Low+Speed+Mode%0Ah2k13%09binary_sensor%09HP2+-+Bottom+plate+heater%0Ah2k14%09binary_sensor%09HP2+-+Crankcase+heater%0Ah2k15%09binary_sensor%09HP2+-+Fan+Defrost+Mode%0Ah2k16%09binary_sensor%09HP2+-+Fan+High+Speed+Mode%0Ah2k17%09binary_sensor%09HP2+-+4-Way+valve%0Ah2k18%09binary_sensor%09HP2+-+DC+Pump+Relay%0Ah2k19%09sensor%09HP2+-+Outside+temperature";
}

inline const char* form_part2(uint8_t hp) {
  return hp == 1
    ? "detail=state&entities=h1k20%09sensor%09HP1+-+Evaporator+coil+temperature%0Ah1k21%09sensor%09HP1+-+Gas+discharge+temperature%0Ah1k22%09sensor%09HP1+-+Gas+return+temperature%0Ah1k23%09sensor%09HP1+-+Evaporator+pressure%0Ah1k24%09sensor%09HP1+-+Condenser+pressure%0Ah1k25%09binary_sensor%09HP1+-+Defrost%0Ah1k26%09sensor%09HP1+-+Condensing+temperature%0Ah1k27%09sensor%09HP1+-+Evaporating+temperature%0Ah1k28%09sensor%09HP1+-+Water+in+temperature%0Ah1k29%09sensor%09HP1+-+Water+out+temperature%0Ah1k30%09sensor%09HP1+-+Inner+coil+temperature%0Ah1k32%09sensor%09HP1+-+Pump+iPWM+feedback+raw%0Ah1k33%09sensor%09HP1+-+Flow%0Ah1k34%09select%09HP1+-+Set+Working+Mode"
    : "detail=state&entities=h2k20%09sensor%09HP2+-+Evaporator+coil+temperature%0Ah2k21%09sensor%09HP2+-+Gas+discharge+temperature%0Ah2k22%09sensor%09HP2+-+Gas+return+temperature%0Ah2k23%09sensor%09HP2+-+Evaporator+pressure%0Ah2k24%09sensor%09HP2+-+Condenser+pressure%0Ah2k25%09binary_sensor%09HP2+-+Defrost%0Ah2k26%09sensor%09HP2+-+Condensing+temperature%0Ah2k27%09sensor%09HP2+-+Evaporating+temperature%0Ah2k28%09sensor%09HP2+-+Water+in+temperature%0Ah2k29%09sensor%09HP2+-+Water+out+temperature%0Ah2k30%09sensor%09HP2+-+Inner+coil+temperature%0Ah2k32%09sensor%09HP2+-+Pump+iPWM+feedback+raw%0Ah2k33%09sensor%09HP2+-+Flow%0Ah2k34%09select%09HP2+-+Set+Working+Mode";
}
inline bool resolve_ipv4(const char* host, in_addr& out_ip) {
  if (inet_aton(host, &out_ip) != 0) return true;
  size_t len = std::strlen(host);
  if (len > 6 && std::strcmp(host + len - 6, ".local") == 0) {
    char name[64]{};
    std::memcpy(name, host, len - 6);
    esp_ip4_addr_t ip4{};
    if (mdns_query_a(name, 4000, &ip4) == ESP_OK && ip4.addr != 0) { out_ip.s_addr = ip4.addr; return true; }
  }
  struct addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo* res = nullptr;
  if (getaddrinfo(host, nullptr, &hints, &res) == 0 && res) {
    out_ip = reinterpret_cast<struct sockaddr_in*>(res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return out_ip.s_addr != 0;
  }
  return false;
}

inline bool recv_exact(int sock, char* dst, size_t len) {
  size_t got = 0;
  while (got < len) {
    int r = lwip_recv(sock, dst + got, len - got, 0);
    if (r <= 0) return false;
    got += static_cast<size_t>(r);
  }
  return true;
}

inline bool recv_line(int sock, std::string& line) {
  line.clear();
  char c = 0;
  while (line.size() < 512) {
    int r = lwip_recv(sock, &c, 1, 0);
    if (r <= 0) return false;
    if (c == '\n') { if (!line.empty() && line.back() == '\r') line.pop_back(); return true; }
    line.push_back(c);
  }
  return false;
}

inline bool http_post_entities(int& sock, in_addr ip, const char* host, const char* user, const char* pass,
                               std::string& realm, std::string& nonce, std::string& opaque, uint32_t& nc,
                               const char* body, int& status_out, std::string& resp_body) {
  for (int attempt = 0; attempt < 2; attempt++) {
    if (sock < 0) {
      sock = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
      if (sock < 0) return false;
      struct timeval tv{2, 500000};
      lwip_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      lwip_setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
      struct sockaddr_in sa{};
      sa.sin_family = AF_INET; sa.sin_port = htons(80); sa.sin_addr = ip;
      if (lwip_connect(sock, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa)) != 0) { lwip_close(sock); sock = -1; return false; }
    }
    std::string auth_hdr;
    if (!nonce.empty() && user && *user) {
      nc++;
      char nc_s[12], cn[20], ha1[33], ha2[33], rh[33], abuf[420];
      std::snprintf(nc_s, sizeof(nc_s), "%08x", nc);
      std::snprintf(cn, sizeof(cn), "%08x%08x", esp_random(), esp_random());
      md5_hex(std::string(user) + ":" + realm + ":" + (pass ? pass : ""), ha1);
      md5_hex("POST:/openquatt/entities", ha2);
      md5_hex(std::string(ha1) + ":" + nonce + ":" + nc_s + ":" + cn + ":auth:" + ha2, rh);
      std::snprintf(abuf, sizeof(abuf),
        "Authorization: Digest username=\"%s\", realm=\"%s\", nonce=\"%s\", uri=\"/openquatt/entities\", qop=auth, nc=%s, cnonce=\"%s\", response=\"%s\"%s%s%s\r\n",
        user, realm.c_str(), nonce.c_str(), nc_s, cn, rh,
        opaque.empty() ? "" : ", opaque=\"", opaque.c_str(), opaque.empty() ? "" : "\"");
      auth_hdr = abuf;
    }
    size_t blen = std::strlen(body);
    char hdr[640];
    int hlen = std::snprintf(hdr, sizeof(hdr),
      "POST /openquatt/entities HTTP/1.1\r\nHost: %s\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: %u\r\nConnection: keep-alive\r\n%s\r\n",
      host, static_cast<unsigned>(blen), auth_hdr.c_str());
    if (lwip_send(sock, hdr, hlen, 0) != hlen || lwip_send(sock, body, blen, 0) != static_cast<int>(blen)) { lwip_close(sock); sock = -1; continue; }
    std::string sline;
    if (!recv_line(sock, sline) || sline.compare(0, 9, "HTTP/1.1 ") != 0) { lwip_close(sock); sock = -1; continue; }
    status_out = std::atoi(sline.c_str() + 9);
    int clen = -1; bool chunked = false, close_conn = false; std::string wauth, line;
    while (recv_line(sock, line) && !line.empty()) {
      if (strncasecmp(line.c_str(), "Content-Length:", 15) == 0) clen = std::atoi(line.c_str() + 15);
      else if (strncasecmp(line.c_str(), "Transfer-Encoding:", 18) == 0 && line.find("chunked") != std::string::npos) chunked = true;
      else if (strncasecmp(line.c_str(), "Connection:", 11) == 0 && line.find("close") != std::string::npos) close_conn = true;
      else if (strncasecmp(line.c_str(), "WWW-Authenticate:", 17) == 0) wauth = line.substr(17);
    }
    resp_body.clear();
    if (chunked) {
      while (true) {
        if (!recv_line(sock, line)) { lwip_close(sock); sock = -1; return false; }
        size_t sz = std::strtoul(line.c_str(), nullptr, 16);
        if (sz == 0) { recv_line(sock, line); break; }
        if (resp_body.size() + sz > 8192) { lwip_close(sock); sock = -1; return false; }
        size_t old = resp_body.size();
        resp_body.resize(old + sz);
        if (!recv_exact(sock, &resp_body[old], sz)) { lwip_close(sock); sock = -1; return false; }
        recv_line(sock, line);
      }
    } else if (clen >= 0 && clen <= 8192) {
      resp_body.resize(clen);
      if (clen > 0 && !recv_exact(sock, &resp_body[0], clen)) { lwip_close(sock); sock = -1; return false; }
    } else { lwip_close(sock); sock = -1; return false; }
    if (close_conn) { lwip_close(sock); sock = -1; }
    if (status_out == 401 && attempt == 0 && !wauth.empty() && user && *user) {
      realm = extract_digest_param(wauth, "realm");
      nonce = extract_digest_param(wauth, "nonce");
      opaque = extract_digest_param(wauth, "opaque");
      nc = 0; continue;
    }
    return true;
  }
  return false;
}
inline bool parse_both(const std::string& j1, const std::string& j2, uint8_t hp, UnitSnapshot& out) {
  JsonDocument d1, d2;
  if (deserializeJson(d1, j1) != DeserializationError::Ok || deserializeJson(d2, j2) != DeserializationError::Ok) return false;
  if (!d1["ok"].as<bool>() || !d2["ok"].as<bool>()) return false;
  if (!d1["missing"].is<JsonArray>() || d1["missing"].as<JsonArray>().size() != 0) return false;
  if (!d2["missing"].is<JsonArray>() || d2["missing"].as<JsonArray>().size() != 0) return false;
  if (!d1["errors"].is<JsonArray>() || d1["errors"].as<JsonArray>().size() != 0) return false;
  if (!d2["errors"].is<JsonArray>() || d2["errors"].as<JsonArray>().size() != 0) return false;
  JsonObject e1 = d1["entities"].as<JsonObject>(), e2 = d2["entities"].as<JsonObject>();
  if (e1.isNull() || e2.isNull()) return false;

  char k[8];
  auto num = [&](JsonObject& e, int idx, float& v) -> bool {
    std::snprintf(k, sizeof(k), "h%uk%02d", hp, idx);
    return e[k].is<JsonObject>() && parse_num(e[k]["value"], v);
  };
  auto flag = [&](JsonObject& e, int idx, bool& b) -> bool {
    std::snprintf(k, sizeof(k), "h%uk%02d", hp, idx);
    return e[k].is<JsonObject>() && parse_flag(e[k]["value"], b);
  };
  auto sel = [&](JsonObject& e, int idx, const char*& s) -> bool {
    std::snprintf(k, sizeof(k), "h%uk%02d", hp, idx);
    if (!e[k].is<JsonObject>() || !e[k]["value"].is<const char*>()) return false;
    s = e[k]["value"].as<const char*>(); return s != nullptr;
  };

  float f = 0; bool b = false; const char* s = nullptr;
  if (!num(e1, 0, f) || f < 0.0f || f > 20.0f || !to_u16(f, out.r1999)) return false;
  if (!sel(e1, 1, s)) return false;
  if (std::strcmp(s, "Off") == 0) out.r2006 = 0; else if (std::strcmp(s, "On") == 0) out.r2006 = 1; else return false;
  if (!sel(e1, 2, s)) return false;
  if (std::strcmp(s, "Off") == 0) out.r2010 = 0; else if (std::strcmp(s, "On") == 0) out.r2010 = 4096; else return false;
  if (!num(e1, 3, f) || f < 0.0f || f > 1000.0f || !to_u16(f, out.r2015)) return false;

  if (!num(e1, 4, f) || !to_u16(f, out.r[0])) return false;           // 2099
  if (!num(e1, 5, f) || !to_u16(f, out.r[1])) return false;           // 2100
  if (!num(e1, 6, f) || !to_u16(f * 10.0f, out.r[2])) return false;   // 2101
  if (!num(e1, 7, f) || !to_u16(f, out.r[3])) return false;           // 2102
  if (!num(e1, 8, f) || !to_u16(f, out.r[4])) return false;           // 2103
  if (!num(e1, 9, f) || !to_u16(f, out.r[5])) return false;           // 2104
  if (!num(e1, 10, f) || !to_u16(f, out.r[6])) return false;          // 2105
  if (!num(e1, 11, f) || !to_u16(f, out.r[8])) return false;          // 2107

  bool b0=false, b1=false, b2=false, b3=false, b4=false, b5=false, b6=false;
  if (!flag(e1,12,b0)||!flag(e1,13,b1)||!flag(e1,14,b2)||!flag(e1,15,b3)||!flag(e1,16,b4)||!flag(e1,17,b5)||!flag(e1,18,b6)) return false;
  out.r[9] = (b0?0x0001:0)|(b1?0x0004:0)|(b2?0x0008:0)|(b3?0x0010:0)|(b4?0x0020:0)|(b5?0x0040:0)|(b6?0x0800:0); // 2108

  if (!num(e1, 19, f) || !to_temp(f, out.r[11])) return false;        // 2110
  if (!num(e2, 20, f) || !to_temp(f, out.r[12])) return false;        // 2111
  if (!num(e2, 21, f) || !to_temp(f, out.r[13])) return false;        // 2112
  if (!num(e2, 22, f) || !to_temp(f, out.r[14])) return false;        // 2113
  if (!num(e2, 23, f) || !to_u16(f * 10.0f, out.r[17])) return false; // 2116
  if (!num(e2, 24, f) || !to_u16(f * 10.0f, out.r[18])) return false; // 2117
  if (!flag(e2, 25, b)) return false;
  out.r[19] = b ? 1 : 0;                                              // 2118
  out.r[23] = 0x011E;                                                 // 2122
  if (!num(e2, 26, f) || !to_temp(f, out.r[32])) return false;        // 2131
  if (!num(e2, 27, f) || !to_temp(f, out.r[33])) return false;        // 2132
  if (!num(e2, 28, f) || !to_temp(f, out.r[34])) return false;        // 2133
  if (!num(e2, 29, f) || !to_temp(f, out.r[35])) return false;        // 2134
  if (!num(e2, 30, f) || !to_temp(f, out.r[36])) return false;        // 2135
  if (!num(e2, 32, f) || !to_u16(f, out.r[38])) return false;         // 2137 raw iPWM
  if (!num(e2, 33, f) || f < 0.0f || !to_u16(f / 0.618f, out.r[39])) return false; // 2138

  if (!sel(e2, 34, s)) return false;
  if (std::strcmp(s, "Standby") == 0) out.r3999 = 0;
  else if (std::strcmp(s, "Cooling") == 0) out.r3999 = 1;
  else if (std::strcmp(s, "Heating") == 0) out.r3999 = 2;
  else return false;
  return true;
}

inline void worker_task(void*) {
  int sock = -1; uint32_t last_gen = 0, nc = 0, backoff = 5000;
  in_addr ip{}; bool has_ip = false; std::string realm, nonce, opaque;
  while (true) {
    BridgeConfig cfg{};
    portENTER_CRITICAL(&g_mux); cfg = g_cfg; portEXIT_CRITICAL(&g_mux);
    if (cfg.generation != last_gen) {
      if (sock >= 0) { lwip_close(sock); sock = -1; }
      has_ip = false; realm.clear(); nonce.clear(); opaque.clear(); nc = 0;
      last_gen = cfg.generation; backoff = 5000;
    }
    if (!has_ip) {
      if (!resolve_ipv4(cfg.host, ip)) {
        portENTER_CRITICAL(&g_mux);
        std::snprintf(g_status.hp1_text, sizeof(g_status.hp1_text), "OpenQuatt niet gevonden (%s)", cfg.host);
        if (cfg.duo) std::snprintf(g_status.hp2_text, sizeof(g_status.hp2_text), "OpenQuatt niet gevonden (%s)", cfg.host);
        portEXIT_CRITICAL(&g_mux);
        vTaskDelay(pdMS_TO_TICKS(backoff));
        if (backoff < 30000) backoff += 5000;
        continue;
      }
      has_ip = true;
    }
    int units = cfg.duo ? 2 : 1; bool all_ok = true;
    for (int u = 0; u < units; u++) {
      uint8_t hp = static_cast<uint8_t>(u + 1);
      int st1 = 0, st2 = 0; std::string b1, b2;
      int64_t t0 = esp_timer_get_time();
      bool ok1 = http_post_entities(sock, ip, cfg.host, cfg.oq_user, cfg.oq_pass, realm, nonce, opaque, nc, form_part1(hp), st1, b1);
      bool ok2 = ok1 && st1 == 200 && http_post_entities(sock, ip, cfg.host, cfg.oq_user, cfg.oq_pass, realm, nonce, opaque, nc, form_part2(hp), st2, b2);
      portENTER_CRITICAL(&g_mux); uint32_t cg = g_cfg.generation; portEXIT_CRITICAL(&g_mux);
      if (cg != last_gen) { all_ok = false; break; }
      if (!ok1 || st1 != 200 || !ok2 || st2 != 200) {
        all_ok = false; if (sock >= 0) { lwip_close(sock); sock = -1; } has_ip = false;
        int code = !ok1 ? st1 : (st1 != 200 ? st1 : st2);
        portENTER_CRITICAL(&g_mux);
        char* tgt = (u == 0) ? g_status.hp1_text : g_status.hp2_text;
        if (code == 401) std::snprintf(tgt, 96, "HTTP 401 inlog vereist (%s)", cfg.host);
        else if (code > 0) std::snprintf(tgt, 96, "HTTP %d van %s", code, cfg.host);
        else std::snprintf(tgt, 96, "Verbindingsfout met %s", cfg.host);
        portEXIT_CRITICAL(&g_mux);
        continue;
      }
      UnitSnapshot snap{};
      if (!parse_both(b1, b2, hp, snap)) {
        all_ok = false;
        portENTER_CRITICAL(&g_mux);
        std::snprintf((u == 0) ? g_status.hp1_text : g_status.hp2_text, 96, "Ongeldige data HP%u", hp);
        portEXIT_CRITICAL(&g_mux);
        continue;
      }
      snap.valid = true; snap.fetched_us = t0;
      portENTER_CRITICAL(&g_mux);
      g_units[u] = snap;
      std::snprintf((u == 0) ? g_status.hp1_text : g_status.hp2_text, 96, "OK (%s)", inet_ntoa(ip));
      portEXIT_CRITICAL(&g_mux);
    }
    if (all_ok) backoff = 5000; else if (backoff < 30000) backoff += 5000;
    vTaskDelay(pdMS_TO_TICKS(backoff));
  }
}

inline void start_worker() {
  if (g_task_started) return;
  g_task_started = true;
  xTaskCreatePinnedToCore(worker_task, "oq_cic_http", 8192, nullptr, 2, nullptr, 0);
}

}  // namespace oq_cic
