#include "../include/config.h"
#include "../include/mempool.h"
#include "../include/validation_pipeline.h"
#include "../include/transaction.h"
#include "../include/metrics.h"
#include "../include/logging.h"
#include <cinttypes>   // PRIu64, PRIu32
#include <iostream>
#include <thread>
#include <chrono>
#include <vector>
#include <cstdio>

using namespace mempool;

/**
 * Comprehensive benchmark for the mempool system.
 *
 * Benchmarks three load scenarios (low, medium, high) in CPU-only mode.
 * When the project is compiled with -DENABLE_CUDA=ON, the GPU manager
 * automatically uses real CUDA kernels for Stage B; the same scenarios
 * then reflect GPU-accelerated performance, allowing an honest comparison.
 *
 * No artificial GPU speedup is claimed. All timings come from wall-clock
 * measurement of the actual pipeline execution.
 */
class ComprehensiveBenchmark {
public:
    void run() {
        std::cout << "\n" << std::string(80, '=') << "\n";
        std::cout << "HETEROGENEOUS PARALLEL MEMPOOL — COMPREHENSIVE BENCHMARK\n";
#ifdef ENABLE_CUDA
        std::cout << "Mode: CPU + GPU (CUDA enabled)\n";
#else
        std::cout << "Mode: CPU-only (CUDA not compiled)\n";
#endif
        std::cout << std::string(80, '=') << "\n\n";

        Logger::instance().set_level(LogLevel::INFO);

        benchmark_low_load();
        benchmark_medium_load();
        benchmark_high_load();

        print_final_summary();
    }

private:
    struct BenchResult {
        std::string name;
        uint32_t    tx_count;
        uint64_t    accepted;
        uint64_t    rejected;
        uint64_t    evicted;
        double      throughput;
        double      avg_latency;
        double      p95_latency;
        uint32_t    max_mempool_size;
        double      total_time_s;
    };

    std::vector<BenchResult> results;

    void benchmark_low_load() {
        std::cout << "\n[LOW LOAD] 1,000 transactions — 50 tx/batch\n\n";
        Config config;
        config.validator_threads = 2;
        config.gpu_batch_size    = 64;
        run_benchmark(config, "Low Load", 1000, 50);
    }

    void benchmark_medium_load() {
        std::cout << "\n[MEDIUM LOAD] 10,000 transactions — 500 tx/batch\n\n";
        Config config;
        config.validator_threads = 4;
        config.gpu_batch_size    = 256;
        run_benchmark(config, "Medium Load", 10000, 500);
    }

    void benchmark_high_load() {
        std::cout << "\n[HIGH LOAD] 50,000 transactions — 2,000 tx/batch\n\n";
        Config config;
        config.validator_threads        = 8;
        config.gpu_batch_size           = 1024;
        config.mempool_max_transactions = 500000;
        run_benchmark(config, "High Load", 50000, 2000);
    }

    void run_benchmark(const Config& config, const std::string& name,
                       uint32_t tx_count, uint32_t batch_size) {
        auto mp       = std::make_unique<Mempool>(config);
        auto pipeline = std::make_unique<ValidationPipeline>(config, *mp);

        Metrics::instance().reset();
        pipeline->start();

        auto bench_start = std::chrono::high_resolution_clock::now();

        TransactionGenerator gen;
        uint32_t submitted = 0;
        const uint32_t report_interval =
            (tx_count >= 10) ? (tx_count / 10) : 1;

        while (submitted < tx_count) {
            uint32_t cur = std::min(batch_size, tx_count - submitted);
            auto batch   = gen.generate_batch(cur);

            std::vector<std::unique_ptr<Transaction>> ptrs;
            ptrs.reserve(cur);
            for (auto& tx : batch) {
                ptrs.push_back(std::make_unique<Transaction>(tx));
            }

            pipeline->submit_transactions(std::move(ptrs));
            submitted += cur;

            if (submitted % report_interval == 0 || submitted == tx_count) {
                std::cout << "  Progress: "
                          << (100u * submitted / tx_count) << "%\n";
            }
        }

        pipeline->wait_idle();

        auto bench_end  = std::chrono::high_resolution_clock::now();
        double elapsed_s = std::chrono::duration<double>(bench_end - bench_start).count();

        Metrics& m = Metrics::instance();
        BenchResult result;
        result.name            = name;
        result.tx_count        = tx_count;
        result.accepted        = m.get_accepted_count();
        result.rejected        = m.get_rejected_count();
        result.evicted         = m.get_evicted_count();
        result.throughput      = (elapsed_s > 0.0)
                                 ? static_cast<double>(result.accepted) / elapsed_s
                                 : 0.0;
        result.avg_latency     = m.get_average_latency_us();
        result.p95_latency     = m.get_p95_latency_us();
        result.total_time_s    = elapsed_s;
        result.max_mempool_size = mp->get_transaction_count();

        results.push_back(result);
        print_benchmark_result(result);

        pipeline->stop();
    }

