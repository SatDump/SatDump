#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dscovr
{
    namespace epic
    {
        /*
        EPIC files come in two JFIF variants (12-bit, baseline Huffman, 1 component):
          - DQT all ones  (e.g. v1021001): a real DCT JPEG -> libjpeg can decode it
          - DQT all zeros (e.g. b1021002): NOT DCT data. The 64 values of each 8x8
            "block", in zigzag stream order, are 1-D DPCM residuals of the block's
            pixels in raster order:
                s[k] = s[k-1] + e[k]   (k = 1..63)
                s[0] = DC (normal JPEG DC prediction, reset at each RSTn)
                       + last pixel of the previous block in the same block row
            This is lossless. libjpeg decodes it to a flat image.
        This decoder has no dependencies beyond the standard library.
        */

        // True if the JFIF has an all-zero quantization table (the DPCM variant).
        bool is_dpcm_jfif(const uint8_t *data, size_t len);

        // Decode the DPCM variant into raw 12-bit counts (row-major, width*height).
        // Returns false (and sets error) on malformed data.
        bool decode_dpcm_jfif(const uint8_t *data, size_t len, std::vector<uint16_t> &counts,
                              int &width, int &height, std::string &error);
    } // namespace epic
} // namespace dscovr
