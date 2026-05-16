#pragma once

#include <cstdint>
#include <vector>
#include <string>

namespace mempool {

/**
 * Simple blockchain-like utilities for hashing and validation.
 * In a real system, would use actual cryptography (SHA256, secp256k1).
 * This is a realistic approximation suitable for benchmarking.
 */
class BlockchainUtils {
public:
    /**
     * Compute a 64-bit hash of data using a simple but realistic algorithm.
     * Not cryptographically secure, but deterministic and reasonably fast.
     */
    static uint64_t compute_hash(const uint8_t* data, uint32_t length);

    /**
     * Compute hash for a transaction ID.
     */
    static uint64_t compute_tx_hash(uint64_t tx_id, const std::vector<uint8_t>& signature);

    /**
     * Verify signature (simplified).
     * Returns a confidence score (0-1000).
     * In reality, this would use actual ECDSA or similar.
     */
    static uint32_t verify_signature(uint64_t tx_id, const std::vector<uint8_t>& signature);

    /**
     * Compute anti-spam score based on transaction characteristics.
     * Higher score = less spammy.
     */
    static float compute_anti_spam_score(uint64_t sender, uint64_t amount, uint64_t fee);

    /**
     * Convert data to hex string for debugging.
     */
    static std::string to_hex(const uint8_t* data, uint32_t length);

    /**
     * Compute priority based on fee and other factors.
     */
    static float compute_priority(uint64_t fee, uint32_t size_bytes, float anti_spam_score);

private:
    // Simple hash mix function
    static uint64_t hash_mix(uint64_t h);
};

}  // namespace mempool
