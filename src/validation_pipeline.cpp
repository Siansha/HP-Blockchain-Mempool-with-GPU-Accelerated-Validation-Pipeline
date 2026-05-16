#include "../include/validation_pipeline.h"
#include "../include/logging.h"
#include "../include/metrics.h"
#include "../include/blockchain_utils.h"
#include <chrono>
#include <vector>
#ifdef ENABLE_CUDA

#include <cuda_runtime.h>
#endif

namespace mempool {

// ============================================================================
// Construction / Destruction
// ============================================================================

ValidationPipeline::ValidationPipeline(const Config& config_, Mempool& mempool_)
    : config(config_), mempool(mempool_) {
    bool cuda_available = false;

    
    int device_count = 0;
    cudaError_t err = cudaGetDeviceCount(&device_count);

    if (err == cudaSuccess && device_count > 0) {
        cuda_available = true;
        Logger::instance().info_fmt("CUDA device detected: {} device(s)", device_count);
    } else {
        Logger::instance().warn("CUDA compiled but no GPU detected — falling back to CPU");
    }
    

    gpu_manager = std::make_unique<GPUManager>(config, cuda_available);

    // Seed simulated account state to match the TransactionGenerator default
    // account range of [1, 1,000,000]. Seeding only 1-1,000 caused ~99.9% of
    // generated transactions to be rejected as "unknown sender".
    const uint64_t seed_count = 1000000;
    account_balances.reserve(seed_count);
    account_nonces.reserve(seed_count);
    for (uint64_t i = 1; i <= seed_count; ++i) {
        account_balances[i] = 10000000;  // 10 M units per account
        account_nonces[i]   = 0;
    }
}

ValidationPipeline::~ValidationPipeline() {
    if (running) {
        stop();
    }
}

// ============================================================================
// Submission
// ============================================================================

void ValidationPipeline::submit_transaction(std::unique_ptr<Transaction> tx) {
    {
        std::unique_lock<std::mutex> lock(input_lock);
        input_queue.push(std::move(tx));
    }
    input_cv.notify_one();
    Metrics::instance().inc_ingested_transactions(1);
}

void ValidationPipeline::submit_transactions(
    std::vector<std::unique_ptr<Transaction>> txs) {
    {
        std::unique_lock<std::mutex> lock(input_lock);
        for (auto& tx : txs) {
            input_queue.push(std::move(tx));
        }
    }
    input_cv.notify_all();
    Metrics::instance().inc_ingested_transactions(
        static_cast<uint32_t>(txs.size()));
}

// ============================================================================
// Lifecycle
// ============================================================================

void ValidationPipeline::start() {
    if (running) return;
    running = true;

    for (uint32_t i = 0; i < config.validator_threads; ++i) {
        stage_a_threads.emplace_back([this] { stage_a_worker(); });
    }
    stage_b_threads.emplace_back([this] { stage_b_worker(); });
    for (uint32_t i = 0; i < config.validator_threads; ++i) {
        stage_c_threads.emplace_back([this] { stage_c_worker(); });
    }

    Logger::instance().info_fmt("Validation pipeline started ({} validator threads)",
                                config.validator_threads);
}

void ValidationPipeline::stop() {
    if (!running) return;
    running = false;

    // Wake every waiting thread so they observe running==false and exit.
    input_cv.notify_all();
    stage_ab_cv.notify_all();
    stage_bc_cv.notify_all();

    for (auto& t : stage_a_threads) if (t.joinable()) t.join();
    for (auto& t : stage_b_threads) if (t.joinable()) t.join();
    for (auto& t : stage_c_threads) if (t.joinable()) t.join();

    Logger::instance().info("Validation pipeline stopped");
}

void ValidationPipeline::wait_idle() {
    // Poll each inter-stage queue independently with short sleeps.
    // Acquiring all three locks simultaneously is avoided (deadlock risk with
    // worker threads that transfer items between queues).
    //
    // After the timeout-flush fix, Stage B may hold a partial batch that is
    // not visible in any queue. We require two consecutive "all-empty"
    // observations spaced 15 ms apart (> one flush_timeout of 10 ms) so that
    // any such in-flight batch has been flushed and fully processed by Stage C
    // before we declare idle.
    const auto POLL_INTERVAL    = std::chrono::milliseconds(15);
    const int  REQUIRED_CLEARS  = 2;
    int        consecutive_empty = 0;

    while (running && consecutive_empty < REQUIRED_CLEARS) {
        bool input_empty, ab_empty, bc_empty;

        {
            std::unique_lock<std::mutex> lk(input_lock);
            input_empty = input_queue.empty();
        }
        {
            std::unique_lock<std::mutex> lk(stage_ab_lock);
            ab_empty = stage_ab_queue.empty();
        }
        {
            std::unique_lock<std::mutex> lk(stage_bc_lock);
            bc_empty = stage_bc_queue.empty();
        }

        if (input_empty && ab_empty && bc_empty) {
            ++consecutive_empty;
        } else {
            consecutive_empty = 0;
        }

        if (consecutive_empty < REQUIRED_CLEARS) {
            std::this_thread::sleep_for(POLL_INTERVAL);
        }
    }
}

uint32_t ValidationPipeline::get_pending_count() const {
    uint32_t count = 0;
    {
        std::unique_lock<std::mutex> lock(input_lock);
        count += static_cast<uint32_t>(input_queue.size());
    }
    {
        std::unique_lock<std::mutex> lock(stage_ab_lock);
        count += static_cast<uint32_t>(stage_ab_queue.size());
    }
    {
        std::unique_lock<std::mutex> lock(stage_bc_lock);
        count += static_cast<uint32_t>(stage_bc_queue.size());
    }
    return count;
}

// ============================================================================
// Stage A: CPU pre-validation
// ============================================================================

void ValidationPipeline::stage_a_worker() {
    while (running) {
        std::unique_ptr<Transaction> tx;

        {
            std::unique_lock<std::mutex> lock(input_lock);
            input_cv.wait(lock,
                [this] { return !input_queue.empty() || !running; });

            if (!running && input_queue.empty()) break;

            if (!input_queue.empty()) {
                tx = std::move(input_queue.front());
                input_queue.pop();
            }
        }

        if (!tx) continue;

        auto t0 = std::chrono::high_resolution_clock::now();

        if (validate_stage_a(*tx)) {
            tx->status = TransactionStatus::PREVALIDATED;
            {
                std::unique_lock<std::mutex> lock(stage_ab_lock);
                stage_ab_queue.push(std::move(tx));
            }
            stage_ab_cv.notify_one();
        } else {
            tx->status = TransactionStatus::REJECTED_INVALID;
            Metrics::instance().inc_rejected_transactions(1);
        }

        auto t1 = std::chrono::high_resolution_clock::now();
        Metrics::instance().record_stage_a_time(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0));
    }
}

