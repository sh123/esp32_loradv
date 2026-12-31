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
  byte packetSize = 0;
  if (!radioServer_->readPacketSize(packetSize)) {
    LOG_ERROR("Radio RX queue underflow");
    return;
  }
  bool drop = packetSize > CfgMaxAudioPayload
    || radioToEspNowQueue_.available() < packetSize
    || radioToEspNowQueueIndex_.isFull();
  for (int i = 0; i < packetSize; i++) {
    byte b;
    if (!radioServer_->readNextByte(b)) {
      LOG_ERROR("Radio RX queue underflow");
      return;
    }
    if (!drop) radioToEspNowQueue_.push(b);
  }
  if (drop) {
    LOG_ERROR("Radio RX packet dropped:", packetSize);
    return;
  }
  radioToEspNowQueueIndex_.push(packetSize);
}

void EspNowClient::processRadioToEspNow()
{
  while (espNowTransport_->canSend() && !radioToEspNowQueueIndex_.isEmpty()) {
    int packetSize = radioToEspNowQueueIndex_.shift();
    if (packetSize <= 0 || packetSize > CfgMaxAudioPayload) {
      LOG_ERROR("Radio to ESP-NOW invalid packet size:", packetSize);
      continue;
    }
    byte packet[CfgMaxAudioPayload];
    for (int i = 0; i < packetSize; i++) packet[i] = radioToEspNowQueue_.shift();
    pmService_->lightSleepReset();
    espNowTransport_->send(EspNowTransport::MsgTypeAudio, packet, packetSize);
  }
}

void EspNowClient::onEspNowAudio(const byte* data, int len)
{
  if (len <= 0 || len > CfgMaxAudioPayload) {
    LOG_ERROR("ESP-NOW audio packet size is wrong:", len);
    return;
  }
  if (espNowToRadioQueue_.available() < len || espNowToRadioQueueIndex_.isFull()) {
    LOG_ERROR("ESP-NOW to radio queue is full");
    return;
  }
  for (int i = 0; i < len; i++) espNowToRadioQueue_.push(data[i]);
  espNowToRadioQueueIndex_.push(len);
}

void EspNowClient::processEspNowToRadio()
{
  while (!espNowToRadioQueueIndex_.isEmpty()) {
    int packetSize = espNowToRadioQueueIndex_.shift();
    if (!radioServer_->hasTxQueueSpace(packetSize)) {
      LOG_ERROR("Radio TX queue is full, dropping ESP-NOW packet");
      for (int i = 0; i < packetSize; i++) espNowToRadioQueue_.shift();
      continue;
    }
    if (!radioServer_->writePacketSize(packetSize)) {
      for (int i = 0; i < packetSize; i++) espNowToRadioQueue_.shift();
      continue;
    }
    radioStartRxTimer_.cancel();
    radioServer_->startTransmit();
    for (int i = 0; i < packetSize; i++) {
      radioServer_->writeNextByte(espNowToRadioQueue_.shift());
    }
    radioServer_->transmit();
    radioStartRxTimer_.in(CfgTxTailMs, radioStartRxTimer, this);
    pmService_->lightSleepReset();
  }
}

void EspNowClient::drainRadioRx()
{
  byte packetSize = 0;
  if (!radioServer_->readPacketSize(packetSize)) {
    LOG_ERROR("Radio RX queue underflow");
    return;
  }
  for (int i = 0; i < packetSize; i++) {
    byte b;
    if (!radioServer_->readNextByte(b)) {
      LOG_ERROR("Radio RX queue underflow");
      break;
    }
  }
}

} // LoraDv
