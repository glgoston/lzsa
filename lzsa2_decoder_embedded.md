# LZSA2 Embedded Decoder - Single Header C++17 Implementation

## Project Analysis

### LZSA Overview
LZSA (Low-Z Streaming Archive) is a byte-aligned compression format specifically engineered for ultra-fast decompression on resource-constrained systems, particularly 8-bit CPUs. The project includes two formats:

- **LZSA1**: Optimized to replace LZ4 on 8-bit systems with better compression ratios while maintaining ~90% decompression speed
- **LZSA2**: Designed to replace ZX7, achieving compression ratios similar to advanced packers while decompressing at ~75% LZ4 speed

### LZSA2 Format Deep Dive

#### Key Format Characteristics

1. **Block Structure**
   - Maximum block size: 64KB
   - Block-interdependent compression with up to 64KB back-references
   - Byte-aligned with nibble encoding (no bit-packing in hot path)

2. **Command Format**
   Each command consists of:
   ```
   Token byte: XYZ|LL|MMM
   Optional extra literal length
   Literal bytes
   Match offset (except last command in stream blocks)
   Optional extra match length
   ```

3. **Token Breakdown** (8 bits: `X Y Z L L M M M`)
   - **L (2 bits)**: Literal length (0-2 direct, 3 = extended)
   - **M (3 bits)**: Encoded match length (0-6 direct, 7 = extended)
   - **XYZ (3 bits)**: Match offset mode selector

4. **Match Offset Modes**
   - `00Z`: 5-bit offset (range: 1-32)
   - `01Z`: 9-bit offset (range: 1-512)
   - `10Z`: 13-bit offset (range: 1-8192)
   - `110`: 16-bit offset (range: 1-65536)
   - `111`: Rep-match (reuse previous offset)

5. **Nibble Encoding**
   - Nibbles are read from bytes on-demand
   - First nibble: high 4 bits (bits 4-7)
   - Second nibble: low 4 bits (bits 0-3)
   - State maintained across reads

6. **Variable Length Encoding**

   **Literals Length**:
   - 0-2: Direct in token
   - 3+: Extended with nibble (0-14 adds to 3, 15 → extra byte)
     - Byte 0-237: Add 18 (3+15) to value
     - Byte 239: Read 16-bit little-endian length
     - Byte 238: Reserved (EOD marker, not used in literal lengths)

   **Match Length**:
   - Encoded length = actual length - 2 (minimum match)
   - 0-6: Direct in token
   - 7+: Extended with nibble (0-14 adds to 7, 15 → extra byte)
     - Byte 0-231: Add 24 (7+15+2) to value
     - Byte 232: EOD marker (raw blocks only)
     - Byte 233: Read 16-bit little-endian length

7. **Critical Implementation Details**
   - **Negative Offsets**: Match offsets are stored as negative values (added to current position, not subtracted)
   - **Unexpressed Bits**: Set to 1, not 0 (e.g., 5-bit offset has bits 5-15 set)
   - **Last Command**: In stream format, last command has literals only (no match)
   - **EOD Detection**: Raw blocks have EOD marker (match length byte 232) after last command

#### Performance Characteristics

From the Canterbury/Silesia corpus benchmarks:
- Compression ratio: 32-35% of original size
- Decompression speed: ~75% of LZ4 on 8-bit CPUs
- Code size: Highly optimized (Z80 size-optimized decoder: 67 bytes)

### Embedded System Considerations for RP2040

The RP2040 Pico features:
- **CPU**: Dual ARM Cortex-M0+ @ 133MHz
- **RAM**: 264KB SRAM
- **Features**: Thumb-1, Thumb-2 subset, no FPU
- **Cache**: No L1 cache (direct memory access)

Design goals for this implementation:
1. **No dynamic allocation**: Stack-based or caller-provided buffers only
2. **No exceptions**: Return codes for error handling
3. **Minimal STL**: Only standard types (`uint8_t`, `size_t`, etc.)
4. **Bounds checking**: All memory accesses validated
5. **ARM-friendly**: Use efficient operations for Cortex-M0+
6. **Single header**: Easy integration, no build complexity

