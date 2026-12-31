#ifndef ESP_NOW_CLIENT_H
#define ESP_NOW_CLIENT_H

#include <Arduino.h>
#include <memory>
#include <arduino-timer.h>

#define CIRCULAR_BUFFER_INT_SAFE
#include <CircularBuffer.hpp>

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
  static constexpr int CfgQueueDataLen = 4096;
  static constexpr int CfgQueueIndexLen = 8;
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

  CircularBuffer<uint8_t, CfgQueueDataLen> radioToEspNowQueue_;
  CircularBuffer<uint8_t, CfgQueueIndexLen> radioToEspNowQueueIndex_;
  CircularBuffer<uint8_t, CfgQueueDataLen> espNowToRadioQueue_;
  CircularBuffer<uint8_t, CfgQueueIndexLen> espNowToRadioQueueIndex_;
  Timer<1> radioStartRxTimer_;
};

} // LoraDv

#endif // ESP_NOW_CLIENT_H
