#pragma once

#include <cstdint>
#include <chrono>
#include <map>
#include <string>
#include <sstream>
#include <mutex>
#include <vector>

namespace mempool {

/**
 * Singleton metrics collector for the mempool system.
 *
 * Thread-safety contract
 * ----------------------
 * All public methods lock metrics_mutex on entry.
 * All private _unlocked() helpers assume the caller already holds
 * metrics_mutex; they must never be called without the lock.
 * public methods must never call other public methods (which would
 * try to re-acquire the non-recursive mutex → deadlock).
 */
class Metrics {
public:
    static Metrics& instance();

    // ---- Counters ----
    void inc_ingested_transactions(uint32_t count = 1);
    void inc_rejected_transactions(uint32_t count = 1);
    void inc_accepted_transactions(uint32_t count = 1);
    void inc_evicted_transactions(uint32_t count = 1);
    void inc_gpu_batches(uint32_t count = 1);

    // ---- Timing records ----
    void record_stage_a_time(std::chrono::nanoseconds ns);
    void record_stage_b_time(std::chrono::nanoseconds ns);
    void record_stage_c_time(std::chrono::nanoseconds ns);
    void record_total_latency(std::chrono::nanoseconds ns);
    void record_gpu_kernel_time(std::chrono::nanoseconds ns);
    void record_h2d_time(std::chrono::nanoseconds ns);
    void record_d2h_time(std::chrono::nanoseconds ns);

    // ---- Gauge updates ----
    void set_mempool_size(uint64_t size);
    void set_queue_depth(uint32_t depth);
    void set_gpu_batch_size(uint32_t size);

    // ---- Reports ----
    void print_summary();
    void print_json_summary();
    std::string get_csv_line();

    // ---- Reset ----
    void reset();

    // ---- Accessors (each acquires its own lock) ----
    uint64_t get_ingested_count() const;
    uint64_t get_accepted_count() const;
    uint64_t get_rejected_count() const;
    uint64_t get_evicted_count() const;
    double   get_average_latency_us() const;
    double   get_p95_latency_us() const;
    double   get_throughput_tps() const;

private:
    Metrics();

    // ---- Raw counters ----
    uint64_t ingested    = 0;
    uint64_t rejected    = 0;
    uint64_t accepted    = 0;
    uint64_t evicted     = 0;
    uint64_t gpu_batches = 0;

    // ---- Latency tracking (nanoseconds) ----
    std::vector<uint64_t> latency_samples;
    uint64_t total_latency_ns    = 0;
    uint64_t stage_a_total_ns    = 0;
    uint64_t stage_b_total_ns    = 0;
    uint64_t stage_c_total_ns    = 0;
    uint64_t gpu_kernel_total_ns = 0;
    uint64_t h2d_total_ns        = 0;
    uint64_t d2h_total_ns        = 0;

    // ---- Gauges ----
    uint64_t current_mempool_size   = 0;
    uint32_t current_queue_depth    = 0;
    uint32_t current_gpu_batch_size = 0;

    // ---- State ----
    std::chrono::system_clock::time_point start_time;
    mutable std::mutex metrics_mutex;

    // ---- Private helpers (caller MUST hold metrics_mutex) ----
    double compute_percentile_unlocked(double percentile) const;
    double get_average_latency_us_unlocked() const;
    double get_p95_latency_us_unlocked() const;

    std::string get_timestamp() const;
};

}  // namespace mempool