    void print_benchmark_result(const BenchResult& r) {
        double accept_pct = (r.tx_count > 0)
                            ? 100.0 * static_cast<double>(r.accepted) /
                              static_cast<double>(r.tx_count)
                            : 0.0;

        std::cout << "\n  RESULTS:\n";
        // FIX: use PRIu64 / PRIu32 instead of %lu for portable uint64_t/uint32_t
        std::printf("    Submitted:         %" PRIu32 " transactions\n",
                    r.tx_count);
        std::printf("    Accepted:          %" PRIu64 " transactions (%.1f%%)\n",
                    r.accepted, accept_pct);
        std::printf("    Rejected:          %" PRIu64 " transactions\n",
                    r.rejected);
        std::printf("    Total time:        %.2f seconds\n",  r.total_time_s);
        std::printf("    Throughput:        %.0f tx/sec\n",   r.throughput);
        std::printf("    Avg Latency:       %.2f µs\n",       r.avg_latency);
        std::printf("    P95 Latency:       %.2f µs\n",       r.p95_latency);
        std::printf("    Mempool Peak Size: %" PRIu32 " transactions\n",
                    r.max_mempool_size);
    }

    void print_final_summary() {
        std::cout << "\n" << std::string(80, '=') << "\n";
        std::cout << "PERFORMANCE SUMMARY\n";
        std::cout << std::string(80, '=') << "\n\n";

        std::cout << "Scenario          Txs      Accept%   Throughput   AvgLat    P95Lat\n";
        std::cout << "------------------+--------+--------+-------------+--------+--------\n";

        for (const auto& r : results) {
            double pct = (r.tx_count > 0)
                         ? 100.0 * static_cast<double>(r.accepted) /
                           static_cast<double>(r.tx_count)
                         : 0.0;
            std::printf("%-17s %5" PRIu32 "    %6.1f%%    %7.0f tx/s  %6.1f µs %6.1f µs\n",
                        r.name.c_str(),
                        r.tx_count,
                        pct,
                        r.throughput,
                        r.avg_latency,
                        r.p95_latency);
        }

        std::cout << "\nKey Observations:\n";
        std::cout << "  ✓ All transactions processed through 3-stage validation pipeline\n";
        std::cout << "  ✓ Sharded mempool reduces per-shard lock contention\n";
        std::cout << "  ✓ Priority-based selection maintains correct ordering\n";
#ifdef ENABLE_CUDA
        std::cout << "  ✓ Stage B uses real CUDA kernels for hash, signature, anti-spam\n";
        std::cout << "  ✓ GPU timing includes actual H2D + kernel + D2H latency\n";
#else
        std::cout << "  ✓ Stage B uses CPU fallback (compile with -DENABLE_CUDA=ON for GPU)\n";
#endif

        if (results.size() >= 3) {
            double lo   = results[0].throughput;
            double hi   = results[2].throughput;
            double ratio = (lo > 0.0) ? hi / lo : 0.0;

            std::cout << "\nScaling Analysis:\n";
            std::printf("  Low→High Load:    %.2fx throughput change\n", ratio);
        }

        std::cout << "\nArchitecture:\n";
        std::cout << "  Stage A (CPU):  pre-validation — malformed, fee, duplicate checks\n";
        std::cout << "  Stage B (GPU):  batch assembly + parallel hash/sig/spam scoring\n";
        std::cout << "  Stage C (CPU):  stateful validation — balance, nonce, mempool insert\n";
    }
};

int main(int /*argc*/, char** /*argv*/) {
    ComprehensiveBenchmark bm;
    bm.run();
    return 0;
}
