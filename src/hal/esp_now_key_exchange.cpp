#include "hal/esp_now_key_exchange.h"

namespace LoraDv {

EspNowKeyExchange::EspNowKeyExchange(std::shared_ptr<Config> config, std::shared_ptr<EspNowTransport> transport)
  : config_(config)
  , transport_(transport)
  , remainingSec_(0)
  , shouldUpdateScreen_(false)
  , borrowedLink_(false)
  , status_(Status::None)
{
  if (transport_) {
    transport_->addFrameHandler([this](uint8_t type, const byte* payload, int len) {
      onFrame(type, payload, len);
    });
  }
}

bool EspNowKeyExchange::ensureLink()
{
  if (!transport_) return false;
  if (transport_->isActive()) return true;
  if (!transport_->start()) return false;
  borrowedLink_ = true;
  return true;
}

void EspNowKeyExchange::releaseBorrowedLink()
{
  if (!borrowedLink_ || !transport_) return;
  transport_->stop();
  borrowedLink_ = false;
}

bool EspNowKeyExchange::sendKey()
{
  if (!ensureLink()) {
    status_ = Status::Na;
    shouldUpdateScreen_ = true;
    return false;
  }
  bool ok = true;
  for (int i = 0; i < CfgKeySendCount; i++) {
    ok = transport_->send(EspNowTransport::MsgTypeKey, config_->AudioPrivacyKey, sizeof(config_->AudioPrivacyKey)) && ok;
  }
  transport_->flush();
  releaseBorrowedLink();
  status_ = ok ? Status::Ok : Status::Na;
  shouldUpdateScreen_ = true;
  return ok;
}

void EspNowKeyExchange::beginReceiveWindow(unsigned long durationMs)
{
  if (!ensureLink()) {
    status_ = Status::Na;
    shouldUpdateScreen_ = true;
    return;
  }
  remainingSec_ = durationMs / CfgMsPerSec;
  countdownTimer_.cancel();
  countdownTimer_.every(CfgMsPerSec, countdownTimer, this);
  status_ = Status::None;
  shouldUpdateScreen_ = true;
}

void EspNowKeyExchange::cancelReceiveWindow()
{
  countdownTimer_.cancel();
  remainingSec_ = 0;
  releaseBorrowedLink();
}

bool EspNowKeyExchange::countdownTimer(void *param)
{
  EspNowKeyExchange* self = static_cast<EspNowKeyExchange*>(param);
  if (self->remainingSec_ > 0) self->remainingSec_--;
  self->shouldUpdateScreen_ = true;
  if (self->remainingSec_ == 0) {
    LOG_INFO("ESP-NOW key receive timed out");
    self->releaseBorrowedLink();
    return false;
  }
  return true;
}

void EspNowKeyExchange::onFrame(uint8_t type, const byte* payload, int len)
{
  if (type != EspNowTransport::MsgTypeKey || !isReceiving()) return;
  if (len != (int)sizeof(config_->AudioPrivacyKey) || !payload) return;
  LOG_INFO("ESP-NOW key received");
  cancelReceiveWindow();
  memcpy(config_->AudioPrivacyKey, payload, sizeof(config_->AudioPrivacyKey));
  status_ = Status::Ok;
  shouldUpdateScreen_ = true;
}

bool EspNowKeyExchange::loop()
{
  countdownTimer_.tick();
  bool changed = shouldUpdateScreen_;
  shouldUpdateScreen_ = false;
  return changed;
}

} // LoraDv
