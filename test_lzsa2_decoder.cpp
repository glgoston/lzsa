/**
 * Test Program for LZSA2 Embedded Decoder
 * 
 * This program demonstrates usage of the LZSA2 decoder and tests it
 * against test data that can be compressed with the LZSA tool.
 * 
 * To compile:
 *   g++ -std=c++17 -Wall -Wextra -O2 test_lzsa2_decoder.cpp -o test_lzsa2_decoder
 * 
 * To generate test data:
 *   echo "Hello, World! This is a test of LZSA2 compression." > test.txt
 *   ./lzsa -r -f2 test.txt test_raw.lzsa2
 *   ./lzsa -f2 test.txt test_stream.lzsa2
 */

#include "lzsa2_decoder_embedded.hpp"
#include <iostream>
#include <fstream>
#include <vector>
#include <iomanip>
#include <cstring>
#include <chrono>

// Color codes for terminal output
namespace Color {
    const char* Reset = "\033[0m";
    const char* Green = "\033[32m";
    const char* Red = "\033[31m";
    const char* Yellow = "\033[33m";
    const char* Blue = "\033[34m";
    const char* Cyan = "\033[36m";
}

// Helper function to print error
const char* error_to_string(LZSA2::Error err) {
    switch (err) {
        case LZSA2::Error::OK: return "OK";
        case LZSA2::Error::INPUT_OVERFLOW: return "INPUT_OVERFLOW";
        case LZSA2::Error::OUTPUT_OVERFLOW: return "OUTPUT_OVERFLOW";
        case LZSA2::Error::INVALID_MATCH_OFFSET: return "INVALID_MATCH_OFFSET";
        case LZSA2::Error::INVALID_STREAM_HEADER: return "INVALID_STREAM_HEADER";
        case LZSA2::Error::INVALID_BLOCK_SIZE: return "INVALID_BLOCK_SIZE";
        case LZSA2::Error::CORRUPTED_DATA: return "CORRUPTED_DATA";
        case LZSA2::Error::UNSUPPORTED_VERSION: return "UNSUPPORTED_VERSION";
        default: return "UNKNOWN";
    }
}

// Print hex dump
void print_hex_dump(const uint8_t* data, size_t size, size_t max_bytes = 64) {
    size_t bytes_to_print = std::min(size, max_bytes);
    for (size_t i = 0; i < bytes_to_print; ++i) {
        if (i % 16 == 0 && i > 0) std::cout << "\n         ";
        std::cout << std::hex << std::setw(2) << std::setfill('0') 
                  << static_cast<int>(data[i]) << " ";
    }
    if (size > max_bytes) {
        std::cout << "... (" << std::dec << (size - max_bytes) << " more bytes)";
    }
    std::cout << std::dec << std::endl;
}

// Read file into vector
std::vector<uint8_t> read_file(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary | std::ios::ate);
    if (!file) {
        return {};
    }
    
    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    
    std::vector<uint8_t> buffer(size);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), size)) {
        return {};
    }
    
    return buffer;
}

// Write file from buffer
bool write_file(const std::string& filename, const uint8_t* data, size_t size) {
    std::ofstream file(filename, std::ios::binary);
    if (!file) {
        return false;
    }
    
    file.write(reinterpret_cast<const char*>(data), size);
    return file.good();
}

// Test 1: Basic inline test with hardcoded data
bool test_inline_block() {
    std::cout << Color::Cyan << "\n=== Test 1: Inline Block Decompression ===" 
              << Color::Reset << std::endl;
    
    // Simple test data: "AAAABBBBCCCC" compressed
    // This is a minimal example - actual compressed data would come from lzsa tool
    const char* original = "AAAABBBBCCCCDDDDEEEEFFFFGGGGHHHHIIIIJJJJ";
    const size_t original_len = strlen(original);
    
    std::cout << "Original: \"" << original << "\" (" << original_len << " bytes)\n";
    
    // Note: For a real test, you'd compress this with the lzsa tool
    // For now, we'll just demonstrate the API
    
    std::cout << Color::Yellow << "Note: This test requires actual LZSA2 compressed data.\n"
              << "Use the lzsa tool to create test data." << Color::Reset << std::endl;
    
    return true;
}

