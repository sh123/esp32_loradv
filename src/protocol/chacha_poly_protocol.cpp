#include "protocol/chacha_poly_protocol.h"

namespace LoraDv {

ChaChaPolyProtocol::ChaChaPolyProtocol(std::shared_ptr<const Config> config, KeySource keySource)
  : config_(config)
  , keySource_(keySource)
{
}

const byte* ChaChaPolyProtocol::getKey() const
{
  return keySource_ == KeySource::EspNow ? config_->EspNowKey_ : config_->AudioPrivacyKey;
}

void ChaChaPolyProtocol::encode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const
{
  ChaChaPoly cipher;
  cipher.setKey(getKey(), sizeof(config_->AudioPrivacyKey));
  esp_fill_random(outBuf, CfgIvSize);
  cipher.setIV(outBuf, CfgIvSize);
  int curOutBufSize = inBufSize + CfgIvSize;
  cipher.encrypt(outBuf + CfgIvSize, inBuf, inBufSize);
  cipher.computeTag(outBuf + curOutBufSize, CfgAuthTagSize);
  outBufSize = curOutBufSize + CfgAuthTagSize;
}

bool ChaChaPolyProtocol::decode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const
{
  int curOutBufSize = inBufSize - getOverhead();
  if (curOutBufSize < 0) return false;

  ChaChaPoly cipher;
  cipher.setKey(getKey(), sizeof(config_->AudioPrivacyKey));
  cipher.setIV(inBuf, CfgIvSize);
  cipher.decrypt(outBuf, inBuf + CfgIvSize, curOutBufSize);
  if (!cipher.checkTag(inBuf + CfgIvSize + curOutBufSize, CfgAuthTagSize)) return false;

  outBufSize = curOutBufSize;
  return true;
}

} // LoraDv
