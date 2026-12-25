#ifndef BLE_SERIAL_H
#define BLE_SERIAL_H

#include <Arduino.h>
#include <Stream.h>
#include <memory>

#include <NimBLEDevice.h>
#include <NimBLEServer.h>
#include <NimBLEUtils.h>

#define CIRCULAR_BUFFER_INT_SAFE
#include <CircularBuffer.hpp>

#define DEBUGLOG_DEFAULT_LOG_LEVEL_INFO
#include <DebugLog.h>

#include "settings/config.h"

namespace LoraDv {

class BLESerial : public Stream {
  friend class BLESerialServerCallbacks;
  friend class BLESerialCharacteristicCallbacks;
  friend class BLESerialTxCharacteristicCallbacks;

public:
  static constexpr const char* CfgServiceUuid = "00000001-ba2a-46c9-ae49-01b0961f68bb";
  static constexpr const char* CfgCharacteristicUuidTx = "00000003-ba2a-46c9-ae49-01b0961f68bb";
  static constexpr const char* CfgCharacteristicUuidRx = "00000002-ba2a-46c9-ae49-01b0961f68bb";

  static constexpr int CfgQueueSize = 256;
  static constexpr int CfgHdrMtuSize = 3;
  static constexpr int CfgMinMtuSize = 23;
  static constexpr int CfgMaxMtuSize = 247;

public:
  BLESerial();
  ~BLESerial();

  bool begin(std::shared_ptr<const Config> config);
  void stopAdvertising();
  void startAdvertising();
  int available() override;
  int peek() override;
  bool connected() const;
  int read() override;
  size_t write(uint8_t c) override;
  size_t write(const uint8_t *buffer, size_t size) override;
  void flush() override;
  void end();

private:
  size_t getMaxPayloadSize() const;
  void transmit();

private:
  std::shared_ptr<const Config> config_;

  volatile bool isConnected_;
  volatile bool isSubscribed_;
  volatile bool isTxReady_;

  NimBLEServer *pServer_;
  NimBLEService *pService_;
  NimBLECharacteristic *pTxCharacteristic_;

  CircularBuffer<uint8_t, CfgQueueSize> transmitQueue_;
  CircularBuffer<uint8_t, CfgQueueSize> receiveQueue_;
};

} // LoraDv

#endif // BLE_SERIAL_H
