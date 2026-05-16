#pragma once

#include <cstdint>
#include <string>

namespace mempool {

/**
 * Configuration for the mempool system.
 * Controls parallelism strategy, GPU usage, capacity, and validation rules.
 */
class Config {
public:
    // Execution mode
    enum class ExecutionMode {
        CPU_ONLY,           // CPU-only validation (no GPU)
        HETEROGENEOUS,      // CPU + GPU heterogeneous
        CPU_FALLBACK        // Can switch to CPU fallback if GPU unavailable
    };

    // Constructor with defaults
    Config();

    // Execution mode
    ExecutionMode execution_mode = ExecutionMode::HETEROGENEOUS;

    // Mempool capacity
    uint32_t mempool_max_transactions = 100000;
    uint64_t mempool_max_bytes = 1024ULL * 1024 * 100;  // 100 MB

    // Shard configuration
    uint32_t num_shards = 32;  // Number of mempool shards

    // GPU batch configuration
    uint32_t gpu_batch_size = 1024;             // Transactions per GPU batch
    uint32_t gpu_max_pending_batches = 10;      // Max concurrent GPU batches

    // Validation thresholds
    uint64_t min_fee = 1;       // Minimum fee for acceptance
    uint64_t min_gas_price = 1; // Minimum gas/priority price
    uint32_t max_tx_size = 4096; // Max transaction size in bytes

    // Account rules
    uint64_t min_balance = 0;   // Minimum account balance

    // Performance tuning
    uint32_t validator_threads = 4;  // CPU validator threads
    uint32_t ingestion_threads = 2;  // Transaction ingestion threads
    uint32_t block_selector_threads = 1;

    // GPU simulation (when CUDA unavailable)
    bool gpu_simulation_enabled = true;
    uint32_t gpu_simulation_latency_us = 100;  // Simulated GPU latency

    // Benchmarking and logging
    bool enable_metrics = true;
    bool verbose_logging = false;
    uint32_t metrics_flush_interval_ms = 1000;  // Flush metrics every 1 sec

    // Eviction policy
    enum class EvictionMode {
        LOWEST_FEE,         // Evict lowest-fee transactions first
        RR_WITH_FEE,        // Round-robin eviction with fee consideration
        SPAM_SCORE_BASED    // Evict based on anti-spam score
    };
    EvictionMode eviction_mode = EvictionMode::LOWEST_FEE;

    // Block selector config
    uint32_t block_target_size = 10000;  // Target transactions per block
    uint32_t block_max_bytes = 1024 * 1024;  // 1 MB block size limit

    // Duplicate detection
    bool enable_duplicate_check = true;

    // Utility
    std::string to_string() const;
};

}  // namespace mempool
