#ifndef ESP_NOW_TRANSPORT_H
#define ESP_NOW_TRANSPORT_H

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>
#include <arduino-timer.h>

#define CIRCULAR_BUFFER_INT_SAFE
#include <CircularBuffer.hpp>

#include "settings/config.h"
#include "protocol/protocol_chain.h"

namespace LoraDv {

class EspNowTransport {
public:
  static constexpr byte MsgTypeAudio = 0;
  static constexpr byte MsgTypeKey = 1;
  static constexpr int CfgMaxPayload = 250;

  using FrameHandler = std::function<void(uint8_t type, const byte* payload, int len)>;

  EspNowTransport(std::shared_ptr<Config> config, std::shared_ptr<const ProtocolChain> protocol);

  bool start();
  void stop();
  bool isActive() const { return isActive_; }
  bool flush();
  void loop();

  void addFrameHandler(FrameHandler handler);

  bool send(byte type, const byte* payload, int len);
  bool canSend();

private:
  static constexpr int CfgQueueDataLen = 4096;
  static constexpr int CfgQueueIndexLen = 8;

  static void onRecvCb(const uint8_t* mac, const uint8_t* data, int len);
  static void onSendCb(const uint8_t* mac, esp_now_send_status_t status);

  void processRx();
  void processTx();
  void clearQueues();

  static EspNowTransport* instance_;

  std::shared_ptr<Config> config_;
  std::shared_ptr<const ProtocolChain> protocol_;

  CircularBuffer<uint8_t, CfgQueueDataLen> rxQueue_;
  CircularBuffer<uint8_t, CfgQueueIndexLen> rxQueueIndex_;
  CircularBuffer<uint8_t, CfgQueueDataLen> txQueue_;
  CircularBuffer<uint8_t, CfgQueueIndexLen> txQueueIndex_;
  std::vector<FrameHandler> frameHandlers_;

  bool isActive_;
  std::atomic<bool> sendPending_;
};

} // LoraDv

#endif // ESP_NOW_TRANSPORT_H
