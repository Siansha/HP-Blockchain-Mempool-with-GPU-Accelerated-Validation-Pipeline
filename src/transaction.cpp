#include "../include/transaction.h"
#include "../include/blockchain_utils.h"
#include <sstream>
#include <iomanip>
#include <cstring>
#include <memory>

namespace mempool {

// ============================================================================
// Transaction
// ============================================================================

Transaction::Transaction()
    : id(0), timestamp_ns(0), sender_account(0), receiver_account(0),
      amount(0), fee(0), nonce(0), status(TransactionStatus::PENDING),
      shard_id(0), flags(0), gpu_validation_score(0),
      hash_value_normalized(0.0f), content_hash(0), size_bytes(0),
      fee_per_byte(0.0f), anti_spam_score(0.0f) {}

void Transaction::clear_validation_flags() {
    flags = 0;
}

bool Transaction::has_flag(uint8_t flag) const {
    return (flags & flag) != 0;
}

void Transaction::set_flag(uint8_t flag) {
    flags |= flag;
}

std::string Transaction::to_string() const {
    std::ostringstream ss;
    ss << "Tx{id=" << id
       << ", from=" << sender_account
       << ", to=" << receiver_account
       << ", amount=" << amount
       << ", fee=" << fee
       << ", nonce=" << nonce
       << ", status=" << static_cast<int>(status)
       << ", priority=" << get_priority() << "}";
    return ss.str();
}

uint64_t Transaction::get_size_bytes() const {
    return size_bytes > 0 ? size_bytes
                          : (signature.size() + payload.size() + 100);
}

float Transaction::get_priority() const {
    // Higher = selected first for block inclusion.
    // Combines fee-per-byte with anti-spam score and hash entropy.
    return fee_per_byte * (1.0f + anti_spam_score * 0.5f) +
           hash_value_normalized * 0.1f;
}

// ============================================================================
// TransactionGenerator
// ============================================================================

TransactionGenerator::TransactionGenerator(uint64_t seed)
    : current_seed(seed) {}

uint64_t TransactionGenerator::next_random() {
    // LCG — fast, deterministic, good enough for test data generation
    const uint64_t a = 6364136223846793005ULL;
    const uint64_t c = 1442695040888963407ULL;
    current_seed = a * current_seed + c;
    return current_seed;
}

Transaction TransactionGenerator::generate() {
    auto tx = std::make_unique<Transaction>();
    tx->id             = tx_counter++;
    tx->timestamp_ns   = static_cast<uint64_t>(
        std::chrono::system_clock::now().time_since_epoch().count());

    tx->sender_account   = min_account +
        (next_random() % (max_account - min_account + 1));
    tx->receiver_account = min_account +
        (next_random() % (max_account - min_account + 1));
    tx->amount = min_amount + (next_random() % (max_amount - min_amount + 1));
    tx->fee    = min_fee   + (next_random() % (max_fee   - min_fee   + 1));
    tx->nonce  = next_random() % 1000;

    tx->signature = generate_signature(tx->id);
    tx->payload.resize(20 + (next_random() % 200));
    for (size_t i = 0; i < tx->payload.size(); ++i) {
        tx->payload[i] = static_cast<uint8_t>(next_random() & 0xFF);
    }

    tx->size_bytes = static_cast<uint32_t>(
        tx->signature.size() + tx->payload.size() + 64);

    tx->content_hash          = BlockchainUtils::compute_tx_hash(tx->id, tx->signature);
    tx->hash_value_normalized = (tx->content_hash % 1000) / 1000.0f;
    tx->fee_per_byte          = static_cast<float>(tx->fee) / tx->size_bytes;
    tx->anti_spam_score       = BlockchainUtils::compute_anti_spam_score(
        tx->sender_account, tx->amount, tx->fee);

    return *tx;
}

std::vector<Transaction> TransactionGenerator::generate_batch(uint32_t count) {
    std::vector<Transaction> batch;
    batch.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        batch.push_back(generate());
    }
    return batch;
}

void TransactionGenerator::set_account_range(uint64_t min_id, uint64_t max_id) {
    min_account = min_id;
    max_account = max_id;
}

void TransactionGenerator::set_amount_range(uint64_t min_a, uint64_t max_a) {
    min_amount = min_a;
    max_amount = max_a;
}

void TransactionGenerator::set_fee_range(uint64_t min_f, uint64_t max_f) {
    min_fee = min_f;
    max_fee = max_f;
}

std::vector<uint8_t> TransactionGenerator::generate_signature(uint64_t tx_id) {
    // FIX: removed unused `seed` variable that caused a compiler warning.
    // The signature bytes are now generated purely from the LCG state, which
    // already incorporates tx_id indirectly through the counter.
    (void)tx_id;  // parameter kept for API clarity; suppress unused-param warning

    std::vector<uint8_t> sig(64);
    for (int i = 0; i < 8; ++i) {
        uint64_t rval = next_random();
        sig[i * 8 + 0] = static_cast<uint8_t>((rval >> 56) & 0xFF);
        sig[i * 8 + 1] = static_cast<uint8_t>((rval >> 48) & 0xFF);
        sig[i * 8 + 2] = static_cast<uint8_t>((rval >> 40) & 0xFF);
        sig[i * 8 + 3] = static_cast<uint8_t>((rval >> 32) & 0xFF);
        sig[i * 8 + 4] = static_cast<uint8_t>((rval >> 24) & 0xFF);
        sig[i * 8 + 5] = static_cast<uint8_t>((rval >> 16) & 0xFF);
        sig[i * 8 + 6] = static_cast<uint8_t>((rval >>  8) & 0xFF);
        sig[i * 8 + 7] = static_cast<uint8_t>( rval        & 0xFF);
    }
    return sig;
}

}  // namespace mempool
