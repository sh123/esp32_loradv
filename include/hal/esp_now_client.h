#ifndef ESP_NOW_CLIENT_H
#define ESP_NOW_CLIENT_H

#include <Arduino.h>
#include <memory>
#include <arduino-timer.h>

#include "utils/safe_circular_buffer.h"

#include "hal/radio_client.h"
#include "hal/esp_now_transport.h"
#include "protocol/chacha_poly_protocol.h"

namespace LoraDv {

class RadioServer;
class PmService;

class EspNowClient : public RadioClient {
public:
  EspNowClient(std::shared_ptr<Config> config,
    std::shared_ptr<PmService> pmService,
    std::shared_ptr<EspNowTransport> espNowTransport);

  bool setup(std::shared_ptr<RadioServer> radioServer) override;
  bool loop() override;
  void onEspNowAudio(const byte* data, int len);

  String getHeaderText() const override;
  String getStatusText(bool btnPressed) const override;

private:
  static constexpr int CfgMaxAudioPayload = EspNowTransport::CfgMaxPayload - 1
    - (ChaChaPolyProtocol::CfgIvSize + ChaChaPolyProtocol::CfgAuthTagSize);
  static constexpr int CfgQueueDepth = 8;
  static constexpr unsigned long CfgTxTailMs = 5;

  static bool radioStartRxTimer(void *param);

  void processRadioRx();
  void processRadioToEspNow();
  void onEspNowData(const byte* data, int len);
  void processEspNowToRadio();
  void drainRadioRx();

  std::shared_ptr<Config> config_;
  std::shared_ptr<PmService> pmService_;
  std::shared_ptr<EspNowTransport> espNowTransport_;
  std::shared_ptr<RadioServer> radioServer_;

  using AudioFrame = PacketFrame<CfgMaxAudioPayload>;

  SafeCircularBuffer<AudioFrame, CfgQueueDepth> radioToEspNowQueue_;
  SafeCircularBuffer<AudioFrame, CfgQueueDepth> espNowToRadioQueue_;
  Timer<1> radioStartRxTimer_;
};

} // LoraDv

#endif // ESP_NOW_CLIENT_H