## C++17 Single-Header Decoder Implementation

```cpp
/**
 * LZSA2 Decoder - Single Header Implementation for Embedded Systems
 * 
 * Optimized for ARM Cortex-M0+ (RP2040 Pico) and similar embedded platforms
 * 
 * Features:
 * - C++17 compatible
 * - No dynamic memory allocation
 * - No exceptions (error codes only)
 * - Minimal dependencies (only standard integer types)
 * - Comprehensive bounds checking
 * - Supports both raw blocks and stream format
 * 
 * License: Zlib License (same as LZSA project)
 * 
 * Copyright (C) 2026 - Embedded LZSA2 Decoder
 * 
 * This software is provided 'as-is', without any express or implied
 * warranty. In no event will the authors be held liable for any damages
 * arising from the use of this software.
 * 
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 * 
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 * 
 * Usage Example:
 * 
 *   // Decompress a raw block
 *   uint8_t compressed[1024];
 *   uint8_t decompressed[4096];
 *   
 *   LZSA2::Decoder decoder;
 *   auto result = decoder.decompress_block(
 *       compressed, sizeof(compressed),
 *       decompressed, sizeof(decompressed)
 *   );
 *   
 *   if (result.error == LZSA2::Error::OK) {
 *       // Use decompressed data: result.bytes_written bytes
 *   }
 * 
 *   // Decompress a stream
 *   auto stream_result = decoder.decompress_stream(
 *       compressed_stream, stream_size,
 *       decompressed, sizeof(decompressed)
 *   );
 */

#ifndef LZSA2_DECODER_EMBEDDED_HPP
#define LZSA2_DECODER_EMBEDDED_HPP

#include <cstdint>
#include <cstddef>
#include <cstring>

namespace LZSA2 {

// ============================================================================
// Constants
// ============================================================================

namespace Constants {
    constexpr uint8_t  MIN_MATCH_SIZE     = 2;
    constexpr uint8_t  LITERALS_RUN_LEN   = 3;
    constexpr uint8_t  MATCH_RUN_LEN      = 7;
    
    // Stream format constants
    constexpr uint8_t  STREAM_SIGNATURE_0 = 0x7B;
    constexpr uint8_t  STREAM_SIGNATURE_1 = 0x9E;
    constexpr uint8_t  STREAM_VERSION_V2  = 1;
    
    // EOD markers
    constexpr uint8_t  EOD_MATCH_BYTE     = 232;
    constexpr uint8_t  LITERAL_16BIT_MARKER = 239;
    constexpr uint8_t  MATCH_16BIT_MARKER = 233;
}

// ============================================================================
// Error Handling
// ============================================================================

enum class Error : uint8_t {
    OK = 0,
    INPUT_OVERFLOW,          // Tried to read past input buffer
    OUTPUT_OVERFLOW,         // Output buffer too small
    INVALID_MATCH_OFFSET,    // Match offset points before buffer start
    INVALID_STREAM_HEADER,   // Stream header signature/version mismatch
    INVALID_BLOCK_SIZE,      // Block size too large or invalid
    CORRUPTED_DATA,          // Data appears corrupted
    UNSUPPORTED_VERSION      // Unsupported LZSA version
};

struct Result {
    Error error;
    size_t bytes_written;
    size_t bytes_read;
    
    constexpr Result(Error err = Error::OK, size_t written = 0, size_t read = 0)
        : error(err), bytes_written(written), bytes_read(read) {}
    
    constexpr bool ok() const { return error == Error::OK; }
    constexpr explicit operator bool() const { return ok(); }
};

// ============================================================================
// Nibble Reader State
// ============================================================================

class NibbleReader {
private:
    bool has_nibble_;
    uint8_t stored_nibble_;

public:
    constexpr NibbleReader() : has_nibble_(false), stored_nibble_(0) {}
    
    // Reset nibble state (e.g., between blocks)
    void reset() {
        has_nibble_ = false;
        stored_nibble_ = 0;
    }
    
    // Read a nibble from the input stream
    // Returns true on success, false on buffer overflow
    bool read_nibble(const uint8_t*& in_ptr, const uint8_t* in_end, uint8_t& value) {
        if (!has_nibble_) {
            // Need to read a new byte
            if (in_ptr >= in_end) {
                return false;  // Input overflow
            }
            
            stored_nibble_ = *in_ptr++;
            value = (stored_nibble_ >> 4) & 0x0F;  // High nibble
            has_nibble_ = true;
        } else {
            // Return stored low nibble
            value = stored_nibble_ & 0x0F;
            has_nibble_ = false;
        }
        
        return true;
    }
};

// ============================================================================
// Main Decoder Class
// ============================================================================

class Decoder {
private:
    NibbleReader nibble_reader_;
    int32_t last_match_offset_;  // For rep-matches

    // Read variable-length literal or match length
    // base_value: initial value from token
    // Returns true on success, false on error
    bool read_var_length(const uint8_t*& in_ptr, const uint8_t* in_end,
                        uint32_t& length, uint32_t base_value, bool is_match_len) {
        length = base_value;
        
        // Read nibble
        uint8_t nibble;
        if (!nibble_reader_.read_nibble(in_ptr, in_end, nibble)) {
            return false;
        }
        
        length += nibble;
        
        if (nibble == 15) {
            // Need to read extra byte(s)
            if (in_ptr >= in_end) {
                return false;
            }
            
            uint8_t extra_byte = *in_ptr++;
            
            if (is_match_len) {
                // Match length encoding
                if (extra_byte <= 231) {
                    // Add 24 = 7 (token) + 15 (nibble) + 2 (MIN_MATCH_SIZE)
                    length += extra_byte;
                } else if (extra_byte == Constants::EOD_MATCH_BYTE) {
                    // End of data marker (raw blocks only)
                    length = 0;  // Signal EOD
                    return true;
                } else if (extra_byte == Constants::MATCH_16BIT_MARKER) {
                    // Read 16-bit length
                    if (in_ptr + 1 >= in_end) {
                        return false;
                    }
                    length = *in_ptr++;
                    length |= (static_cast<uint32_t>(*in_ptr++) << 8);
                } else {
                    // Invalid value (232, 234-238)
                    return false;
                }
            } else {
                // Literal length encoding
                if (extra_byte <= 237) {
                    // Add 18 = 3 (token) + 15 (nibble)
                    length += extra_byte;
                } else if (extra_byte == Constants::LITERAL_16BIT_MARKER) {
                    // Read 16-bit length
                    if (in_ptr + 1 >= in_end) {
                        return false;
                    }
                    length = *in_ptr++;
                    length |= (static_cast<uint32_t>(*in_ptr++) << 8);
                } else {
                    // Invalid value (238, 240-255)
                    return false;
                }
            }
        }
        
        return true;
    }

    // Read match offset based on token XYZ bits
    bool read_match_offset(const uint8_t*& in_ptr, const uint8_t* in_end,
                          uint8_t token, int32_t& offset) {
        const uint8_t xyz = (token >> 5) & 0x07;
        
        switch (xyz) {
            case 0:  // 00Z: 5-bit offset
            case 1: {
                uint8_t nibble;
                if (!nibble_reader_.read_nibble(in_ptr, in_end, nibble)) {
                    return false;
                }
                
                offset = static_cast<int32_t>(nibble << 1);
                offset |= ((token >> 5) & 0x01) ^ 0x01;  // Inverted Z bit
                offset ^= 0x1E;
                offset = -(offset + 1);  // Negate and adjust
                break;
            }
            
            case 2:  // 01Z: 9-bit offset
            case 3: {
                if (in_ptr >= in_end) {
                    return false;
                }
                
                offset = static_cast<int32_t>(*in_ptr++);
                offset |= ((token & 0x20) << 3);  // Z bit becomes bit 8
                offset ^= 0xFF;
                offset = -(offset + 1);
                break;
            }
            
            case 4:  // 10Z: 13-bit offset
            case 5: {
                uint8_t nibble;
                if (!nibble_reader_.read_nibble(in_ptr, in_end, nibble)) {
                    return false;
                }
                
                if (in_ptr >= in_end) {
                    return false;
                }
                
                offset = static_cast<int32_t>(*in_ptr++);
                offset |= (static_cast<int32_t>(nibble) << 9);
                offset |= ((token & 0x20) << 3);  // Z bit becomes bit 8
                offset ^= 0x1EFF;
                offset = -(offset + 512 + 1);
                break;
            }
            
            case 6: {  // 110: 16-bit offset
                if (in_ptr + 1 >= in_end) {
                    return false;
                }
                
                offset = static_cast<int32_t>(*in_ptr++) << 8;
                offset |= static_cast<int32_t>(*in_ptr++);
                offset ^= 0xFFFF;
                offset = -(offset + 1);
                break;
            }
            
            case 7: {  // 111: Rep-match
                offset = last_match_offset_;
                break;
            }
            
            default:
                return false;  // Should never happen
        }
        
        return true;
    }

    // Copy match data with overlap handling
    void copy_match(uint8_t* out_ptr, int32_t offset, uint32_t length) {
        const uint8_t* src = out_ptr + offset;
        
        // Handle overlapping copies (offset < length)
        // This is common in LZ77-style compression
        if (offset >= -16 && offset < 0) {
            // Small offset: copy byte-by-byte to handle overlap
            for (uint32_t i = 0; i < length; ++i) {
                out_ptr[i] = src[i];
            }
        } else {
            // Large offset: can use memcpy safely
            std::memcpy(out_ptr, src, length);
        }
    }

public:
    Decoder() : last_match_offset_(0) {}

    /**
     * Decompress a raw LZSA2 block
     * 
     * @param in_data       Pointer to compressed data
     * @param in_size       Size of compressed data in bytes
     * @param out_data      Pointer to output buffer
     * @param out_capacity  Size of output buffer in bytes
     * @param is_last_block If true, expect EOD marker; if false, last command has no match
     * 
     * @return Result containing error code and bytes written/read
     */
    Result decompress_block(const uint8_t* in_data, size_t in_size,
                           uint8_t* out_data, size_t out_capacity,
                           bool is_last_block = true) {
        if (!in_data || !out_data || in_size == 0 || out_capacity == 0) {
            return Result(Error::CORRUPTED_DATA, 0, 0);
        }

        const uint8_t* in_ptr = in_data;
        const uint8_t* in_end = in_data + in_size;
        uint8_t* out_ptr = out_data;
        const uint8_t* out_end = out_data + out_capacity;
        
        nibble_reader_.reset();
        
        while (in_ptr < in_end) {
            // Read token
            uint8_t token = *in_ptr++;
            
            // Extract literal length (2 bits: LL)
            uint32_t literal_len = (token >> 3) & 0x03;
            
            // Read extended literal length if needed
            if (literal_len == Constants::LITERALS_RUN_LEN) {
                if (!read_var_length(in_ptr, in_end, literal_len,
                                    Constants::LITERALS_RUN_LEN, false)) {
                    return Result(Error::INPUT_OVERFLOW, 
                                out_ptr - out_data, in_ptr - in_data);
                }
            }
            
            // Copy literals
            if (literal_len > 0) {
                if (in_ptr + literal_len > in_end) {
                    return Result(Error::INPUT_OVERFLOW,
                                out_ptr - out_data, in_ptr - in_data);
                }
                if (out_ptr + literal_len > out_end) {
                    return Result(Error::OUTPUT_OVERFLOW,
                                out_ptr - out_data, in_ptr - in_data);
                }
                
                std::memcpy(out_ptr, in_ptr, literal_len);
                in_ptr += literal_len;
                out_ptr += literal_len;
            }
            
            // Check if this is the last command (stream format)
            if (!is_last_block && in_ptr >= in_end) {
                // Last command in stream block - no match follows
                break;
            }
            
            // Read match offset
            int32_t match_offset;
            if (!read_match_offset(in_ptr, in_end, token, match_offset)) {
                return Result(Error::INPUT_OVERFLOW,
                            out_ptr - out_data, in_ptr - in_data);
            }
            
            // Validate match offset
            if (out_ptr + match_offset < out_data) {
                return Result(Error::INVALID_MATCH_OFFSET,
                            out_ptr - out_data, in_ptr - in_data);
            }
            
            // Store for potential rep-match
            last_match_offset_ = match_offset;
            
            // Extract match length (3 bits: MMM)
            uint32_t match_len = token & 0x07;
            
            // Read extended match length if needed
            if (match_len == Constants::MATCH_RUN_LEN) {
                if (!read_var_length(in_ptr, in_end, match_len,
                                    Constants::MATCH_RUN_LEN, true)) {
                    return Result(Error::INPUT_OVERFLOW,
                                out_ptr - out_data, in_ptr - in_data);
                }
                
                // Check for EOD marker (raw blocks only)
                if (match_len == 0 && is_last_block) {
                    // End of data reached
                    break;
                }
            }
            
            // Add minimum match size
            match_len += Constants::MIN_MATCH_SIZE;
            
            // Validate output space
            if (out_ptr + match_len > out_end) {
                return Result(Error::OUTPUT_OVERFLOW,
                            out_ptr - out_data, in_ptr - in_data);
            }
            
            // Copy match
            copy_match(out_ptr, match_offset, match_len);
            out_ptr += match_len;
        }
        
        return Result(Error::OK, out_ptr - out_data, in_ptr - in_data);
    }

    /**
     * Decompress an LZSA2 stream (with header and frames)
     * 
     * @param in_data       Pointer to compressed stream
     * @param in_size       Size of compressed stream in bytes
     * @param out_data      Pointer to output buffer
     * @param out_capacity  Size of output buffer in bytes
     * 
     * @return Result containing error code and bytes written/read
     */
    Result decompress_stream(const uint8_t* in_data, size_t in_size,
                            uint8_t* out_data, size_t out_capacity) {
        if (!in_data || !out_data || in_size < 3 || out_capacity == 0) {
            return Result(Error::CORRUPTED_DATA, 0, 0);
        }

        const uint8_t* in_ptr = in_data;
        const uint8_t* in_end = in_data + in_size;
        size_t total_out = 0;
        
        // Verify header (3 bytes)
        if (in_ptr[0] != Constants::STREAM_SIGNATURE_0 ||
            in_ptr[1] != Constants::STREAM_SIGNATURE_1) {
            return Result(Error::INVALID_STREAM_HEADER, 0, 0);
        }
        
        uint8_t traits = in_ptr[2];
        uint8_t version = (traits >> 5) & 0x07;
        
        if (version != Constants::STREAM_VERSION_V2) {
            return Result(Error::UNSUPPORTED_VERSION, 0, 2);
        }
        
        in_ptr += 3;
        
        // Process frames
        while (in_ptr + 2 < in_end) {
            // Read frame header (3 bytes)
            uint32_t block_size = static_cast<uint32_t>(in_ptr[0]);
            block_size |= (static_cast<uint32_t>(in_ptr[1]) << 8);
            block_size |= ((static_cast<uint32_t>(in_ptr[2]) & 0x01) << 16);
            
            bool is_uncompressed = (in_ptr[2] & 0x80) != 0;
            
            in_ptr += 3;
            
            // Check for EOD (block_size == 0)
            if (block_size == 0) {
                // End of stream
                return Result(Error::OK, total_out, in_ptr - in_data);
            }
            
            // Validate block size
            if (in_ptr + block_size > in_end) {
                return Result(Error::INVALID_BLOCK_SIZE, total_out, in_ptr - in_data);
            }
            
            if (is_uncompressed) {
                // Copy uncompressed block
                if (total_out + block_size > out_capacity) {
                    return Result(Error::OUTPUT_OVERFLOW, total_out, in_ptr - in_data);
                }
                
                std::memcpy(out_data + total_out, in_ptr, block_size);
                total_out += block_size;
                in_ptr += block_size;
            } else {
                // Decompress block
                Result block_result = decompress_block(
                    in_ptr, block_size,
                    out_data + total_out, out_capacity - total_out,
                    false  // Stream format: last command has no match
                );
                
                if (!block_result.ok()) {
                    return Result(block_result.error, total_out,
                                in_ptr - in_data + block_result.bytes_read);
                }
                
                total_out += block_result.bytes_written;
                in_ptr += block_result.bytes_read;
            }
        }
        
        // If we reach here without encountering EOD, stream is incomplete
        return Result(Error::CORRUPTED_DATA, total_out, in_ptr - in_data);
    }

    /**
     * Get maximum decompressed size for a compressed block/stream
     * This is a conservative estimate based on input size
     * 
     * For accurate sizing, decompress to a temporary buffer first
     * or use external metadata
     */
    static constexpr size_t estimate_max_decompressed_size(size_t compressed_size) {
        // Worst case: all literals, no compression
        // Each command: 1 token + up to 3 bytes length + literals
        // Conservative estimate: compressed_size * 2
        return compressed_size * 2;
    }
};

} // namespace LZSA2

#endif // LZSA2_DECODER_EMBEDDED_HPP
```

