// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (c) 2026 IT and More Systems (SimpleGo)
//
// Reference harness, airtime part: asks RadioLib (the commit the pinned firmware uses) for the time
// on air of LongFast frames on an SX1262, as the firmware's computePacketTime() does
// (calculateTimeOnAir in microseconds, then divided by 1000). No radio is touched: the HAL below
// is empty and only the arithmetic is called. Output: JSON lines on stdout.

#include <RadioLib.h>
#include <cstdio>

#include "harness_inputs.h"

class NullHal : public RadioLibHal
{
  public:
    NullHal() : RadioLibHal(0, 1, 0, 1, 1, 0) {}
    void pinMode(uint32_t, uint32_t) override {}
    void digitalWrite(uint32_t, uint32_t) override {}
    uint32_t digitalRead(uint32_t) override { return 0; }
    void attachInterrupt(uint32_t, void (*)(void), uint32_t) override {}
    void detachInterrupt(uint32_t) override {}
    void delay(RadioLibTime_t) override {}
    void delayMicroseconds(RadioLibTime_t) override {}
    RadioLibTime_t millis() override { return 0; }
    RadioLibTime_t micros() override { return 0; }
    long pulseIn(uint32_t, uint32_t, RadioLibTime_t) override { return 0; }
    void spiBegin() override {}
    void spiBeginTransaction() override {}
    void spiTransfer(uint8_t *, size_t, uint8_t *) override {}
    void spiEndTransaction() override {}
    void spiEnd() override {}
};

int main()
{
    NullHal hal;
    Module mod(&hal, 1, 2, 3, 4);
    SX1262 radio(&mod);
    // The firmware's getDataRate()/getPacketConfig() for LongFast in EU868 (bw 250, sf 11, cr 5, preamble 16).
    const float bw = 250.0f;
    const uint8_t sf = 11, cr = 5;
    const uint16_t preambleLength = 16;
    DataRate_t dr = {};
    dr.lora.spreadingFactor = sf;
    dr.lora.bandwidth = bw;
    dr.lora.codingRate = cr;
    PacketConfig_t pc = {};
    pc.lora.preambleLength = preambleLength;
    pc.lora.implicitHeader = false;
    pc.lora.crcEnabled = true;
    pc.lora.ldrOptimize = (1 << sf) / bw >= 16;
    printf("[");
    bool first = true;
    for (unsigned pl : kAirtimeLengths) {
        RadioLibTime_t us = radio.calculateTimeOnAir(RADIOLIB_MODEM_LORA, dr, pc, pl);
        printf("%s\n  {\"kind\": \"airtime_radiolib_sx126x\", \"pl\": %u, \"us\": %lu, \"ms\": %lu}", first ? "" : ",", pl,
               (unsigned long)us, (unsigned long)(us / 1000));
        first = false;
    }
    printf("\n]\n");
    return 0;
}
