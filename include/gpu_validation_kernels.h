#pragma once

// This header declares the CUDA host-callable functions that are implemented
// in cuda/gpu_validation_kernels.cu.  It must only be visible (and thus only
// included) when the project is compiled with CUDA support.
//
// gpu_manager.cpp already wraps its inclusion in #ifdef ENABLE_CUDA, but
// adding the guard here as well makes the file safe to include from any
// translation unit without accidentally dragging in CUDA symbol references
// in CPU-only builds.

#ifdef ENABLE_CUDA

#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Compute transaction content hashes in parallel on the GPU.
 *
 * @param h_tx_ids        Host array of transaction IDs [batch_size]
 * @param h_signatures    Host array of packed signature bytes [batch_size * sig_length]
 * @param sig_length      Stride of each signature in bytes (e.g. 64)
 * @param batch_size      Number of transactions in the batch
 * @param h_output_hashes Host array to receive computed hashes [batch_size]
 */
void gpu_compute_batch_hashes(
    const uint64_t* h_tx_ids,
    const uint8_t*  h_signatures,
    uint32_t        sig_length,
    uint32_t        batch_size,
    uint64_t*       h_output_hashes);

/**
 * Validate transaction signatures in parallel on the GPU.
 *
 * @param h_tx_ids          Host array of transaction IDs [batch_size]
 * @param h_signatures      Host array of signatures [batch_size * sig_length]
 * @param sig_length        Signature stride in bytes
 * @param batch_size        Number of transactions
 * @param h_public_keys     Host array of public keys [batch_size * key_length]
 * @param key_length        Public-key stride in bytes (e.g. 32)
 * @param h_output_scores   Host array to receive validation scores 0-100 [batch_size]
 */
void gpu_validate_batch_signatures(
    const uint64_t* h_tx_ids,
    const uint8_t*  h_signatures,
    uint32_t        sig_length,
    uint32_t        batch_size,
    const uint8_t*  h_public_keys,
    uint32_t        key_length,
    uint32_t*       h_output_scores);

/**
 * Compute anti-spam scores in parallel on the GPU.
 *
 * @param h_sender_accounts Host array of sender account IDs [batch_size]
 * @param h_amounts         Host array of transaction amounts [batch_size]
 * @param h_fees            Host array of transaction fees [batch_size]
 * @param batch_size        Number of transactions
 * @param h_output_scores   Host array to receive scores in [0.0, 1.0] [batch_size]
 */
void gpu_compute_anti_spam_scores(
    const uint64_t* h_sender_accounts,
    const uint64_t* h_amounts,
    const uint64_t* h_fees,
    uint32_t        batch_size,
    float*          h_output_scores);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // ENABLE_CUDA
