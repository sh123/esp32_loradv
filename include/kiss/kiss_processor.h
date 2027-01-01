#ifndef KISS_PROCESSOR_H
#define KISS_PROCESSOR_H

#include <Arduino.h>
#include <memory>
#include <vector>

#define DEBUGLOG_DEFAULT_LOG_LEVEL_INFO
#include <DebugLog.h>

#include "utils/safe_circular_buffer.h"

namespace LoraDv {
namespace Kiss {

class Processor {
protected:
  enum Marker {
    Fend = 0xc0,
    Fesc = 0xdb,
    Tfend = 0xdc,
    Tfesc = 0xdd
  };

  enum State {
    GetStart = 0,
    GetEnd,
    GetCmd,
    GetData,
    GetP,
    GetSlotTime,
    GetTxDelay,
    GetTxTail,
    Escape
  };

  enum Cmd {
    Data = 0x00,
    TxDelay = 0x01,
    P = 0x02,
    SlotTime = 0x03,
    TxTail = 0x04,
    SetHardware = 0x06,
    SignalReport = 0x07,
    RebootRequested = 0x08,
    Telemetry = 0x09,
    NoCmd = 0x80
  };

  enum DataType {
    Raw = 0,
    Control,
    Reboot,
    None = 0x80
  };

  static constexpr int CfgSerialToRigQueueSize = 4096;
  static constexpr int CfgRigToSerialQueueDepth = 16;
  static constexpr size_t CfgMaxControlCommandSize = 64;

public:
  Processor();
  virtual ~Processor() = default;

  void queueRigToSerial(Cmd cmd, const byte *packet, int packetLength);
  void queueSerialToRig(Cmd cmd, const byte *packet, int packetLength);
  void sendRigToSerial(Cmd cmd, const byte *packet, int packetLength);

  bool processRigToSerial();
  bool processSerialToRig();

protected:
  virtual bool onRigTxBegin() = 0;
  virtual void onRigTx(byte b) = 0;
  virtual void onRigTxEnd() = 0;
  virtual void onRigPacket(const byte *packet, int packetLength) = 0;
  virtual void onSerialTx(byte b) = 0;
  virtual void onSerialTxEnd() = 0;
  virtual bool onSerialRxHasData() = 0;
  virtual bool onSerialRx(byte *b) = 0;
  virtual void onControlCommand(Cmd cmd, byte value) {}
  virtual void onRadioControlCommand(const std::vector<byte> &command) {}
  virtual void onRebootCommand() {}

private:
  bool receiveByte(byte rxByte);
  bool receiveByteKiss(byte rxByte);
  bool processCommand(byte rxByte);
  void processData(byte rxByte);

private:
  State state_;
  DataType dataType_;
  std::vector<byte> cmdBuffer_;

  using SerialFrame = PacketFrame<255>;

  SafeCircularBuffer<uint8_t, CfgSerialToRigQueueSize> serialToRigQueue_;
  SafeCircularBuffer<SerialFrame, CfgRigToSerialQueueDepth> rigToSerialQueue_;
};

} // Kiss
} // LoraDv

#endif // KISS_PROCESSOR_H
