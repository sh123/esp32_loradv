#include "hal/radio_server.h"

namespace LoraDv {

volatile bool RadioServer::isIsrEnabled_ = true;
TaskHandle_t RadioServer::loraTaskHandle_;
static portMUX_TYPE radioParamsMux = portMUX_INITIALIZER_UNLOCKED;

RadioServer::RadioServer(std::shared_ptr<const Config> config)
  : config_(config)
  , radioModule_(nullptr)
  , cipher_(new ChaChaPoly())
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

bool RadioServer::setup()
{
  cipher_->setKey(config_->AudioPrivacyKey_, sizeof(config_->AudioPrivacyKey_));
  return xTaskCreatePinnedToCore(&task, "RadioServer", CfgRadioServerStack, this, CfgTaskPriority, &loraTaskHandle_, CfgCoreId) == pdPASS;
}

void RadioServer::setupRig(const RadioParams& params)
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
  int state = radioModule_->begin((float)params.freqRx / 1e6, (float)params.bw / 1e3, params.sf, params.cr, params.sync, params.pwr);
  if (state != RADIOLIB_ERR_NONE) {
    LOG_ERROR("Radio start error:", state);
  }
  radioModule_->setCRC(params.crc);
  radioModule_->setPreambleLength(config_->LoraPreambleLen_);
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

void RadioServer::setupRigFsk(const RadioParams& params)
{
  LOG_INFO("Initializing FSK");
  LOG_INFO("Frequency:", params.freqRx, "Hz");
  LOG_INFO("Bit rate:", params.fskBitRate, "kbps");
  LOG_INFO("Deviation:", params.fskFreqDev, "kHz");
  LOG_INFO("Bandwidth:", params.fskRxBw, "kHz");
  LOG_INFO("Power:", params.pwr, "dBm");
  LOG_INFO("Shaping:", config_->FskShaping);
  radioModule_ = make_shared<MODULE_NAME>(new Module(config_->LoraPinSs_, config_->LoraPinA_, config_->LoraPinRst_, config_->LoraPinB_));
  int state = radioModule_->beginFSK((float)params.freqRx / 1e6, params.fskBitRate, params.fskFreqDev, params.fskRxBw, params.pwr);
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

void RadioServer::setFreq(long loraFreq) const 
{
  radioModule_->setFrequency((float)loraFreq / (float)1e6);
}

void RadioServer::setDefaultRadioParams()
{
  setRadioParams(radioParams_);
}

void RadioServer::setRadioParams(const RadioParams& params)
{
  portENTER_CRITICAL(&radioParamsMux);
  curRadioParams_ = params;
  portEXIT_CRITICAL(&radioParamsMux);
  xTaskNotify(loraTaskHandle_, CfgRadioSetupBit, eSetBits);
}

void RadioServer::rigTaskSetupRadio()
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
  if (params.modType == CFG_MOD_TYPE_FSK) {
    setupRigFsk(params);
  } else {
    setupRig(params);
  }
  rigTaskStartReceive();
}

bool RadioServer::hasData() const 
{
  return radioRxQueue_.index.size() > 0;
}

bool RadioServer::readPacketSize(byte &packetSize)
{
  if (!hasData()) return false;
  packetSize = radioRxQueue_.index.shift();
  return true;
}

bool RadioServer::readNextByte(byte &b)
{
  if (radioRxQueue_.data.size() == 0) return false;
  b = radioRxQueue_.data.shift();
  return true;
}

bool RadioServer::writePacketSize(byte packetSize)
{
  return radioTxQueue_.index.push(packetSize);
}

bool RadioServer::writeNextByte(byte b) 
{
  return radioTxQueue_.data.push(b);
}

IRAM_ATTR void RadioServer::onRigIsrRxPacket() 
{
  if (!isIsrEnabled_) return;
  BaseType_t xHigherPriorityTaskWoken;
  xTaskNotifyFromISR(loraTaskHandle_, CfgRadioRxBit, eSetBits, &xHigherPriorityTaskWoken);
}

void RadioServer::task(void *param)
{
  reinterpret_cast<RadioServer*>(param)->rigTask();
}

void RadioServer::startTransmit() const
{
  xTaskNotify(loraTaskHandle_, CfgRadioTxStartBit, eSetBits);
}

void RadioServer::startReceive() const
{
  xTaskNotify(loraTaskHandle_, CfgRadioRxStartBit, eSetBits);
}

void RadioServer::transmit() const
{
  xTaskNotify(loraTaskHandle_, CfgRadioTxBit, eSetBits);
}

void RadioServer::rigTask() 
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
  if (params.modType == CFG_MOD_TYPE_FSK) {
    setupRigFsk(params);
  } else {
    setupRig(params);
  }

  int32_t seed = radioModule_->random(0x7FFFFFFF);
  LOG_INFO("Random seed:", String(seed, HEX));
  randomSeed(seed);