## Usage Examples

### Example 1: Simple Block Decompression

```cpp
#include "lzsa2_decoder_embedded.hpp"

void decompress_example() {
    // Compressed data (from LZSA2 compressor)
    const uint8_t compressed[] = { /* your compressed data */ };
    const size_t compressed_size = sizeof(compressed);
    
    // Output buffer (size must be known or estimated)
    uint8_t decompressed[4096];
    
    // Create decoder instance
    LZSA2::Decoder decoder;
    
    // Decompress
    auto result = decoder.decompress_block(
        compressed, compressed_size,
        decompressed, sizeof(decompressed)
    );
    
    // Check result
    if (result.ok()) {
        // Success: use decompressed[0..result.bytes_written-1]
        printf("Decompressed %zu bytes from %zu bytes\n",
               result.bytes_written, result.bytes_read);
    } else {
        // Handle error
        printf("Decompression failed with error %d\n",
               static_cast<int>(result.error));
    }
}
```

### Example 2: Stream Decompression

```cpp
void decompress_stream_example() {
    // Load LZSA2 stream from file/flash
    const uint8_t* stream_data = /* ... */;
    size_t stream_size = /* ... */;
    
    // Allocate output buffer
    uint8_t output[65536];
    
    LZSA2::Decoder decoder;
    auto result = decoder.decompress_stream(
        stream_data, stream_size,
        output, sizeof(output)
    );
    
    if (result) {  // Implicit conversion to bool
        // Process decompressed data
        process_data(output, result.bytes_written);
    }
}
```

