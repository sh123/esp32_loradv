#include "hal/pm_service.h"

namespace LoraDv {

PmService::PmService(std::shared_ptr<const Config> config, std::shared_ptr<Adafruit_SSD1306> display) 
  : config_(config)
  , display_(display)
  , lightSleepTimerTask_(0)
  , isExitFromSleep_(false)
  , isLightSleepEnabled_(true)
  , isScreenOff_(false)
{
}

void PmService::setSleepCallbacks(std::function<void()> onSleepEnter, std::function<void()> onSleepExit)
{
  onSleepEnter_ = onSleepEnter;
  onSleepExit_ = onSleepExit;
}

void PmService::lightSleepReset() 
{
  LOG_DEBUG("Reset light sleep");
  if (isScreenOff_) screenOn();
  if (lightSleepTimerTask_ != 0) {
    lightSleepTimer_.cancel(lightSleepTimerTask_);
  }
  lightSleepTimerTask_ = lightSleepTimer_.in(config_->PmSleepAfterMs, lightSleepEnterTimer, this);
}

void PmService::setLightSleepEnabled(bool enabled)
{
  if (isLightSleepEnabled_ == enabled) return;
  isLightSleepEnabled_ = enabled;
  LOG_INFO("Light sleep", enabled ? "enabled" : "disabled");
  lightSleepReset();
}

bool PmService::lightSleepEnterTimer(void *param) 
{
  PmService* self = static_cast<PmService*>(param);
  if (self->isLightSleepEnabled_) self->lightSleepEnter();
  else self->screenOff();
  return false;
}

void PmService::lightSleepEnter(void) 
{
  LOG_INFO("Entering light sleep");
  if (onSleepEnter_) onSleepEnter_();

  // shutdown display
  screenOff();

#if CFG_PM_OPTIMIZE_SLEEP == true
  #pragma message("Using optimized sleep mode")

  // set minimum frequency if current frequency is not minimal
  uint32_t savedCpuFrequencyMhz = getCpuFrequencyMhz();
  if (savedCpuFrequencyMhz > CfgMinCpuFrequencyMhz)
    setCpuFrequencyMhz(CfgMinCpuFrequencyMhz);
#endif
  // enter polling sleep with periodic wakeup to avoid battery boost controller going into off mode
  esp_sleep_wakeup_cause_t wakeupCause = ESP_SLEEP_WAKEUP_UNDEFINED;
  while (true) {
    wakeupCause = lightSleepWait(config_->PmLightSleepDurationMs_ * 1000UL);
    if (wakeupCause != ESP_SLEEP_WAKEUP_TIMER) break;
    delay(config_->PmLightSleepAwakeMs_);
  }

#if CFG_PM_OPTIMIZE_SLEEP == true
  // restore frequency if saved is not minimal
  if (savedCpuFrequencyMhz > CfgMinCpuFrequencyMhz)
    setCpuFrequencyMhz(savedCpuFrequencyMhz);
#endif
  // start display
  screenOn();
  if (onSleepExit_) onSleepExit_();
  LOG_INFO("Exiting light sleep");
  isExitFromSleep_ = true;
}

void PmService::screenOff()
{
  if (isScreenOff_) return;
  LOG_INFO("Turning screen off");
  display_->clearDisplay();
  display_->display();
#if CFG_PM_OPTIMIZE_SLEEP == true
  display_->ssd1306_command(SSD1306_DISPLAYOFF);
#endif
  isScreenOff_ = true;
}

void PmService::screenOn()
{
  if (!isScreenOff_) return;
  LOG_INFO("Waking screen");
  display_->display();
#if CFG_PM_OPTIMIZE_SLEEP == true
  display_->ssd1306_command(SSD1306_DISPLAYON);
#endif
  isScreenOff_ = false;
}

esp_sleep_wakeup_cause_t PmService::lightSleepWait(uint64_t sleepTimeUs) const
{
  esp_sleep_enable_ext0_wakeup((gpio_num_t)config_->PttBtnPin_, LOW);
  uint64_t bitMask = (uint64_t)(1 << config_->LoraPinA_);
#ifdef USE_SX126X
  // NOTE, not needed, but could be useful to wakeup and indicate activity on the band
  //bitMask |= (int64_t)(1 << config_->LoraPinB_);
#endif
  esp_sleep_enable_ext1_wakeup(bitMask, ESP_EXT1_WAKEUP_ANY_HIGH);
  esp_sleep_enable_timer_wakeup(sleepTimeUs);
  esp_light_sleep_start();
  return esp_sleep_get_wakeup_cause();
}

bool PmService::loop()
{
  lightSleepTimer_.tick();
  bool isExitFromSleep = isExitFromSleep_;
  isExitFromSleep_ = false;
  if (isExitFromSleep)
    lightSleepReset();
  return isExitFromSleep;
}

} // LoraDv