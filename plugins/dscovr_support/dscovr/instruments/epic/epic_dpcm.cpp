#include "epic_dpcm.h"

#include <algorithm>
#include <array>

namespace dscovr
{
    namespace epic
    {
        namespace
        {
            // 16-bit lookup table: peeked 16 bits -> symbol and code length (0 = invalid)
            struct HuffLut
            {
                std::vector<uint8_t> sym = std::vector<uint8_t>(1 << 16, 0);
                std::vector<uint8_t> len = std::vector<uint8_t>(1 << 16, 0);
                bool valid = false;
            };

            struct Header
            {
                int width = 0, height = 0, dri = 0;
                size_t scan_start = 0;
                bool dqt_zero = false, have_dqt = false;
                HuffLut dc, ac;
            };

            inline int be16(const uint8_t *p) { return (p[0] << 8) | p[1]; }

            bool build_lut(const uint8_t *counts, const uint8_t *syms, size_t nsyms, HuffLut &lut)
            {
                int code = 0;
                size_t k = 0;
                for (int length = 1; length <= 16; length++)
                {
                    for (int i = 0; i < counts[length - 1]; i++)
                    {
                        if (k >= nsyms)
                            return false;
                        int lo = code << (16 - length), hi = (code + 1) << (16 - length);
                        if (hi > (1 << 16))
                            return false;
                        std::fill(lut.sym.begin() + lo, lut.sym.begin() + hi, syms[k]);
                        std::fill(lut.len.begin() + lo, lut.len.begin() + hi, (uint8_t)length);
                        k++;
                        code++;
                    }
                    code <<= 1;
                }
                lut.valid = true;
                return true;
            }

            bool parse_header(const uint8_t *d, size_t len, Header &h, std::string &error)
            {
                if (len < 4 || d[0] != 0xFF || d[1] != 0xD8)
                {
                    error = "not a JPEG";
                    return false;
                }
                size_t i = 2;
                while (i + 4 <= len)
                {
                    if (d[i] != 0xFF)
                    {
                        error = "bad marker";
                        return false;
                    }
                    int m = d[i + 1];
                    size_t L = be16(&d[i + 2]);
                    const uint8_t *seg = &d[i + 4];
                    if (L < 2 || i + 2 + L > len)
                    {
                        error = "truncated header";
                        return false;
                    }
                    size_t sl = L - 2;
                    if (m == 0xC0 && sl >= 6)
                    {
                        h.height = be16(&seg[1]);
                        h.width = be16(&seg[3]);
                        if (seg[5] != 1)
                        {
                            error = "expected 1 component";
                            return false;
                        }
                    }
                    else if (m == 0xC4)
                    {
                        size_t p = 0;
                        while (p + 17 <= sl)
                        {
                            int tc_th = seg[p];
                            size_t n = 0;
                            for (int c = 0; c < 16; c++)
                                n += seg[p + 1 + c];
                            if (p + 17 + n > sl)
                                break;
                            HuffLut *lut = tc_th == 0x00 ? &h.dc : tc_th == 0x10 ? &h.ac : nullptr;
                            if (lut && !build_lut(&seg[p + 1], &seg[p + 17], n, *lut))
                            {
                                error = "bad Huffman table";
                                return false;
                            }
                            p += 17 + n;
                        }
                    }
                    else if (m == 0xDB)
                    {
                        h.have_dqt = true;
                        h.dqt_zero = true;
                        for (size_t k = 1; k < sl; k++) // skip Pq/Tq byte
                            if (seg[k] != 0)
                                h.dqt_zero = false;
                    }
                    else if (m == 0xDD && sl >= 2)
                    {
                        h.dri = be16(seg);
                    }
                    else if (m == 0xDA)
                    {
                        h.scan_start = i + 2 + L;
                        return true;
                    }
                    i += 2 + L;
                }
                error = "no scan";
                return false;
            }
        } // namespace

        bool is_dpcm_jfif(const uint8_t *data, size_t len)
        {
            Header h;
            std::string err;
            return parse_header(data, len, h, err) && h.have_dqt && h.dqt_zero;
        }

