#ifndef PACKET_PROTOCOL_H
#define PACKET_PROTOCOL_H

#include <Arduino.h>

namespace LoraDv {

class PacketProtocol {
public:
  virtual ~PacketProtocol() = default;

  virtual void encode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const = 0;
  virtual bool decode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const = 0;
  virtual int getOverhead() const = 0;
};

} // LoraDv

#endif // PACKET_PROTOCOL_H
