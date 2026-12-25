#ifndef PM_SERVICE_H
#define PM_SERVICE_H

#include <Arduino.h>
#include <functional>
#include <memory>
#include <arduino-timer.h>
#include <Adafruit_SSD1306.h>

#include "settings/config.h"

namespace LoraDv {

class PmService {

public:
  PmService(std::shared_ptr<const Config> config, std::shared_ptr<Adafruit_SSD1306> display);

  void setup();
  bool loop();

  void lightSleepReset();
  void setLightSleepEnabled(bool enabled);
  void setSleepCallbacks(std::function<void()> onSleepEnter, std::function<void()> onSleepExit);

  void setMaxCpuFrequency() { setCpuFrequencyMhz(CfgMaxCpuFrequencyMhz); }
  void setMinCpuFrequency() { setCpuFrequencyMhz(CfgMinCpuFrequencyMhz); }

private:
  static constexpr uint32_t CfgMinCpuFrequencyMhz = 80;
  static constexpr uint32_t CfgMaxCpuFrequencyMhz = 240;

private:
  static bool lightSleepEnterTimer(void *param);
  void lightSleepEnter();
  void screenOff();
  void screenOn();
  esp_sleep_wakeup_cause_t lightSleepWait(uint64_t sleepTimeUs) const;

private:
  std::shared_ptr<const Config> config_;
  std::shared_ptr<Adafruit_SSD1306> display_;

  Timer<1> lightSleepTimer_;
  Timer<1>::Task lightSleepTimerTask_;

  bool isExitFromSleep_;
  bool isLightSleepEnabled_;
  bool isScreenOff_;
  std::function<void()> onSleepEnter_;
  std::function<void()> onSleepExit_;
};

} // LoraDv

#endif // PM_SERVICE_H