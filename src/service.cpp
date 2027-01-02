#include "service.h"
#include "audio/audio_client.h"
#include "kiss/kiss_client.h"
#include "hal/esp_now_client.h"

namespace LoraDv {

std::shared_ptr<AiEsp32RotaryEncoder> Service::rotaryEncoder_;

static std::shared_ptr<const ProtocolChain> createRadioProtocol(std::shared_ptr<const Config> config)
{
  std::vector<std::shared_ptr<const PacketProtocol>> protocols;
  if (config->AudioEnPriv && config->HtMode != CFG_MODE_KISS) {
    protocols.push_back(std::make_shared<ChaChaPolyProtocol>(config, ChaChaPolyProtocol::KeySource::AudioPrivacy));
  }
  if (config->ModType == CFG_MOD_TYPE_FSK_RS) {
    protocols.push_back(std::make_shared<ReedSolomonProtocol>());
  }
  return std::make_shared<ProtocolChain>(protocols);
}

Service::Service(std::shared_ptr<Config> config)
  : config_(config)
  , display_(std::make_shared<Adafruit_SSD1306>(CfgDisplayWidth, CfgDisplayHeight, &Wire, -1))
  , pmService_(std::make_shared<PmService>(config, display_))
  , hwMonitor_(std::make_shared<HwMonitor>(config))
  , radioProtocol_(createRadioProtocol(config))
  , espNowProtocol_(std::make_shared<ProtocolChain>(std::vector<std::shared_ptr<const PacketProtocol>>{
      std::make_shared<ChaChaPolyProtocol>(config, ChaChaPolyProtocol::KeySource::EspNow)}))
  , espNowTransport_(config->HtMode != CFG_MODE_KISS
      ? std::make_shared<EspNowTransport>(config, espNowProtocol_) : nullptr)
  , espNowKeyExchange_(espNowTransport_ ? std::make_shared<EspNowKeyExchange>(config, espNowTransport_) : nullptr)
  , radioServer_(config->HtMode == CFG_MODE_HT_ESPNOW
      ? std::static_pointer_cast<RadioServer>(std::make_shared<RadioServerEspNow>(config, espNowTransport_, pmService_))
      : std::static_pointer_cast<RadioServer>(std::make_shared<RadioServerLora>(config, radioProtocol_)))
  , radioClient_(nullptr)
  , settingsMenu_(nullptr)
  , btnPressed_(false)
{
  rotaryEncoder_ = std::make_shared<AiEsp32RotaryEncoder>(config->EncoderPinA_, config->EncoderPinB_, 
    config->EncoderPinBtn_, config->EncoderPinVcc_, config->EncoderSteps_);
}

void Service::setup()
{
  LOG_SET_LEVEL(config_->LogLevel);
  LOG_INFO("Board setup started");

  // setup peripherals
  setupEncoder();
  setupScreen();
  setupPttButton();
  setupRadioClient();
  setupEspNowTransport();
  setupRadioServer();

  updateScreen();
  LOG_INFO("Board setup completed");
}

void Service::setupEspNowTransport()
{
  if (!espNowTransport_) return;
  if (config_->HtMode == CFG_MODE_R2E || config_->HtMode == CFG_MODE_E2R ||
      config_->HtMode == CFG_MODE_HT_ESPNOW) {
    espNowTransport_->start();
  }
}

void Service::setupRadioClient()
{
  if (config_->HtMode == CFG_MODE_KISS)
    radioClient_ = std::make_shared<KissClient>(config_, pmService_, hwMonitor_);
  else if (config_->HtMode == CFG_MODE_R2E || config_->HtMode == CFG_MODE_E2R)
    radioClient_ = std::make_shared<EspNowClient>(config_, pmService_, espNowTransport_);
  else
    radioClient_ = std::make_shared<AudioClient>(config_, pmService_);

  radioClient_->setup(radioServer_);
}

void Service::setupRadioServer()
{
  radioServer_->setup();
}

void Service::setupEncoder() 
{
  LOG_INFO("Encoder setup started");
  rotaryEncoder_->begin();
  rotaryEncoder_->setup(isrReadEncoder);
  LOG_INFO("Encoder setup completed");
}

void Service::setupScreen() 
{
  if(display_->begin(SSD1306_SWITCHCAPVCC, 0x3C)) { 
    LOG_INFO("Display setup completed");
  } else {
    LOG_ERROR("Display init failed");
  }
}

void Service::setupPttButton() 
{
  LOG_INFO("PTT setup started");
  pinMode(config_->PttBtnPin_, INPUT);
  LOG_INFO("PTT setup completed");
}

IRAM_ATTR void Service::isrReadEncoder()
{
  rotaryEncoder_->readEncoder_ISR();
}

void Service::updateScreen() const
{
  if (settingsMenu_) {
    settingsMenu_->draw(display_);
    return;
  }

  display_->clearDisplay();
  display_->setTextColor(WHITE);
  display_->setCursor(0, 0);

  display_->setTextSize(1);
  display_->print("[");
  display_->print(radioClient_->getHeaderText());
  display_->print("] "); 
  display_->print(hwMonitor_->getBatteryVoltage()); display_->print("V ");
  if (radioClient_->isPlaying() && config_->HtMode != CFG_MODE_HT_ESPNOW)
    display_->print(radioServer_->getRssi());
  display_->println();

  display_->setCursor(0, CfgDisplayHeight/2 + 2);
  display_->setTextSize(2);
  if (config_->HtMode == CFG_MODE_HT_ESPNOW) {
    display_->print("CH"); display_->print(config_->EspNowChannel_);
  } else if (btnPressed_)
    display_->print((float)config_->LoraFreqTx / 1e6, 3);
  else
    display_->print((float)config_->LoraFreqRx / 1e6, 3);
  display_->print(" "); 
  display_->print(radioClient_->getStatusText(btnPressed_));
  display_->println();

  display_->display();
}

bool Service::processPttButton()
{
  if (digitalRead(config_->PttBtnPin_) == LOW && !btnPressed_) {
    btnPressed_ = true;
    pmService_->lightSleepReset();
    radioClient_->setPtt(true);
    LOG_INFO("PTT pushed");
    return true;
  } else if (digitalRead(config_->PttBtnPin_) == HIGH && btnPressed_) {
    btnPressed_ = false;
    pmService_->lightSleepReset();
    radioClient_->setPtt(false);
    LOG_INFO("PTT released");
    return true;
  }
  return false;
}

bool Service::processRotaryEncoder()
{
  bool shouldUpdateScreen = false;
  long encoderDelta = rotaryEncoder_->encoderChanged();

  if (encoderDelta != 0) {
    LOG_INFO("Encoder changed:", rotaryEncoder_->readEncoder(), encoderDelta);
    if (settingsMenu_) {
      settingsMenu_->onEncoderPositionChanged(encoderDelta);
    } else {
      radioClient_->changeEncoder(encoderDelta);
    }
    shouldUpdateScreen = true;
    pmService_->lightSleepReset();
  }

  if (rotaryEncoder_->isEncoderButtonClicked()) {
    LOG_INFO("Encoder button clicked", esp_get_free_heap_size());
    if (settingsMenu_) {
      settingsMenu_->onEncoderButtonClicked();
    }
    shouldUpdateScreen = true;
    pmService_->lightSleepReset();
  }

  if (rotaryEncoder_->isEncoderButtonClicked(CfgEncoderBtnLongMs)) {
    LOG_INFO("Encoder button long clicked");
    if (settingsMenu_) {
      settingsMenu_.reset();
    } else {
      settingsMenu_ = std::make_shared<SettingsMenu>(config_, espNowKeyExchange_);
    }
    shouldUpdateScreen = true;
    pmService_->lightSleepReset();
  }

  return shouldUpdateScreen;
}

void Service::loop() 
{
  bool screenNeedsUpdate = false;
  
  if (espNowTransport_) {
    espNowTransport_->loop();
  }
  if (espNowKeyExchange_) {
    screenNeedsUpdate |= espNowKeyExchange_->loop();
  }
  screenNeedsUpdate |= radioServer_->loop();
  screenNeedsUpdate |= radioClient_->loop();
  screenNeedsUpdate |= pmService_->loop();
  screenNeedsUpdate |= processPttButton();
  screenNeedsUpdate |= processRotaryEncoder();

  if (screenNeedsUpdate) {
    updateScreen();
  }
}

} // LoraDv