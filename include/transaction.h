#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <cstring>
#include <chrono>

namespace mempool {

/**
 * Transaction status tracking.
 */
enum class TransactionStatus {
    PENDING,                 // Initial state
    PREVALIDATED,            // Passed CPU pre-validation (Stage A)
    GPU_BATCH_SCHEDULED,     // Scheduled for GPU batch
    GPU_VALIDATED,           // GPU validation complete (Stage B)
    STATEFUL_VALIDATED,      // CPU stateful validation complete (Stage C)
    ACCEPTED,                // Final accepted state, in mempool
    REJECTED_INVALID,        // Failed pre-validation
    REJECTED_GPU,            // Failed GPU validation
    REJECTED_STATEFUL,       // Failed stateful validation
    REJECTED_DUPLICATE,      // Duplicate transaction
    EVICTED                  // Removed due to capacity
};

/**
 * Core transaction model for the blockchain mempool.
 * Hot data separated from cold data to optimize cache.
 */
struct Transaction {
    // --- HOT DATA (frequently accessed) ---
    uint64_t id;                          // Transaction ID (should be unique)
    uint64_t timestamp_ns;                // Ingestion timestamp in nanoseconds
    uint64_t sender_account;              // Sender account ID
    uint64_t receiver_account;            // Receiver account ID
    uint64_t amount;                      // Transfer amount
    uint64_t fee;                         // Transaction fee
    uint64_t nonce;                       // Account nonce (ordering)

    TransactionStatus status;             // Current validation status
    uint32_t shard_id;                    // Which mempool shard this belongs to

    // Validation flags (compact)
    uint8_t flags;
    static constexpr uint8_t FLAG_SIGNATURE_CHECKED = 1 << 0;
    static constexpr uint8_t FLAG_HASH_COMPUTED = 1 << 1;
    static constexpr uint8_t FLAG_ANTI_SPAM_SCORED = 1 << 2;
    static constexpr uint8_t FLAG_BALANCE_CHECKED = 1 << 3;

    // GPU validation results
    uint32_t gpu_validation_score;        // Score from GPU batch (0-1000)
    float hash_value_normalized;          // Normalized hash for priority

    // --- COLD DATA (less frequently accessed) ---
    std::vector<uint8_t> signature;       // Digital signature data
    std::vector<uint8_t> payload;         // Transaction payload

    // Computed hash and metrics
    uint64_t content_hash;                // SHA256-like hash of transaction
    uint32_t size_bytes;                  // Total transaction size
    float fee_per_byte;                   // Fee efficiency metric
    float anti_spam_score;                // Anti-spam heuristic (0.0-1.0)

    // Error tracking
    std::string last_error;               // Last validation error message

    // Constructor
    Transaction();

    // Utility methods
    void clear_validation_flags();
    bool has_flag(uint8_t flag) const;
    void set_flag(uint8_t flag);

    std::string to_string() const;
    uint64_t get_size_bytes() const;

    // For priority comparisons
    float get_priority() const;  // Higher = more important
};

/**
 * Simple transaction generator for testing and benchmarking.
 * Generates realistic-looking transactions.
 */
class TransactionGenerator {
public:
    explicit TransactionGenerator(uint64_t seed = 12345);

    // Generate a single transaction
    Transaction generate();

    // Generate multiple transactions
    std::vector<Transaction> generate_batch(uint32_t count);

    // Set generation parameters
    void set_account_range(uint64_t min_id, uint64_t max_id);
    void set_amount_range(uint64_t min_amount, uint64_t max_amount);
    void set_fee_range(uint64_t min_fee, uint64_t max_fee);

private:
    uint64_t tx_counter = 0;
    uint64_t current_seed;

    uint64_t min_account = 1;
    uint64_t max_account = 1000000;
    uint64_t min_amount = 1;
    uint64_t max_amount = 1000000;
    uint64_t min_fee = 1;
    uint64_t max_fee = 100;

    uint64_t next_random();
    std::vector<uint8_t> generate_signature(uint64_t tx_id);
};

}  // namespace mempool
