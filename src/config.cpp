#include "../include/config.h"
#include <sstream>

namespace mempool {

Config::Config() = default;

std::string Config::to_string() const {
    std::ostringstream ss;
    ss << "Config{\n";
    ss << "  execution_mode: " << (int)execution_mode << "\n";
    ss << "  mempool_max_transactions: " << mempool_max_transactions << "\n";
    ss << "  mempool_max_bytes: " << mempool_max_bytes << "\n";
    ss << "  num_shards: " << num_shards << "\n";
    ss << "  gpu_batch_size: " << gpu_batch_size << "\n";
    ss << "  validator_threads: " << validator_threads << "\n";
    ss << "  block_target_size: " << block_target_size << "\n";
    ss << "}";
    return ss.str();
}

}  // namespace mempool
