#include "../include/mempool.h"
#include "../include/logging.h"
#include <algorithm>
#include <iostream>

namespace mempool {

// ============================================================================
// MempoolShard
// ============================================================================

bool MempoolShard::TransactionComparator::operator()(const Transaction* a,
                                                      const Transaction* b) const {
    return a->get_priority() < b->get_priority();  // max-heap: higher priority first
}

MempoolShard::MempoolShard(uint32_t shard_id_) : shard_id(shard_id_) {}

bool MempoolShard::insert(std::unique_ptr<Transaction> tx) {
    std::unique_lock<std::mutex> lock(shard_lock);

    if (contains_unlocked(tx->id)) {
        return false;  // duplicate
    }

    uint64_t tx_bytes = tx->get_size_bytes();
    tx->shard_id = shard_id;

    tx_id_set.insert(tx->id);
    transactions[tx->id] = std::move(tx);
    total_bytes += tx_bytes;

    rebuild_priority_queue_unlocked();
    return true;
}

std::vector<Transaction*> MempoolShard::get_top_transactions(uint32_t limit) {
    std::unique_lock<std::mutex> lock(shard_lock);
    std::vector<Transaction*> result;

    auto pq = priority_queue;  // copy so we can pop without mutating state
    uint32_t count = 0;
    while (!pq.empty() && count < limit) {
        result.push_back(pq.top());
        pq.pop();
        ++count;
    }
    return result;
}

bool MempoolShard::remove(uint64_t tx_id) {
    std::unique_lock<std::mutex> lock(shard_lock);

    auto it = transactions.find(tx_id);
    if (it == transactions.end()) return false;

    total_bytes -= it->second->get_size_bytes();
    tx_id_set.erase(tx_id);
    transactions.erase(it);

    rebuild_priority_queue_unlocked();
    return true;
}

bool MempoolShard::contains(uint64_t tx_id) const {
    std::unique_lock<std::mutex> lock(shard_lock);
    return contains_unlocked(tx_id);
}

uint32_t MempoolShard::get_transaction_count() const {
    std::unique_lock<std::mutex> lock(shard_lock);
    return static_cast<uint32_t>(transactions.size());
}

uint64_t MempoolShard::get_total_bytes() const {
    std::unique_lock<std::mutex> lock(shard_lock);
    return total_bytes;
}

uint32_t MempoolShard::evict_while(bool (*predicate)(uint32_t current_count)) {
    // FIX: original evict_until() passed *this to the predicate while holding
    // shard_lock. If the predicate called any public method (e.g.
    // get_transaction_count()) it would try to re-acquire shard_lock →
    // deadlock on a non-recursive mutex.
    //
    // The new signature passes the current count (a plain uint32_t) so the
    // predicate never needs to touch the shard object.

    std::unique_lock<std::mutex> lock(shard_lock);

    uint32_t evicted = 0;
    while (!transactions.empty() && predicate(static_cast<uint32_t>(transactions.size()))) {
        if (priority_queue.empty()) break;

        Transaction* to_evict = priority_queue.top();
        priority_queue.pop();

        auto it = transactions.find(to_evict->id);
        if (it != transactions.end()) {
            total_bytes -= it->second->get_size_bytes();
            tx_id_set.erase(to_evict->id);
            transactions.erase(it);
        }
        ++evicted;
    }

    // Rebuild only if we actually removed anything
    if (evicted > 0) {
        rebuild_priority_queue_unlocked();
    }

    return evicted;
}

std::vector<Transaction*> MempoolShard::get_all_transactions() {
    std::unique_lock<std::mutex> lock(shard_lock);
    std::vector<Transaction*> result;
    result.reserve(transactions.size());
    for (auto& [id, tx] : transactions) {
        result.push_back(tx.get());
    }
    return result;
}

void MempoolShard::clear() {
    std::unique_lock<std::mutex> lock(shard_lock);
    transactions.clear();
    tx_id_set.clear();
    total_bytes = 0;
    PriorityQueue empty;
    std::swap(priority_queue, empty);
}

void MempoolShard::rebuild_priority_queue_unlocked() {
    PriorityQueue new_pq;
    for (auto& [id, tx] : transactions) {
        new_pq.push(tx.get());
    }
    priority_queue = std::move(new_pq);
}

// ============================================================================
// Mempool
// ============================================================================

Mempool::Mempool(const Config& config_) : config(config_) {
    for (uint32_t i = 0; i < config.num_shards; ++i) {
        shards.push_back(std::make_unique<MempoolShard>(i));
    }
}

Mempool::~Mempool() = default;

uint32_t Mempool::compute_shard_id(uint64_t tx_id) const {
    return static_cast<uint32_t>(tx_id % config.num_shards);
}

bool Mempool::insert(std::unique_ptr<Transaction> tx) {
    std::unique_lock<std::mutex> lock(global_lock);

    if (is_at_capacity_unlocked()) {
        return false;
    }

    uint32_t shard_id = compute_shard_id(tx->id);
    // shard->insert acquires shard_lock inside. This is fine: we hold
    // global_lock first, then shard_lock — the consistent order prevents
    // deadlock.
    if (!shards[shard_id]->insert(std::move(tx))) {
        return false;  // duplicate within shard
    }

    ++total_transactions_cached;
    return true;
}

std::vector<Transaction*> Mempool::select_for_block(uint32_t target_count) {
    std::unique_lock<std::mutex> lock(global_lock);

    std::vector<Transaction*> selected;
    uint32_t per_shard = (target_count + config.num_shards - 1) / config.num_shards;

    for (auto& shard : shards) {
        auto top = shard->get_top_transactions(per_shard);
        selected.insert(selected.end(), top.begin(), top.end());
    }

    std::sort(selected.begin(), selected.end(),
              [](const Transaction* a, const Transaction* b) {
                  return a->get_priority() > b->get_priority();
              });

    if (selected.size() > target_count) {
        selected.resize(target_count);
    }

    return selected;
}

bool Mempool::remove(uint64_t tx_id) {
    std::unique_lock<std::mutex> lock(global_lock);

    uint32_t shard_id = compute_shard_id(tx_id);
    if (shards[shard_id]->remove(tx_id)) {
        if (total_transactions_cached > 0) --total_transactions_cached;
        return true;
    }
    return false;
}

bool Mempool::contains(uint64_t tx_id) const {
    std::unique_lock<std::mutex> lock(global_lock);
    uint32_t shard_id = compute_shard_id(tx_id);
    return shards[shard_id]->contains(tx_id);
}

// ---- Private unlocked helpers ----

uint32_t Mempool::get_transaction_count_unlocked() const {
    uint32_t count = 0;
    for (const auto& shard : shards) {
        count += shard->get_transaction_count();
    }
    return count;
}

uint64_t Mempool::get_total_bytes_unlocked() const {
    uint64_t bytes = 0;
    for (const auto& shard : shards) {
        bytes += shard->get_total_bytes();
    }
    return bytes;
}

std::vector<uint32_t> Mempool::get_shard_occupancy_unlocked() const {
    std::vector<uint32_t> occ;
    occ.reserve(shards.size());
    for (const auto& shard : shards) {
        occ.push_back(shard->get_transaction_count());
    }
    return occ;
}

bool Mempool::is_at_capacity_unlocked() const {
    return get_transaction_count_unlocked() >= config.mempool_max_transactions ||
           get_total_bytes_unlocked()        >= config.mempool_max_bytes;
}

// ---- Public accessors ----

uint32_t Mempool::get_transaction_count() const {
    std::unique_lock<std::mutex> lock(global_lock);
    return get_transaction_count_unlocked();
}

uint64_t Mempool::get_total_bytes() const {
    std::unique_lock<std::mutex> lock(global_lock);
    return get_total_bytes_unlocked();
}

std::vector<uint32_t> Mempool::get_shard_occupancy() const {
    std::unique_lock<std::mutex> lock(global_lock);
    return get_shard_occupancy_unlocked();
}

bool Mempool::is_at_capacity() const {
    std::unique_lock<std::mutex> lock(global_lock);
    return is_at_capacity_unlocked();
}

uint32_t Mempool::remaining_capacity() const {
    std::unique_lock<std::mutex> lock(global_lock);
    uint32_t tx_count  = get_transaction_count_unlocked();
    uint64_t tx_bytes  = get_total_bytes_unlocked();

    uint32_t tx_cap = (config.mempool_max_transactions > tx_count)
                      ? (config.mempool_max_transactions - tx_count)
                      : 0u;
    uint64_t byte_cap = (config.mempool_max_bytes > tx_bytes)
                        ? (config.mempool_max_bytes - tx_bytes) / 1000u
                        : 0u;

    return std::min(tx_cap, static_cast<uint32_t>(byte_cap));
}

uint32_t Mempool::evict_low_priority(uint32_t target_count) {
    // FIX: the original did not hold global_lock, making the eviction
    // non-atomic with respect to concurrent inserts. We now hold global_lock
    // for the full operation.
    std::unique_lock<std::mutex> lock(global_lock);

    uint32_t evicted = 0;

    for (auto& shard : shards) {
        if (evicted >= target_count) break;

        auto all_txs = shard->get_all_transactions();
        if (all_txs.empty()) continue;

        // Sort ascending (lowest priority first)
        std::sort(all_txs.begin(), all_txs.end(),
                  [](const Transaction* a, const Transaction* b) {
                      return a->get_priority() < b->get_priority();
                  });

        uint32_t to_evict = std::min(static_cast<uint32_t>(all_txs.size()),
                                     target_count - evicted);
        for (uint32_t i = 0; i < to_evict; ++i) {
            if (shard->remove(all_txs[i]->id)) {
                ++evicted;
                if (total_transactions_cached > 0) --total_transactions_cached;
            }
        }
    }

    return evicted;
}

void Mempool::clear() {
    std::unique_lock<std::mutex> lock(global_lock);
    for (auto& shard : shards) {
        shard->clear();
    }
    total_transactions_cached = 0;
}

MempoolShard* Mempool::get_shard(uint32_t shard_id) {
    if (shard_id >= static_cast<uint32_t>(shards.size())) return nullptr;
    return shards[shard_id].get();
}

}  // namespace mempool
