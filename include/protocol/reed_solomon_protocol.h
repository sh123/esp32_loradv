#ifndef REED_SOLOMON_PROTOCOL_H
#define REED_SOLOMON_PROTOCOL_H

#include "protocol/packet_protocol.h"

namespace LoraDv {

class ReedSolomonProtocol : public PacketProtocol {
public:
  void encode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const override;
  bool decode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const override;
  int getOverhead() const override;
};

} // LoraDv

#endif // REED_SOLOMON_PROTOCOL_H