bool ValidationPipeline::validate_stage_a(const Transaction& tx) {
    if (tx.size_bytes == 0 || tx.size_bytes > config.max_tx_size) return false;
    if (config.enable_duplicate_check && mempool.contains(tx.id)) return false;
    if (tx.fee < config.min_fee) return false;
    if (tx.amount == 0 || tx.sender_account == 0 || tx.receiver_account == 0) return false;
    return true;
}

// ============================================================================
// Stage B: GPU batch orchestration
// ============================================================================

// Internal helper — process current_batch through GPU/CPU, forward to Stage C,
// then reset current_batch to a fresh empty batch.
// Precondition: current_batch->size > 0.
void ValidationPipeline::flush_batch(std::shared_ptr<TransactionBatch>& current_batch,
                                      uint32_t& batch_counter) {
    auto t0 = std::chrono::high_resolution_clock::now();
    gpu_manager->process_batch(current_batch);
    auto t1 = std::chrono::high_resolution_clock::now();

    Metrics::instance().record_stage_b_time(
        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0));
    Metrics::instance().set_gpu_batch_size(current_batch->size);

    {
        std::unique_lock<std::mutex> lock(stage_bc_lock);
        stage_bc_queue.push(current_batch);
    }
    stage_bc_cv.notify_one();

    current_batch = std::make_shared<TransactionBatch>(
        ++batch_counter, config.gpu_batch_size);
}

