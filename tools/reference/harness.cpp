// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (c) 2026 IT and More Systems (SimpleGo)
//
// Reference harness: runs the pinned Meshtastic firmware's own code on the PC and prints the
// results as JSON. It is built by tools/reference/make_vectors.py, which fetches the firmware,
// copies the firmware files it needs into a scratch build folder unchanged and extracts single
// functions word for word (extract.py). This file only feeds inputs in and prints outputs; it
// holds no protocol logic of its own. The output is test data for tests/ (expected values).

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "Arduino.h"
#include "CryptoEngine.h"
#include "HardwareRNG.h"
#include "aes-ccm.h"
#include "meshUtils.h"
#include <pb_decode.h>
#include <pb_encode.h>

#include "harness_inputs.h" // written by make_vectors.py

// ---- names the extracted firmware pieces expect ----
typedef uint32_t NodeNum;
typedef uint32_t PacketId;
#define NO_NEXT_HOP_PREFERENCE 0
#define NO_RELAY_NODE 0
#define HOP_MAX 7
#define HOP_RELIABLE 3
#define PRESET(name) meshtastic_Config_LoRaConfig_ModemPreset_##name
typedef uint8_t ChannelIndex;

#include "fw_extract.h" // PacketHeader, RadioBuffer, flag masks, modemPresetToParams, defaultpsk

// ---- platform stand-ins ----
meshtastic_MyNodeInfo myNodeInfo = meshtastic_MyNodeInfo_init_zero;
uint32_t millis() { return 0; }
long random() { return std::rand(); }
long random(long howbig) { return howbig ? (long)(std::rand() % howbig) : 0; }
long random(long howsmall, long howbig) { return howsmall + random(howbig - howsmall); }
bool memfll(const uint8_t *mem, uint8_t find, size_t numbytes)
{
    for (size_t i = 0; i < numbytes; i++)
        if (mem[i] != find)
            return false;
    return true;
}

// deviceonly.pb references the firmware's NodeDB stream callback; the harness never encodes a NodeDatabase.
bool meshtastic_NodeDatabase_callback(pb_istream_t *, pb_ostream_t *, const pb_field_t *)
{
    return false;
}

// HardwareRNG: the harness hands out a chosen value, so the PKI extra nonce is known.
static std::vector<uint8_t> g_rng;
bool HardwareRNG::fill(uint8_t *buffer, size_t length, bool)
{
    if (g_rng.size() < length)
        return false;
    memcpy(buffer, g_rng.data(), length);
    g_rng.erase(g_rng.begin(), g_rng.begin() + length);
    return true;
}
bool HardwareRNG::seed(uint32_t &seedOut)
{
    seedOut = 0;
    return false;
}

// RNG.cpp is not compiled (it needs Arduino storage); key generation is not exercised.
#include "RNG.h"
RNGClass CryptRNG;
RNGClass::RNGClass() {}
RNGClass::~RNGClass() {}
void RNGClass::begin(const char *) {}
void RNGClass::stir(const uint8_t *, size_t, unsigned int) {}
void RNGClass::rand(uint8_t *data, size_t len)
{
    memset(data, 0, len);
}

// ---- stand-in for the parts of RadioInterface the extracted functions use ----
struct ProfileLite {
    float spacing, padding;
};
struct RegionInfoLite {
    float freqStart, freqEnd;
    bool wideLora;
    const ProfileLite *profile;
};
static const ProfileLite kEu868Profile = {EU868_SPACING, EU868_PADDING};
static const RegionInfoLite kEu868 = {EU868_FREQ_START, EU868_FREQ_END, false, &kEu868Profile};
static const RegionInfoLite *myRegion = &kEu868;

class RadioInterface
{
  public:
    float bw = 125;
    uint8_t sf = 9;
    uint8_t cr = 5;
    uint16_t preambleLength = 16;
    static constexpr uint8_t NUM_SYM_CAD = 4;
    static constexpr uint8_t NUM_SYM_CAD_24GHZ = 8;
    static constexpr uint8_t CWmin = 3;
    static constexpr uint8_t CWmax = 8;
    uint32_t slotTimeMsec = 0;
    RadioBuffer radioBuffer;

    uint8_t getCadSymbolCount() const { return myRegion->wideLora ? NUM_SYM_CAD_24GHZ : NUM_SYM_CAD; }
    uint32_t computeTimeOnAirMsec(uint32_t pl) const;
    uint8_t getCWsize(float snr);
    uint32_t getTxDelayMsecWeightedWorst(float snr);
    uint32_t computeSlotTimeMsec();
    size_t encodeRadioBuffer(meshtastic_MeshPacket *p);
};

