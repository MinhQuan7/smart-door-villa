/**
 * @file dtg_wifi.cpp
 */
#include "dtg_wifi.h"

#include "dtg_debug.h"
#include "dtg_platform.h"
#include "dtg_wifi_store.h"

#include <new>
#include <stdio.h>
#include <string.h>

#if defined(ESP8266)
#include <time.h>
#else
#include <esp_netif.h>
#endif

namespace
{

#if !defined(ESP8266)
unsigned long s_lastStaDiscLogMs = 0;
uint16_t s_staDiscSkip = 0;
uint32_t s_staDiscCount = 0;
int s_lastRssiDbm = 0;
bool s_wifiEventsBound = false;

void dtgWifiDisablePowerSave()
{
  // Keep the Arduino cache in sync so STA_START does not restore MIN_MODEM.
  (void)WiFi.setSleep(false);
  wifi_ps_type_t ps = WIFI_PS_MIN_MODEM;
  if (esp_wifi_get_ps(&ps) != ESP_OK || ps != WIFI_PS_NONE)
    (void)esp_wifi_set_ps(WIFI_PS_NONE);
}

int dtgWifiDriverPs()
{
  wifi_ps_type_t ps = WIFI_PS_MIN_MODEM;
  if (esp_wifi_get_ps(&ps) != ESP_OK)
    return -1;
  return static_cast<int>(ps);
}

void dtgWifiOnNetEvent(arduino_event_id_t event, arduino_event_info_t info)
{
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
  {
    const unsigned long now = millis();
    if (s_staDiscCount < 0xFFFFFFFFu)
      s_staDiscCount++;
    if (s_lastStaDiscLogMs != 0 && (now - s_lastStaDiscLogMs) < 1000UL)
    {
      if (s_staDiscSkip < 0xFFFFu)
        s_staDiscSkip++;
      return;
    }
    s_lastStaDiscLogMs = now;
    const uint8_t *bssid = info.wifi_sta_disconnected.bssid;
    const unsigned reason = static_cast<unsigned>(info.wifi_sta_disconnected.reason);
    const char *name = WiFi.disconnectReasonName(
        static_cast<wifi_err_reason_t>(info.wifi_sta_disconnected.reason));
    DTG_LOG("Wi-Fi STA disconnected reason=%u %s rssi=%d bssid=%02X:%02X:%02X:%02X:%02X:%02X n=%lu skip=%u",
            reason, name ? name : "-", s_lastRssiDbm, bssid[0], bssid[1], bssid[2], bssid[3],
            bssid[4], bssid[5], static_cast<unsigned long>(s_staDiscCount),
            static_cast<unsigned>(s_staDiscSkip));
    s_staDiscSkip = 0;
    return;
  }
  if (event != ARDUINO_EVENT_WIFI_STA_GOT_IP)
    return;

  dtgWifiDisablePowerSave();
  s_lastRssiDbm = WiFi.RSSI();
  const IPAddress ip = WiFi.localIP();
  const IPAddress gw = WiFi.gatewayIP();
  const IPAddress dns = WiFi.dnsIP(0);
  uint8_t bssid[6] = {};
  (void)WiFi.BSSID(bssid);
  DTG_LOG("Wi-Fi up ip=%u.%u.%u.%u gw=%u.%u.%u.%u dns=%u.%u.%u.%u ch=%d rssi=%d ps=%d bssid=%02X:%02X:%02X:%02X:%02X:%02X",
          ip[0], ip[1], ip[2], ip[3], gw[0], gw[1], gw[2], gw[3], dns[0], dns[1], dns[2],
          dns[3], static_cast<int>(WiFi.channel()), s_lastRssiDbm, dtgWifiDriverPs(), bssid[0],
          bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
}
#endif


bool dtgWifiGetIp(char *buf, size_t bufLen, void *userData)
{
  (void)userData;
  if (!buf || bufLen < 8 || WiFi.status() != WL_CONNECTED)
    return false;
  const IPAddress ip = WiFi.localIP();
  const int n = snprintf(buf, bufLen, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  return n > 0 && (size_t)n < bufLen;
}

bool dtgWifiGetMac(char *buf, size_t bufLen, void *userData)
{
  (void)userData;
  if (!buf || bufLen < 18)
    return false;
  uint8_t mac[6] = {};
  WiFi.macAddress(mac);
  const int n = snprintf(buf, bufLen, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0],
                         mac[1], mac[2], mac[3], mac[4], mac[5]);
  return n > 0 && (size_t)n < bufLen;
}

bool dtgWifiGetRssi(int *rssiDbm, void *userData)
{
  (void)userData;
  if (!rssiDbm || WiFi.status() != WL_CONNECTED)
    return false;
  const int rssi = WiFi.RSSI();
  if (rssi >= 0)
    return false;
  *rssiDbm = rssi;
  return true;
}

bool dtgWifiGetSsid(char *buf, size_t bufLen, void *userData)
{
  (void)userData;
  return dtgWifiSsid(buf, bufLen);
}

} // namespace

void DtgWiFi::installWifiRuntimeProvider()
{
  wifiRuntimeProvider_.getIp = dtgWifiGetIp;
  wifiRuntimeProvider_.getMac = dtgWifiGetMac;
  wifiRuntimeProvider_.getSsid = dtgWifiGetSsid;
  wifiRuntimeProvider_.getRssi = dtgWifiGetRssi;
  wifiRuntimeProvider_.networkType = "wifi";
  wifiRuntimeProvider_.userData = nullptr;
  setRuntimeInfoProvider(&wifiRuntimeProvider_);
}

DtgWiFi::DtgWiFi(const char *projectId, const char *gwAlias, const char *mqttUser,
                 const char *mqttPass, const char *clientId)
    : DtgClient(projectId, gwAlias, mqttUser, mqttPass, clientId)
{
  provisioner_.attach(this);
}

void DtgWiFi::setBootConfigPin(uint8_t pin)
{
  provisioner_.setBootConfigPin(pin);
  pinMode(pin, INPUT_PULLUP);
}

void DtgWiFi::applyPreferredDns()
{
#if defined(ESP8266)
  // Keep DHCP-provided DNS. Overriding previously forced Google DNS and broke captive/firewalled LANs.
  DTG_LOG("Wi-Fi DNS from DHCP");
#else
  // FALLBACK is never overwritten by DHCP; lwIP uses it only if MAIN/BACKUP fail.
  esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (!netif)
  {
    DTG_LOG("Wi-Fi DNS fallback skipped (no STA netif)");
    return;
  }
  esp_netif_dns_info_t dns{};
  dns.ip.type = ESP_IPADDR_TYPE_V4;
  dns.ip.u_addr.ip4.addr =
      IPAddress(DTG_DNS_PRIMARY_A, DTG_DNS_PRIMARY_B, DTG_DNS_PRIMARY_C, DTG_DNS_PRIMARY_D);
  const esp_err_t err = esp_netif_set_dns_info(netif, ESP_NETIF_DNS_FALLBACK, &dns);
  DTG_LOG("Wi-Fi DNS fallback %s", err == ESP_OK ? "ok" : "failed");
#endif
}

#if defined(ESP8266)
void DtgWiFi::releaseTrustAnchors()
{
  delete trustAnchors_;
  trustAnchors_ = nullptr;
  trustAnchorsReady_ = false;
}

void DtgWiFi::ensureTrustAnchors()
{
  if (trustAnchorsReady_ && trustAnchors_)
    return;
  releaseTrustAnchors();

  const char *pem = caCert();
  if (!pem || !pem[0])
    return;

  // BearSSL reads PEM from RAM — PROGMEM bytes must be copied once.
  const size_t len = strlen_P(pem);
  char *ram = static_cast<char *>(malloc(len + 1));
  if (!ram)
  {
    DTG_LOG("TLS: CA malloc failed len=%u", static_cast<unsigned>(len));
    return;
  }
  memcpy_P(ram, pem, len);
  ram[len] = '\0';

  trustAnchors_ = new (std::nothrow) BearSSL::X509List(ram);
  free(ram);
  if (!trustAnchors_)
  {
    DTG_LOG("TLS: X509List alloc failed");
    return;
  }
  tlsClient_.setTrustAnchors(trustAnchors_);
  trustAnchorsReady_ = true;
}
#endif

void DtgWiFi::beginStaProfile(const DtgWifiCredentials &cred)
{
  if (!cred.configured)
    return;
  WiFi.mode(WIFI_STA);
  dtgWifiDisconnect(true);
#if defined(ESP8266)
  WiFi.config(0, 0, 0);
#else
  WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
#endif
  WiFi.begin(cred.ssid, cred.pass);
#if defined(ESP8266)
  (void)WiFi.setSleepMode(WIFI_NONE_SLEEP);
#else
  dtgWifiDisablePowerSave();
#endif
  staFailSinceMs_ = millis();
  dnsApplied_ = false;
#if defined(ESP8266)
  ntpStarted_ = false;
#endif
  DTG_LOG("Wi-Fi connecting to %s...", cred.ssid);
}

void DtgWiFi::begin(const char *wifiSsid, const char *wifiPass, bool useTls,
                    bool tlsInsecure)
{
  applyWatchdogDefaultIfUnset();
  useTlsTransport_ = useTls;
  setUseTls(useTls);
  setTlsInsecure(tlsInsecure);
  printBootBannerOnce();

  if (!mqttBrokerConfigured_)
  {
    const uint16_t port =
        useTls ? static_cast<uint16_t>(DTG_MQTT_PORT_TLS)
               : static_cast<uint16_t>(DTG_MQTT_PORT_PLAIN);
    setMqttEndpoint(DTG_MQTT_HOST, port);
  }

  if (useTlsTransport_)
    attachNetworkClient(tlsClient_);
  else
    attachNetworkClient(plainClient_);

#if defined(ESP8266)
  WiFi.persistent(false);
#else
  if (!s_wifiEventsBound)
  {
    WiFi.onEvent(dtgWifiOnNetEvent);
    s_wifiEventsBound = true;
  }
#endif

  dtgWifiStoreBegin();
#if DTG_WIFI_FORCE_SKETCH_CREDS
  if (wifiSsid && wifiSsid[0] != '\0' && dtgWifiValidateSsid(wifiSsid) &&
      dtgWifiValidatePass(wifiPass))
  {
    (void)dtgWifiStoreSavePrimary(wifiSsid, wifiPass ? wifiPass : "");
    DTG_LOG("Wi-Fi credentials synced from sketch (force)");
  }
#else
  (void)dtgWifiStoreSeedPrimaryIfEmpty(wifiSsid, wifiPass);
#endif

  DtgWifiCredentials pri{};
  if (!dtgWifiStoreLoadPrimary(&pri))
  {
    DTG_LOG("No primary Wi-Fi in NVS - using sketch credentials");
    strlcpy(pri.ssid, wifiSsid ? wifiSsid : "", sizeof(pri.ssid));
    strlcpy(pri.pass, wifiPass ? wifiPass : "", sizeof(pri.pass));
    pri.configured = pri.ssid[0] != '\0';
  }

  provisioner_.setState(DtgWifiState::StaPrimary);
  beginStaProfile(pri);
  installWifiRuntimeProvider();
#if DTG_WIFI_BOOT_PIN != 255
  setBootConfigPin(DTG_WIFI_BOOT_PIN);
#endif
}

void DtgWiFi::maintainSta(unsigned long nowMs)
{
  const DtgWifiState st = provisioner_.state();
  if (st == DtgWifiState::ApSetup)
    return;

  if (WiFi.status() == WL_CONNECTED)
  {
    if (!dnsApplied_)
    {
      applyPreferredDns();
      dnsApplied_ = true;
    }
#if defined(ESP8266)
    if (useTlsTransport_ && !tlsInsecure_ && !ntpStarted_)
    {
      configTime(0, 0, "pool.ntp.org", "time.nist.gov");
      ntpStarted_ = true;
      DTG_LOG("NTP started for TLS time validation");
    }
#endif
    staFailSinceMs_ = 0;
#if defined(ESP8266)
    (void)WiFi.setSleepMode(WIFI_NONE_SLEEP);
#else
    const int rssiNow = WiFi.RSSI();
    if (rssiNow < 0)
      s_lastRssiDbm = rssiNow;
    if (dtgWifiDriverPs() != static_cast<int>(WIFI_PS_NONE))
      dtgWifiDisablePowerSave();
#endif

    if (st == DtgWifiState::OfflineWatch)
    {
      provisioner_.setState(DtgWifiState::StaPrimary);
    }
    return;
  }

  if (staFailSinceMs_ == 0)
    staFailSinceMs_ = nowMs;

  if (st == DtgWifiState::StaPrimary &&
      nowMs - staFailSinceMs_ >= DTG_WIFI_FAILOVER_MS)
  {
    DtgWifiCredentials bak{};
    if (dtgWifiStoreLoadBackup(&bak))
    {
      DTG_LOG("Primary timeout - failing over to backup Wi-Fi");
      provisioner_.setState(DtgWifiState::StaBackup);
      beginStaProfile(bak);
      return;
    }
    provisioner_.setState(DtgWifiState::OfflineWatch);
    staFailSinceMs_ = nowMs;
    DTG_LOG("Primary timeout - no backup, offline watch");
    return;
  }

  if (st == DtgWifiState::StaBackup &&
      nowMs - staFailSinceMs_ >= DTG_WIFI_FAILOVER_MS)
  {
    DtgWifiCredentials pri{};
    if (dtgWifiStoreLoadPrimary(&pri))
    {
      DTG_LOG("Backup timeout - retrying primary Wi-Fi");
      provisioner_.setState(DtgWifiState::StaPrimary);
      beginStaProfile(pri);
      return;
    }
    provisioner_.setState(DtgWifiState::OfflineWatch);
    staFailSinceMs_ = nowMs;
    DTG_LOG("Backup timeout - no primary, offline watch");
    return;
  }

  if (st == DtgWifiState::OfflineWatch &&
      nowMs - staFailSinceMs_ >= DTG_WIFI_FAILOVER_MS)
  {
    DtgWifiCredentials pri{};
    if (dtgWifiStoreLoadPrimary(&pri))
    {
      DTG_LOG("Offline watch - retry primary Wi-Fi (%s)", pri.ssid);
      provisioner_.setState(DtgWifiState::StaPrimary);
      beginStaProfile(pri);
      staFailSinceMs_ = nowMs;
    }
  }
}

bool DtgWiFi::netLayerReady() const
{
  if (WiFi.status() != WL_CONNECTED)
    return false;
#if defined(ESP8266)
  // BearSSL requires wall clock for cert expiry checks (unless insecure).
  if (useTlsTransport_ && !tlsInsecure_)
  {
    const time_t now = time(nullptr);
    if (now < 1700000000) // ~2023-11 — reject unset/epoch time
      return false;
  }
#endif
  return true;
}

bool DtgWiFi::run()
{
  const unsigned long now = millis();

  provisioner_.tick(now, WiFi.status() == WL_CONNECTED);

  if (provisioner_.state() == DtgWifiState::ApSetup)
  {
    (void)provisioner_.handleApSetup(now);
    loopIdle();
    return false;
  }

  maintainSta(now);
  return DtgClient::run();
}

void DtgWiFi::configureTransportBeforeMqttConnect()
{
  if (!useTlsTransport_)
    return;
#if defined(ESP8266)
  tlsClient_.setTimeout(DTG_TLS_CONNECT_TIMEOUT_MS);
#else
  tlsClient_.setHandshakeTimeout(DTG_TLS_HANDSHAKE_TIMEOUT_S);
  tlsClient_.setConnectionTimeout(DTG_TLS_CONNECT_TIMEOUT_MS);
#endif
  if (tlsInsecure_)
  {
    tlsClient_.setInsecure();
    return;
  }
#if defined(ESP8266)
  ensureTrustAnchors();
#else
  tlsClient_.setCACert(caCert());
#endif
}

void DtgWiFi::logMqttConnectFailure()
{
  char tlsErr[96] = {};
  const char *host = mqttBrokerHost();
  IPAddress resolved;
  int dnsOk = 0;
  if (host && host[0])
    dnsOk = WiFi.hostByName(host, resolved);

#if defined(ESP8266)
  (void)tlsClient_.getLastSSLError(tlsErr, sizeof(tlsErr));
#else
  (void)tlsClient_.lastError(tlsErr, sizeof(tlsErr));
#endif

  if (host && host[0] && dnsOk == 1)
  {
    DTG_LOG("mqtt fail port=%u state=%d dns=%u.%u.%u.%u tls=%s",
            static_cast<unsigned>(mqttBrokerPort()), mqtt.state(), resolved[0], resolved[1],
            resolved[2], resolved[3], tlsErr[0] ? tlsErr : "-");
  }
  else
  {
    DTG_LOG("mqtt fail port=%u state=%d dns=fail tls=%s",
            static_cast<unsigned>(mqttBrokerPort()), mqtt.state(), tlsErr[0] ? tlsErr : "-");
  }
}
