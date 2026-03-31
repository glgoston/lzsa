# LZSA2 Decoder - Quick Start Guide

## Overview

This directory contains a standalone C++17 LZSA2 decoder optimized for embedded systems like the RP2040 Pico.

## Files

- `lzsa2_decoder_embedded.hpp` - Single-header decoder library
- `test_lzsa2_decoder.cpp` - Comprehensive test suite
- `Makefile.decoder` - Build system for tests
- `lzsa2_decoder_embedded.md` - Full documentation and analysis

## Quick Start

### 1. Build the LZSA compressor tool (if not already built)

```bash
make
```

### 2. Build and run the test suite

```bash
# Build test program
make -f Makefile.decoder

# Create test data and run tests
make -f Makefile.decoder test
```

### 3. Manual testing

```bash
# Create test files
echo "Hello, World!" > test.txt
./lzsa -f2 test.txt test_stream.lzsa2
./lzsa -r -f2 test.txt test_raw.lzsa2

# Run tests
./test_lzsa2_decoder test_stream.lzsa2 test_raw.lzsa2
```

## Using the Decoder in Your Project

### Simple Integration

Just include the header file in your project:

```cpp
#include "lzsa2_decoder_embedded.hpp"

uint8_t compressed_data[] = { /* ... */ };
uint8_t output_buffer[4096];

LZSA2::Decoder decoder;
auto result = decoder.decompress_block(
    compressed_data, sizeof(compressed_data),
    output_buffer, sizeof(output_buffer)
);

if (result.ok()) {
    // Use output_buffer[0..result.bytes_written-1]
    printf("Decompressed %zu bytes\n", result.bytes_written);
}
```

### For RP2040 Pico

Add to your CMakeLists.txt:

```cmake
target_include_directories(your_project PRIVATE 
    ${CMAKE_CURRENT_LIST_DIR}/path/to/lzsa
)
```

Then in your code:

```cpp
#include "lzsa2_decoder_embedded.hpp"

// Decompress from flash
const uint8_t* flash_data = (const uint8_t*)(XIP_BASE + FLASH_OFFSET);
uint8_t ram_buffer[8192];

LZSA2::Decoder decoder;
auto result = decoder.decompress_stream(
    flash_data, compressed_size,
    ram_buffer, sizeof(ram_buffer)
);
```

## API Reference

### Decompress a block

```cpp
Result decompress_block(
    const uint8_t* in_data,      // Compressed data
    size_t in_size,              // Size of compressed data
    uint8_t* out_data,           // Output buffer
    size_t out_capacity,         // Size of output buffer
    bool is_last_block = true    // Raw format (true) or stream format (false)
);
```

### Decompress a stream

```cpp
Result decompress_stream(
    const uint8_t* in_data,      // Compressed stream with header
    size_t in_size,              // Size of compressed stream
    uint8_t* out_data,           // Output buffer
    size_t out_capacity          // Size of output buffer
);
```

### Result structure

```cpp
struct Result {
    Error error;           // Error code (OK if successful)
    size_t bytes_written;  // Number of bytes written to output
    size_t bytes_read;     // Number of bytes read from input
    
    bool ok() const;       // Returns true if no error
};
```

## Error Handling

All errors are returned via the `Result` structure:

- `Error::OK` - Success
- `Error::INPUT_OVERFLOW` - Corrupted input data
- `Error::OUTPUT_OVERFLOW` - Output buffer too small
- `Error::INVALID_MATCH_OFFSET` - Invalid back-reference
- `Error::INVALID_STREAM_HEADER` - Bad stream header
- `Error::CORRUPTED_DATA` - Data corruption detected

## Compression Tool Usage

Create compressed files for testing:

```bash
# Stream format (with header and frames)
./lzsa -f2 input.bin output.lzsa2

# Raw block format (single block, EOD marker)
./lzsa -r -f2 input.bin output.lzsa2

# Verbose output
./lzsa -v -f2 input.bin output.lzsa2
```

## Performance Tips

1. **Pre-allocate buffers** - Avoid dynamic allocation in embedded systems
2. **Use stream format** - Better for large files (multiple 64KB blocks)
3. **Know output size** - Store decompressed size in metadata if possible
4. **Compiler flags** - Use `-Os` for size, `-O2` for speed

## Testing

The test suite includes:

- **Basic functionality tests** - Verify decompression works
- **Error handling tests** - Check robust error detection
- **File-based tests** - Test with real compressed data
- **Performance benchmarks** - Measure throughput

Run specific tests:

```bash
# All tests
./test_lzsa2_decoder test_stream.lzsa2

# With debug output
./test_lzsa2_decoder test_stream.lzsa2 2>&1 | less

# Performance only
make -f Makefile.decoder test
```

## Memory Requirements

- **Decoder object**: 8 bytes (nibble state + last offset)
- **Stack usage**: ~50-100 bytes per call
- **No heap allocation**: All memory is stack or caller-provided

## Compatibility

- **C++ Standard**: C++17 or later
- **Platforms**: ARM, x86, x64, RISC-V, etc.
- **Compilers**: GCC 7+, Clang 5+, MSVC 2017+
- **Systems**: Bare metal, RTOS, Linux, Windows

## License

This decoder implementation uses the same Zlib license as the LZSA project, allowing free use in commercial and non-commercial applications.

## Support

For questions or issues:
1. Check the full documentation in `lzsa2_decoder_embedded.md`
2. Review the LZSA2 format specification in `BlockFormat_LZSA2.md`
3. Examine the reference implementation in `src/expand_block_v2.c`

## Advanced Usage

See `lzsa2_decoder_embedded.md` for:
- Detailed format analysis
- Performance optimization tips
- RP2040-specific examples
- Integration with DMA
- Custom memory allocators
