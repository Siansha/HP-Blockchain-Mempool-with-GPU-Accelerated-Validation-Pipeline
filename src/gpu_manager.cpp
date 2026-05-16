#include "../include/gpu_manager.h"
#include "../include/logging.h"
#include "../include/metrics.h"
#include "../include/blockchain_utils.h"
#include <chrono>
#include <thread>
#include <cstring>
#include <cstddef>

// CRITICAL: include the CUDA kernel declarations ONLY when CUDA is compiled in.
// With the corrected CMakeLists.txt, ENABLE_CUDA is defined solely when
// -DENABLE_CUDA=ON is passed to cmake. In CPU-only builds this block is
// entirely absent, so the linker never sees references to CUDA symbols.
#ifdef ENABLE_CUDA
#include "../include/gpu_validation_kernels.h"
#endif

namespace mempool {

GPUManager::GPUManager(const Config& config_, bool cuda_available_)
    : config(config_), cuda_enabled(cuda_available_) {
#ifdef ENABLE_CUDA
    if (cuda_enabled) {
        Logger::instance().info("GPU Manager: CUDA support active");
    } else {
        Logger::instance().info("GPU Manager: CUDA compiled in but no GPU found — using CPU fallback");
    }
#else
    // cuda_available_ is ignored in CPU-only builds
    cuda_enabled = false;
    Logger::instance().info("GPU Manager: CPU-only build — using CPU fallback");
#endif
}

GPUManager::~GPUManager() = default;

void GPUManager::process_batch(std::shared_ptr<TransactionBatch> batch) {
    if (!batch || batch->size == 0) {
        return;
    }

    auto start_time = std::chrono::high_resolution_clock::now();

#ifdef ENABLE_CUDA
    if (cuda_enabled) {
        process_batch_cuda(batch);
    } else {
        process_batch_cpu(batch);
    }
#else
    // CPU-only build: always use CPU implementation
    process_batch_cpu(batch);
#endif

    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(
        end_time - start_time);

    Metrics::instance().record_gpu_kernel_time(duration);
    integrate_gpu_results(batch);
}

// ============================================================================
// CPU fallback implementation — always compiled
// ============================================================================

void GPUManager::process_batch_cpu(std::shared_ptr<TransactionBatch> batch) {
    for (uint32_t i = 0; i < batch->size; ++i) {
        Transaction* tx = batch->transactions[i].get();

        batch->gpu_computed_hashes[i] = BlockchainUtils::compute_tx_hash(
            tx->id, tx->signature);

        batch->gpu_validation_scores[i] = BlockchainUtils::verify_signature(
            tx->id, tx->signature);

        batch->gpu_anti_spam_scores[i] = BlockchainUtils::compute_anti_spam_score(
            tx->sender_account, tx->amount, tx->fee);
    }

    // Optional simulated GPU latency (useful for benchmarking CPU-only overhead)
    if (config.gpu_simulation_enabled && config.gpu_simulation_latency_us > 0) {
        std::this_thread::sleep_for(
            std::chrono::microseconds(config.gpu_simulation_latency_us));
    }

    Metrics::instance().inc_gpu_batches(1);
}

// ============================================================================
// Integrate results from GPU (or CPU fallback) back into transactions
// ============================================================================

void GPUManager::integrate_gpu_results(std::shared_ptr<TransactionBatch> batch) {
    for (uint32_t i = 0; i < batch->size; ++i) {
        Transaction* tx = batch->transactions[i].get();

        tx->gpu_validation_score   = batch->gpu_validation_scores[i];
        tx->content_hash           = batch->gpu_computed_hashes[i];
        tx->anti_spam_score        = batch->gpu_anti_spam_scores[i];
        tx->hash_value_normalized  = (tx->content_hash % 1000) / 1000.0f;
        tx->status                 = TransactionStatus::GPU_VALIDATED;

        tx->set_flag(Transaction::FLAG_HASH_COMPUTED);
        tx->set_flag(Transaction::FLAG_SIGNATURE_CHECKED);
        tx->set_flag(Transaction::FLAG_ANTI_SPAM_SCORED);
    }
}

// ============================================================================
// Real CUDA path — only compiled when ENABLE_CUDA is defined
// ============================================================================

#ifdef ENABLE_CUDA
void GPUManager::process_batch_cuda(std::shared_ptr<TransactionBatch> batch) {
    if (batch->size == 0) return;

    // ---- Prepare host-side staging buffers ----
    std::vector<uint64_t> h_tx_ids(batch->size);
    std::vector<uint8_t>  h_signatures(batch->size * 64, 0);   // 64-byte signatures
    std::vector<uint64_t> h_amounts(batch->size);
    std::vector<uint64_t> h_fees(batch->size);
    std::vector<uint64_t> h_sender_accounts(batch->size);
    std::vector<uint8_t>  h_public_keys(batch->size * 32, 0);  // 32-byte public keys

    for (uint32_t i = 0; i < batch->size; ++i) {
        Transaction* tx = batch->transactions[i].get();
        h_tx_ids[i]          = tx->id;
        h_amounts[i]         = tx->amount;
        h_fees[i]            = tx->fee;
        h_sender_accounts[i] = tx->sender_account;

        // Copy signature bytes (zero-padded to exactly 64 bytes)
        const size_t sig_copy = std::min(tx->signature.size(), static_cast<size_t>(64));
        if (sig_copy > 0) {
            std::memcpy(h_signatures.data() + i * 64, tx->signature.data(), sig_copy);
        }

        // Public key derived from tx->id (simulated; replace with real key lookup)
        const size_t id_copy = std::min(sizeof(tx->id), static_cast<size_t>(32));
        std::memcpy(h_public_keys.data() + i * 32, &tx->id, id_copy);
    }

    // ---- Output buffers ----
    std::vector<uint64_t> h_output_hashes(batch->size, 0);
    std::vector<uint32_t> h_validation_scores(batch->size, 0);
    std::vector<float>    h_anti_spam_scores(batch->size, 0.0f);

    // ---- Kernel 1: Batch hash computation (includes H2D + D2H) ----
    auto t0 = std::chrono::high_resolution_clock::now();

    gpu_compute_batch_hashes(
        h_tx_ids.data(),
        h_signatures.data(),
        64,              // signature stride in bytes
        batch->size,
        h_output_hashes.data());

    auto t1 = std::chrono::high_resolution_clock::now();

    // ---- Kernel 2: Signature validation ----
    gpu_validate_batch_signatures(
        h_tx_ids.data(),
        h_signatures.data(),
        64,
        batch->size,
        h_public_keys.data(),
        32,              // public key stride in bytes
        h_validation_scores.data());

    // ---- Kernel 3: Anti-spam scoring ----
    gpu_compute_anti_spam_scores(
        h_sender_accounts.data(),
        h_amounts.data(),
        h_fees.data(),
        batch->size,
        h_anti_spam_scores.data());

    auto t2 = std::chrono::high_resolution_clock::now();

    // Record transfer timing (Kernel 1 dominates H2D/D2H)
    batch->h2d_time = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0);
    batch->d2h_time = std::chrono::duration_cast<std::chrono::nanoseconds>(t2 - t1);

    // ---- Copy results into batch ----
    for (uint32_t i = 0; i < batch->size; ++i) {
        batch->gpu_computed_hashes[i]    = h_output_hashes[i];
        batch->gpu_validation_scores[i]  = h_validation_scores[i];
        batch->gpu_anti_spam_scores[i]   = h_anti_spam_scores[i];
    }

    Metrics::instance().inc_gpu_batches(1);

    Logger::instance().debug_fmt(
        "CUDA batch {}: {} tx, hash={}ns, sig+spam={}ns",
        batch->batch_id,
        batch->size,
        batch->h2d_time.count(),
        batch->d2h_time.count());
}
#endif  // ENABLE_CUDA

void GPUManager::synchronize() {
    // All kernels in this implementation are synchronous (cudaMemcpy blocks).
    // A production system would call cudaStreamSynchronize() here.
}

uint32_t GPUManager::get_pending_batches() const {
    return 0;  // Synchronous implementation: no in-flight batches
}

}  // namespace mempool
