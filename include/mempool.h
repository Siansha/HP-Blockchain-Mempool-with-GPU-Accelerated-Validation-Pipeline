#pragma once

#include "transaction.h"
#include "config.h"
#include <queue>
#include <vector>
#include <mutex>
#include <set>
#include <unordered_set>
#include <map>
#include <memory>
#include <cstdint>

namespace mempool {

/**
 * Single shard of the mempool.
 *
 * Locking discipline
 * ------------------
 * Every public method acquires shard_lock on entry.
 * Private _unlocked() helpers assume the caller already holds shard_lock.
 * Public methods must never call other public methods (non-recursive mutex).
 *
 * The evict_until() predicate receives a raw transaction count rather than
 * a reference to *this to prevent the predicate from re-acquiring shard_lock.
 */
class MempoolShard {
public:
    explicit MempoolShard(uint32_t shard_id);

    bool insert(std::unique_ptr<Transaction> tx);

    // Get top N transactions by priority (for block building)
    std::vector<Transaction*> get_top_transactions(uint32_t limit);

    bool remove(uint64_t tx_id);
    bool contains(uint64_t tx_id) const;

    uint32_t get_transaction_count() const;
    uint64_t get_total_bytes() const;

    // Evict lowest-priority transactions while predicate(current_count) is true.
    // The predicate receives the current transaction count (not a shard reference)
    // to prevent re-entrant locking.
    uint32_t evict_while(bool (*predicate)(uint32_t current_count));

    std::vector<Transaction*> get_all_transactions();
    void clear();

private:
    uint32_t shard_id;
    mutable std::mutex shard_lock;

    std::map<uint64_t, std::unique_ptr<Transaction>> transactions;
    std::unordered_set<uint64_t> tx_id_set;

    struct TransactionComparator {
        bool operator()(const Transaction* a, const Transaction* b) const;
    };

    using PriorityQueue = std::priority_queue<Transaction*,
                                              std::vector<Transaction*>,
                                              TransactionComparator>;
    PriorityQueue priority_queue;
    uint64_t total_bytes = 0;

    // ---- Private unlocked helpers (caller must hold shard_lock) ----
    bool contains_unlocked(uint64_t tx_id) const {
        return tx_id_set.find(tx_id) != tx_id_set.end();
    }
    void rebuild_priority_queue_unlocked();
};

/**
 * Sharded transaction mempool.
 *
 * Locking discipline
 * ------------------
 * global_lock guards the shard vector and the cached totals.
 * Shard-level operations acquire their own shard_lock *after* global_lock
 * is already held (or without global_lock for shard-only calls).
 * The order global_lock → shard_lock is always respected; the reverse
 * order never occurs, so no deadlock is possible.
 *
 * _unlocked() helpers must only be called while holding global_lock.
 */
class Mempool {
public:
    explicit Mempool(const Config& config);
    ~Mempool();

    bool insert(std::unique_ptr<Transaction> tx);
    std::vector<Transaction*> select_for_block(uint32_t target_count);
    bool remove(uint64_t tx_id);
    bool contains(uint64_t tx_id) const;

    uint32_t get_transaction_count() const;
    uint64_t get_total_bytes() const;
    std::vector<uint32_t> get_shard_occupancy() const;

    bool is_at_capacity() const;
    uint32_t remaining_capacity() const;

    uint32_t evict_low_priority(uint32_t target_count);
    void clear();

    MempoolShard* get_shard(uint32_t shard_id);

private:
    Config config;
    std::vector<std::unique_ptr<MempoolShard>> shards;

    mutable std::mutex global_lock;
    uint32_t total_transactions_cached = 0;

    uint32_t compute_shard_id(uint64_t tx_id) const;

    // ---- Private unlocked helpers (caller must hold global_lock) ----
    uint32_t get_transaction_count_unlocked() const;
    uint64_t get_total_bytes_unlocked() const;
    std::vector<uint32_t> get_shard_occupancy_unlocked() const;
    bool is_at_capacity_unlocked() const;
};

}  // namespace mempool
