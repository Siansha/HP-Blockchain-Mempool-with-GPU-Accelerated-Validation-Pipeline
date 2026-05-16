#include "../include/blockchain_utils.h"
#include <cstring>
#include <sstream>
#include <iomanip>
#include <cmath>

namespace mempool {

uint64_t BlockchainUtils::hash_mix(uint64_t h) {
    h ^= h >> 23;
    h *= 0x2127599bf4325c37ULL;
    h ^= h >> 47;
    return h;
}

uint64_t BlockchainUtils::compute_hash(const uint8_t* data, uint32_t length) {
    // FIX: removed the unused `prime` variable that caused a compiler warning.
    // The hash now uses a pure FNV-1a-style mixer via hash_mix().
    uint64_t hash = 0xCBF29CE484222325ULL;  // FNV-1a offset basis

    for (uint32_t i = 0; i < length; ++i) {
        hash ^= data[i];
        hash  = hash_mix(hash);
    }

    return hash;
}

uint64_t BlockchainUtils::compute_tx_hash(uint64_t tx_id,
                                           const std::vector<uint8_t>& signature) {
    uint8_t buffer[16];
    std::memcpy(buffer,     &tx_id, 8);
    const size_t sig_bytes = std::min(signature.size(), static_cast<size_t>(8));
    if (sig_bytes > 0) {
        std::memcpy(buffer + 8, signature.data(), sig_bytes);
    } else {
        std::memset(buffer + 8, 0, 8);
    }
    return compute_hash(buffer, 16);
}

uint32_t BlockchainUtils::verify_signature(uint64_t /*tx_id*/,
                                            const std::vector<uint8_t>& signature) {
    // Simplified heuristic: real implementation would use ECDSA / EdDSA.
    if (signature.empty() || signature.size() < 32) {
        return 100;  // low confidence for tiny signatures
    }

    uint32_t nonzero = 0;
    for (uint8_t byte : signature) {
        if (byte != 0) ++nonzero;
    }

    uint32_t score = 500u + (nonzero * 500u) /
                     static_cast<uint32_t>(signature.size());
    return std::min(1000u, score);
}

float BlockchainUtils::compute_anti_spam_score(uint64_t /*sender*/,
                                                uint64_t amount,
                                                uint64_t fee) {
    // Higher fee-to-amount ratio → less likely to be spam.
    float score = 0.5f;

    if (amount > 0) {
        float fee_ratio = static_cast<float>(fee) / static_cast<float>(amount);
        score += std::min(0.4f, fee_ratio * 0.1f);
    }

    if (amount > 0 && amount < 1000000000ULL) {
        score += 0.05f;
    }

    return std::max(0.0f, std::min(1.0f, score));
}

std::string BlockchainUtils::to_hex(const uint8_t* data, uint32_t length) {
    std::ostringstream ss;
    for (uint32_t i = 0; i < length; ++i) {
        ss << std::hex << std::setw(2) << std::setfill('0')
           << static_cast<int>(data[i]);
    }
    return ss.str();
}

float BlockchainUtils::compute_priority(uint64_t fee,
                                         uint32_t size_bytes,
                                         float anti_spam_score) {
    if (size_bytes == 0) return 0.0f;
    float fee_per_byte = static_cast<float>(fee) / static_cast<float>(size_bytes);
    return fee_per_byte * (1.0f + anti_spam_score * 0.5f);
}

}  // namespace mempool
