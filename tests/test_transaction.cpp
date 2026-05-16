#include "../include/transaction.h"
#include "../include/blockchain_utils.h"
#include <iostream>
#include <cassert>

using namespace mempool;

void test_transaction_creation() {
    std::cout << "Test: Transaction creation... ";
    Transaction tx;
    tx.id = 1;
    tx.sender_account = 100;
    tx.receiver_account = 200;
    tx.amount = 1000;
    tx.fee = 10;
    tx.nonce = 5;

    assert(tx.id == 1);
    assert(tx.sender_account == 100);
    assert(tx.amount == 1000);
    std::cout << "PASS\n";
}

void test_transaction_priority() {
    std::cout << "Test: Transaction priority calculation... ";
    Transaction tx1, tx2;

    tx1.fee = 100;
    tx1.size_bytes = 1000;
    tx1.anti_spam_score = 0.8f;

    tx2.fee = 50;
    tx2.size_bytes = 500;
    tx2.anti_spam_score = 0.5f;

    tx1.fee_per_byte = 100.0f / 1000;
    tx2.fee_per_byte = 50.0f / 500;

    assert(tx1.get_priority() > tx2.get_priority());
    std::cout << "PASS\n";
}

void test_transaction_generator() {
    std::cout << "Test: Transaction generator... ";
    TransactionGenerator gen(12345);
    gen.set_account_range(1, 1000);
    gen.set_amount_range(1, 10000);
    gen.set_fee_range(1, 100);

    auto txs = gen.generate_batch(10);
    assert(txs.size() == 10);

    for (const auto& tx : txs) {
        assert(tx.sender_account >= 1 && tx.sender_account <= 1000);
        assert(tx.amount >= 1 && tx.amount <= 10000);
        assert(tx.fee >= 1 && tx.fee <= 100);
        (void)tx;  // suppress unused-variable warning on some compilers
    }

    std::cout << "PASS\n";
}

void test_blockchain_utils() {
    std::cout << "Test: Blockchain utilities... ";

    // Test hashing
    uint8_t data1[] = {1, 2, 3, 4, 5};
    uint8_t data2[] = {1, 2, 3, 4, 6};

    uint64_t hash1 = BlockchainUtils::compute_hash(data1, 5);
    uint64_t hash2 = BlockchainUtils::compute_hash(data2, 5);
    assert(hash1 != hash2);
    (void)hash1; (void)hash2;

    float score = BlockchainUtils::compute_anti_spam_score(100, 1000, 50);
    assert(score >= 0.0f && score <= 1.0f);
    (void)score;

    std::cout << "PASS\n";
}

int main() {
    std::cout << "=== Transaction Tests ===\n\n";

    test_transaction_creation();
    test_transaction_priority();
    test_transaction_generator();
    test_blockchain_utils();

    std::cout << "\n=== All tests passed! ===\n";
    return 0;
}