class Channels
{
  public:
    meshtastic_Channel channels[8];
    ChannelIndex primaryIndex = 0;
    meshtastic_Channel &getByIndex(ChannelIndex i) { return channels[i]; }
    CryptoKey getKey(ChannelIndex chIndex);
    int16_t hashFor(ChannelIndex channelNum, const char *name);
};

#include "fw_extract.inc"
#include "fw_stmts.inc"

static void decodeHeader(RadioBuffer &radioBuffer, meshtastic_MeshPacket *mp)
{
    FW_HEADER_DECODE
}

static int slotFromHash(const char *hashOf, uint32_t numFreqSlots)
{
    FW_SLOT_FROM_HASH_STMT
}

// ---- JSON output helpers ----
static std::string hex(const uint8_t *b, size_t n)
{
    static const char *d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) {
        s += d[b[i] >> 4];
        s += d[b[i] & 15];
    }
    return s;
}
static bool first_item = true;
static void item_begin(const char *kind)
{
    printf("%s\n  {\"kind\": \"%s\"", first_item ? "" : ",", kind);
    first_item = false;
}
static void kv_s(const char *k, const std::string &v) { printf(", \"%s\": \"%s\"", k, v.c_str()); }
static void kv_u(const char *k, unsigned long long v) { printf(", \"%s\": %llu", k, v); }
static void kv_f(const char *k, double v) { printf(", \"%s\": %.6f", k, v); }
static void item_end() { printf("}"); }

static CryptoKey channelKey(Channels &chs, const uint8_t *psk, size_t len, bool aead, const char *name)
{
    meshtastic_Channel &c = chs.channels[0];
    c = meshtastic_Channel_init_zero;
    c.has_settings = true;
    c.role = meshtastic_Channel_Role_PRIMARY;
    memcpy(c.settings.psk.bytes, psk, len);
    c.settings.psk.size = len;
    c.settings.use_aead = aead;
    strncpy(c.settings.name, name, sizeof(c.settings.name) - 1);
    return chs.getKey(0);
}

