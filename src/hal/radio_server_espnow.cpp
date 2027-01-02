#include "hal/radio_server_espnow.h"

namespace LoraDv {

RadioServerEspNow::RadioServerEspNow(std::shared_ptr<const Config> config, std::shared_ptr<EspNowTransport> transport,
  std::shared_ptr<PmService> pmService)
  : config_(config)
  , transport_(transport)
  , pmService_(pmService)
{
}

bool RadioServerEspNow::setup()
{
  if (!transport_ || !pmService_) {
    LOG_ERROR("ESP-NOW transport or power manager is not configured");
    return false;
  }
  pmService_->setLightSleepEnabled(false);
  transport_->addFrameHandler([this](uint8_t type, const byte* payload, int len) {
    if (type != EspNowTransport::MsgTypeAudio) return;
    if (len <= 0 || len > CfgMaxAudioPayload) {
      LOG_ERROR("ESP-NOW audio RX invalid size:", len);
      return;
    }
    AudioFrame frame;
    frame.len = (uint8_t)len;
    memcpy(frame.data, payload, len);
    if (!rxQueue_.push(frame)) {
      LOG_ERROR("ESP-NOW audio RX queue overflow, dropping packet:", len);
      return;
    }
    if (packetCallback_) packetCallback_();
  });
  return true;
}

bool RadioServerEspNow::hasData() const
{
  return !rxQueue_.isEmpty();
}

bool RadioServerEspNow::readPacket(byte *buf, int maxLen, int &packetSize)
{
  if (rxQueue_.isEmpty()) return false;
  AudioFrame frame = rxQueue_.pop();
  packetSize = frame.len;
  if (packetSize <= 0 || packetSize > maxLen || packetSize > (int)sizeof(frame.data)) {
    LOG_ERROR("ESP-NOW audio RX invalid queued packet size:", packetSize);
    return false;
  }
  memcpy(buf, frame.data, packetSize);
  return true;
}

bool RadioServerEspNow::writePacket(const byte *buf, int packetSize)
{
  if (!transport_ || !transport_->isActive()) {
    LOG_ERROR("ESP-NOW transport is not active");
    return false;
  }
  if (packetSize <= 0 || packetSize > CfgMaxAudioPayload) {
    LOG_ERROR("ESP-NOW audio TX invalid packet size:", packetSize);
    return false;
  }
  if (!transport_->send(EspNowTransport::MsgTypeAudio, buf, packetSize)) {
    LOG_ERROR("ESP-NOW audio TX send failed, size:", packetSize);
    return false;
  }
  return true;
}

} // LoraDv
