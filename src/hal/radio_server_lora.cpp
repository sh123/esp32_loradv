#include "hal/radio_server_lora.h"
#include <utils/ReedSolomon.h>

namespace LoraDv {

volatile bool RadioServerLora::isIsrEnabled_ = true;
TaskHandle_t RadioServerLora::loraTaskHandle_;
static portMUX_TYPE radioParamsMux = portMUX_INITIALIZER_UNLOCKED;

RadioServerLora::RadioServerLora(std::shared_ptr<const Config> config, std::shared_ptr<const ProtocolChain> protocol)
  : config_(config)
  , radioModule_(nullptr)
  , protocol_(protocol)
  , isImplicitMode_(false)
  , isIsrInstalled_(false)
  , isRunning_(false)
  , shouldUpdateScreen_(false)
  , lastRssi_(0)
  , lastSnr_(0)
  , radioParams_()
  , curRadioParams_()
{
}

bool RadioServerLora::setup()
{
  return xTaskCreatePinnedToCore(&task, "RadioServer", CfgRadioServerStack, this, CfgTaskPriority, &loraTaskHandle_, CfgCoreId) == pdPASS;
}

void RadioServerLora::setupRig(const RadioParams& params)
{
  LOG_INFO("Initializing LoRa");
  LOG_INFO("Frequency:", params.freqRx, "Hz");
  LOG_INFO("Bandwidth:", params.bw, "Hz");
  LOG_INFO("Spreading:", params.sf);
  LOG_INFO("Coding rate:", params.cr);
  LOG_INFO("Power:", params.pwr, "dBm");
  LOG_INFO("Sync:", "0x" + String(params.sync, HEX));
  LOG_INFO("CRC:", params.crc);
  LOG_INFO("Speed:", Utils::loraGetSpeed(params.sf, params.cr, params.bw), "bps");
  LOG_INFO("Min level:", Utils::loraGetSnrLimit(params.sf, params.bw));
  radioModule_ = std::make_shared<MODULE_NAME>(new Module(config_->LoraPinSs_, config_->LoraPinA_, config_->LoraPinRst_, config_->LoraPinB_));
  ConfigLoRa_t cfg;
  cfg.frequency = params.freqRx;
  cfg.bandwidth = params.bw;
  cfg.spreadingFactor = params.sf;
  cfg.codingRate = params.cr;
  cfg.syncWord = params.sync;
  cfg.power = params.pwr;
  cfg.preambleLength = config_->LoraPreambleLen_;
  int state = radioModule_->begin(cfg);
  if (state != RADIOLIB_ERR_NONE) {
    LOG_ERROR("Radio start error:", state);
  }
  radioModule_->setCRC(params.crc);
#ifdef USE_SX126X
    #pragma message("Using SX126X")
    LOG_INFO("Using SX126X module");
    radioModule_->setRfSwitchPins(config_->LoraPinSwitchRx_, config_->LoraPinSwitchTx_);
    if (isIsrInstalled_) radioModule_->clearDio1Action();
    radioModule_->setDio1Action(onRigIsrRxPacket);
    isIsrInstalled_ = true;
#else
    #pragma message("Using SX127X")
    LOG_INFO("Using SX127X module");
    if (isIsrInstalled_) radioModule_->clearDio0Action();
    radioModule_->setDio0Action(onRigIsrRxPacket, RISING);
    isIsrInstalled_ = true;
#endif
  radioModule_->explicitHeader();
  LOG_INFO("LoRa initialized");
}

void RadioServerLora::setupRigFsk(const RadioParams& params)
{
  LOG_INFO("Initializing FSK");
  LOG_INFO("Frequency:", params.freqRx, "Hz");
  LOG_INFO("Bit rate:", params.fskBitRate, "kbps");
  LOG_INFO("Deviation:", params.fskFreqDev, "kHz");
  LOG_INFO("Bandwidth:", params.fskRxBw, "kHz");
  LOG_INFO("Power:", params.pwr, "dBm");
  LOG_INFO("Shaping:", config_->FskShaping);
  radioModule_ = std::make_shared<MODULE_NAME>(new Module(config_->LoraPinSs_, config_->LoraPinA_, config_->LoraPinRst_, config_->LoraPinB_));
  ConfigFSK_t cfg;
  cfg.frequency = params.freqRx;
  cfg.bitRate = (uint32_t)(params.fskBitRate * 1000.0f);
  cfg.frequencyDeviation = (uint32_t)(params.fskFreqDev * 1000.0f);
  cfg.receiverBandwidth = (uint32_t)(params.fskRxBw * 1000.0f);
  cfg.power = params.pwr;
  int state = radioModule_->beginFSK(cfg);
  if (state != RADIOLIB_ERR_NONE) {
    LOG_ERROR("Radio start error:", state);
  }
  radioModule_->setDataShaping(config_->FskShaping);
#ifdef USE_SX126X
    LOG_INFO("Using SX126X module");
    radioModule_->setRfSwitchPins(config_->LoraPinSwitchRx_, config_->LoraPinSwitchTx_);
    if (isIsrInstalled_) radioModule_->clearDio1Action();
    radioModule_->setDio1Action(onRigIsrRxPacket);
    isIsrInstalled_ = true;
#else
    LOG_INFO("Using SX127X module");
    if (isIsrInstalled_) radioModule_->clearDio0Action();
    radioModule_->setDio0Action(onRigIsrRxPacket, RISING);
    isIsrInstalled_ = true;
#endif
  LOG_INFO("FSK initialized");
}

void RadioServerLora::setFreq(long loraFreq) const 
{
  radioModule_->setFrequency((uint32_t)loraFreq);
}

void RadioServerLora::setDefaultRadioParams()
{
  setRadioParams(radioParams_);
}

void RadioServerLora::setRadioParams(const RadioParams& params)
{
  portENTER_CRITICAL(&radioParamsMux);
  curRadioParams_ = params;
  portEXIT_CRITICAL(&radioParamsMux);
  xTaskNotify(loraTaskHandle_, CfgRadioSetupBit, eSetBits);
}

void RadioServerLora::rigTaskSetupRadio()
{
  RadioParams params;
  portENTER_CRITICAL(&radioParamsMux);
  params = curRadioParams_;
  portEXIT_CRITICAL(&radioParamsMux);

  LOG_INFO("Reconfiguring radio");
  isIsrEnabled_ = false;
  if (radioModule_) {
#ifdef USE_SX126X
    radioModule_->clearDio1Action();
#else
    radioModule_->clearDio0Action();
#endif
    radioModule_->sleep();
  }
  if (params.modType == CFG_MOD_TYPE_FSK || params.modType == CFG_MOD_TYPE_FSK_RS) {
    setupRigFsk(params);
  } else {
    setupRig(params);
  }
  rigTaskStartReceive();
}

bool RadioServerLora::hasData() const 
{
  return !radioRxQueue_.isEmpty();
}

bool RadioServerLora::readPacket(byte *buf, int maxLen, int &packetSize)
{
  if (radioRxQueue_.isEmpty()) return false;
  RadioPacket frame = radioRxQueue_.pop();
  packetSize = frame.len;
  if (packetSize <= 0 || packetSize > maxLen || packetSize > (int)sizeof(frame.data)) {
    LOG_ERROR("Invalid queued packet size:", packetSize);
    return false;
  }
  memcpy(buf, frame.data, packetSize);
  return true;
}

int RadioServerLora::getMaxTxPacketSize() const
{
  if (config_->ModType == CFG_MOD_TYPE_FSK_RS)
    return RADIOLIB_RS_BLOCK - protocol_->getMaxOverhead();
  return 255;
}

bool RadioServerLora::writePacket(const byte *buf, int packetSize)
{
  if (packetSize <= 0 || packetSize > getMaxTxPacketSize()) {
    LOG_ERROR("Invalid TX packet size:", packetSize);
    return false;
  }
  RadioPacket frame;
  frame.len = (uint8_t)packetSize;
  memcpy(frame.data, buf, packetSize);
  if (!radioTxQueue_.push(frame)) {
    LOG_ERROR("Radio TX queue overflow, dropping packet:", packetSize);
    return false;
  }
  return true;
}

IRAM_ATTR void RadioServerLora::onRigIsrRxPacket() 
{
  if (!isIsrEnabled_) return;
  BaseType_t xHigherPriorityTaskWoken;
  xTaskNotifyFromISR(loraTaskHandle_, CfgRadioRxBit, eSetBits, &xHigherPriorityTaskWoken);
}

void RadioServerLora::task(void *param)
{
  reinterpret_cast<RadioServerLora*>(param)->rigTask();
}

void RadioServerLora::startTransmit() const
{
  xTaskNotify(loraTaskHandle_, CfgRadioTxStartBit, eSetBits);
}

void RadioServerLora::startReceive() const
{
  xTaskNotify(loraTaskHandle_, CfgRadioRxStartBit, eSetBits);
}

void RadioServerLora::transmit() const
{
  xTaskNotify(loraTaskHandle_, CfgRadioTxBit, eSetBits);
}

void RadioServerLora::rigTask() 
{
  LOG_INFO("Radio task started");
  isRunning_ = true;

  RadioParams params;
  params.freqRx = config_->LoraFreqRx;
  params.freqTx = config_->LoraFreqTx;
  params.modType = config_->ModType;
  params.bw = config_->LoraBw;
  params.sf = config_->LoraSf;
  params.cr = config_->LoraCodingRate;
  params.pwr = config_->LoraPower;
  params.sync = config_->LoraSync_;
  params.crc = config_->LoraCrc_;
  params.fskBitRate = config_->FskBitRate;
  params.fskFreqDev = config_->FskFreqDev;
  params.fskRxBw = config_->FskRxBw;
  portENTER_CRITICAL(&radioParamsMux);
  curRadioParams_ = params;
  radioParams_ = params;
  portEXIT_CRITICAL(&radioParamsMux);
  if (params.modType == CFG_MOD_TYPE_FSK || params.modType == CFG_MOD_TYPE_FSK_RS) {
    setupRigFsk(params);
  } else {
    setupRig(params);
  }

  int32_t seed = radioModule_->random(0x7FFFFFFF);
  LOG_INFO("Random seed:", String(seed, HEX));
  randomSeed(seed);

  rigTaskStartReceive();

  byte *packetBuf = new byte[CfgRadioPacketBufLen];
  byte *tmpBuf = new byte[CfgRadioPacketBufLen + protocol_->getMaxOverhead()];

  while (isRunning_) {
    uint32_t cmdBits = 0;
    xTaskNotifyWaitIndexed(0, 0x00, ULONG_MAX, &cmdBits, portMAX_DELAY);

    LOG_DEBUG("Radio task bits", cmdBits);
    if (cmdBits & CfgRadioSetupBit) {
      rigTaskSetupRadio();
    }
    if (cmdBits & CfgRadioTxStartBit) {
      rigTaskStartTransmit();
    }
    if (cmdBits & CfgRadioRxBit) {
      rigTaskReceive(packetBuf, tmpBuf);
    } else if (cmdBits & CfgRadioTxBit) {
      rigTaskTransmit(packetBuf, tmpBuf);
    }
    if (cmdBits & CfgRadioRxStartBit) {
      rigTaskStartReceive();
    }
  } 

  delete tmpBuf;
  delete packetBuf;
  LOG_INFO("Radio task stopped");
  vTaskDelete(NULL);
}

bool RadioServerLora::loop() 
{
  bool shouldUpdateScreen = shouldUpdateScreen_;
  shouldUpdateScreen_ = false;
  return shouldUpdateScreen;
}

void RadioServerLora::rigTaskStartReceive() 
{
  LOG_INFO("Start receive");
  if (isHalfDuplex()) setFreq(config_->LoraFreqRx);
  int loraRadioState = radioModule_->startReceive();
  if (loraRadioState != RADIOLIB_ERR_NONE) {
    LOG_ERROR("Start receive error:", loraRadioState);
  }
  vTaskDelay(1);
  isIsrEnabled_ = true;
}

void RadioServerLora::rigTaskStartTransmit() 
{
  LOG_INFO("Start transmit");
  isIsrEnabled_ = false;
  if (isHalfDuplex()) setFreq(config_->LoraFreqTx);
}

void RadioServerLora::rigTaskReceive(byte *packetBuf, byte *tmpBuf) 
{
  int packetSize = radioModule_->getPacketLength();
  bool isValidPacket = packetSize > 0 && packetSize <= CfgRadioPacketBufLen && packetSize <= 255;
  bool useProtocol = protocol_->getMaxOverhead() > 0;

  if (useProtocol)
    isValidPacket &= packetSize > protocol_->getMaxOverhead();

  if (isValidPacket) {
    // receive packet
    int state = radioModule_->readData(packetBuf, packetSize);
    bool isValidPacket = true;
    if (state == RADIOLIB_ERR_NONE) {
      byte *receiveBuf = packetBuf;
      if (useProtocol) {
        isValidPacket = protocol_->decode(packetBuf, packetSize, tmpBuf, packetSize);
        receiveBuf = tmpBuf;
      }
      // send packet to the RX queue
      if (isValidPacket) {
        LOG_DEBUG("Received packet, size", packetSize);
        RadioPacket frame;
        frame.len = (uint8_t)packetSize;
        memcpy(frame.data, receiveBuf, packetSize);
        if (!radioRxQueue_.push(frame)) {
          LOG_ERROR("Radio RX queue overflow, dropping packet:", packetSize);
        } else {
          if (packetCallback_) packetCallback_();
        }
      } else {
        LOG_ERROR("Invalid packet was received");
      }
    } else {
      LOG_ERROR("Read data error:", state);
    }
    lastRssi_ = radioModule_->getRSSI();
    lastSnr_ = (config_->ModType == CFG_MOD_TYPE_LORA) ? radioModule_->getSNR() : 0;
  } else {
    LOG_ERROR("Wrong incoming packet size:", packetSize);
  }
  // start receive next
  int state = radioModule_->startReceive();
  if (state != RADIOLIB_ERR_NONE) {
    LOG_ERROR("Start receive error:", state);
  }
}

void RadioServerLora::rigTaskTransmit(byte *packetBuf, byte *tmpBuf) 
{
  while (!radioTxQueue_.isEmpty()) {
    RadioPacket frame = radioTxQueue_.pop();
    int txBytesCnt = frame.len;
    if (txBytesCnt <= 0 || txBytesCnt > CfgRadioPacketBufLen) {
      LOG_ERROR("Invalid queued packet size, not transmitting:", txBytesCnt);
      continue;
    }
    memcpy(packetBuf, frame.data, txBytesCnt);
    byte *sendBuf = packetBuf;
    if (protocol_->getMaxOverhead() > 0) {
      protocol_->encode(packetBuf, txBytesCnt, tmpBuf, txBytesCnt);
      sendBuf = tmpBuf;
    }
    int loraRadioState = radioModule_->transmit(sendBuf, txBytesCnt);
    if (loraRadioState != RADIOLIB_ERR_NONE) {
      LOG_ERROR("Radio transmit failed:", loraRadioState, txBytesCnt);
    } else {
      LOG_DEBUG("Transmitted packet, size:", txBytesCnt);
    }
    yield();
  }
}

} // LoraDv