void ValidationPipeline::stage_b_worker() {
    // --- Bug that was here (now fixed) -----------------------------------
    // The previous code only flushed when (a) the batch was full or
    // (b) the pipeline was stopping.  When gpu_batch_size (default 1024)
    // exceeds the number of submitted transactions (e.g. 1 or 10 in tests),
    // the batch never filled while the pipeline was running, so Stage C
    // never received the batch, and accepted/rejected counts stayed at 0.
    //
    // Fix: three flush triggers:
    //   (a) batch full             — maximum GPU throughput
    //   (b) timeout (10 ms)        — forward small/partial batches promptly
    //   (c) pipeline shutting down — drain everything before exit
    // ---------------------------------------------------------------------

    uint32_t batch_counter = 0;
    auto current_batch = std::make_shared<TransactionBatch>(batch_counter,
                                                            config.gpu_batch_size);

    // Timestamp of when the first tx was placed into the current batch.
    auto batch_open_since    = std::chrono::steady_clock::now();
    bool batch_has_open_time = false;

    // 10 ms < 200 ms sleep in test_validation_pipeline_flow,
    //       < 500 ms sleep in test_batch_submission,
    //       and negligible relative to benchmark durations.
    const auto FLUSH_TIMEOUT = std::chrono::milliseconds(10);

    while (true) {
        std::unique_ptr<Transaction> tx;

        {
            std::unique_lock<std::mutex> lock(stage_ab_lock);

            if (current_batch->size > 0 && batch_has_open_time) {
                // Open partial batch: use a timed wait so we do not block
                // indefinitely when the batch will never fill.
                auto deadline = batch_open_since + FLUSH_TIMEOUT;
                stage_ab_cv.wait_until(lock, deadline,
                    [this] { return !stage_ab_queue.empty() || !running; });
            } else {
                // No open batch: block until a transaction arrives or shutdown.
                stage_ab_cv.wait(lock,
                    [this] { return !stage_ab_queue.empty() || !running; });
            }

            if (!stage_ab_queue.empty()) {
                tx = std::move(stage_ab_queue.front());
                stage_ab_queue.pop();
            }
        }

        if (tx) {
            if (!batch_has_open_time) {
                batch_open_since    = std::chrono::steady_clock::now();
                batch_has_open_time = true;
            }
            current_batch->add_transaction(
                std::make_shared<Transaction>(std::move(*tx)));
        }

        // Evaluate all three flush conditions.
        const bool is_full   = current_batch->is_full(config.gpu_batch_size);
        const bool stopping  = !running;
        const bool timed_out = batch_has_open_time &&
                               (std::chrono::steady_clock::now() - batch_open_since)
                               >= FLUSH_TIMEOUT;

        if (current_batch->size > 0 && (is_full || stopping || timed_out)) {
            flush_batch(current_batch, batch_counter);
            batch_has_open_time = false;
        }

        // On shutdown: drain any residual transactions Stage A deposited while
        // we were executing flush_batch above, then exit.
        if (!running) {
            {
                std::unique_lock<std::mutex> lock(stage_ab_lock);
                while (!stage_ab_queue.empty()) {
                    current_batch->add_transaction(
                        std::make_shared<Transaction>(
                            std::move(*stage_ab_queue.front())));
                    stage_ab_queue.pop();
                }
            }
            if (current_batch->size > 0) {
                flush_batch(current_batch, batch_counter);
            }
            break;
        }
    }

    gpu_manager->synchronize();
}

