#include "kiss/kiss_processor.h"

namespace LoraDv {
namespace Kiss {

Processor::Processor()
  : state_(State::GetStart)
  , dataType_(DataType::None)
{
}

void Processor::sendRigToSerial(Cmd cmd, const byte *packet, int packetLength)
{
  onSerialTx((byte)Marker::Fend);
  onSerialTx((byte)cmd);

  for (int i = 0; i < packetLength; i++) {
    byte rxByte = packet[i];
    if (rxByte == Marker::Fend) {
      onSerialTx((byte)Marker::Fesc);
      onSerialTx((byte)Marker::Tfend);
    } else if (rxByte == Marker::Fesc) {
      onSerialTx((byte)Marker::Fesc);
      onSerialTx((byte)Marker::Tfesc);
    } else {
      onSerialTx(rxByte);
    }
  }

  onSerialTx((byte)Marker::Fend);
  onSerialTxEnd();
}

void Processor::queueSerialToRig(Cmd cmd, const byte *packet, int packetLength) 
{
  if (packetLength < 0) {
    LOG_ERROR("Serial to rig invalid packet length:", packetLength);
    return;
  }
  size_t needed = 3; // FEND + cmd + FEND
  for (int i = 0; i < packetLength; i++) {
    if (packet[i] == Marker::Fend || packet[i] == Marker::Fesc) needed += 2;
    else needed += 1;
  }
  if (serialToRigQueue_.available() < needed) {
    LOG_ERROR("Serial to rig queue overflow, dropping frame:", packetLength);
    return;
  }

  bool result = 1;
  result &= serialToRigQueue_.unshift(Marker::Fend);
  result &= serialToRigQueue_.unshift(cmd);
  
  for (int i = 0; i < packetLength; i++) {
    byte rxByte = packet[i];
  
    if (rxByte == Marker::Fend) {
      result &= serialToRigQueue_.unshift(Marker::Fesc);
      result &= serialToRigQueue_.unshift(Marker::Tfend);
    }
    else if (rxByte == Marker::Fesc) {
      result &= serialToRigQueue_.unshift(Marker::Fesc);
      result &= serialToRigQueue_.unshift(Marker::Tfesc);
    }
    else {
      result &= serialToRigQueue_.unshift(rxByte);
    }
  }
  
  result &= serialToRigQueue_.unshift(Marker::Fend);

  if (!result) {
    LOG_ERROR("Serial to rig queue overflow, frame may be corrupted:", packetLength);
  }
}

void Processor::queueRigToSerial(Cmd cmd, const byte *packet, int packetLength)
{
  if (packetLength < 0 || packetLength > 255) {
    LOG_ERROR("Rig to serial invalid packet length:", packetLength);
    return;
  }
  SerialFrame frame;
  frame.len = (uint8_t)packetLength;
  if (packetLength > 0) memcpy(frame.data, packet, packetLength);
  if (!rigToSerialQueue_.push(frame)) {
    LOG_ERROR("Rig to serial queue is full, dropping packet:", packetLength);
  }
}

bool Processor::processRigToSerial()
{
  bool isProcessed = false;

  while (!rigToSerialQueue_.isEmpty()) {
    SerialFrame frame = rigToSerialQueue_.pop();
    int rxPacketSize = frame.len;
    if (rxPacketSize <= 0 || rxPacketSize > 255) {
      LOG_ERROR("Rig to serial invalid packet size:", rxPacketSize);
      continue;
    }
    std::vector<byte> buf(frame.data, frame.data + rxPacketSize);
    sendRigToSerial(Cmd::Data, buf.data(), rxPacketSize);
    onRigPacket(buf.data(), rxPacketSize);
    isProcessed = true;
    yield();
  }
  return isProcessed;
}

bool Processor::processSerialToRig()
{
  bool allProcessed = false;

  while (onSerialRxHasData() || !serialToRigQueue_.isEmpty()) {
    byte rxByte;
    if (onSerialRxHasData()) {
      if (onSerialRx(&rxByte)) {
        if (!serialToRigQueue_.unshift(rxByte)) {
          LOG_WARN("Serial to rig buffer is full!");
        }
      }
    }
    if (!serialToRigQueue_.isEmpty()) {
      rxByte = serialToRigQueue_.pop();
      if (receiveByte(rxByte)) {
        allProcessed = true;
      } else {
        serialToRigQueue_.pushFront(rxByte);
      }
    }
    yield();
  }
  return allProcessed;
}

bool Processor::processCommand(byte rxByte)
{
  switch (rxByte) {
    case Cmd::Data:
      if (!onRigTxBegin()) {
        return false;
      }
      state_ = State::GetData;
      dataType_ = DataType::Raw;
      break;
    case Cmd::SetHardware:
      state_ = State::GetData;
      dataType_ = DataType::Control;
      cmdBuffer_.clear();
      break;
    case Cmd::RebootRequested:
      state_ = State::GetData;
      dataType_ = DataType::Reboot;
      cmdBuffer_.clear();
      break;
    case Cmd::P:
      state_ = State::GetP;
      break;
    case Cmd::SlotTime:
      state_ = State::GetSlotTime;
      break;
    case Cmd::TxDelay:
      state_ = State::GetTxDelay;
      break;
    case Cmd::TxTail:
      state_ = State::GetTxTail;
      break;
    case Marker::Fend:
      break;
    default:
      state_ = State::GetEnd;
      return true;
  }
  return true;
}

void Processor::processData(byte rxByte)
{
  switch (rxByte) {
    case Marker::Fesc:
      state_ = State::Escape;
      break;
    case Marker::Fend:
      if (dataType_ == DataType::Raw) {
        onRigTxEnd();
      } else if (dataType_ == DataType::Control) {
        onRadioControlCommand(cmdBuffer_);
      } else if (dataType_ == DataType::Reboot) {
        onRebootCommand();
      }
      state_ = State::GetStart;
      break;
    default:
      if (dataType_ == DataType::Raw) {
        onRigTx(rxByte);
      } else if (dataType_ == DataType::Control) {
        if (cmdBuffer_.size() >= CfgMaxControlCommandSize) {
          LOG_ERROR("KISS control command too large, dropping");
          cmdBuffer_.clear();
          state_ = State::GetEnd;
          break;
        }
        cmdBuffer_.push_back(rxByte);
      }
      break;
  }
}

bool Processor::receiveByteKiss(byte rxByte)
{
  switch (state_) {
    case State::GetStart:
      if (rxByte == Marker::Fend) {
        state_ = State::GetCmd;
      }
      break;
    case State::GetEnd:
      if (rxByte == Marker::Fend) {
        state_ = State::GetStart;
      }
      break;
    case State::GetCmd:
      if (!processCommand(rxByte)) {
        return false;
      }
      break;
    case State::GetP:
      onControlCommand(Cmd::P, rxByte);
      state_ = State::GetEnd;
      break;
    case State::GetSlotTime:
      onControlCommand(Cmd::SlotTime, rxByte);
      state_ = State::GetEnd;
      break;
    case State::GetTxDelay:
      onControlCommand(Cmd::TxDelay, rxByte);
      state_ = State::GetEnd;
      break;
    case State::GetTxTail:
      onControlCommand(Cmd::TxTail, rxByte);
      state_ = State::GetEnd;
      break;
    case State::GetData:
      processData(rxByte);
      break;
    case State::Escape:
      if (rxByte == Marker::Tfend) {
        if (dataType_ == DataType::Raw) {
          onRigTx((byte)Marker::Fend);
        } else if (dataType_ == DataType::Control) {
          if (cmdBuffer_.size() >= CfgMaxControlCommandSize) {
            LOG_ERROR("KISS control command too large, dropping");
            cmdBuffer_.clear();
            state_ = State::GetEnd;
            break;
          }
          cmdBuffer_.push_back((byte)Marker::Fend);
        }
        state_ = State::GetData;
      } else if (rxByte == Marker::Tfesc) {
        if (dataType_ == DataType::Raw) {
          onRigTx((byte)Marker::Fesc);
        } else if (dataType_ == DataType::Control) {
          if (cmdBuffer_.size() >= CfgMaxControlCommandSize) {
            LOG_ERROR("KISS control command too large, dropping");
            cmdBuffer_.clear();
            state_ = State::GetEnd;
            break;
          }
          cmdBuffer_.push_back((byte)Marker::Fesc);
        }
        state_ = State::GetData;
      } else if (rxByte != Marker::Fend) {
        state_ = State::GetEnd;
      }
      break;
    default:
      state_ = State::GetStart;
      break;
  }
  return true;
}

bool Processor::receiveByte(byte rxByte)
{
  return receiveByteKiss(rxByte);
}

} // Kiss
} // LoraDv
