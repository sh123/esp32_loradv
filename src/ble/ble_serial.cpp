#include "ble/ble_serial.h"
#include <esp_mac.h>

namespace LoraDv {

class BLESerialServerCallbacks : public NimBLEServerCallbacks {
  friend class BLESerial;
  BLESerial* bleSerial_ = nullptr;

  void onConnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo) override {
    NimBLEDevice::stopAdvertising();
    bleSerial_->isConnected_ = true;
    LOG_INFO("BLE client connected, stopped advertising");
  }

  void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
    NimBLEDevice::startAdvertising();
    bleSerial_->isConnected_ = false;
    bleSerial_->isSubscribed_ = false;
    bleSerial_->transmitQueue_.clear();
    bleSerial_->receiveQueue_.clear();
    LOG_INFO("BLE client disconnected, started advertising");
  }

  uint32_t onPassKeyDisplay() override {
    LOG_INFO("Passkey requested");
    return bleSerial_->config_->BtPassKey_;
  }

  void onAuthenticationComplete(NimBLEConnInfo& connInfo) override {
    if (!connInfo.isEncrypted()) {
      NimBLEDevice::getServer()->disconnect(connInfo.getConnHandle());
      LOG_ERROR("Encrypt connection failed - disconnecting client");
      return;
    }
    LOG_INFO("Secured connection");
  }
};

class BLESerialCharacteristicCallbacks : public NimBLECharacteristicCallbacks {
  friend class BLESerial;
  BLESerial* bleSerial_ = nullptr;

  void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
    if (!bleSerial_ || !pCharacteristic) return;
    NimBLEAttValue attValue = pCharacteristic->getValue();
    if (bleSerial_->receiveQueue_.available() < attValue.size()) {
      LOG_ERROR("RX queue overflow");
      return;
    }
    for (size_t i = 0; i < attValue.size(); i++)
      bleSerial_->receiveQueue_.unshift(attValue.data()[i]);
  }
};

class BLESerialTxCharacteristicCallbacks : public NimBLECharacteristicCallbacks {
  friend class BLESerial;
  BLESerial* bleSerial_ = nullptr;

  void onSubscribe(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo, uint16_t subValue) override {
    if (bleSerial_) {
      bleSerial_->isSubscribed_ = (subValue & 0x0001) != 0;
    }
  }
  void onStatus(NimBLECharacteristic* pCharacteristic, int code) override {
    if (bleSerial_) {
      bleSerial_->isTxReady_ = (code == 0);
    }
  }
};

BLESerial::BLESerial()
  : isConnected_(false)
  , isSubscribed_(false)
  , isTxReady_(true)
  , pServer_(nullptr)
  , pService_(nullptr)
  , pTxCharacteristic_(nullptr)
{
}

BLESerial::~BLESerial()
{
}

bool BLESerial::begin(std::shared_ptr<const Config> config)
{
  config_ = config;

  String bleName = String(config_->BtName_);
#if CFG_BT_NAME_MAC_SUFFIX
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_BT);
  char suffix[5];
  snprintf(suffix, sizeof(suffix), "%02X%02X", mac[4], mac[5]);
  bleName += "_";
  bleName += suffix;
