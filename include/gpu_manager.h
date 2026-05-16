#pragma once

#include "batch.h"
#include "config.h"
#include <memory>
#include <vector>
#include <cstdint>

namespace mempool {

/**
 * GPU Manager: abstracts all batch processing.
 *
 * When ENABLE_CUDA is defined (i.e. cmake -DENABLE_CUDA=ON):
 *   - Uses real CUDA kernels for hashing, signature verification,
 *     and anti-spam scoring.
 *
 * When ENABLE_CUDA is NOT defined (CPU-only build):
 *   - The CUDA code path is entirely absent from compilation.
 *   - All batch processing is performed by process_batch_cpu().
 *
 * NOTE: The cmake fix ensures ENABLE_CUDA is only defined when CUDA
 * is actually enabled. Do NOT call this ENABLE_CUDA=0; simply leave
 * it undefined for CPU-only builds so that #ifdef ENABLE_CUDA is
 * correctly false and no CUDA symbols are referenced at link time.
 */
class GPUManager {
public:
    explicit GPUManager(const Config& config, bool cuda_available = false);
    ~GPUManager();

    // True only when compiled with CUDA support AND GPU was found at runtime
    bool is_cuda_available() const { return cuda_enabled; }

    // Process a batch: routes to CUDA path or CPU fallback
    void process_batch(std::shared_ptr<TransactionBatch> batch);

    // Block until all pending GPU work is complete
    void synchronize();

    // Number of in-flight batches (always 0 in synchronous mode)
    uint32_t get_pending_batches() const;

private:
    Config config;
    bool cuda_enabled;

    // Real CUDA path — only compiled when ENABLE_CUDA is defined
#ifdef ENABLE_CUDA
    void process_batch_cuda(std::shared_ptr<TransactionBatch> batch);
#endif

    // CPU fallback — always compiled, used in CPU-only mode and when
    // CUDA is compiled in but no GPU is available at runtime
    void process_batch_cpu(std::shared_ptr<TransactionBatch> batch);

    // Write GPU results back into individual Transaction objects
    void integrate_gpu_results(std::shared_ptr<TransactionBatch> batch);
};

}  // namespace mempool
