#pragma once

#include "transaction.h"
#include "batch.h"
#include "config.h"
#include "mempool.h"
#include "gpu_manager.h"
#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <memory>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <unordered_map>

namespace mempool {

/**
 * Three-stage validation pipeline for transactions.
 *
 * Stage A: CPU Pre-validation
 *   - Cheap checks: malformed, format, basic rules
 *   - Produces: Pass/Fail
 *
 * Stage B: GPU Batch Validation
 *   - CPU batches pre-validated transactions
 *   - GPU performs: hashing, signature-like verification, anti-spam scoring
 *   - Produces: Validation scores, hashes
 *
 * Stage C: CPU Stateful Validation
 *   - Balance checks, nonce checks, conflict detection
 *   - Produces: Accept/Reject
 *   - Inserts into mempool if accepted
 */
class ValidationPipeline {
public:
    ValidationPipeline(const Config& config, Mempool& mempool);
    ~ValidationPipeline();

    // Main entry point: submit a transaction for full validation
    void submit_transaction(std::unique_ptr<Transaction> tx);

    // Batch submission
    void submit_transactions(std::vector<std::unique_ptr<Transaction>> txs);

    // Start processing pipeline (spawns background threads)
    void start();

    // Stop pipeline gracefully
    void stop();

    // Wait for all pending transactions to be processed
    void wait_idle();

    // Get statistics
    uint32_t get_pending_count() const;

private:
    Config config;
    Mempool& mempool;
    std::unique_ptr<GPUManager> gpu_manager;

    // Input queue (incoming transactions)
    std::queue<std::unique_ptr<Transaction>> input_queue;
    mutable std::mutex input_lock;
    std::condition_variable input_cv;

    // Stage A to B transfer (pre-validated transactions)
    std::queue<std::unique_ptr<Transaction>> stage_ab_queue;
    mutable std::mutex stage_ab_lock;
    std::condition_variable stage_ab_cv;

    // Stage B output (GPU-validated batches)
    std::queue<std::shared_ptr<TransactionBatch>> stage_bc_queue;
    mutable std::mutex stage_bc_lock;
    std::condition_variable stage_bc_cv;

    // Background threads
    std::vector<std::thread> stage_a_threads;
    std::vector<std::thread> stage_b_threads;
    std::vector<std::thread> stage_c_threads;

    std::atomic<bool> running{false};

    // Simulated account state for stateful validation
    std::unordered_map<uint64_t, uint64_t> account_balances;  // account_id -> balance
    std::unordered_map<uint64_t, uint64_t> account_nonces;    // account_id -> nonce
    mutable std::mutex account_state_lock;

    // Stage functions
    void stage_a_worker();      // Pre-validation
    void stage_b_worker();      // GPU batch orchestration
    void stage_c_worker();      // Stateful validation

    // Helper methods
    void flush_batch(std::shared_ptr<TransactionBatch>& batch, uint32_t& batch_counter);
    bool validate_stage_a(const Transaction& tx);
    bool validate_stage_c(Transaction& tx);

    // Account state management
    uint64_t get_account_balance(uint64_t account_id);
    uint64_t get_account_nonce(uint64_t account_id);
    void update_account_nonce(uint64_t account_id, uint64_t new_nonce);
    bool charge_account(uint64_t account_id, uint64_t amount);

    // Metrics
    std::chrono::nanoseconds measure_stage_a(const std::function<void()>& fn);
    std::chrono::nanoseconds measure_stage_c(const std::function<void()>& fn);
};

}  // namespace mempool
