#include "../include/mempool.h"
#include "../include/transaction.h"
#include <iostream>
#include <cassert>

using namespace mempool;

void test_mempool_insert() {
    std::cout << "Test: Mempool insert... ";
    Config config;
    Mempool mempool(config);

    auto tx = std::make_unique<Transaction>();
    tx->id = 1;
    tx->sender_account = 100;
    tx->receiver_account = 200;
    tx->amount = 1000;
    tx->fee = 10;
    tx->size_bytes = 200;

    assert(mempool.insert(std::move(tx)));
    assert(mempool.get_transaction_count() == 1);

    std::cout << "PASS\n";
}

void test_mempool_duplicate() {
    std::cout << "Test: Mempool duplicate detection... ";
    Config config;
    Mempool mempool(config);

    auto tx1 = std::make_unique<Transaction>();
    tx1->id = 1;
    tx1->size_bytes = 200;

    auto tx2 = std::make_unique<Transaction>();
    tx2->id = 1;  // Same ID
    tx2->size_bytes = 200;

    assert(mempool.insert(std::move(tx1)));
    assert(!mempool.insert(std::move(tx2)));  // Should reject duplicate

    std::cout << "PASS\n";
}

void test_mempool_selection() {
    std::cout << "Test: Mempool block selection... ";
    Config config;
    Mempool mempool(config);

    // Insert transactions with varying priorities
    for (int i = 0; i < 10; ++i) {
        auto tx = std::make_unique<Transaction>();
        tx->id = i;
        tx->fee = 10 + i * 10;
        tx->size_bytes = 200;
        tx->fee_per_byte = tx->fee / 200.0f;
        mempool.insert(std::move(tx));
    }

    auto selected = mempool.select_for_block(5);
    assert(selected.size() == 5);

    // Verify they're sorted by priority
    for (size_t i = 1; i < selected.size(); ++i) {
        assert(selected[i-1]->get_priority() >= selected[i]->get_priority());
    }

    std::cout << "PASS\n";
}

void test_mempool_capacity() {
    std::cout << "Test: Mempool capacity limit... ";
    Config config;
    config.mempool_max_transactions = 5;

    Mempool mempool(config);

    // Insert up to capacity
    for (int i = 0; i < 5; ++i) {
        auto tx = std::make_unique<Transaction>();
        tx->id = i;
        tx->size_bytes = 200;
        assert(mempool.insert(std::move(tx)));
    }

    // Should be at capacity
    assert(mempool.is_at_capacity());

    std::cout << "PASS\n";
}

void test_mempool_shard_distribution() {
    std::cout << "Test: Mempool shard distribution... ";
    Config config;
    config.num_shards = 8;
    Mempool mempool(config);

    // Insert transactions across shards
    for (int i = 0; i < 100; ++i) {
        auto tx = std::make_unique<Transaction>();
        tx->id = i;
        tx->size_bytes = 200;
        mempool.insert(std::move(tx));
    }

    auto occupancy = mempool.get_shard_occupancy();
    assert(occupancy.size() == 8);

    uint32_t total = 0;
    for (auto count : occupancy) {
        total += count;
    }
    assert(total == 100);

    std::cout << "PASS\n";
}

int main() {
    std::cout << "=== Mempool Tests ===\n\n";

    test_mempool_insert();
    test_mempool_duplicate();
    test_mempool_selection();
    test_mempool_capacity();
    test_mempool_shard_distribution();

    std::cout << "\n=== All mempool tests passed! ===\n";
    return 0;
}
