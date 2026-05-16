#include <cuda_runtime.h>
#include <cstdio>
#include <cstdlib>

// Simple CUDA error checking macro
#define CUDA_CHECK(call) \
    do { \
        cudaError_t err = (call); \
        if (err != cudaSuccess) { \
            fprintf(stderr, "CUDA error at %s:%d: %s\n", __FILE__, __LINE__, cudaGetErrorString(err)); \
            exit(1); \
        } \
    } while (0)

/**
 * GPU KERNEL 1: Batch Hash Computation
 * Computes content hash for each transaction in parallel
 * 
 * Inputs:
 *   - d_tx_ids: array of transaction IDs (64-bit)
 *   - d_signatures: array of signatures (raw bytes)
 *   - sig_length: length of each signature in bytes
 *   - batch_size: number of transactions
 * 
 * Outputs:
 *   - d_hashes: array of computed hashes
 */
__global__ void kernel_batch_hash(
    uint64_t* d_tx_ids,
    uint8_t* d_signatures,
    uint32_t sig_length,
    uint32_t batch_size,
    uint64_t* d_hashes)
{
    uint32_t tx_idx = blockIdx.x * blockDim.x + threadIdx.x;
    
    if (tx_idx >= batch_size) {
        return;
    }
    
    // Simple hash: combine tx_id and signature bytes
    uint64_t hash = d_tx_ids[tx_idx];
    
    // XOR with signature bytes to create content-dependent hash
    uint8_t* sig_ptr = d_signatures + (tx_idx * sig_length);
    for (uint32_t i = 0; i < sig_length; i++) {
        hash ^= (((uint64_t)sig_ptr[i]) << ((i % 8) * 8));
    }
    
    // Mix bits for better distribution
    hash = hash ^ (hash >> 33);
    hash = hash * 0xff51afd7ed558ccd;
    hash = hash ^ (hash >> 33);
    
    d_hashes[tx_idx] = hash;
}

/**
 * GPU KERNEL 2: Batch Signature Verification
 * Performs signature validation for each transaction in parallel
 * Simulates real crypto verification work
 * 
 * Inputs:
 *   - d_tx_ids: array of transaction IDs
 *   - d_signatures: array of signatures (raw bytes)
 *   - sig_length: length of each signature
 *   - batch_size: number of transactions
 *   - d_public_keys: array of public keys (simulated)
 * 
 * Outputs:
 *   - d_validation_scores: signature validity scores (0-100)
 */
__global__ void kernel_batch_validate(
    uint64_t* d_tx_ids,
    uint8_t* d_signatures,
    uint32_t sig_length,
    uint32_t batch_size,
    uint8_t* d_public_keys,
    uint32_t key_length,
    uint32_t* d_validation_scores)
{
    uint32_t tx_idx = blockIdx.x * blockDim.x + threadIdx.x;
    
    if (tx_idx >= batch_size) {
        return;
    }
    
    // Simulate signature verification
    // Real implementation would use ECDSA/EdDSA verification
    uint64_t tx_id = d_tx_ids[tx_idx];
    
    uint8_t* sig = d_signatures + (tx_idx * sig_length);
    uint8_t* key = d_public_keys + (tx_idx * key_length);
    
    // Checksum-based validation (simplified)
    uint32_t sig_checksum = 0;
    for (uint32_t i = 0; i < sig_length; i++) {
        sig_checksum += sig[i];
    }
    
    uint32_t key_checksum = 0;
    for (uint32_t i = 0; i < key_length; i++) {
        key_checksum += key[i];
    }
    
    // Score based on checksums and tx_id (deterministic simulation)
    uint32_t score = ((sig_checksum ^ key_checksum) % 100);
    
    // Transactions with favorable properties get higher scores
    if ((tx_id ^ sig_checksum) % 7 == 0) {
        score = score * 101 / 100;  // Boost to max 100
    }
    
    d_validation_scores[tx_idx] = (score <= 100) ? score : 100;
}

/**
 * GPU KERNEL 3: Anti-Spam Scoring
 * Computes anti-spam score for each transaction in parallel
 * Detects patterns indicative of spam or denial-of-service attacks
 * 
 * Inputs:
 *   - d_sender_accounts: sender account IDs
 *   - d_amounts: transaction amounts
 *   - d_fees: transaction fees
 *   - batch_size: number of transactions
 * 
 * Outputs:
 *   - d_anti_spam_scores: anti-spam scores (0.0 = spam, 1.0 = legitimate)
 */