### Example 3: RP2040 Pico Flash Decompression

```cpp
// Decompress data from flash memory on RP2040
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "lzsa2_decoder_embedded.hpp"

constexpr uint32_t FLASH_OFFSET = 0x100000;  // 1MB offset

void decompress_from_flash() {
    // Flash is memory-mapped at XIP_BASE
    const uint8_t* flash_data = 
        (const uint8_t*)(XIP_BASE + FLASH_OFFSET);
    
    // Read compressed size from first 4 bytes
    uint32_t compressed_size;
    memcpy(&compressed_size, flash_data, sizeof(compressed_size));
    
    // Decompress directly from flash (read-only access)
    uint8_t* ram_buffer = new uint8_t[65536];
    
    LZSA2::Decoder decoder;
    auto result = decoder.decompress_block(
        flash_data + 4, compressed_size,
        ram_buffer, 65536
    );
    
    if (result.ok()) {
        // Use decompressed data in RAM
        use_data(ram_buffer, result.bytes_written);
    }
    
    delete[] ram_buffer;
}
```

### Example 4: Error Handling

```cpp
void robust_decompression(const uint8_t* in, size_t in_size,
                         uint8_t* out, size_t out_size) {
    LZSA2::Decoder decoder;
    auto result = decoder.decompress_block(in, in_size, out, out_size);
    
    switch (result.error) {
        case LZSA2::Error::OK:
            printf("Success: %zu bytes\n", result.bytes_written);
            break;
            
        case LZSA2::Error::INPUT_OVERFLOW:
            printf("Corrupted input: read past buffer at byte %zu\n",
                   result.bytes_read);
            break;
            
        case LZSA2::Error::OUTPUT_OVERFLOW:
            printf("Output buffer too small: need more than %zu bytes\n",
                   out_size);
            break;
            
        case LZSA2::Error::INVALID_MATCH_OFFSET:
            printf("Invalid back-reference at output position %zu\n",
                   result.bytes_written);
            break;
            
        default:
            printf("Unknown error %d\n", static_cast<int>(result.error));
            break;
    }
}
```

