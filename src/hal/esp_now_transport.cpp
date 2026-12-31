#include "hal/esp_now_transport.h"
#include <esp_wifi.h>

namespace LoraDv {

EspNowTransport* EspNowTransport::instance_ = nullptr;

static const uint8_t CfgBroadcastMac[ESP_NOW_ETH_ALEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

EspNowTransport::EspNowTransport(std::shared_ptr<Config> config, std::shared_ptr<const ProtocolChain> protocol)
  : config_(config)
  , protocol_(protocol)
  , isActive_(false)
  , sendPending_(false)
{
  instance_ = this;
}

void EspNowTransport::addFrameHandler(FrameHandler handler)
{
  if (handler) frameHandlers_.push_back(handler);
}

bool EspNowTransport::start()
{
  if (isActive_) return true;
  LOG_INFO("Starting ESP-NOW");
  WiFi.mode(WIFI_STA);
  esp_err_t err = esp_wifi_set_channel(config_->EspNowChannel_, WIFI_SECOND_CHAN_NONE);
  if (err != ESP_OK) {
    LOG_ERROR("ESP-NOW set channel failed:", err);
    WiFi.mode(WIFI_OFF);
    return false;
  }
  err = esp_wifi_set_max_tx_power(config_->EspNowPowerDb_ * 4);
  if (err != ESP_OK) {
    LOG_ERROR("ESP-NOW set TX power failed:", err);
    WiFi.mode(WIFI_OFF);
    return false;
  }

  err = esp_now_init();
  if (err != ESP_OK) {
    LOG_ERROR("ESP-NOW init failed:", err);
    WiFi.mode(WIFI_OFF);
    return false;
  }

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, CfgBroadcastMac, ESP_NOW_ETH_ALEN);
  peer.channel = config_->EspNowChannel_;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  err = esp_now_add_peer(&peer);
  if (err != ESP_OK) {
    LOG_ERROR("ESP-NOW broadcast peer failed:", err);
    esp_now_deinit();
    WiFi.mode(WIFI_OFF);
    return false;
  }

  err = esp_now_register_recv_cb(onRecvCb);
  if (err != ESP_OK) {
    LOG_ERROR("ESP-NOW register recv callback failed:", err);
    esp_now_del_peer(CfgBroadcastMac);
    esp_now_deinit();
    WiFi.mode(WIFI_OFF);
    return false;
  }
  err = esp_now_register_send_cb(onSendCb);
  if (err != ESP_OK) {
    LOG_ERROR("ESP-NOW register send callback failed:", err);
    esp_now_unregister_recv_cb();
    esp_now_del_peer(CfgBroadcastMac);
    esp_now_deinit();
    WiFi.mode(WIFI_OFF);
    return false;
  }
  sendPending_ = false;
  isActive_ = true;
  return true;
}

void EspNowTransport::stop()
{
  if (!isActive_) return;
  LOG_INFO("Stopping ESP-NOW");
  esp_now_unregister_recv_cb();
  esp_now_unregister_send_cb();
  esp_now_deinit();
  WiFi.mode(WIFI_OFF);
  isActive_ = false;
  sendPending_ = false;
  clearQueues();
}

bool EspNowTransport::flush()
{
  if (!isActive_) return true;
  while (!txQueueIndex_.isEmpty() || sendPending_) {
    loop();
    delay(1);
  }
  return true;
}

void EspNowTransport::clearQueues()
{
  while (!rxQueueIndex_.isEmpty()) {
    int frameLen = rxQueueIndex_.shift();
    for (int i = 0; i < frameLen; i++) rxQueue_.shift();
  }
  while (!txQueueIndex_.isEmpty()) {
    int frameLen = txQueueIndex_.shift();
    for (int i = 0; i < frameLen; i++) txQueue_.shift();
  }
}

void EspNowTransport::onRecvCb(const uint8_t* mac, const uint8_t* data, int len)
{
  (void)mac;
  if (!instance_ || len <= 0 || len > CfgMaxPayload) return;
  if (instance_->rxQueue_.available() < len || instance_->rxQueueIndex_.isFull()) {
    LOG_ERROR("ESP-NOW RX queue is full");
    return;
  }
  for (int i = 0; i < len; i++) instance_->rxQueue_.push(data[i]);
  instance_->rxQueueIndex_.push(len);
}

void EspNowTransport::onSendCb(const uint8_t* mac, esp_now_send_status_t status)
{
  (void)mac;
  if (instance_) instance_->sendPending_ = false;
  if (status != ESP_NOW_SEND_SUCCESS) {
    LOG_ERROR("ESP-NOW send failed, status:", (int)status);
  }
}

bool EspNowTransport::canSend()
{
  return isActive_ && !txQueueIndex_.isFull();
}

bool EspNowTransport::send(byte type, const byte* payload, int len)
{
  if (!isActive_) return false;
  if (len < 0 || len > CfgMaxPayload || (len > 0 && !payload)) {
    LOG_ERROR("ESP-NOW invalid payload size:", len);
    return false;
  }
  int frameSize = 1 + len;
  if (frameSize + protocol_->getMaxOverhead() > CfgMaxPayload) {
    LOG_ERROR("ESP-NOW packet too large:", len);
    return false;
  }
  byte frame[CfgMaxPayload];
  byte encFrame[CfgMaxPayload];
  frame[0] = type;
  if (len > 0) memcpy(frame + 1, payload, len);
  int encLen = 0;
  protocol_->encode(frame, frameSize, encFrame, encLen);
  if (encLen <= 0 || encLen > CfgMaxPayload) {
    LOG_ERROR("ESP-NOW invalid encoded size:", encLen);
    return false;
  }
  if (!canSend() || txQueue_.available() < encLen) {
    LOG_ERROR("ESP-NOW TX queue is full");
    return false;
  }
  for (int i = 0; i < encLen; i++) txQueue_.push(encFrame[i]);
  txQueueIndex_.push(encLen);
  return true;
}

void EspNowTransport::processTx()
{
  if (sendPending_ || txQueueIndex_.isEmpty()) return;

  int frameLen = txQueueIndex_.shift();
  if (frameLen <= 0 || frameLen > CfgMaxPayload) {
    LOG_ERROR("ESP-NOW invalid queued frame size:", frameLen);
    return;
  }
  byte frame[CfgMaxPayload];
  for (int i = 0; i < frameLen; i++) frame[i] = txQueue_.shift();

  sendPending_ = true;
  esp_err_t err = esp_now_send(CfgBroadcastMac, frame, frameLen);
  if (err != ESP_OK) {
    sendPending_ = false;
    LOG_ERROR("ESP-NOW send failed:", err);
    return;
  }
}

void EspNowTransport::processRx()
{
  while (!rxQueueIndex_.isEmpty()) {
    int frameLen = rxQueueIndex_.shift();
    if (frameLen <= 0 || frameLen > CfgMaxPayload) {
      LOG_ERROR("ESP-NOW invalid received frame size:", frameLen);
      continue;
    }
    byte frame[CfgMaxPayload];
    for (int i = 0; i < frameLen; i++) frame[i] = rxQueue_.shift();
    byte plain[CfgMaxPayload];
    int plainLen = 0;
    if (!protocol_->decode(frame, frameLen, plain, plainLen) || plainLen < 1) {
      LOG_ERROR("Invalid ESP-NOW packet was received");
      continue;
    }
    for (const auto& handler : frameHandlers_) handler(plain[0], plain + 1, plainLen - 1);
  }
}

void EspNowTransport::loop()
{
  if (!isActive_) return;
  processRx();
  processTx();
}

} // LoraDv
