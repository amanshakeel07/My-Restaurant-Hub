#pragma once
#include <string>
#include <vector>
#include <array>
#include <cstdint>
#include <cstddef>
#include <random>

// Salted password hashing: PBKDF2-HMAC-SHA256, written from scratch like the rest of the project.
// A stored credential looks like  pbkdf2$<iterations>$<salt in hex>$<hash in hex>
// and never contains '|' or line breaks, so it is safe in the accounts file.
//
// NOTE: this is a teaching-quality implementation of standard algorithms. For a real deployment
// prefer a vetted library (libsodium / OpenSSL) and a memory-hard function such as Argon2id.
namespace PasswordHasher {

    typedef std::array<std::uint8_t, 32> Digest;
    constexpr int DEFAULT_ITERATIONS = 20000;
    constexpr std::size_t SALT_BYTES = 16;

    namespace detail {
        inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

        struct Sha256 {
            std::uint32_t state[8];
            std::uint8_t buffer[64];
            std::size_t bufferLen;
            std::uint64_t totalBytes;

            Sha256() { reset(); }

            void reset() {
                static const std::uint32_t init[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
                for (int i = 0; i < 8; i++) state[i] = init[i];
                bufferLen = 0;
                totalBytes = 0;
            }

            void block(const std::uint8_t* p) {
                static const std::uint32_t k[64] = {
                    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
                    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
                    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
                    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
                    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
                    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
                    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
                    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
                std::uint32_t w[64];
                for (int i = 0; i < 16; i++) {
                    w[i] = (std::uint32_t(p[i * 4]) << 24) | (std::uint32_t(p[i * 4 + 1]) << 16) |
                        (std::uint32_t(p[i * 4 + 2]) << 8) | std::uint32_t(p[i * 4 + 3]);
                }
                for (int i = 16; i < 64; i++) {
                    std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
                    std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
                    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
                }
                std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
                std::uint32_t e = state[4], f = state[5], g = state[6], hh = state[7];
                for (int i = 0; i < 64; i++) {
                    std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
                    std::uint32_t ch = (e & f) ^ (~e & g);
                    std::uint32_t t1 = hh + S1 + ch + k[i] + w[i];
                    std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
                    std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
                    std::uint32_t t2 = S0 + maj;
                    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
                }
                state[0] += a; state[1] += b; state[2] += c; state[3] += d;
                state[4] += e; state[5] += f; state[6] += g; state[7] += hh;
            }

            void update(const std::uint8_t* data, std::size_t len) {
                totalBytes += len;
                while (len > 0) {
                    std::size_t take = 64 - bufferLen;
                    if (take > len) take = len;
                    for (std::size_t i = 0; i < take; i++) buffer[bufferLen + i] = data[i];
                    bufferLen += take;
                    data += take;
                    len -= take;
                    if (bufferLen == 64) { block(buffer); bufferLen = 0; }
                }
            }

            Digest finish() {
                std::uint64_t bits = totalBytes * 8;
                std::uint8_t pad = 0x80;
                update(&pad, 1);
                std::uint8_t zero = 0;
                while (bufferLen != 56) update(&zero, 1);
                std::uint8_t lenBytes[8];
                for (int i = 0; i < 8; i++) lenBytes[i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
                update(lenBytes, 8);
                Digest out;
                for (int i = 0; i < 8; i++) {
                    out[i * 4] = static_cast<std::uint8_t>(state[i] >> 24);
                    out[i * 4 + 1] = static_cast<std::uint8_t>(state[i] >> 16);
                    out[i * 4 + 2] = static_cast<std::uint8_t>(state[i] >> 8);
                    out[i * 4 + 3] = static_cast<std::uint8_t>(state[i]);
                }
                return out;
            }
        };

        inline const char* hexDigits() { return "0123456789abcdef"; }
    }

    inline Digest sha256(const std::string& text) {
        detail::Sha256 h;
        h.update(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
        return h.finish();
    }

    inline std::string toHex(const std::uint8_t* data, std::size_t len) {
        std::string out;
        out.reserve(len * 2);
        for (std::size_t i = 0; i < len; i++) {
            out += detail::hexDigits()[data[i] >> 4];
            out += detail::hexDigits()[data[i] & 15];
        }
        return out;
    }

    inline std::string toHex(const Digest& d) { return toHex(d.data(), d.size()); }

    inline bool fromHex(const std::string& hex, std::vector<std::uint8_t>& out) {
        out.clear();
        if (hex.size() % 2 != 0) return false;
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
            };
        for (std::size_t i = 0; i < hex.size(); i += 2) {
            int hi = nibble(hex[i]), lo = nibble(hex[i + 1]);
            if (hi < 0 || lo < 0) return false;
            out.push_back(static_cast<std::uint8_t>(hi * 16 + lo));
        }
        return true;
    }

    inline Digest hmacSha256(const std::vector<std::uint8_t>& key, const std::uint8_t* msg, std::size_t len) {
        std::uint8_t k[64] = {};
        if (key.size() > 64) {
            detail::Sha256 kh;
            kh.update(key.data(), key.size());
            Digest d = kh.finish();
            for (std::size_t i = 0; i < d.size(); i++) k[i] = d[i];
        }
        else {
            for (std::size_t i = 0; i < key.size(); i++) k[i] = key[i];
        }
        std::uint8_t ipad[64], opad[64];
        for (int i = 0; i < 64; i++) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
        detail::Sha256 inner;
        inner.update(ipad, 64);
        inner.update(msg, len);
        Digest innerDigest = inner.finish();
        detail::Sha256 outer;
        outer.update(opad, 64);
        outer.update(innerDigest.data(), innerDigest.size());
        return outer.finish();
    }

    // PBKDF2-HMAC-SHA256, first 32 bytes of output (one block)
    inline Digest pbkdf2(const std::string& password, const std::vector<std::uint8_t>& salt, int iterations) {
        std::vector<std::uint8_t> key(password.begin(), password.end());
        std::vector<std::uint8_t> first(salt);
        first.push_back(0); first.push_back(0); first.push_back(0); first.push_back(1);   // block index 1
        Digest u = hmacSha256(key, first.data(), first.size());
        Digest result = u;
        for (int i = 1; i < iterations; i++) {
            u = hmacSha256(key, u.data(), u.size());
            for (std::size_t j = 0; j < result.size(); j++) result[j] ^= u[j];
        }
        return result;
    }

    // compare without stopping at the first difference (so timing does not reveal how much matched)
    inline bool constantTimeEquals(const Digest& a, const Digest& b) {
        std::uint8_t diff = 0;
        for (std::size_t i = 0; i < a.size(); i++) diff |= static_cast<std::uint8_t>(a[i] ^ b[i]);
        return diff == 0;
    }

    inline std::vector<std::uint8_t> randomSalt() {
        std::random_device rd;
        std::vector<std::uint8_t> salt(SALT_BYTES);
        for (std::uint8_t& b : salt) b = static_cast<std::uint8_t>(rd() & 0xFF);
        return salt;
    }

    // build a storable credential with the given salt (the salt argument makes this testable)
    inline std::string hashWithSalt(const std::string& password, const std::vector<std::uint8_t>& salt,
        int iterations = DEFAULT_ITERATIONS) {
        Digest d = pbkdf2(password, salt, iterations);
        return "pbkdf2$" + std::to_string(iterations) + "$" + toHex(salt.data(), salt.size()) + "$" + toHex(d);
    }

    inline std::string hash(const std::string& password) { return hashWithSalt(password, randomSalt()); }

    // does this text look like a credential produced by hash()?
    inline bool looksHashed(const std::string& stored) {
        return stored.compare(0, 7, "pbkdf2$") == 0;
    }

    inline bool verify(const std::string& password, const std::string& stored) {
        if (!looksHashed(stored)) return false;
        std::size_t a = stored.find('$', 7);
        if (a == std::string::npos) return false;
        std::size_t b = stored.find('$', a + 1);
        if (b == std::string::npos) return false;
        int iterations = 0;
        try { iterations = std::stoi(stored.substr(7, a - 7)); }
        catch (...) { return false; }
        if (iterations < 1 || iterations > 10000000) return false;
        std::vector<std::uint8_t> salt, expectedBytes;
        if (!fromHex(stored.substr(a + 1, b - a - 1), salt) || salt.empty()) return false;
        if (!fromHex(stored.substr(b + 1), expectedBytes) || expectedBytes.size() != 32) return false;
        Digest expected;
        for (std::size_t i = 0; i < 32; i++) expected[i] = expectedBytes[i];
        return constantTimeEquals(pbkdf2(password, salt, iterations), expected);
    }
}
