#ifndef LORADV_SERVICE_H
#define LORADV_SERVICE_H

#include <Arduino.h>
#include <memory>
#include <RadioLib.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <AiEsp32RotaryEncoder.h>
#include <driver/i2s.h>
#include <codec2.h>
#include <arduino-timer.h>

#include "settings/config.h"
#include "protocol/protocol_chain.h"
#include "protocol/chacha_poly_protocol.h"
#include "protocol/reed_solomon_protocol.h"
#include "hal/radio_server.h"
#include "hal/radio_server_lora.h"
#include "hal/radio_server_espnow.h"
#include "hal/radio_client.h"
#include "hal/esp_now_transport.h"
#include "hal/esp_now_key_exchange.h"
#include "hal/pm_service.h"
#include "hal/hw_monitor.h"
#include "settings/settings_menu.h"

namespace LoraDv {

class Service {

public:
  Service(std::shared_ptr<Config> conf);

  void setup();
  void loop();

private:
  static constexpr int CfgDisplayWidth = 128;                // display width
  static constexpr int CfgDisplayHeight = 32;                // display height

  static constexpr int CfgEncoderBtnLongMs = 2000;           // encoder long button press

private:
  void setupEncoder();
  void setupScreen();
  void setupPttButton();
  void setupEspNowTransport();
  void setupRadioClient();
  void setupRadioServer();

  static IRAM_ATTR void isrReadEncoder();

  void updateScreen() const;

  bool processPttButton();
  bool processRotaryEncoder();

private:
  std::shared_ptr<Config> config_;

  std::shared_ptr<Adafruit_SSD1306> display_;
  static std::shared_ptr<AiEsp32RotaryEncoder> rotaryEncoder_;

  std::shared_ptr<PmService> pmService_;
  std::shared_ptr<HwMonitor> hwMonitor_;

  std::shared_ptr<const ProtocolChain> radioProtocol_;
  std::shared_ptr<const ProtocolChain> espNowProtocol_;

  std::shared_ptr<EspNowTransport> espNowTransport_;
  std::shared_ptr<EspNowKeyExchange> espNowKeyExchange_;
  std::shared_ptr<RadioServer> radioServer_;
  std::shared_ptr<RadioClient> radioClient_;

  std::shared_ptr<SettingsMenu> settingsMenu_;

  // other
  volatile bool btnPressed_;

}; // Service

} // LoraDv

#endif // LORADV_SERVICE_H