__global__ void kernel_batch_anti_spam(
    uint64_t* d_sender_accounts,
    uint64_t* d_amounts,
    uint64_t* d_fees,
    uint32_t batch_size,
    float* d_anti_spam_scores)
{
    uint32_t tx_idx = blockIdx.x * blockDim.x + threadIdx.x;
    
    if (tx_idx >= batch_size) {
        return;
    }
    
    uint64_t sender = d_sender_accounts[tx_idx];
    uint64_t amount = d_amounts[tx_idx];
    uint64_t fee = d_fees[tx_idx];
    
    // Compute anti-spam score based on transaction characteristics
    float score = 1.0f;  // Start with legitimate
    
    // Check 1: Dust amounts (very small amounts)
    if (amount < 1000 && amount > 0) {
        score -= 0.2f;  // Reduce score for dust
    }
    
    // Check 2: Zero-fee transactions (potential spam)
    if (fee == 0) {
        score -= 0.3f;
    }
    
    // Check 3: Gas efficiency (fee to amount ratio)
    if (amount > 0) {
        float fee_ratio = (float)fee / (float)amount;
        if (fee_ratio > 0.5f) {
            score -= 0.1f;  // Unusual fee structure
        }
    }
    
    // Check 4: Account reputation based on sender ID entropy
    // Accounts with more entropy in ID are considered higher risk
    uint64_t sender_entropy = sender;
    sender_entropy ^= (sender_entropy >> 33);
    sender_entropy = sender_entropy * 0xff51afd7ed558ccd;
    uint32_t bit_count = __popcll(sender_entropy);
    
    if (bit_count > 40) {
        score -= 0.1f;  // High entropy sender is slightly suspicious
    }
    
    // Clamp score to [0.0, 1.0]
    if (score < 0.0f) score = 0.0f;
    if (score > 1.0f) score = 1.0f;
    
    d_anti_spam_scores[tx_idx] = score;
}

/**
 * Host function to dispatch batch hash computation
 * Allocates device memory, launches kernel, and retrieves results
 */
extern "C" void gpu_compute_batch_hashes(
    const uint64_t* h_tx_ids,
    const uint8_t* h_signatures,
    uint32_t sig_length,
    uint32_t batch_size,
    uint64_t* h_output_hashes)
{
    // Allocate device memory
    uint64_t* d_tx_ids;
    uint8_t* d_signatures;
    uint64_t* d_hashes;
    
    CUDA_CHECK(cudaMalloc(&d_tx_ids, batch_size * sizeof(uint64_t)));
    CUDA_CHECK(cudaMalloc(&d_signatures, batch_size * sig_length * sizeof(uint8_t)));
    CUDA_CHECK(cudaMalloc(&d_hashes, batch_size * sizeof(uint64_t)));
    
    // Copy input data to device
    CUDA_CHECK(cudaMemcpy(d_tx_ids, h_tx_ids, batch_size * sizeof(uint64_t), cudaMemcpyHostToDevice));
    CUDA_CHECK(cudaMemcpy(d_signatures, h_signatures, batch_size * sig_length * sizeof(uint8_t), cudaMemcpyHostToDevice));
    
    // Launch kernel
    uint32_t block_size = 256;
    uint32_t grid_size = (batch_size + block_size - 1) / block_size;
    kernel_batch_hash<<<grid_size, block_size>>>(
        d_tx_ids, d_signatures, sig_length, batch_size, d_hashes);
    
    // Copy results back to host
    CUDA_CHECK(cudaMemcpy(h_output_hashes, d_hashes, batch_size * sizeof(uint64_t), cudaMemcpyDeviceToHost));
    
    // Free device memory
    CUDA_CHECK(cudaFree(d_tx_ids));
    CUDA_CHECK(cudaFree(d_signatures));
    CUDA_CHECK(cudaFree(d_hashes));
}

/**
 * Host function to dispatch batch signature verification
 */
