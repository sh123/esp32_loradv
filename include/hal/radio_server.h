#ifndef RADIO_SERVER_H
#define RADIO_SERVER_H
#include <Arduino.h>
#include <functional>
#include <memory>
#include <RadioLib.h>
#define CIRCULAR_BUFFER_INT_SAFE
#include <CircularBuffer.hpp>
#include <ChaChaPoly.h>
#include <esp_random.h>

#define DEBUGLOG_DEFAULT_LOG_LEVEL_INFO
#include <DebugLog.h>

#include "settings/config.h"
#include "utils/utils.h"
#include "settings/settings_menu.h"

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

class RadioServer {

public:
  explicit RadioServer(std::shared_ptr<const Config> config);

  using PacketCallback = std::function<void()>;

  bool setup();
  inline void stop() { isRunning_ = false; }
  bool loop();

  inline void setPacketCallback(PacketCallback callback) { packetCallback_ = callback; }
  void setFreq(long freq) const;

  void setDefaultRadioParams();
  void setRadioParams(const RadioParams& params);

  inline bool isHalfDuplex() const { return config_->LoraFreqTx != config_->LoraFreqRx; }
  inline float getRssi() const { return lastRssi_; }
  inline float getSnr() const { return lastSnr_; }

  bool hasData() const;
  bool readPacketSize(byte &packetSize);
  bool readNextByte(byte &b);

  void transmit() const;
  void startTransmit() const;
  void startReceive() const;
  
  bool writePacketSize(byte packetSize);
  bool writeNextByte(byte b);
  inline bool hasTxQueueSpace(int bytes) const {
    return radioTxQueue_.data.available() >= bytes && !radioTxQueue_.index.isFull();
  }

private:
  static constexpr int CfgCoreId = 1;                   // core id where task will run
  static constexpr int CfgTaskPriority = 2;             // task priority

  static constexpr int CfgRadioQueueLen = 512;          // circular buffer length
  static constexpr int CfgRadioPacketBufLen = 256;      // packet buffer length

  static constexpr uint32_t CfgRadioRxBit = 0x01;       // task bit for rx
  static constexpr uint32_t CfgRadioTxBit = 0x02;       // task bit for tx
  static constexpr uint32_t CfgRadioRxStartBit = 0x04;  // task bit for start rx
  static constexpr uint32_t CfgRadioSetupBit = 0x08;    // task bit for radio reconfiguration
  static constexpr uint32_t CfgRadioTxStartBit = 0x10;  // task bit for start tx

  static constexpr int CfgRadioServerStack = 4096;        // task stack size
  static constexpr size_t CfgIvSize = 12;               // IV/nonce, initialization vector size
  static constexpr size_t CfgAuthTagSize = 16;          // auth tag size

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

  void encryptPacket(byte *inBuf, byte *outBuf, int inBufSize, int& outBufSize);
  bool decryptPacket(byte *inBuf, byte *outBuf, int inBufSize, int& outBufSize);
private:
  std::shared_ptr<const Config> config_;

  std::shared_ptr<MODULE_NAME> radioModule_;
  PacketCallback packetCallback_;

  std::shared_ptr<ChaChaPoly> cipher_;

  static TaskHandle_t loraTaskHandle_;

  struct RadioQueue {
    CircularBuffer<uint8_t, CfgRadioQueueLen> data;
    CircularBuffer<uint8_t, CfgRadioQueueLen> index;
  };

  RadioQueue radioRxQueue_;
  RadioQueue radioTxQueue_;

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

}

#endif // RADIO_SERVER_H