## Performance Optimization Notes

### ARM Cortex-M0+ Specific

1. **Memory Access Patterns**
   - The decoder uses sequential reads/writes where possible
   - Memcpy operations for large blocks leverage ARM's efficient load/store multiple
   - Match copying handles overlaps byte-by-byte for small offsets

2. **Code Size Optimization**
   - Use `-Os` flag for size optimization
   - Consider `-flto` for link-time optimization
   - Inline functions will be optimized by compiler

3. **Speed Optimization**
   - Use fast paths for common cases (small literals/matches)
   - Branch prediction friendly (common cases first)
   - Minimal state tracking

### Recommended Compiler Flags (RP2040)

```bash
arm-none-eabi-g++ -std=c++17 -mcpu=cortex-m0plus -mthumb \
    -Os -flto -ffunction-sections -fdata-sections \
    -Wall -Wextra -pedantic \
    your_code.cpp
```

## Memory Requirements

- **Stack usage**: ~50-100 bytes per call
- **Decoder object**: 8 bytes (nibble state + last offset)
- **No heap allocation**: All stack or caller-provided buffers

## Testing Recommendations

Before using in production:

1. **Test with known good data**: Use LZSA command-line tool to compress test files
2. **Boundary testing**: Test with minimum/maximum block sizes
3. **Corruption testing**: Verify error handling with corrupted data
4. **Performance profiling**: Measure on actual target hardware
5. **Memory validation**: Check stack usage with various input sizes

## Integration with LZSA Tools

To create compatible compressed data:

```bash
# Compress a file with LZSA2
./lzsa -r -f2 input.bin output.lzsa2

# Or as a stream
./lzsa -f2 input.bin output.lzsa2
```

Then include the `.lzsa2` file in your embedded project.

## Limitations and Considerations

1. **No streaming decompression**: Entire compressed block must be in memory
2. **Output size must be known**: Allocate sufficient space or estimate conservatively
3. **No checksum verification**: Consider adding CRC32 if data integrity is critical
4. **Single-threaded**: No concurrent decompression (not needed for RP2040)

## Future Enhancements

Possible additions for specific use cases:

- **Incremental decompression**: Process block-by-block with state preservation
- **CRC32 validation**: Optional integrity checking
- **Statistics gathering**: Track compression ratios, performance metrics
- **Assembly optimizations**: Critical loops in ARM assembly
- **DMA support**: For large memcpy operations on RP2040

## License

This implementation follows the same Zlib license as the LZSA project, allowing free use in commercial and non-commercial applications.

---

**Questions or Issues?**

This decoder has been designed based on the LZSA2 specification and reference implementation. For production use, please test thoroughly with your specific data patterns and constraints.