extern "C" void gpu_validate_batch_signatures(
    const uint64_t* h_tx_ids,
    const uint8_t* h_signatures,
    uint32_t sig_length,
    uint32_t batch_size,
    const uint8_t* h_public_keys,
    uint32_t key_length,
    uint32_t* h_output_scores)
{
    // Allocate device memory
    uint64_t* d_tx_ids;
    uint8_t* d_signatures;
    uint8_t* d_public_keys;
    uint32_t* d_validation_scores;
    
    CUDA_CHECK(cudaMalloc(&d_tx_ids, batch_size * sizeof(uint64_t)));
    CUDA_CHECK(cudaMalloc(&d_signatures, batch_size * sig_length * sizeof(uint8_t)));
    CUDA_CHECK(cudaMalloc(&d_public_keys, batch_size * key_length * sizeof(uint8_t)));
    CUDA_CHECK(cudaMalloc(&d_validation_scores, batch_size * sizeof(uint32_t)));
    
    // Copy input data to device
    CUDA_CHECK(cudaMemcpy(d_tx_ids, h_tx_ids, batch_size * sizeof(uint64_t), cudaMemcpyHostToDevice));
    CUDA_CHECK(cudaMemcpy(d_signatures, h_signatures, batch_size * sig_length * sizeof(uint8_t), cudaMemcpyHostToDevice));
    CUDA_CHECK(cudaMemcpy(d_public_keys, h_public_keys, batch_size * key_length * sizeof(uint8_t), cudaMemcpyHostToDevice));
    
    // Launch kernel
    uint32_t block_size = 256;
    uint32_t grid_size = (batch_size + block_size - 1) / block_size;
    kernel_batch_validate<<<grid_size, block_size>>>(
        d_tx_ids, d_signatures, sig_length, batch_size, d_public_keys, key_length, d_validation_scores);
    
    // Copy results back to host
    CUDA_CHECK(cudaMemcpy(h_output_scores, d_validation_scores, batch_size * sizeof(uint32_t), cudaMemcpyDeviceToHost));
    
    // Free device memory
    CUDA_CHECK(cudaFree(d_tx_ids));
    CUDA_CHECK(cudaFree(d_signatures));
    CUDA_CHECK(cudaFree(d_public_keys));
    CUDA_CHECK(cudaFree(d_validation_scores));
}

/**
 * Host function to dispatch anti-spam scoring
 */
extern "C" void gpu_compute_anti_spam_scores(
    const uint64_t* h_sender_accounts,
    const uint64_t* h_amounts,
    const uint64_t* h_fees,
    uint32_t batch_size,
    float* h_output_scores)
{
    // Allocate device memory
    uint64_t* d_sender_accounts;
    uint64_t* d_amounts;
    uint64_t* d_fees;
    float* d_anti_spam_scores;
    
    CUDA_CHECK(cudaMalloc(&d_sender_accounts, batch_size * sizeof(uint64_t)));
    CUDA_CHECK(cudaMalloc(&d_amounts, batch_size * sizeof(uint64_t)));
    CUDA_CHECK(cudaMalloc(&d_fees, batch_size * sizeof(uint64_t)));
    CUDA_CHECK(cudaMalloc(&d_anti_spam_scores, batch_size * sizeof(float)));
    
    // Copy input data to device
    CUDA_CHECK(cudaMemcpy(d_sender_accounts, h_sender_accounts, batch_size * sizeof(uint64_t), cudaMemcpyHostToDevice));
    CUDA_CHECK(cudaMemcpy(d_amounts, h_amounts, batch_size * sizeof(uint64_t), cudaMemcpyHostToDevice));
    CUDA_CHECK(cudaMemcpy(d_fees, h_fees, batch_size * sizeof(uint64_t), cudaMemcpyHostToDevice));
    
    // Launch kernel
    uint32_t block_size = 256;
    uint32_t grid_size = (batch_size + block_size - 1) / block_size;
    kernel_batch_anti_spam<<<grid_size, block_size>>>(
        d_sender_accounts, d_amounts, d_fees, batch_size, d_anti_spam_scores);
    
    // Copy results back to host
    CUDA_CHECK(cudaMemcpy(h_output_scores, d_anti_spam_scores, batch_size * sizeof(float), cudaMemcpyDeviceToHost));
    
    // Free device memory
    CUDA_CHECK(cudaFree(d_sender_accounts));
    CUDA_CHECK(cudaFree(d_amounts));
    CUDA_CHECK(cudaFree(d_fees));
    CUDA_CHECK(cudaFree(d_anti_spam_scores));
}
