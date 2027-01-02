#ifndef RADIO_SERVER_H
#define RADIO_SERVER_H

#include <Arduino.h>
#include <functional>
#include <memory>

namespace LoraDv {

class RadioServer {
public:
  using PacketCallback = std::function<void()>;
  virtual ~RadioServer() = default;

  virtual bool setup() = 0;
  virtual void stop() = 0;
  virtual bool loop() = 0;

  virtual void setPacketCallback(PacketCallback callback) = 0;
  virtual bool hasData() const = 0;
  virtual bool readPacket(byte *buf, int maxLen, int &packetSize) = 0;
  virtual bool writePacket(const byte *buf, int packetSize) = 0;
  virtual void transmit() const = 0;
  virtual void startTransmit() const = 0;
  virtual void startReceive() const = 0;

  virtual int getMaxTxPacketSize() const { return 255; }
  virtual float getRssi() const { return 0; }
  virtual float getSnr() const { return 0; }
};

} // LoraDv

#endif // RADIO_SERVER_H
