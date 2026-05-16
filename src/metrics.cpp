#include "../include/metrics.h"
#include <iostream>
#include <iomanip>
#include <algorithm>
#include <chrono>
#include <sstream>

namespace mempool {

Metrics::Metrics() {
    start_time = std::chrono::system_clock::now();
}

Metrics& Metrics::instance() {
    static Metrics metrics;
    return metrics;
}

// ============================================================================
// Counter increments
// ============================================================================

void Metrics::inc_ingested_transactions(uint32_t count) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    ingested += count;
}

void Metrics::inc_rejected_transactions(uint32_t count) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    rejected += count;
}

void Metrics::inc_accepted_transactions(uint32_t count) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    accepted += count;
}

void Metrics::inc_evicted_transactions(uint32_t count) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    evicted += count;
}

void Metrics::inc_gpu_batches(uint32_t count) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    gpu_batches += count;
}

// ============================================================================
// Timing records
// ============================================================================

void Metrics::record_stage_a_time(std::chrono::nanoseconds ns) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    stage_a_total_ns += static_cast<uint64_t>(ns.count());
}

void Metrics::record_stage_b_time(std::chrono::nanoseconds ns) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    stage_b_total_ns += static_cast<uint64_t>(ns.count());
}

void Metrics::record_stage_c_time(std::chrono::nanoseconds ns) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    stage_c_total_ns += static_cast<uint64_t>(ns.count());
}

void Metrics::record_total_latency(std::chrono::nanoseconds ns) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    uint64_t v = static_cast<uint64_t>(ns.count());
    total_latency_ns += v;
    latency_samples.push_back(v);
}

void Metrics::record_gpu_kernel_time(std::chrono::nanoseconds ns) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    gpu_kernel_total_ns += static_cast<uint64_t>(ns.count());
}

void Metrics::record_h2d_time(std::chrono::nanoseconds ns) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    h2d_total_ns += static_cast<uint64_t>(ns.count());
}

void Metrics::record_d2h_time(std::chrono::nanoseconds ns) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    d2h_total_ns += static_cast<uint64_t>(ns.count());
}

// ============================================================================
// Gauge updates
// ============================================================================

void Metrics::set_mempool_size(uint64_t size) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    current_mempool_size = size;
}

void Metrics::set_queue_depth(uint32_t depth) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    current_queue_depth = depth;
}

void Metrics::set_gpu_batch_size(uint32_t size) {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    current_gpu_batch_size = size;
}

// ============================================================================
// Private unlocked helpers — caller MUST hold metrics_mutex
// ============================================================================

double Metrics::compute_percentile_unlocked(double percentile) const {
    if (latency_samples.empty()) return 0.0;

    std::vector<uint64_t> sorted = latency_samples;
    std::sort(sorted.begin(), sorted.end());

    size_t index = static_cast<size_t>(sorted.size() * percentile / 100.0);
    if (index >= sorted.size()) index = sorted.size() - 1;

    return sorted[index] / 1000.0;  // nanoseconds → microseconds
}

double Metrics::get_average_latency_us_unlocked() const {
    if (ingested == 0) return 0.0;
    return static_cast<double>(total_latency_ns) / 1000.0 / static_cast<double>(ingested);
}

double Metrics::get_p95_latency_us_unlocked() const {
    return compute_percentile_unlocked(95.0);
}

// ============================================================================
// Public accessors — each acquires the lock, then calls the unlocked helper
// ============================================================================

uint64_t Metrics::get_ingested_count() const {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    return ingested;
}

uint64_t Metrics::get_accepted_count() const {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    return accepted;
}

uint64_t Metrics::get_rejected_count() const {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    return rejected;
}

uint64_t Metrics::get_evicted_count() const {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    return evicted;
}

double Metrics::get_average_latency_us() const {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    return get_average_latency_us_unlocked();
}

double Metrics::get_p95_latency_us() const {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    // FIX: was calling compute_percentile() which tried to re-lock → deadlock.
    // Now calls the unlocked variant directly.
    return get_p95_latency_us_unlocked();
}

