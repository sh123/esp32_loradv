#ifndef RADIO_CLIENT_H
#define RADIO_CLIENT_H

#include <Arduino.h>
#include <memory>

namespace LoraDv {

class RadioServer;

class RadioClient {
public:
  virtual ~RadioClient() = default;

  virtual bool setup(std::shared_ptr<RadioServer> radioServer) = 0;
  virtual bool loop() = 0;

  virtual void setPtt(bool pressed) {}
  virtual void changeEncoder(int delta) {}
  virtual bool isPlaying() const { return false; }
  virtual String getHeaderText() const = 0;
  virtual String getStatusText(bool btnPressed) const = 0;
};

} // LoraDv

#endif // RADIO_CLIENT_H
