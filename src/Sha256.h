#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

struct Sha256Context {
    uint32_t state[8];
    uint64_t totalBytes;
    unsigned char buffer[64];
    size_t bufferLen;

    Sha256Context() { Reset(); }

    void Reset() {
        state[0] = 0x6a09e667u; state[1] = 0xbb67ae85u;
        state[2] = 0x3c6ef372u; state[3] = 0xa54ff53au;
        state[4] = 0x510e527fu; state[5] = 0x9b05688cu;
        state[6] = 0x1f83d9abu; state[7] = 0x5be0cd19u;
        totalBytes = 0;
        bufferLen = 0;
    }

    static uint32_t Ror(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

    void ProcessBlock(const unsigned char block[64]) {
        static constexpr uint32_t k[64] = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
        };
        uint32_t w[64];
        for (unsigned i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (unsigned i = 16; i < 64; ++i) {
            uint32_t s0 = Ror(w[i - 15], 7) ^ Ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = Ror(w[i - 2], 17) ^ Ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
        for (unsigned i = 0; i < 64; ++i) {
            uint32_t S1 = Ror(e, 6) ^ Ror(e, 11) ^ Ror(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = h + S1 + ch + k[i] + w[i];
            uint32_t S0 = Ror(a, 2) ^ Ror(a, 13) ^ Ror(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = S0 + maj;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d;
        state[4] += e; state[5] += f; state[6] += g; state[7] += h;
    }

    void Update(const void* data, size_t len) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        totalBytes += len;
        if (bufferLen > 0) {
            size_t need = 64 - bufferLen;
            if (len < need) {
                memcpy(buffer + bufferLen, bytes, len);
                bufferLen += len;
                return;
            }
            memcpy(buffer + bufferLen, bytes, need);
            ProcessBlock(buffer);
            bytes += need;
            len -= need;
            bufferLen = 0;
        }
        while (len >= 64) {
            ProcessBlock(bytes);
            bytes += 64;
            len -= 64;
        }
        if (len > 0) {
            memcpy(buffer, bytes, len);
            bufferLen = len;
        }
    }

    void Final(unsigned char digest[32]) {
        uint64_t totalBits = totalBytes * 8;
        unsigned char pad = 0x80;
        Update(&pad, 1);
        unsigned char zero = 0;
        while (bufferLen != 56) Update(&zero, 1);
        unsigned char lengthBytes[8];
        for (unsigned i = 0; i < 8; ++i)
            lengthBytes[i] = static_cast<unsigned char>(totalBits >> ((7 - i) * 8));
        Update(lengthBytes, 8);
        for (unsigned i = 0; i < 8; ++i) {
            digest[i * 4]     = static_cast<unsigned char>(state[i] >> 24);
            digest[i * 4 + 1] = static_cast<unsigned char>(state[i] >> 16);
            digest[i * 4 + 2] = static_cast<unsigned char>(state[i] >> 8);
            digest[i * 4 + 3] = static_cast<unsigned char>(state[i]);
        }
    }
};

inline void Sha256Bytes(const void* data, size_t size, unsigned char out[32]) {
    Sha256Context ctx;
    ctx.Update(data, size);
    ctx.Final(out);
}

inline void Sha256Hex(const unsigned char digest[32], char out[65]) {
    static constexpr char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < 32; ++i) {
        out[i * 2]     = hex[digest[i] >> 4];
        out[i * 2 + 1] = hex[digest[i] & 0x0f];
    }
    out[64] = '\0';
}
