#include "vision/sha256.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace ZoneGuardAI
{
namespace Vision
{
namespace
{
// The names follow the standard, FIPS 180-4.
constexpr std::array<std::uint32_t, 64> kConstants{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

std::uint32_t rotated(std::uint32_t value, unsigned bits)
{
    return (value >> bits) | (value << (32U - bits));
}
}  // namespace

std::string sha256(std::string const& data)
{
    // One bit, zeros up to a full block, then the length in bits.
    std::string padded{data};
    padded.push_back('\x80');
    while (padded.size() % 64 != 56)
    {
        padded.push_back('\0');
    }
    std::uint64_t const bits{static_cast<std::uint64_t>(data.size()) * 8U};
    for (int shift{56}; shift >= 0; shift -= 8)
    {
        padded.push_back(static_cast<char>((bits >> static_cast<unsigned>(shift)) & 0xFFU));
    }

    std::array<std::uint32_t, 8> hash{0x6a09e667,
                                      0xbb67ae85,
                                      0x3c6ef372,
                                      0xa54ff53a,
                                      0x510e527f,
                                      0x9b05688c,
                                      0x1f83d9ab,
                                      0x5be0cd19};
    for (std::size_t block{0}; block < padded.size(); block += 64)
    {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i{0}; i < 64; ++i)
        {
            if (i < 16)
            {
                for (std::size_t byte{0}; byte < 4; ++byte)
                {
                    w[i] = (w[i] << 8U) | static_cast<unsigned char>(padded[block + i * 4 + byte]);
                }
                continue;
            }
            std::uint32_t const s0{rotated(w[i - 15], 7) ^ rotated(w[i - 15], 18) ^ (w[i - 15] >> 3U)};
            std::uint32_t const s1{rotated(w[i - 2], 17) ^ rotated(w[i - 2], 19) ^ (w[i - 2] >> 10U)};
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        auto [a, b, c, d, e, f, g, h] = hash;
        for (std::size_t i{0}; i < 64; ++i)
        {
            std::uint32_t const s1{rotated(e, 6) ^ rotated(e, 11) ^ rotated(e, 25)};
            std::uint32_t const t1{h + s1 + ((e & f) ^ (~e & g)) + kConstants[i] + w[i]};
            std::uint32_t const s0{rotated(a, 2) ^ rotated(a, 13) ^ rotated(a, 22)};
            std::uint32_t const t2{s0 + ((a & b) ^ (a & c) ^ (b & c))};
            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        std::array<std::uint32_t, 8> const added{a, b, c, d, e, f, g, h};
        for (std::size_t i{0}; i < hash.size(); ++i)
        {
            hash[i] += added[i];
        }
    }

    std::string text{};
    for (std::uint32_t const part : hash)
    {
        for (int shift{28}; shift >= 0; shift -= 4)
        {
            text.push_back("0123456789abcdef"[(part >> static_cast<unsigned>(shift)) & 0xFU]);
        }
    }
    return text;
}

}  // namespace Vision
}  // namespace ZoneGuardAI
