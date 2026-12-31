#ifndef ESP_NOW_KEY_EXCHANGE_H
#define ESP_NOW_KEY_EXCHANGE_H

#include <Arduino.h>
#include <memory>
#include <arduino-timer.h>

#include "settings/config.h"
#include "hal/esp_now_transport.h"

namespace LoraDv {

class EspNowKeyExchange {
public:
  enum class Status { None, Ok, Na };

  EspNowKeyExchange(std::shared_ptr<Config> config, std::shared_ptr<EspNowTransport> transport);

  bool sendKey();
  void beginReceiveWindow(unsigned long durationMs);
  void cancelReceiveWindow();
  bool isReceiving() const { return remainingSec_ != 0; }
  unsigned long getRemainingMs() const { return remainingSec_ * CfgMsPerSec; }
  Status getStatus() const { return status_; }
  void clearStatus() { status_ = Status::None; }

  void onFrame(uint8_t type, const byte* payload, int len);
  bool loop();

private:
  static constexpr unsigned long CfgMsPerSec = 1000;
  static constexpr int CfgKeySendCount = 3;

  static bool countdownTimer(void *param);
  bool ensureLink();
  void releaseBorrowedLink();

  std::shared_ptr<Config> config_;
  std::shared_ptr<EspNowTransport> transport_;
  Timer<1> countdownTimer_;
  unsigned long remainingSec_;
  bool shouldUpdateScreen_;
  bool borrowedLink_;
  Status status_;
};

} // LoraDv

#endif // ESP_NOW_KEY_EXCHANGE_H
