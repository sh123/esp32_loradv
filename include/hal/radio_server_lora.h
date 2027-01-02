#ifndef RADIO_SERVER_LORA_H
#define RADIO_SERVER_LORA_H

#include <Arduino.h>
#include <functional>
#include <memory>
#include <RadioLib.h>

#include "utils/safe_circular_buffer.h"

#define DEBUGLOG_DEFAULT_LOG_LEVEL_INFO
#include <DebugLog.h>

#include "hal/radio_server.h"
#include "settings/config.h"
#include "protocol/protocol_chain.h"
#include "utils/utils.h"

namespace LoraDv {

struct RadioParams {
  long freqRx;
  long freqTx;
  int modType;
  long bw;
  int sf;
  int cr;
  int pwr;
  int sync;
  int crc;
  float fskBitRate;
  float fskFreqDev;
  float fskRxBw;
};

class RadioServerLora : public RadioServer {
public:
  RadioServerLora(std::shared_ptr<const Config> config, std::shared_ptr<const ProtocolChain> protocol);

  bool setup() override;
  inline void stop() override { isRunning_ = false; }
  bool loop() override;

  inline void setPacketCallback(PacketCallback callback) override { packetCallback_ = callback; }
  void setFreq(long freq) const;

  void setDefaultRadioParams();
  void setRadioParams(const RadioParams& params);

  inline bool isHalfDuplex() const { return config_->LoraFreqTx != config_->LoraFreqRx; }
  int getMaxTxPacketSize() const override;
  inline float getRssi() const override { return lastRssi_; }
  inline float getSnr() const override { return lastSnr_; }

  bool hasData() const override;
  bool readPacket(byte *buf, int maxLen, int &packetSize) override;
  bool writePacket(const byte *buf, int packetSize) override;

  void transmit() const override;
  void startTransmit() const override;
  void startReceive() const override;

private:
  static constexpr int CfgCoreId = 1;
  static constexpr int CfgTaskPriority = 1;
  static constexpr int CfgRadioQueueDepth = 4;
  static constexpr int CfgRadioPacketBufLen = 256;
  static constexpr uint32_t CfgRadioRxBit = 0x01;
  static constexpr uint32_t CfgRadioTxBit = 0x02;
  static constexpr uint32_t CfgRadioRxStartBit = 0x04;
  static constexpr uint32_t CfgRadioSetupBit = 0x08;
  static constexpr uint32_t CfgRadioTxStartBit = 0x10;
  static constexpr int CfgRadioServerStack = 4096;

private:
  void setupRig(const RadioParams& params);
  void setupRigFsk(const RadioParams& params);
  static IRAM_ATTR void onRigIsrRxPacket();
  static void task(void *param);
  void rigTask();
  void rigTaskSetupRadio();
  void rigTaskReceive(byte *packetBuf, byte *tmpBuf);
  void rigTaskTransmit(byte *packetBuf, byte *tmpBuf);
  void rigTaskStartReceive();
  void rigTaskStartTransmit();

private:
  std::shared_ptr<const Config> config_;
  std::shared_ptr<MODULE_NAME> radioModule_;
  PacketCallback packetCallback_;
  std::shared_ptr<const ProtocolChain> protocol_;
  static TaskHandle_t loraTaskHandle_;
  using RadioPacket = PacketFrame<CfgRadioPacketBufLen>;
  SafeCircularBuffer<RadioPacket, CfgRadioQueueDepth> radioRxQueue_;
  SafeCircularBuffer<RadioPacket, CfgRadioQueueDepth> radioTxQueue_;
  bool isImplicitMode_;
  bool isIsrInstalled_;
  static volatile bool isIsrEnabled_;
  volatile bool isRunning_;
  volatile bool shouldUpdateScreen_;
  float lastRssi_;
  float lastSnr_;
  RadioParams curRadioParams_;
  RadioParams radioParams_;
};

} // LoraDv

#endif // RADIO_SERVER_LORA_H
