#include "protocol/reed_solomon_protocol.h"

#include <utils/ReedSolomon.h>

#define DEBUGLOG_DEFAULT_LOG_LEVEL_INFO
#include <DebugLog.h>

namespace LoraDv {

int ReedSolomonProtocol::getOverhead() const
{
  return RADIOLIB_RS_NROOTS;
}

void ReedSolomonProtocol::encode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const
{
  outBufSize = 0;

  if (inBuf == nullptr || outBuf == nullptr ||
      inBufSize <= 0 || inBufSize > RADIOLIB_RS_NDATA) {
    LOG_ERROR("Reed-Solomon encode invalid data size:", inBufSize);
    return;
  }

  const int pad = RADIOLIB_RS_NDATA - inBufSize;
  byte parity[RADIOLIB_RS_NROOTS];

  // The implementation reads RADIOLIB_RS_NDATA - pad bytes from inBuf,
  // then writes the parity symbols to parity.
  rlb_encode_rs_8(inBuf, parity, pad);

  // Output layout: [data][parity]
  memmove(outBuf, inBuf, inBufSize);
  memcpy(outBuf + inBufSize, parity, RADIOLIB_RS_NROOTS);

  outBufSize = inBufSize + RADIOLIB_RS_NROOTS;
}

bool ReedSolomonProtocol::decode(const byte* inBuf, int inBufSize, byte* outBuf, int& outBufSize) const
{
  outBufSize = 0;

  if (inBuf == nullptr || outBuf == nullptr ||
      inBufSize <= RADIOLIB_RS_NROOTS ||
      inBufSize > RADIOLIB_RS_BLOCK) {
    LOG_ERROR("Reed-Solomon decode invalid packet size:", inBufSize);
    return false;
  }

  // The packet is compact: [data][parity].
  // pad is the omitted leading data length in the full RS block.
  const int pad = RADIOLIB_RS_BLOCK - inBufSize;

  // Decoder modifies the codeword in place, so copy it to output storage.
  memmove(outBuf, inBuf, inBufSize);

  const int corrected = rlb_decode_rs_8(outBuf, nullptr, 0, pad);
  if (corrected < 0) {
    LOG_ERROR("Reed-Solomon decode failed, corrected:", corrected);
    return false;
  }

  if (corrected > 0) {
    LOG_DEBUG("Reed-Solomon corrected symbols:", corrected);
  }

  // The decoded data occupies the beginning of the compact buffer.
  outBufSize = inBufSize - RADIOLIB_RS_NROOTS;
  return true;
}

} // LoraDv
