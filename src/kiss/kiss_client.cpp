#include "kiss/kiss_client.h"

namespace LoraDv {

KissClient::KissClient(std::shared_ptr<Config> config, std::shared_ptr<PmService> pmService,
  std::shared_ptr<HwMonitor> hwMonitor)
  : config_(config)
  , pmService_(pmService)
  , radioServer_(nullptr)
  , hwMonitor_(hwMonitor)
  , isConnectedState_(false)
  , shouldUpdateScreen_(false)
  , curRigTxPacketSize_(0)
  , maxTxPacketSize_(CfgMaxPacketSize)
  , rigTxOverflow_(false)
  , csmaP_(CfgCsmaPersistence)
  , csmaSlotTime_(CfgCsmaSlotTimeMs)
  , csmaSlotTimePrev_(0)
  , txDelayMs_(CfgTxDelayMs)
  , txTailMs_(CfgTxTailMs)
{
}

bool KissClient::setup(std::shared_ptr<RadioServer> radioServer)
{
  radioServer_ = std::static_pointer_cast<RadioServerLora>(radioServer);
  if (!radioServer_) {
    LOG_ERROR("KISS client requires LoRa radio server");
    return false;
  }
  maxTxPacketSize_ = min(CfgMaxPacketSize, radioServer_->getMaxTxPacketSize());
  pmService_->setMinCpuFrequency();
  pmService_->setSleepCallbacks(
    [this]() { bleSerial_.stopAdvertising(); },
    [this]() { bleSerial_.startAdvertising(); });
  radioServer_->setPacketCallback([this]() { processRadioRx(); });
  telemetryTimer_.every(CfgTelemetryPeriodMs, sendTelemetryTimer, this);
  return bleSerial_.begin(config_);
}

bool KissClient::loop()
{
  bool updated = false;
  if (!processRigToSerial()) {
    unsigned long now = millis();
    if (now >= csmaSlotTimePrev_ + csmaSlotTime_ && random(0, 255) < csmaP_) {
      processSerialToRig();
      csmaSlotTimePrev_ = now;
    }
  }
  telemetryTimer_.tick();
  startRxTimer_.tick();

  bool isConnected = bleSerial_.connected();
  if (isConnected != isConnectedState_) {
    isConnectedState_ = isConnected;
    if (!isConnected) {
      LOG_INFO("BLE client disconnected");
      radioServer_->setDefaultRadioParams();
    }
    pmService_->setLightSleepEnabled(!isConnected);
    updated = true;
  }

  bool shouldUpdateScreen = shouldUpdateScreen_ || updated;
  shouldUpdateScreen_ = false;
  return shouldUpdateScreen;
}


String KissClient::getHeaderText() const
{
  return bleSerial_.connected() ? "BT" : "--";
}

String KissClient::getStatusText(bool btnPressed) const
{
  return btnPressed ? "PT" : bleSerial_.connected() ? "BT" : "--";
}

bool KissClient::startRxTimer(void *param)
{
  static_cast<KissClient*>(param)->startRx();
  return true;
}

void KissClient::startRx() 
{
  radioServer_->startReceive();
}

void KissClient::processRadioRx()
{
  byte packet[CfgMaxPacketSize];
  int packetSize = 0;
  if (!radioServer_->readPacket(packet, sizeof(packet), packetSize)) {
    LOG_ERROR("KISS radio read error");
    return;
  }
  if (packetSize <= 0 || packetSize > CfgMaxPacketSize) {
    LOG_ERROR("KISS invalid received frame size:", packetSize);
    return;
  }
  queueRigToSerial(Cmd::Data, packet, packetSize);
}

bool KissClient::onRigTxBegin()
{
  startRxTimer_.cancel();
  curRigTxPacketSize_ = 0;
  rigTxOverflow_ = false;
  radioServer_->startTransmit();
  return true;
}

void KissClient::onRigTx(byte b)
{
  if (curRigTxPacketSize_ < maxTxPacketSize_) {
    rigTxBuffer_[curRigTxPacketSize_++] = b;
  } else {
    rigTxOverflow_ = true;
  }
}

void KissClient::onRigTxEnd()
{
  if (rigTxOverflow_ || !radioServer_->writePacket(rigTxBuffer_, curRigTxPacketSize_)) {
    LOG_ERROR("KISS TX frame dropped, size:", curRigTxPacketSize_);
  } else {
    radioServer_->transmit();
  }
  curRigTxPacketSize_ = 0;
  rigTxOverflow_ = false;
  startRxTimer_.in(txTailMs_, startRxTimer, this);
}

void KissClient::onRigPacket(const byte *packet, int packetLength)
{
  sendSignalReportEvent();
}

void KissClient::onSerialTx(byte b)
{
  bleSerial_.write(b);
}

void KissClient::onSerialTxEnd()
{
  bleSerial_.flush();
}

bool KissClient::onSerialRxHasData()
{
  return bleSerial_.connected() && bleSerial_.available() > 0;
}

bool KissClient::onSerialRx(byte *b)
{
  int rxByte = bleSerial_.read();
  if (rxByte < 0) return false;
  *b = (byte)rxByte;
  return true;
}

void KissClient::onControlCommand(Cmd cmd, byte value)
{
  LOG_INFO("");
  switch (cmd) {
    case Cmd::P:
      LOG_INFO("CSMA P:", value);
      csmaP_ = value;
      break;
    case Cmd::SlotTime:
      LOG_INFO("CSMA SlotTime:", value);
      csmaSlotTime_ = (long)value * 10;
      break;
    case Cmd::TxDelay:
      LOG_INFO("TX delay:", value);
      txDelayMs_ = (long)value * 10;
      break;
    case Cmd::TxTail:
      LOG_INFO("TX tail:", value);
      txTailMs_ = (long)value * 10;
      break;
    default:
      break;
  }
}

void KissClient::onRadioControlCommand(const std::vector<byte> &command)
{
  if (command.size() != sizeof(SetHardware)) {
    LOG_ERROR("Radio control command of wrong size", command.size());
    return;
  }
  const SetHardware *hw = reinterpret_cast<const SetHardware *>(command.data());
  RadioParams params;
  params.freqRx = be32toh(hw->freqRx);
  params.freqTx = be32toh(hw->freqTx);
  params.modType = hw->modType;
  params.pwr = (int16_t)be16toh(hw->pwr);
  params.bw = be32toh(hw->bw);
  params.sf = be16toh(hw->sf);
  params.cr = be16toh(hw->cr);
  params.sync = be16toh(hw->sync);
  params.crc = hw->crc ? config_->LoraCrc_ : 0;
  params.fskBitRate = (float)be32toh(hw->fskBitRate) / 1e3;
  params.fskFreqDev = (float)be32toh(hw->fskFreqDev) / 1e3;
  params.fskRxBw = (float)be32toh(hw->fskRxBw) / 1e3;

  if ((params.freqRx < config_->LoraFreqMin_ || params.freqRx > config_->LoraFreqMax_) ||
      (params.freqTx < config_->LoraFreqMin_ || params.freqTx > config_->LoraFreqMax_) ||
      (params.modType != CFG_MOD_TYPE_LORA && params.modType != CFG_MOD_TYPE_FSK &&
       params.modType != CFG_MOD_TYPE_FSK_RS)) {
    LOG_ERROR("Invalid radio parameters");
    return;
  }

  LOG_INFO("Setting new radio parameters");
  radioServer_->setRadioParams(params);
}

void KissClient::sendSignalReportEvent()
{
  SignalReport signalReport;
  signalReport.rssi = htobe16((int16_t)radioServer_->getRssi());
  signalReport.snr = htobe16((int16_t)(radioServer_->getSnr() * 100));
  sendRigToSerial(Cmd::SignalReport, (const byte *)&signalReport, sizeof(signalReport));
}

bool KissClient::sendTelemetryTimer(void *param)
{
  static_cast<KissClient *>(param)->sendTelemetry();
  return true;
}

void KissClient::sendTelemetry()
{
  float batVoltage = hwMonitor_->getBatteryVoltage();
  Telemetry telemetry;
  telemetry.batteryVoltage = htobe16((int16_t)(100 * batVoltage));
  sendRigToSerial(Cmd::Telemetry, (const byte *)&telemetry, sizeof(telemetry));
}

void KissClient::onRebootCommand()
{
  LOG_INFO("KISS reboot requested");
  ESP.restart();
}

} // LoraDv
