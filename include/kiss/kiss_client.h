#ifndef KISS_CLIENT_H
#define KISS_CLIENT_H

#include <Arduino.h>
#include <memory>
#include <vector>
#include <arduino-timer.h>

#include "ble/ble_serial.h"
#include "kiss/kiss_processor.h"
#include "hal/hw_monitor.h"
#include "hal/pm_service.h"
#include "hal/radio_client.h"
#include "hal/radio_server_lora.h"
#include "settings/config.h"

namespace LoraDv {

class KissClient : public Kiss::Processor, public RadioClient {
public:
  KissClient(std::shared_ptr<Config> config, std::shared_ptr<PmService> pmService,
    std::shared_ptr<HwMonitor> hwMonitor);

  bool setup(std::shared_ptr<RadioServer> radioServer) override;
  bool loop() override;
  inline bool isConnected() const { return bleSerial_.connected(); }
  String getHeaderText() const override;
  String getStatusText(bool btnPressed) const override;

protected:
  void onControlCommand(Cmd cmd, byte value) override;
  void onRadioControlCommand(const std::vector<byte> &command) override;
  void onRebootCommand() override;

private:
  struct SetHardware {
    uint32_t freqRx;
    uint32_t freqTx;
    uint8_t modType;
    int16_t pwr;
    uint32_t bw;
    uint16_t sf;
    uint16_t cr;
    uint16_t sync;
    uint8_t crc;
    uint32_t fskBitRate;
    uint32_t fskFreqDev;
    uint32_t fskRxBw;
  } __attribute__((packed));

  struct SignalReport {
    int16_t rssi;
    int16_t snr;
  } __attribute__((packed));

  struct Telemetry {
    int16_t batteryVoltage;
  } __attribute__((packed));

  static constexpr int CfgMaxPacketSize = 255;
  static constexpr unsigned long CfgRxIndicatorMs = 500;
  static constexpr unsigned long CfgTelemetryPeriodMs = 60000;
  static constexpr int CfgCsmaPersistence = 255;
  static constexpr long CfgCsmaSlotTimeMs = 0;
  static constexpr long CfgTxDelayMs = 10;
  static constexpr long CfgTxTailMs = 5;

  static bool sendTelemetryTimer(void *param);
  static bool startRxTimer(void *param);

  void startRx();
  void processRadioRx();

  void sendSignalReportEvent();
  void sendTelemetry();

  bool onRigTxBegin() override;
  void onRigTx(byte b) override;
  void onRigTxEnd() override;
  void onRigPacket(const byte *packet, int packetLength) override;
  void onSerialTx(byte b) override;
  void onSerialTxEnd() override;
  bool onSerialRxHasData() override;
  bool onSerialRx(byte *b) override;

private:
  std::shared_ptr<Config> config_;
  std::shared_ptr<PmService> pmService_;
  std::shared_ptr<RadioServerLora> radioServer_;
  std::shared_ptr<HwMonitor> hwMonitor_;
  BLESerial bleSerial_;

  byte rigTxBuffer_[CfgMaxPacketSize];
  int curRigTxPacketSize_;
  int maxTxPacketSize_;
  bool rigTxOverflow_;
  Timer<1> telemetryTimer_;
  Timer<1> startRxTimer_;
  bool isConnectedState_;
  bool shouldUpdateScreen_;
  int csmaP_;
  long csmaSlotTime_;
  unsigned long csmaSlotTimePrev_;
  long txDelayMs_;
  long txTailMs_;
};

} // LoraDv

#endif // KISS_CLIENT_H