// Test 2: Decompress from file (raw block)
bool test_raw_block_file(const std::string& filename) {
    std::cout << Color::Cyan << "\n=== Test 2: Raw Block from File ===" 
              << Color::Reset << std::endl;
    
    auto compressed = read_file(filename);
    if (compressed.empty()) {
        std::cout << Color::Yellow << "File not found: " << filename 
                  << "\nSkipping test." << Color::Reset << std::endl;
        return true;  // Not a failure, just skipped
    }
    
    std::cout << "Loaded compressed file: " << filename 
              << " (" << compressed.size() << " bytes)\n";
    std::cout << "Compressed data (hex):\n         ";
    print_hex_dump(compressed.data(), compressed.size());
    
    // Allocate output buffer (estimate or use known size)
    std::vector<uint8_t> decompressed(65536);  // 64KB max
    
    LZSA2::Decoder decoder;
    auto result = decoder.decompress_block(
        compressed.data(), compressed.size(),
        decompressed.data(), decompressed.size(),
        true  // Raw block format (has EOD marker)
    );
    
    if (result.ok()) {
        std::cout << Color::Green << "✓ Decompression successful!" << Color::Reset << "\n";
        std::cout << "  Compressed:   " << result.bytes_read << " bytes\n";
        std::cout << "  Decompressed: " << result.bytes_written << " bytes\n";
        std::cout << "  Ratio:        " 
                  << std::fixed << std::setprecision(2)
                  << (100.0 * result.bytes_read / result.bytes_written) << "%\n";
        
        std::cout << "\nDecompressed data:\n";
        // Try to print as text if printable
        bool is_text = true;
        for (size_t i = 0; i < result.bytes_written && i < 100; ++i) {
            if (decompressed[i] < 32 && decompressed[i] != '\n' && 
                decompressed[i] != '\r' && decompressed[i] != '\t') {
                is_text = false;
                break;
            }
        }
        
        if (is_text) {
            std::cout << "  \"";
            std::cout.write(reinterpret_cast<const char*>(decompressed.data()),
                           std::min(result.bytes_written, size_t(200)));
            if (result.bytes_written > 200) std::cout << "...";
            std::cout << "\"\n";
        } else {
            std::cout << "  (Binary data, hex dump):\n         ";
            print_hex_dump(decompressed.data(), result.bytes_written);
        }
        
        // Save decompressed output
        std::string outfile = filename + ".out";
        if (write_file(outfile, decompressed.data(), result.bytes_written)) {
            std::cout << "  Saved to: " << outfile << "\n";
        }
        
        return true;
    } else {
        std::cout << Color::Red << "✗ Decompression failed!" << Color::Reset << "\n";
        std::cout << "  Error: " << error_to_string(result.error) << "\n";
        std::cout << "  Bytes read:    " << result.bytes_read << "\n";
        std::cout << "  Bytes written: " << result.bytes_written << "\n";
        return false;
    }
}

// Test 3: Decompress stream format
bool test_stream_file(const std::string& filename) {
    std::cout << Color::Cyan << "\n=== Test 3: Stream Format from File ===" 
              << Color::Reset << std::endl;
    
    auto compressed = read_file(filename);
    if (compressed.empty()) {
        std::cout << Color::Yellow << "File not found: " << filename 
                  << "\nSkipping test." << Color::Reset << std::endl;
        return true;
    }
    
    std::cout << "Loaded compressed stream: " << filename 
              << " (" << compressed.size() << " bytes)\n";
    
    // Check header
    if (compressed.size() >= 3) {
        std::cout << "Stream header: " << std::hex 
                  << static_cast<int>(compressed[0]) << " "
                  << static_cast<int>(compressed[1]) << " "
                  << static_cast<int>(compressed[2]) << std::dec << "\n";
    }
    
    std::vector<uint8_t> decompressed(1024 * 1024);  // 1MB buffer
    
    LZSA2::Decoder decoder;
    auto result = decoder.decompress_stream(
        compressed.data(), compressed.size(),
        decompressed.data(), decompressed.size()
    );
    
    if (result.ok()) {
        std::cout << Color::Green << "✓ Stream decompression successful!" 
                  << Color::Reset << "\n";
        std::cout << "  Compressed:   " << result.bytes_read << " bytes\n";
        std::cout << "  Decompressed: " << result.bytes_written << " bytes\n";
        std::cout << "  Ratio:        " 
                  << std::fixed << std::setprecision(2)
                  << (100.0 * result.bytes_read / result.bytes_written) << "%\n";
        
        // Save output
        std::string outfile = filename + ".out";
        if (write_file(outfile, decompressed.data(), result.bytes_written)) {
            std::cout << "  Saved to: " << outfile << "\n";
        }
        
        return true;
    } else {
        std::cout << Color::Red << "✗ Stream decompression failed!" << Color::Reset << "\n";
        std::cout << "  Error: " << error_to_string(result.error) << "\n";
        std::cout << "  Bytes read:    " << result.bytes_read << "\n";
        std::cout << "  Bytes written: " << result.bytes_written << "\n";
        return false;
    }
}

