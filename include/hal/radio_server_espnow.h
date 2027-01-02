#ifndef RADIO_SERVER_ESPNOW_H
#define RADIO_SERVER_ESPNOW_H

#include <Arduino.h>
#include <memory>

#include "hal/radio_server.h"
#include "hal/pm_service.h"
#include "hal/esp_now_transport.h"
#include "protocol/chacha_poly_protocol.h"
#include "settings/config.h"
#include "utils/safe_circular_buffer.h"

#define DEBUGLOG_DEFAULT_LOG_LEVEL_INFO
#include <DebugLog.h>

namespace LoraDv {

class RadioServerEspNow : public RadioServer {
public:
  RadioServerEspNow(std::shared_ptr<const Config> config, std::shared_ptr<EspNowTransport> transport,
    std::shared_ptr<PmService> pmService);

  bool setup() override;
  void stop() override {}
  bool loop() override { return false; }

  void setPacketCallback(PacketCallback callback) override { packetCallback_ = callback; }
  bool hasData() const override;
  bool readPacket(byte *buf, int maxLen, int &packetSize) override;
  bool writePacket(const byte *buf, int packetSize) override;
  void transmit() const override {}
  void startTransmit() const override {}
  void startReceive() const override {}
  int getMaxTxPacketSize() const override { return CfgMaxAudioPayload; }

private:
  static constexpr int CfgMaxAudioPayload = EspNowTransport::CfgMaxPayload - 1
    - (ChaChaPolyProtocol::CfgIvSize + ChaChaPolyProtocol::CfgAuthTagSize);
  static constexpr int CfgQueueDepth = 8;

  using AudioFrame = PacketFrame<CfgMaxAudioPayload>;

  std::shared_ptr<const Config> config_;
  std::shared_ptr<EspNowTransport> transport_;
  std::shared_ptr<PmService> pmService_;
  PacketCallback packetCallback_;
  SafeCircularBuffer<AudioFrame, CfgQueueDepth> rxQueue_;
};

} // LoraDv

#endif // RADIO_SERVER_ESPNOW_H
