cmake_minimum_required(VERSION 3.16)

# Use CXX only initially; conditionally enable CUDA
project(BlockchainMempool CXX)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Set output directories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# Find packages
find_package(Threads REQUIRED)

# --- Option for CUDA support ---
option(ENABLE_CUDA "Enable CUDA GPU support" OFF)

# CRITICAL FIX: Only define ENABLE_CUDA when it is actually ON.
# Previously, -DENABLE_CUDA=0 was emitted for CPU-only builds,
# which made #ifdef ENABLE_CUDA evaluate to TRUE (it was defined,
# just to zero). In CPU-only mode we emit NO definition at all,
# so #ifdef ENABLE_CUDA is correctly false and no CUDA symbols
# are referenced, eliminating the link-stage failures.
if(ENABLE_CUDA)
    enable_language(CUDA)
    set(CMAKE_CUDA_STANDARD 17)
    set(CMAKE_CUDA_STANDARD_REQUIRED ON)
    find_package(CUDAToolkit REQUIRED)
    add_compile_definitions(ENABLE_CUDA)
    message(STATUS "CUDA support enabled")
    message(STATUS "CUDA toolkit: ${CUDAToolkit_VERSION}")
else()
    # Do NOT define ENABLE_CUDA at all — #ifdef ENABLE_CUDA must be false.
    message(STATUS "CUDA support disabled (CPU-only mode)")
endif()

# --- Core Library Sources ---
set(MEMPOOL_CORE_SOURCES
    src/config.cpp
    src/logging.cpp
    src/transaction.cpp
    src/blockchain_utils.cpp
    src/thread_pool.cpp
    src/metrics.cpp
    src/mempool.cpp
    src/validation_pipeline.cpp
    src/gpu_manager.cpp
)

# Add CUDA kernel source only when CUDA is enabled
if(ENABLE_CUDA)
    list(APPEND MEMPOOL_CORE_SOURCES cuda/gpu_validation_kernels.cu)
endif()

add_library(mempool_core STATIC ${MEMPOOL_CORE_SOURCES})

target_include_directories(mempool_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(mempool_core PUBLIC
    Threads::Threads
)

if(ENABLE_CUDA)
    target_include_directories(mempool_core PUBLIC
        ${CUDAToolkit_INCLUDE_DIRS}
    )
    target_link_libraries(mempool_core PUBLIC
        CUDA::cudart
    )
    # Adjust CUDA architectures to match your GPU(s)
    set_target_properties(mempool_core PROPERTIES
        CUDA_ARCHITECTURES 120
    )
endif()

# --- Main Application ---
add_executable(mempool src/main.cpp)
target_link_libraries(mempool PRIVATE mempool_core)
if(ENABLE_CUDA)
    set_target_properties(mempool PROPERTIES
        CUDA_ARCHITECTURES 120
    )
endif()

# --- Tests ---
enable_testing()

add_executable(test_transaction tests/test_transaction.cpp)
target_link_libraries(test_transaction PRIVATE mempool_core)
add_test(NAME TransactionTest COMMAND test_transaction)

add_executable(test_mempool tests/test_mempool.cpp)
target_link_libraries(test_mempool PRIVATE mempool_core)
add_test(NAME MempoolTest COMMAND test_mempool)

add_executable(test_validation tests/test_validation.cpp)
target_link_libraries(test_validation PRIVATE mempool_core)
add_test(NAME ValidationTest COMMAND test_validation)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/benchmark.cpp")
    add_executable(benchmark tests/benchmark.cpp)
    target_link_libraries(benchmark PRIVATE mempool_core)
    add_test(NAME BenchmarkTest COMMAND benchmark)
endif()

# --- Compiler Flags ---
# Use a helper function to avoid repeating flags for every target
function(apply_compile_flags target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive->
        )
    else()
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic>
        )
    endif()
endfunction()

apply_compile_flags(mempool_core)
apply_compile_flags(mempool)
apply_compile_flags(test_transaction)
apply_compile_flags(test_mempool)
apply_compile_flags(test_validation)

# --- Build summary ---
message(STATUS "Build type:    ${CMAKE_BUILD_TYPE}")
message(STATUS "CUDA enabled:  ${ENABLE_CUDA}")
message(STATUS "Targets:       mempool, test_transaction, test_mempool, test_validation, benchmark")