        bool decode_dpcm_jfif(const uint8_t *data, size_t len, std::vector<uint16_t> &counts,
                              int &width, int &height, std::string &error)
        {
            Header h;
            if (!parse_header(data, len, h, error))
                return false;
            if (!h.dc.valid || !h.ac.valid || h.width <= 0 || h.height <= 0)
            {
                error = "missing tables or size";
                return false;
            }
            const int bx = (h.width + 7) / 8, by = (h.height + 7) / 8;
            const size_t nblocks = (size_t)bx * by;
            const size_t dri = h.dri ? h.dri : nblocks;

            // Unstuff entropy-coded data, split on RSTn, stop at EOI.
            // (EPIC puts padding bytes before markers; they end up unused.)
            std::vector<uint8_t> scan;
            scan.reserve(len - h.scan_start);
            std::vector<size_t> seg_start{0}, seg_end;
            for (size_t p = h.scan_start; p < len; p++)
            {
                uint8_t b = data[p];
                if (b == 0xFF && p + 1 < len)
                {
                    uint8_t n = data[p + 1];
                    if (n == 0x00)
                    {
                        scan.push_back(0xFF);
                        p++;
                        continue;
                    }
                    if (n >= 0xD0 && n <= 0xD7)
                    {
                        seg_end.push_back(scan.size());
                        seg_start.push_back(scan.size());
                        p++;
                        continue;
                    }
                    if (n == 0xD9)
                        break;
                    if (n == 0xFF) // fill byte
                        continue;
                }
                scan.push_back(b);
            }
            seg_end.push_back(scan.size());

            // Huffman decode: coefficients in zigzag *stream* order
            std::vector<int32_t> zz(nblocks * 64, 0);
            size_t blk = 0;
            for (size_t s = 0; s < seg_start.size() && blk < nblocks; s++)
            {
                size_t pos = seg_start[s];
                const size_t end = seg_end[s];
                uint64_t acc = 0;
                int nb = 0;
                int32_t pred = 0;
                for (size_t b = 0; b < dri && blk < nblocks; b++, blk++)
                {
                    int32_t *out = &zz[blk * 64];
                    int k = 0;
                    while (k < 64)
                    {
                        while (nb <= 32) // >= 33 bits: 16 code + 15 value max
                        {
                            acc = ((acc << 8) | (pos < end ? scan[pos] : 0)) & 0xFFFFFFFFFFULL;
                            pos++;
                            nb += 8;
                        }
                        int peek = (int)((acc >> (nb - 16)) & 0xFFFF);
                        const HuffLut &lut = k == 0 ? h.dc : h.ac;
                        int sym = lut.sym[peek], ln = lut.len[peek];
                        if (ln == 0)
                        {
                            error = "bad Huffman code in block " + std::to_string(blk);
                            return false;
                        }
                        nb -= ln;
                        int t;
                        if (k == 0)
                            t = sym;
                        else
                        {
                            int r = sym >> 4;
                            t = sym & 15;
                            if (t == 0)
                            {
                                if (r == 15)
                                {
                                    k += 16;
                                    continue;
                                }
                                break; // EOB
                            }
                            k += r;
                        }
                        int32_t v = 0;
                        if (t)
                        {
                            nb -= t;
                            v = (int32_t)((acc >> nb) & ((1u << t) - 1));
                            if (v < (1 << (t - 1)))
                                v = v - (1 << t) + 1;
                        }
                        if (k == 0)
                            v = pred += v;
                        if (k < 64)
                            out[k] = v;
                        k++;
                    }
                }
            }
            if (blk < nblocks)
            {
                error = "scan ended after " + std::to_string(blk) + " of " + std::to_string(nblocks) + " blocks";
                return false;
            }

            // DPCM reconstruction, block raster order inside each block
            width = h.width;
            height = h.height;
            counts.assign((size_t)width * height, 0);
            for (int yb = 0; yb < by; yb++)
            {
                int32_t carry = 0; // last pixel of the previous block in this block row
                for (int xb = 0; xb < bx; xb++)
                {
                    const int32_t *e = &zz[((size_t)yb * bx + xb) * 64];
                    int32_t s = carry;
                    for (int k = 0; k < 64; k++)
                    {
                        s += e[k];
                        int y = yb * 8 + k / 8, x = xb * 8 + k % 8;
                        if (y < height && x < width)
                            counts[(size_t)y * width + x] = (uint16_t)std::clamp<int32_t>(s, 0, 4095);
                    }
                    carry = s;
                }
            }
            return true;
        }
    } // namespace epic
} // namespace dscovr