double Metrics::get_throughput_tps() const {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    auto now        = std::chrono::system_clock::now();
    auto elapsed_ns = static_cast<double>((now - start_time).count());
    if (elapsed_ns <= 0.0) return 0.0;
    return (static_cast<double>(accepted) * 1e9) / elapsed_ns;
}

// ============================================================================
// Reports
// ============================================================================

void Metrics::print_summary() {
    // Extract every value inside a single lock scope, then print outside.
    // This prevents any nested-lock deadlock and keeps I/O outside the lock.
    double   avg_latency_us;
    double   p95_latency_us;
    uint64_t now_ns;
    uint64_t ingested_count;
    uint64_t accepted_count;
    uint64_t rejected_count;
    uint64_t evicted_count;
    uint64_t gpu_batches_count;
    uint64_t mempool_size_count;
    uint64_t stage_a_ns;
    uint64_t stage_b_ns;
    uint64_t stage_c_ns;
    uint64_t gpu_kernel_ns;
    uint64_t h2d_ns;
    uint64_t d2h_ns;

    {
        std::unique_lock<std::mutex> lock(metrics_mutex);
        auto now = std::chrono::system_clock::now();
        now_ns   = static_cast<uint64_t>((now - start_time).count());

        ingested_count    = ingested;
        accepted_count    = accepted;
        rejected_count    = rejected;
        evicted_count     = evicted;
        gpu_batches_count = gpu_batches;
        mempool_size_count = current_mempool_size;
        stage_a_ns        = stage_a_total_ns;
        stage_b_ns        = stage_b_total_ns;
        stage_c_ns        = stage_c_total_ns;
        gpu_kernel_ns     = gpu_kernel_total_ns;
        h2d_ns            = h2d_total_ns;
        d2h_ns            = d2h_total_ns;

        // Use unlocked helpers — lock is already held
        avg_latency_us = get_average_latency_us_unlocked();
        p95_latency_us = get_p95_latency_us_unlocked();
    }
    // Lock released — safe to do I/O

    double elapsed_s = static_cast<double>(now_ns) / 1e9;
    double throughput = (elapsed_s > 0.0)
                        ? static_cast<double>(accepted_count) / elapsed_s
                        : 0.0;
    double accept_pct = (ingested_count > 0)
                        ? 100.0 * static_cast<double>(accepted_count) /
                          static_cast<double>(ingested_count)
                        : 0.0;

    std::cout << "\n=== MEMPOOL METRICS SUMMARY ===\n";
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Elapsed time:          " << elapsed_s              << " s\n";
    std::cout << "Total ingested:        " << ingested_count         << " transactions\n";
    std::cout << "Total accepted:        " << accepted_count         << " transactions\n";
    std::cout << "Total rejected:        " << rejected_count         << " transactions\n";
    std::cout << "Total evicted:         " << evicted_count          << " transactions\n";
    std::cout << "Acceptance rate:       " << accept_pct             << "%\n";
    std::cout << "Throughput:            " << throughput             << " tx/s\n";
    std::cout << std::setprecision(3);
    std::cout << "Average latency:       " << avg_latency_us         << " µs\n";
    std::cout << "P95 latency:           " << p95_latency_us         << " µs\n";
    std::cout << std::setprecision(2);
    std::cout << "GPU batches processed: " << gpu_batches_count      << "\n";
    std::cout << "Current mempool size:  " << mempool_size_count     << " transactions\n";
    std::cout << "\nStage Timings:\n";
    std::cout << "  Stage A (pre-val):   " << (stage_a_ns    / 1e6) << " ms total\n";
    std::cout << "  Stage B (GPU batch): " << (stage_b_ns    / 1e6) << " ms total\n";
    std::cout << "  Stage C (stateful):  " << (stage_c_ns    / 1e6) << " ms total\n";
    std::cout << "  GPU kernel:          " << (gpu_kernel_ns / 1e6) << " ms total\n";
    std::cout << "  H2D transfer:        " << (h2d_ns        / 1e6) << " ms total\n";
    std::cout << "  D2H transfer:        " << (d2h_ns        / 1e6) << " ms total\n";
    std::cout << "================================\n\n";
}

