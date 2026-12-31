#ifndef CHACHA_POLY_PROTOCOL_H
#define CHACHA_POLY_PROTOCOL_H

#include <Arduino.h>
#include <ChaChaPoly.h>
#include <esp_random.h>
#include <memory>

#include "protocol/packet_protocol.h"
#include "settings/config.h"

namespace LoraDv {

class ChaChaPolyProtocol : public PacketProtocol {
public:
  static constexpr size_t CfgIvSize = 12;
  static constexpr size_t CfgAuthTagSize = 16;

  enum class KeySource { AudioPrivacy, EspNow };

  ChaChaPolyProtocol(std::shared_ptr<const Config> config, KeySource keySource);

  void encode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const override;
  bool decode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const override;
  int getOverhead() const override { return CfgIvSize + CfgAuthTagSize; }

private:
  const byte* getKey() const;

  std::shared_ptr<const Config> config_;
  KeySource keySource_;
};

} // LoraDv

#endif // CHACHA_POLY_PROTOCOL_H