int main()
{
    printf("[");
    Channels chs;
    memset(&chs, 0, sizeof(chs));

    // 0. Payloads as the firmware's nanopb encoder writes them: the Python package's bytes decoded and
    //    encoded again with the same generated descriptors and nanopb the firmware links (inner User or
    //    Routing too, as the firmware builds those from structs).
    for (const auto &pc : kPayloadCases) {
        meshtastic_Data d = meshtastic_Data_init_zero;
        pb_istream_t is = pb_istream_from_buffer(pc.bytes, pc.len);
        assert(pb_decode(&is, meshtastic_Data_fields, &d));
        if (d.portnum == meshtastic_PortNum_NODEINFO_APP) {
            meshtastic_User u = meshtastic_User_init_zero;
            pb_istream_t us = pb_istream_from_buffer(d.payload.bytes, d.payload.size);
            assert(pb_decode(&us, meshtastic_User_fields, &u));
            pb_ostream_t uo = pb_ostream_from_buffer(d.payload.bytes, sizeof(d.payload.bytes));
            assert(pb_encode(&uo, meshtastic_User_fields, &u));
            d.payload.size = uo.bytes_written;
        } else if (d.portnum == meshtastic_PortNum_ROUTING_APP) {
            meshtastic_Routing r = meshtastic_Routing_init_zero;
            pb_istream_t rs = pb_istream_from_buffer(d.payload.bytes, d.payload.size);
            assert(pb_decode(&rs, meshtastic_Routing_fields, &r));
            pb_ostream_t ro = pb_ostream_from_buffer(d.payload.bytes, sizeof(d.payload.bytes));
            assert(pb_encode(&ro, meshtastic_Routing_fields, &r));
            d.payload.size = ro.bytes_written;
        }
        uint8_t out[256];
        pb_ostream_t os = pb_ostream_from_buffer(out, sizeof(out));
        assert(pb_encode(&os, meshtastic_Data_fields, &d));
        item_begin("payload_fw");
        kv_s("label", pc.label);
        kv_s("hex", hex(out, os.bytes_written));
        item_end();
    }

    // 1. Channel keys and hashes (firmware Channels::getKey / Channels::hashFor).
    for (const auto &ck : kChannelCases) {
        const bool aeads[2] = {false, true};
        for (bool aead : aeads) {
            CryptoKey k = channelKey(chs, ck.psk, ck.psk_len, aead, ck.name);
            item_begin("channel");
            kv_s("key_label", ck.key_label);
            kv_s("name", ck.name);
            kv_s("hashed_name", ck.hashed_name);
            kv_u("aead", aead);
            kv_s("psk", hex(ck.psk, ck.psk_len));
            kv_s("expanded_key", hex(k.bytes, k.length > 0 ? k.length : 0));
            kv_u("hash", (unsigned)chs.hashFor(0, ck.hashed_name));
            item_end();
        }
    }

    // 2. Channel encryption: AES-CTR (encryptPacket) and AES-CCM (encryptPacketCCM).
    for (const auto &cc : kCryptCases) {
        CryptoKey k = channelKey(chs, cc.psk, cc.psk_len, false, "");
        std::vector<uint8_t> buf(cc.plain, cc.plain + cc.plain_len);
        crypto->setKey(k);
        crypto->encryptPacket(cc.from, cc.id, buf.size(), buf.data());
        item_begin("channel_ctr");
        kv_s("case", cc.label);
        kv_s("key", hex(k.bytes, k.length));
        kv_u("from", cc.from);
        kv_u("id", cc.id);
        kv_s("plain", hex(cc.plain, cc.plain_len));
        kv_s("cipher", hex(buf.data(), buf.size()));
        item_end();

        std::vector<uint8_t> out(cc.plain_len + CryptoEngine::AEAD_TAG_SIZE);
        bool ok = crypto->encryptPacketCCM(k, cc.from, cc.to, cc.id, cc.plain_len, cc.plain, out.data());
        item_begin("channel_ccm");
        kv_s("case", cc.label);
        kv_s("key", hex(k.bytes, k.length));
        kv_u("from", cc.from);
        kv_u("to", cc.to);
        kv_u("id", cc.id);
        kv_u("ok", ok);
        kv_s("plain", hex(cc.plain, cc.plain_len));
        kv_s("cipher", hex(out.data(), out.size()));
        item_end();
    }

    // 3. PKI direct messages: public keys, shared key, encryptCurve25519 with a chosen extra nonce.
    for (const auto &pc : kPkiCases) {
        uint8_t priv[32], pub[32], peerPriv[32], peerPub[32];
        memcpy(priv, pc.sender_priv, 32);
        memcpy(peerPriv, pc.recipient_priv, 32);
        crypto->regeneratePublicKey(pub, priv);
        crypto->regeneratePublicKey(peerPub, peerPriv);
        crypto->setDHPrivateKey(priv);
        meshtastic_NodeInfoLite_public_key_t rp = {32, {0}};
        memcpy(rp.bytes, peerPub, 32);
        g_rng.assign((const uint8_t *)&pc.extra_nonce, (const uint8_t *)&pc.extra_nonce + 4);
        std::vector<uint8_t> out(pc.plain_len + MESHTASTIC_PKC_OVERHEAD);
        bool ok = crypto->encryptCurve25519(pc.to, pc.from, rp, pc.id, pc.plain_len, pc.plain, out.data());
        item_begin("pki");
        kv_s("case", pc.label);
        kv_s("sender_private_clamped", hex(priv, 32));
        kv_s("sender_public", hex(pub, 32));
        kv_s("recipient_private_clamped", hex(peerPriv, 32));
        kv_s("recipient_public", hex(peerPub, 32));
        kv_s("shared_key", hex(crypto->shared_key, 32));
        kv_s("nonce13", hex(crypto->nonce, 13));
        kv_u("from", pc.from);
        kv_u("to", pc.to);
        kv_u("id", pc.id);
        kv_u("extra_nonce", pc.extra_nonce);
        kv_u("ok", ok);
        kv_s("plain", hex(pc.plain, pc.plain_len));
        kv_s("cipher", hex(out.data(), out.size()));
        item_end();
        // and the recipient decrypts it with its own key (round trip inside the firmware code)
        crypto->setDHPrivateKey(peerPriv);
        meshtastic_NodeInfoLite_public_key_t sp = {32, {0}};
        memcpy(sp.bytes, pub, 32);
        std::vector<uint8_t> back(pc.plain_len);
        bool ok2 = crypto->decryptCurve25519(pc.from, sp, pc.id, out.size(), out.data(), back.data());
        assert(ok2 && memcmp(back.data(), pc.plain, pc.plain_len) == 0);
    }

    // 4. Over-the-air header: encodeRadioBuffer and the receive-side decode.
    RadioInterface ri;
    for (const auto &hc : kHeaderCases) {
        meshtastic_MeshPacket p = meshtastic_MeshPacket_init_zero;
        p.from = hc.from;
        p.to = hc.to;
        p.id = hc.id;
        p.channel = hc.channel;
        p.next_hop = hc.next_hop;
        p.relay_node = hc.relay_node;
        p.hop_limit = hc.hop_limit;
        p.hop_start = hc.hop_start;
        p.want_ack = hc.want_ack;
        p.via_mqtt = hc.via_mqtt;
        p.which_payload_variant = meshtastic_MeshPacket_encrypted_tag;
        p.encrypted.size = hc.payload_len;
        memcpy(p.encrypted.bytes, hc.payload, hc.payload_len);
        size_t n = ri.encodeRadioBuffer(&p);
        item_begin("header");
        kv_s("case", hc.label);
        kv_u("from", hc.from);
        kv_u("to", hc.to);
        kv_u("id", hc.id);
        kv_u("channel", hc.channel);
        kv_u("next_hop", hc.next_hop);
        kv_u("relay_node", hc.relay_node);
        kv_u("hop_limit", hc.hop_limit);
        kv_u("hop_start", hc.hop_start);
        kv_u("want_ack", hc.want_ack);
        kv_u("via_mqtt", hc.via_mqtt);
        kv_s("frame", hex((const uint8_t *)&ri.radioBuffer, n));
        meshtastic_MeshPacket d = meshtastic_MeshPacket_init_zero;
        decodeHeader(ri.radioBuffer, &d);
        kv_u("dec_hop_limit", d.hop_limit);
        kv_u("dec_hop_start", d.hop_start);
        kv_u("dec_want_ack", d.want_ack);
        kv_u("dec_via_mqtt", d.via_mqtt);
        kv_u("dec_next_hop", d.next_hop);
        kv_u("dec_relay_node", d.relay_node);
        item_end();
    }

    // 5. EU868 with LongFast: preset parameters, slot, frequency, slot time, airtime, CW sizes.
    float bw;
    uint8_t sf, cr;
    modemPresetToParams(meshtastic_Config_LoRaConfig_ModemPreset_LONG_FAST, false, bw, sf, cr);
    ri.bw = bw;
    ri.sf = sf;
    ri.cr = cr;
    ri.preambleLength = 16;
    ri.slotTimeMsec = ri.computeSlotTimeMsec();
    {
        const RegionInfoLite *newRegion = myRegion;
        FW_SLOT_WIDTH_STMT;
        FW_NUM_SLOTS_STMT;
        for (const auto &name : kSlotNames) {
            uint32_t slot = slotFromHash(name, numFreqSlots);
            uint32_t channel_num = slot - 1;
            float freq;
            FW_FREQ_STMT;
            item_begin("slot");
            kv_s("region", "EU_868");
            kv_s("preset", "LONG_FAST");
            kv_s("hashed_name", name);
            kv_u("djb2", hash(name));
            kv_u("num_slots", numFreqSlots);
            kv_u("slot", slot);
            kv_f("freq_mhz", freq);
            item_end();
        }
    }
    item_begin("preset");
    kv_s("region", "EU_868");
    kv_s("preset", "LONG_FAST");
    kv_f("bw_khz", ri.bw);
    kv_u("sf", ri.sf);
    kv_u("cr", ri.cr);
    kv_u("preamble", ri.preambleLength);
    kv_u("slot_time_ms", ri.slotTimeMsec);
    item_end();
    for (unsigned pl : kAirtimeLengths) {
        item_begin("airtime_fw_formula");
        kv_u("pl", pl);
        kv_u("ms", ri.computeTimeOnAirMsec(pl));
        item_end();
    }
    for (int snr = -25; snr <= 15; snr += 1) {
        item_begin("cw");
        printf(", \"snr\": %d", snr);
        kv_u("cw", ri.getCWsize((float)snr));
        kv_u("worst_ms", ri.getTxDelayMsecWeightedWorst((float)snr));
        item_end();
    }
    for (float snr : {-7.25f, -0.5f, 0.5f, 6.75f}) {
        item_begin("cw");
        kv_f("snr", snr);
        kv_u("cw", ri.getCWsize(snr));
        kv_u("worst_ms", ri.getTxDelayMsecWeightedWorst(snr));
        item_end();
    }
    printf("\n]\n");
    return 0;
}
