#include "hal/esp_now_client.h"
#include "hal/radio_server.h"
#include "hal/pm_service.h"

namespace LoraDv {

EspNowClient::EspNowClient(std::shared_ptr<Config> config,
  std::shared_ptr<PmService> pmService,
  std::shared_ptr<EspNowTransport> espNowTransport)
  : config_(config)
  , pmService_(pmService)
  , espNowTransport_(espNowTransport)
  , radioServer_(nullptr)
{
}

bool EspNowClient::setup(std::shared_ptr<RadioServer> radioServer)
{
  radioServer_ = radioServer;
  pmService_->setMinCpuFrequency();
  pmService_->setLightSleepEnabled(false);
  pmService_->lightSleepReset();

  if (config_->HtMode == CFG_MODE_R2E) {
    radioServer_->setPacketCallback([this]() { processRadioRx(); });
  } else {
    radioServer_->setPacketCallback([this]() { drainRadioRx(); });
    espNowTransport_->addFrameHandler([this](uint8_t type, const byte* payload, int len) {
      if (type == EspNowTransport::MsgTypeAudio) onEspNowAudio(payload, len);
    });
  }
  return true;
}

bool EspNowClient::loop()
{
  processRadioToEspNow();
  processEspNowToRadio();
  radioStartRxTimer_.tick();
  return false;
}

bool EspNowClient::radioStartRxTimer(void *param)
{
  static_cast<EspNowClient*>(param)->radioServer_->startReceive();
  return true;
}

String EspNowClient::getHeaderText() const
{
  return config_->HtMode == CFG_MODE_R2E ? "R>E" : "E>R";
}

String EspNowClient::getStatusText(bool btnPressed) const
{
  if (btnPressed) return "PT"; 
  if (!espNowTransport_->isActive()) return "--";
  return "EN";
}

void EspNowClient::processRadioRx()
{
  byte packet[CfgMaxAudioPayload];
  int packetSize = 0;
  if (!radioServer_->readPacket(packet, sizeof(packet), packetSize)) {
    LOG_ERROR("Radio RX read error");
    return;
  }
  AudioFrame frame;
  frame.len = (uint8_t)packetSize;
  memcpy(frame.data, packet, packetSize);
  if (!radioToEspNowQueue_.push(frame)) {
    LOG_ERROR("Radio to ESP-NOW queue is full");
  }
}

void EspNowClient::processRadioToEspNow()
{
  while (espNowTransport_->canSend() && !radioToEspNowQueue_.isEmpty()) {
    AudioFrame frame = radioToEspNowQueue_.pop();
    if (frame.len <= 0 || frame.len > CfgMaxAudioPayload) {
      LOG_ERROR("Radio to ESP-NOW invalid packet size:", frame.len);
      continue;
    }
    pmService_->lightSleepReset();
    espNowTransport_->send(EspNowTransport::MsgTypeAudio, frame.data, frame.len);
  }
}

void EspNowClient::onEspNowAudio(const byte* data, int len)
{
  if (len <= 0 || len > CfgMaxAudioPayload) {
    LOG_ERROR("ESP-NOW audio packet size is wrong:", len);
    return;
  }
  AudioFrame frame;
  frame.len = (uint8_t)len;
  memcpy(frame.data, data, len);
  if (!espNowToRadioQueue_.push(frame)) {
    LOG_ERROR("ESP-NOW to radio queue is full");
  }
}

void EspNowClient::processEspNowToRadio()
{
  while (!espNowToRadioQueue_.isEmpty()) {
    AudioFrame frame = espNowToRadioQueue_.pop();
    if (frame.len <= 0 || frame.len > CfgMaxAudioPayload) {
      LOG_ERROR("ESP-NOW to radio invalid packet size:", frame.len);
      continue;
    }
    if (radioServer_->writePacket(frame.data, frame.len)) {
      radioStartRxTimer_.cancel();
      radioServer_->startTransmit();
      radioServer_->transmit();
      radioStartRxTimer_.in(CfgTxTailMs, radioStartRxTimer, this);
      pmService_->lightSleepReset();
    }
  }
}

void EspNowClient::drainRadioRx()
{
  byte packet[256];
  int packetSize = 0;
  radioServer_->readPacket(packet, sizeof(packet), packetSize);
}

} // LoraDv