void Metrics::print_json_summary() {
    double   avg_latency_us;
    double   p95_latency_us;
    uint64_t now_ns;
    uint64_t ingested_count;
    uint64_t accepted_count;
    uint64_t rejected_count;
    uint64_t evicted_count;
    uint64_t gpu_batches_count;
    uint64_t mempool_size_count;

    {
        std::unique_lock<std::mutex> lock(metrics_mutex);
        auto now = std::chrono::system_clock::now();
        now_ns   = static_cast<uint64_t>((now - start_time).count());

        ingested_count     = ingested;
        accepted_count     = accepted;
        rejected_count     = rejected;
        evicted_count      = evicted;
        gpu_batches_count  = gpu_batches;
        mempool_size_count = current_mempool_size;

        avg_latency_us = get_average_latency_us_unlocked();
        p95_latency_us = get_p95_latency_us_unlocked();
    }

    double elapsed_s = static_cast<double>(now_ns) / 1e9;
    double throughput = (elapsed_s > 0.0)
                        ? static_cast<double>(accepted_count) / elapsed_s
                        : 0.0;

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "{\n";
    std::cout << "  \"timestamp\": \""        << get_timestamp()     << "\",\n";
    std::cout << "  \"elapsed_seconds\": "    << elapsed_s           << ",\n";
    std::cout << "  \"ingested\": "           << ingested_count      << ",\n";
    std::cout << "  \"accepted\": "           << accepted_count      << ",\n";
    std::cout << "  \"rejected\": "           << rejected_count      << ",\n";
    std::cout << "  \"evicted\": "            << evicted_count       << ",\n";
    std::cout << "  \"throughput_tps\": "     << throughput          << ",\n";
    std::cout << std::setprecision(3);
    std::cout << "  \"avg_latency_us\": "     << avg_latency_us      << ",\n";
    std::cout << "  \"p95_latency_us\": "     << p95_latency_us      << ",\n";
    std::cout << std::setprecision(0);
    std::cout << "  \"gpu_batches\": "        << gpu_batches_count   << ",\n";
    std::cout << "  \"mempool_size\": "       << mempool_size_count  << "\n";
    std::cout << "}\n";
}

std::string Metrics::get_csv_line() {
    // FIX: the original called get_average_latency_us() and get_p95_latency_us()
    // while already holding metrics_mutex → deadlock on non-recursive mutex.
    // Now we extract all values inside a single lock and use unlocked helpers.
    double   avg_us;
    double   p95_us;
    uint64_t ingested_count;
    uint64_t accepted_count;
    uint64_t rejected_count;
    double   elapsed_s;

    {
        std::unique_lock<std::mutex> lock(metrics_mutex);
        auto now       = std::chrono::system_clock::now();
        auto elapsed_n = static_cast<double>((now - start_time).count());
        elapsed_s      = elapsed_n / 1e9;

        ingested_count = ingested;
        accepted_count = accepted;
        rejected_count = rejected;

        avg_us = get_average_latency_us_unlocked();
        p95_us = get_p95_latency_us_unlocked();
    }

    double throughput = (elapsed_s > 0.0)
                        ? static_cast<double>(accepted_count) / elapsed_s
                        : 0.0;

    std::ostringstream ss;
    ss << std::fixed << std::setprecision(2);
    ss << elapsed_s      << ","
       << ingested_count << ","
       << accepted_count << ","
       << rejected_count << ","
       << throughput     << ","
       << avg_us         << ","
       << p95_us         << ","
       << current_mempool_size;

    return ss.str();
}

void Metrics::reset() {
    std::unique_lock<std::mutex> lock(metrics_mutex);
    ingested = rejected = accepted = evicted = gpu_batches = 0;
    total_latency_ns = stage_a_total_ns = stage_b_total_ns = 0;
    stage_c_total_ns = gpu_kernel_total_ns = h2d_total_ns = d2h_total_ns = 0;
    current_mempool_size = current_queue_depth = current_gpu_batch_size = 0;
    latency_samples.clear();
    start_time = std::chrono::system_clock::now();
}

std::string Metrics::get_timestamp() const {
    auto now      = std::chrono::system_clock::now();
    auto duration = now.time_since_epoch();
    return std::to_string(duration.count());
}

}  // namespace mempool