// ============================================================================
// Stage C: CPU stateful validation
// ============================================================================

void ValidationPipeline::stage_c_worker() {
    while (running) {
        std::shared_ptr<TransactionBatch> batch;

        {
            std::unique_lock<std::mutex> lock(stage_bc_lock);
            stage_bc_cv.wait(lock,
                [this] { return !stage_bc_queue.empty() || !running; });

            if (!running && stage_bc_queue.empty()) break;

            if (!stage_bc_queue.empty()) {
                batch = std::move(stage_bc_queue.front());
                stage_bc_queue.pop();
            }
        }

        if (!batch || batch->size == 0) continue;

        auto t0 = std::chrono::high_resolution_clock::now();

        for (uint32_t i = 0; i < batch->size; ++i) {
            Transaction* tx = batch->transactions[i].get();

            if (validate_stage_c(*tx)) {
                tx->status = TransactionStatus::ACCEPTED;

                auto tx_copy = std::make_unique<Transaction>(*tx);
                if (mempool.insert(std::move(tx_copy))) {
                    Metrics::instance().inc_accepted_transactions(1);
                    Metrics::instance().set_mempool_size(
                        mempool.get_transaction_count());
                } else {
                    Metrics::instance().inc_rejected_transactions(1);
                }
            } else {
                tx->status = TransactionStatus::REJECTED_STATEFUL;
                Metrics::instance().inc_rejected_transactions(1);
            }
        }

        auto t1 = std::chrono::high_resolution_clock::now();
        Metrics::instance().record_stage_c_time(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0));
    }
}

bool ValidationPipeline::validate_stage_c(Transaction& tx) {
    std::unique_lock<std::mutex> lock(account_state_lock);

    if (account_balances.find(tx.sender_account) == account_balances.end()) {
        return false;  // unknown sender
    }

    uint64_t total_cost = tx.amount + tx.fee;
    if (account_balances[tx.sender_account] < total_cost) {
        return false;  // insufficient balance
    }

    account_balances[tx.sender_account] -= total_cost;
    account_nonces[tx.sender_account]++;

    return true;
}

// ============================================================================
// Account state helpers
// ============================================================================

uint64_t ValidationPipeline::get_account_balance(uint64_t account_id) {
    std::unique_lock<std::mutex> lock(account_state_lock);
    auto it = account_balances.find(account_id);
    return (it != account_balances.end()) ? it->second : 0;
}

uint64_t ValidationPipeline::get_account_nonce(uint64_t account_id) {
    std::unique_lock<std::mutex> lock(account_state_lock);
    auto it = account_nonces.find(account_id);
    return (it != account_nonces.end()) ? it->second : 0;
}

void ValidationPipeline::update_account_nonce(uint64_t account_id,
                                               uint64_t new_nonce) {
    std::unique_lock<std::mutex> lock(account_state_lock);
    account_nonces[account_id] = new_nonce;
}

bool ValidationPipeline::charge_account(uint64_t account_id, uint64_t amount) {
    std::unique_lock<std::mutex> lock(account_state_lock);
    auto it = account_balances.find(account_id);
    if (it == account_balances.end() || it->second < amount) return false;
    it->second -= amount;
    return true;
}

// ============================================================================
// Timing helpers
// ============================================================================

std::chrono::nanoseconds ValidationPipeline::measure_stage_a(
    const std::function<void()>& fn) {
    auto t0 = std::chrono::high_resolution_clock::now();
    fn();
    auto t1 = std::chrono::high_resolution_clock::now();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0);
}

std::chrono::nanoseconds ValidationPipeline::measure_stage_c(
    const std::function<void()>& fn) {
    auto t0 = std::chrono::high_resolution_clock::now();
    fn();
    auto t1 = std::chrono::high_resolution_clock::now();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0);
}

}  // namespace mempool
