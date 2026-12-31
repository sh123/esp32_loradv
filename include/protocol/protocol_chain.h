#ifndef PROTOCOL_CHAIN_H
#define PROTOCOL_CHAIN_H

#include <Arduino.h>
#include <memory>
#include <vector>

#include "protocol/packet_protocol.h"

namespace LoraDv {

class ProtocolChain {
public:
  explicit ProtocolChain(std::vector<std::shared_ptr<const PacketProtocol>> protocols)
    : protocols_(std::move(protocols)) {}

  int getMaxOverhead() const {
    int overhead = 0;
    for (const auto& protocol : protocols_) overhead += protocol->getOverhead();
    return overhead;
  }

  void encode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const {
    if (protocols_.size() == 1) {
      protocols_.front()->encode(inBuf, inBufSize, outBuf, outBufSize);
      return;
    }
    int bufSize = inBufSize + getMaxOverhead();
    std::vector<byte> bufA(bufSize);
    std::vector<byte> bufB(bufSize);
    const byte* src = inBuf;
    int size = inBufSize;
    byte* dst = bufA.data();
    for (const auto& protocol : protocols_) {
      int newSize = 0;
      protocol->encode(src, size, dst, newSize);
      src = dst;
      size = newSize;
      dst = (dst == bufA.data()) ? bufB.data() : bufA.data();
    }
    if (src != outBuf) memcpy(outBuf, src, size);
    outBufSize = size;
  }

  bool decode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const {
    if (protocols_.size() == 1) return protocols_.front()->decode(inBuf, inBufSize, outBuf, outBufSize);
    std::vector<byte> bufA(inBufSize);
    std::vector<byte> bufB(inBufSize);
    const byte* src = inBuf;
    int size = inBufSize;
    byte* dst = bufA.data();
    for (auto it = protocols_.rbegin(); it != protocols_.rend(); ++it) {
      int newSize = 0;
      if (!(*it)->decode(src, size, dst, newSize)) return false;
      src = dst;
      size = newSize;
      dst = (dst == bufA.data()) ? bufB.data() : bufA.data();
    }
    if (src != outBuf) memcpy(outBuf, src, size);
    outBufSize = size;
    return true;
  }

private:
  std::vector<std::shared_ptr<const PacketProtocol>> protocols_;
};

} // LoraDv

#endif // PROTOCOL_CHAIN_H
