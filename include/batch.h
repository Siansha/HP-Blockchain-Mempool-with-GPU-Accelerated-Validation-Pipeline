#pragma once

#include "transaction.h"
#include <vector>
#include <cstdint>
#include <memory>
#include <chrono>

namespace mempool {

/**
 * Batch of transactions prepared for GPU processing.
 * Contains both CPU-side data and pointers for GPU work.
 * 
 * NOTE: TransactionBatch now owns shared_ptr<Transaction> to ensure
 * transaction lifetime extends as long as the batch exists.
 * This prevents use-after-free bugs when raw-pointer batches outlive
 * the pipeline stage that created them.
 */
struct TransactionBatch {
    uint32_t batch_id;
    uint32_t size;  // Number of transactions in this batch

    // CPU-side transaction ownership - batch now owns transactions via shared_ptr
    // This ensures transactions are not destroyed while GPU work is pending
    std::vector<std::shared_ptr<Transaction>> transactions;

    // GPU-side buffers (allocated on device if using CUDA)
    // These would contain hashes, signatures, anti-spam scores
    void* gpu_tx_ids = nullptr;
    void* gpu_amounts = nullptr;
    void* gpu_fees = nullptr;
    void* gpu_signatures = nullptr;
    void* gpu_output_scores = nullptr;
    void* gpu_output_hashes = nullptr;

    // Results from GPU (host-side copies)
    std::vector<uint32_t> gpu_validation_scores;
    std::vector<uint64_t> gpu_computed_hashes;
    std::vector<float> gpu_anti_spam_scores;

    // Timing
    std::chrono::system_clock::time_point created_at;
    std::chrono::nanoseconds gpu_kernel_time{0};
    std::chrono::nanoseconds h2d_time{0};  // Host-to-device transfer
    std::chrono::nanoseconds d2h_time{0};  // Device-to-host transfer

    TransactionBatch() : batch_id(0), size(0) {}
    explicit TransactionBatch(uint32_t id, uint32_t cap = 1024)
        : batch_id(id), size(0) {
        transactions.reserve(cap);
        gpu_validation_scores.reserve(cap);
        gpu_computed_hashes.reserve(cap);
        gpu_anti_spam_scores.reserve(cap);
    }

    // Add transaction to batch, taking ownership of the shared_ptr
    void add_transaction(std::shared_ptr<Transaction> tx) {
        if (size < transactions.capacity()) {
            transactions.push_back(tx);
            size++;
            gpu_validation_scores.push_back(0);
            gpu_computed_hashes.push_back(0);
            gpu_anti_spam_scores.push_back(0.0f);
        }
    }

    void reset() {
        transactions.clear();
        gpu_validation_scores.clear();
        gpu_computed_hashes.clear();
        gpu_anti_spam_scores.clear();
        size = 0;
    }

    bool is_full(uint32_t max_batch_size) const {
        return size >= max_batch_size;
    }
};

}  // namespace mempool
