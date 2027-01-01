#ifndef SAFE_CIRCULAR_BUFFER_H
#define SAFE_CIRCULAR_BUFFER_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

namespace LoraDv {

template <size_t MaxData>
struct PacketFrame {
  uint8_t len;
  uint8_t data[MaxData];
};

template <typename T, size_t S>
class SafeCircularBuffer {
public:
  static constexpr size_t capacity = S;
  using index_t = size_t;

  SafeCircularBuffer()
    : handle_(xQueueCreateStatic(S, sizeof(T), storage_, &queue_)) {
    configASSERT(handle_ != nullptr);
  }

  ~SafeCircularBuffer() {
    if (handle_ != nullptr) {
      vQueueDelete(handle_);
    }
  }

  SafeCircularBuffer(const SafeCircularBuffer&) = delete;
  SafeCircularBuffer(SafeCircularBuffer&&) = delete;
  SafeCircularBuffer& operator=(const SafeCircularBuffer&) = delete;
  SafeCircularBuffer& operator=(SafeCircularBuffer&&) = delete;

  inline bool push(T value) {
    return handle_ != nullptr && xQueueSendToBack(handle_, &value, 0) == pdTRUE;
  }

  inline bool unshift(T value) {
    return handle_ != nullptr && xQueueSendToBack(handle_, &value, 0) == pdTRUE;
  }

  inline bool pushFront(T value) {
    return handle_ != nullptr && xQueueSendToFront(handle_, &value, 0) == pdTRUE;
  }

  inline T shift() {
    return receive();
  }

  inline T pop() {
    return receive();
  }

  inline T last() const {
    T value{};
    if (handle_ != nullptr) {
      xQueuePeek(handle_, &value, 0);
    }
    return value;
  }

  inline size_t size() const {
    return handle_ != nullptr ? uxQueueMessagesWaiting(handle_) : 0;
  }

  inline size_t available() const {
    return handle_ != nullptr ? uxQueueSpacesAvailable(handle_) : S;
  }

  inline bool isEmpty() const {
    return size() == 0;
  }

  inline bool isFull() const {
    return size() >= S;
  }

  inline void clear() {
    if (handle_ != nullptr) {
      xQueueReset(handle_);
    }
  }

private:
  inline T receive() {
    T value{};
    if (handle_ != nullptr) {
      xQueueReceive(handle_, &value, 0);
    }
    return value;
  }

  alignas(T) uint8_t storage_[S * sizeof(T)];
  StaticQueue_t queue_;
  QueueHandle_t handle_;
};

} // LoraDv

#endif // SAFE_CIRCULAR_BUFFER_H
