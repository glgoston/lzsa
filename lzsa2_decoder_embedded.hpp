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
    uint32_t last_match_offset_;  // For rep-matches (stored as positive distance)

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
    // Returns positive offset value (distance to go back)
    bool read_match_offset(const uint8_t*& in_ptr, const uint8_t* in_end,
                          uint8_t token, uint32_t& offset) {
        const uint8_t offset_mode = token & 0xE0;  // Top 3 bits (XYZ)
        uint8_t nibble;
        
        switch (offset_mode) {
            case 0x00:  // 00Z: 5-bit offset
            case 0x20: {
                if (!nibble_reader_.read_nibble(in_ptr, in_end, nibble)) {
                    return false;
                }
                offset = nibble << 1;
                offset |= ((token & 0x20) >> 5);
                offset ^= 0x1E;
                offset++;
                break;
            }
            
            case 0x40:  // 01Z: 9-bit offset
            case 0x60: {
                if (in_ptr >= in_end) {
                    return false;
                }
                offset = *in_ptr++;
                offset |= ((token & 0x20) << 3);
                offset ^= 0xFF;
                offset++;
                break;
            }
            
            case 0x80:  // 10Z: 13-bit offset
            case 0xA0: {
                if (!nibble_reader_.read_nibble(in_ptr, in_end, nibble)) {
                    return false;
                }
                if (in_ptr >= in_end) {
                    return false;
                }
                offset = *in_ptr++;
                offset |= (nibble << 9);
                offset |= ((token & 0x20) << 3);
                offset ^= 0x1EFF;
                offset += (512 + 1);
                break;
            }
            
            case 0xC0:  // 11Z
            case 0xE0: {
                // Check bit 5 to distinguish 16-bit offset vs rep-match
                if ((token & 0x20) == 0) {
                    // 110: 16-bit offset
                    if (in_ptr + 1 >= in_end) {
                        return false;
                    }
                    offset = static_cast<uint32_t>(*in_ptr++) << 8;
                    offset |= *in_ptr++;
                    offset ^= 0xFFFF;
                    offset++;
                } else {
                    // 111: Rep-match - reuse last offset
                    offset = last_match_offset_;
                }
                break;
            }
            
            default:
                return false;
        }
        
        return true;
    }

    // Copy match data with overlap handling
    // offset is positive distance back from current position
    void copy_match(uint8_t* out_ptr, uint32_t offset, uint32_t length) {
        const uint8_t* src = out_ptr - offset;
        
        // Check for overlapping copies or small offsets
        // If offset < length, we have overlapping copy (src and dst overlap)
        // OR if offset is small (< 16), copy byte-by-byte for better handling
        if (offset < length || offset < 16) {
            // Copy byte-by-byte to handle overlap correctly
            for (uint32_t i = 0; i < length; ++i) {
                out_ptr[i] = src[i];
            }
        } else {
            // No overlap and offset >= 16: safe to use memcpy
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
            uint32_t match_offset;
            if (!read_match_offset(in_ptr, in_end, token, match_offset)) {
                return Result(Error::INPUT_OVERFLOW,
                            out_ptr - out_data, in_ptr - in_data);
            }
            
            // Validate match offset (check if it points before buffer start)
            if (match_offset > static_cast<size_t>(out_ptr - out_data)) {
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