#endif
  LOG_INFO("Setting up BLE", bleName.c_str());

  NimBLEDevice::init(bleName.c_str());
  NimBLEDevice::setPower(config_->BtBlePwr_);

  bool hasPinCode = config_->BtPassKey_ != 0;

  if (hasPinCode) {
    LOG_INFO("Enabling passkey auth");
    NimBLEDevice::setSecurityAuth(true, true, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  }
  pServer_ = NimBLEDevice::createServer();
  if (pServer_ == nullptr) {
    LOG_ERROR("Failed to create server");
    return false;
  }

  BLESerialServerCallbacks* bleSerialServerCallbacks = new BLESerialServerCallbacks();
  bleSerialServerCallbacks->bleSerial_ = this;
  pServer_->setCallbacks(bleSerialServerCallbacks);

  pService_ = pServer_->createService(CfgServiceUuid);
  if (pService_ == nullptr) {
    LOG_ERROR("Failed to create service");
    return false;
  }

  uint32_t txProperties = NIMBLE_PROPERTY::NOTIFY;
  pTxCharacteristic_ = pService_->createCharacteristic(CfgCharacteristicUuidTx, txProperties);
  if (pTxCharacteristic_ == nullptr) {
    LOG_ERROR("Failed to create TX characteristic");
    return false;
  }

  BLESerialTxCharacteristicCallbacks* bleSerialTxCharacteristicCallbacks = new BLESerialTxCharacteristicCallbacks();
  bleSerialTxCharacteristicCallbacks->bleSerial_ = this;
  pTxCharacteristic_->setCallbacks(bleSerialTxCharacteristicCallbacks);

  uint32_t rxProperties = NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR;
  if (hasPinCode)
    rxProperties |= NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN;
  NimBLECharacteristic * pRxCharacteristic = pService_->createCharacteristic(CfgCharacteristicUuidRx, rxProperties);
  if (pRxCharacteristic == nullptr) {
    LOG_ERROR("Failed to create RX characteristic");
    return false;
  }

  BLESerialCharacteristicCallbacks* bleSerialCharacteristicCallbacks = new BLESerialCharacteristicCallbacks();
  bleSerialCharacteristicCallbacks->bleSerial_ = this;
  pRxCharacteristic->setCallbacks(bleSerialCharacteristicCallbacks);

  pService_->start();
  LOG_INFO("BLE started service");

  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  if (advertising) {
    advertising->setName(bleName.c_str());
    advertising->addServiceUUID(pService_->getUUID());
    advertising->enableScanResponse(false);
    advertising->start();
  }
  LOG_INFO("BLE started advertising and waiting for client connection...");
  return true;
}

void BLESerial::stopAdvertising()
{
  NimBLEDevice::stopAdvertising();
}

void BLESerial::startAdvertising()
{
  if (pServer_) NimBLEDevice::startAdvertising();
}

int BLESerial::available()
{
  return receiveQueue_.size();
}

int BLESerial::peek()
{
  if (receiveQueue_.size() > 0)
    return receiveQueue_.last();
  return -1;
}

bool BLESerial::connected() const
{
  return (pServer_ && pServer_->getConnectedCount() > 0) || isConnected_;
}

int BLESerial::read()
{
  if (receiveQueue_.size() > 0)
    return receiveQueue_.pop();
  return -1;
}

size_t BLESerial::write(uint8_t c)
{
  if (!isConnected_ || !isSubscribed_) return 0;
  if (transmitQueue_.isFull()) {
    LOG_ERROR("TX queue overflow");
    return 0;
  }
  transmitQueue_.unshift(c);
  if (transmitQueue_.size() >= getMaxPayloadSize())
    transmit();
  return 1;
}

size_t BLESerial::write(const uint8_t *buffer, size_t size)
{
  if (!isConnected_ || !isSubscribed_) return 0;
  if (transmitQueue_.isFull()) {
    LOG_ERROR("TX queue overflow");
    return 0;
  }
  size_t cntWritten = 0;
  for (size_t i = 0; i < size; i++)
    cntWritten += write(buffer[i]);
  return cntWritten;
}

size_t BLESerial::getMaxPayloadSize() const
{
  uint16_t mtu = NimBLEDevice::getMTU();
  return (mtu >= CfgMinMtuSize && mtu <= CfgMaxMtuSize)
    ? (size_t)(mtu - CfgHdrMtuSize)
    : CfgMinMtuSize - CfgHdrMtuSize;
}

void BLESerial::transmit()
{
  if (!pTxCharacteristic_) {
    LOG_ERROR("No TX characteristic to transmit");
    return;
  }
  size_t maxPayloadSize = getMaxPayloadSize();
  uint8_t buffer[CfgMaxMtuSize];

  while (transmitQueue_.size() > 0) {
    size_t queueLen = transmitQueue_.size();
    size_t txLen = queueLen > maxPayloadSize ? maxPayloadSize : queueLen;
    for (size_t i = 0; i < txLen; i++)
      buffer[i] = transmitQueue_.pop();
    pTxCharacteristic_->setValue(buffer, txLen);
    pTxCharacteristic_->notify();
    vTaskDelay(1);
  }
}

void BLESerial::flush()
{
  transmit();
}

void BLESerial::end()
{
  LOG_INFO("Deinitializing BLE");
  NimBLEDevice::stopAdvertising();
  pServer_ = nullptr;
  pTxCharacteristic_ = nullptr;
  pService_ = nullptr;
  NimBLEDevice::deinit(true);
}

} // LoraDv
