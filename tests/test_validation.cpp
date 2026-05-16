#include "../include/validation_pipeline.h"
#include "../include/mempool.h"
#include "../include/transaction.h"
#include "../include/metrics.h"
#include <iostream>
#include <cassert>
#include <thread>
#include <chrono>

using namespace mempool;

void test_validation_pipeline_flow() {
    std::cout << "Test: Validation pipeline flow... ";
    Config config;
    config.validator_threads = 2;

    Mempool mempool(config);
    ValidationPipeline pipeline(config, mempool);

    Metrics::instance().reset();
    pipeline.start();

    // Submit a single transaction
    auto tx = std::make_unique<Transaction>();
    tx->id = 1;
    tx->sender_account = 100;
    tx->receiver_account = 200;
    tx->amount = 100;
    tx->fee = 10;
    tx->size_bytes = 200;

    pipeline.submit_transaction(std::move(tx));

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    assert(Metrics::instance().get_ingested_count() == 1);
    assert(Metrics::instance().get_accepted_count() > 0 ||
           Metrics::instance().get_rejected_count() > 0);

    pipeline.stop();
    std::cout << "PASS\n";
}

void test_batch_submission() {
    std::cout << "Test: Batch transaction submission... ";
    Config config;
    config.validator_threads = 2;

    Mempool mempool(config);
    ValidationPipeline pipeline(config, mempool);

    Metrics::instance().reset();
    pipeline.start();

    // Generate and submit batch
    TransactionGenerator gen;
    std::vector<std::unique_ptr<Transaction>> batch;
    for (int i = 0; i < 10; ++i) {
        auto tx = std::make_unique<Transaction>(gen.generate());
        batch.push_back(std::move(tx));
    }

    pipeline.submit_transactions(std::move(batch));

    // Wait for processing
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    assert(Metrics::instance().get_ingested_count() == 10);

    pipeline.stop();
    std::cout << "PASS\n";
}

void test_validation_stages() {
    std::cout << "Test: Three-stage validation... ";
    Config config;
    config.validator_threads = 1;
    config.min_fee = 1;
    config.max_tx_size = 5000;

    Mempool mempool(config);
    ValidationPipeline pipeline(config, mempool);

    Metrics::instance().reset();
    pipeline.start();

    // Valid transaction
    auto valid_tx = std::make_unique<Transaction>();
    valid_tx->id = 1;
    valid_tx->sender_account = 100;
    valid_tx->receiver_account = 200;
    valid_tx->amount = 100;
    valid_tx->fee = 10;
    valid_tx->size_bytes = 200;

    // Invalid transaction (insufficient fee)
    auto invalid_tx = std::make_unique<Transaction>();
    invalid_tx->id = 2;
    invalid_tx->sender_account = 101;
    invalid_tx->receiver_account = 201;
    invalid_tx->amount = 100;
    invalid_tx->fee = 0;  // Too low
    invalid_tx->size_bytes = 200;

    pipeline.submit_transaction(std::move(valid_tx));
    pipeline.submit_transaction(std::move(invalid_tx));

    pipeline.wait_idle();

    assert(Metrics::instance().get_ingested_count() == 2);
    assert(Metrics::instance().get_accepted_count() >= 1);

    pipeline.stop();
    std::cout << "PASS\n";
}

int main() {
    std::cout << "=== Validation Pipeline Tests ===\n\n";

    test_validation_pipeline_flow();
    test_batch_submission();
    test_validation_stages();

    std::cout << "\n=== All validation tests passed! ===\n";
    return 0;
}