  rigTaskStartReceive();

  byte *packetBuf = new byte[CfgRadioPacketBufLen];
  byte *tmpBuf = new byte[CfgRadioPacketBufLen + CfgIvSize + CfgAuthTagSize];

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

bool RadioServer::loop() 
{
  bool shouldUpdateScreen = shouldUpdateScreen_;
  shouldUpdateScreen_ = false;
  return shouldUpdateScreen;
}

void RadioServer::rigTaskStartReceive() 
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

void RadioServer::rigTaskStartTransmit() 
{
  LOG_INFO("Start transmit");
  isIsrEnabled_ = false;
  if (isHalfDuplex()) setFreq(config_->LoraFreqTx);
}

void RadioServer::rigTaskReceive(byte *packetBuf, byte *tmpBuf) 
{
  int packetSize = radioModule_->getPacketLength();
  bool isValidPacket = packetSize <= CfgRadioPacketBufLen;
  bool usePrivacy = config_->AudioEnPriv && config_->HtMode == CFG_MODE_HT;

  // should be larger than iv and tag length if privacy enabled
  if (usePrivacy)
    isValidPacket &= packetSize > CfgIvSize + CfgAuthTagSize;

  if (isValidPacket) {
    // receive packet
    int state = radioModule_->readData(packetBuf, packetSize);
    bool isValidPacket = true;
    if (state == RADIOLIB_ERR_NONE) {
      byte *receiveBuf = packetBuf;
      // if privacy enabled
      if (usePrivacy) {
        isValidPacket = decryptPacket(packetBuf, tmpBuf, packetSize, packetSize);
        receiveBuf = tmpBuf;
      }
      // send packet to the RX queue
      if (isValidPacket) {
        LOG_DEBUG("Received packet, size", packetSize);
        for (int i = 0; i < packetSize; i++) {
          radioRxQueue_.data.push(receiveBuf[i]);
        }
        radioRxQueue_.index.push(packetSize);
        if (packetCallback_) packetCallback_();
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

void RadioServer::rigTaskTransmit(byte *packetBuf, byte *tmpBuf) 
{
  // while there are no more packets
  while (radioTxQueue_.index.size() > 0) {
    // fetch packet size
    int txBytesCnt = radioTxQueue_.index.shift();
    // ignore wrong too large packets
    if (txBytesCnt > CfgRadioPacketBufLen) {
      LOG_ERROR("Packet size is too large, not transmitting");
      for (int i = 0; i < txBytesCnt; i++) {
        radioTxQueue_.data.shift();
      }
      vTaskDelay(1);
      continue;
    }
    // read packet from the queue
    for (int i = 0; i < txBytesCnt; i++) {
        packetBuf[i] = radioTxQueue_.data.shift();
    }
    byte *sendBuf = packetBuf;
    // if privacy enabled
    if (config_->AudioEnPriv && config_->HtMode == CFG_MODE_HT) {
      encryptPacket(packetBuf, tmpBuf, txBytesCnt, txBytesCnt);
      sendBuf = tmpBuf;
    }
    // transmit
    int loraRadioState = radioModule_->transmit(sendBuf, txBytesCnt);
    if (loraRadioState != RADIOLIB_ERR_NONE) {
      LOG_ERROR("Radio transmit failed:", loraRadioState, txBytesCnt);
    } else {
      LOG_DEBUG("Transmitted packet, size:", txBytesCnt);
    }
    vTaskDelay(1);
  }
}

void RadioServer::encryptPacket(byte *inBuf, byte *outBuf, int inBufSize, int& outBufSize) 
{
  int curOutBufSize = inBufSize;
  // generate iv and include it into payload head
  esp_fill_random(outBuf, CfgIvSize);
  cipher_->setIV(outBuf, CfgIvSize);
  // encrypt
  cipher_->encrypt(outBuf + CfgIvSize, inBuf, inBufSize);
  curOutBufSize += CfgIvSize;
  // generate auth tag and include it into payload tail
  cipher_->computeTag(outBuf + curOutBufSize, CfgAuthTagSize);
  curOutBufSize += CfgAuthTagSize;
  outBufSize = curOutBufSize;
}

bool RadioServer::decryptPacket(byte *inBuf, byte *outBuf, int inBufSize, int& outBufSize) 
{
  int curOutBufSize = inBufSize - (CfgIvSize + CfgAuthTagSize);
  // set iv from the packet and decrypt
  cipher_->setIV(inBuf, CfgIvSize);
  cipher_->decrypt(outBuf, inBuf + CfgIvSize, curOutBufSize);
  outBufSize = curOutBufSize;
  // check tag validity from the received packet
  return cipher_->checkTag(inBuf + CfgIvSize + curOutBufSize, CfgAuthTagSize);
}

} // LoraDv