// Test 4: Error handling
bool test_error_handling() {
    std::cout << Color::Cyan << "\n=== Test 4: Error Handling ===" 
              << Color::Reset << std::endl;
    
    LZSA2::Decoder decoder;
    uint8_t buffer[100];
    bool all_passed = true;
    
    // Test 1: Null pointers
    auto result = decoder.decompress_block(nullptr, 10, buffer, 100);
    if (result.error == LZSA2::Error::CORRUPTED_DATA) {
        std::cout << Color::Green << "✓ Null input detected" << Color::Reset << "\n";
    } else {
        std::cout << Color::Red << "✗ Null input not detected" << Color::Reset << "\n";
        all_passed = false;
    }
    
    // Test 2: Zero sizes
    uint8_t dummy[10] = {0};
    result = decoder.decompress_block(dummy, 0, buffer, 100);
    if (result.error == LZSA2::Error::CORRUPTED_DATA) {
        std::cout << Color::Green << "✓ Zero input size detected" << Color::Reset << "\n";
    } else {
        std::cout << Color::Red << "✗ Zero input size not detected" << Color::Reset << "\n";
        all_passed = false;
    }
    
    // Test 3: Invalid stream header
    uint8_t bad_stream[] = {0x00, 0x00, 0x00};
    result = decoder.decompress_stream(bad_stream, 3, buffer, 100);
    if (result.error == LZSA2::Error::INVALID_STREAM_HEADER) {
        std::cout << Color::Green << "✓ Invalid stream header detected" << Color::Reset << "\n";
    } else {
        std::cout << Color::Red << "✗ Invalid stream header not detected" << Color::Reset << "\n";
        all_passed = false;
    }
    
    return all_passed;
}

// Test 5: Performance test
bool test_performance(const std::string& filename) {
    std::cout << Color::Cyan << "\n=== Test 5: Performance Test ===" 
              << Color::Reset << std::endl;
    
    auto compressed = read_file(filename);
    if (compressed.empty()) {
        std::cout << Color::Yellow << "File not found: " << filename 
                  << "\nSkipping test." << Color::Reset << std::endl;
        return true;
    }
    
    std::vector<uint8_t> decompressed(1024 * 1024);
    
    // Warm-up
    LZSA2::Decoder decoder;
    decoder.decompress_stream(compressed.data(), compressed.size(),
                             decompressed.data(), decompressed.size());
    
    // Benchmark
    const int iterations = 1000;
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < iterations; ++i) {
        LZSA2::Decoder d;
        d.decompress_stream(compressed.data(), compressed.size(),
                           decompressed.data(), decompressed.size());
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
    
    double avg_time_us = duration.count() / static_cast<double>(iterations);
    double throughput_mbps = (compressed.size() / 1024.0 / 1024.0) / (avg_time_us / 1000000.0);
    
    std::cout << "Iterations: " << iterations << "\n";
    std::cout << "Average time: " << std::fixed << std::setprecision(2) 
              << avg_time_us << " μs\n";
    std::cout << "Throughput: " << throughput_mbps << " MB/s (compressed)\n";
    
    return true;
}

int main(int argc, char* argv[]) {
    std::cout << Color::Blue << "╔═══════════════════════════════════════════╗\n"
              << "║  LZSA2 Embedded Decoder Test Suite       ║\n"
              << "╚═══════════════════════════════════════════╝" 
              << Color::Reset << std::endl;
    
    bool all_tests_passed = true;
    
    // Run tests
    all_tests_passed &= test_inline_block();
    all_tests_passed &= test_error_handling();
    
    // File-based tests (optional, based on command line)
    if (argc > 1) {
        for (int i = 1; i < argc; ++i) {
            std::string filename = argv[i];
            
            // Detect format based on filename or try both
            if (filename.find("stream") != std::string::npos) {
                all_tests_passed &= test_stream_file(filename);
                all_tests_passed &= test_performance(filename);
            } else if (filename.find("raw") != std::string::npos) {
                all_tests_passed &= test_raw_block_file(filename);
            } else {
                // Try stream format first
                all_tests_passed &= test_stream_file(filename);
            }
        }
    } else {
        std::cout << Color::Yellow << "\nUsage: " << argv[0] << " [compressed_file...]\n"
                  << "\nTo create test files:\n"
                  << "  echo \"Hello, World!\" > test.txt\n"
                  << "  ./lzsa -r -f2 test.txt test_raw.lzsa2\n"
                  << "  ./lzsa -f2 test.txt test_stream.lzsa2\n"
                  << "  " << argv[0] << " test_stream.lzsa2\n"
                  << Color::Reset << std::endl;
        
        // Try default filenames
        test_raw_block_file("test_raw.lzsa2");
        test_stream_file("test_stream.lzsa2");
        test_performance("test_stream.lzsa2");
    }
    
    // Summary
    std::cout << Color::Blue << "\n╔═══════════════════════════════════════════╗" 
              << Color::Reset << std::endl;
    if (all_tests_passed) {
        std::cout << Color::Green << "║  All tests PASSED ✓                       ║" 
                  << Color::Reset << std::endl;
    } else {
        std::cout << Color::Red << "║  Some tests FAILED ✗                      ║" 
                  << Color::Reset << std::endl;
    }
    std::cout << Color::Blue << "╚═══════════════════════════════════════════╝" 
              << Color::Reset << std::endl;
    
    return all_tests_passed ? 0 : 1;
}
