#include "crc_generic.h"

namespace codings
{
    namespace crc
    {
        GenericCRC::GenericCRC(unsigned num_bits,
                               uint64_t poly,
                               uint64_t initial_value,
                               uint64_t final_xor,
                               bool input_reflected,
                               bool result_reflected)
            : d_num_bits((num_bits >= 1 && num_bits <= 64) ? num_bits : 0),
              d_mask(d_num_bits == 0 ? 0
                                     : (d_num_bits == 64 ? ~static_cast<uint64_t>(0)
                                                         : (static_cast<uint64_t>(1) << d_num_bits) - 1)),
              d_initial_value(initial_value & d_mask),
              d_final_xor(final_xor & d_mask),
              d_input_reflected(input_reflected),
              d_result_reflected(result_reflected),
              d_poly(poly & d_mask)
        {
            for (int k = 0; k < 256; ++k)
                d_table[k] = 0;

            if (d_num_bits == 0)
                return;

            if (d_input_reflected)
            {
                d_poly = reflect(d_poly);
                d_initial_value = reflect(d_initial_value);
                if (d_num_bits >= 8)
                {
                    uint64_t crc = 1;
                    int i = 128;
                    do
                    {
                        if (crc & 1)
                            crc = (crc >> 1) ^ d_poly;
                        else
                            crc >>= 1;
                        for (int j = 0; j < 256; j += 2 * i)
                            d_table[i + j] = (crc ^ d_table[j]) & d_mask;
                        i >>= 1;
                    } while (i > 0);
                }
            }
            else if (d_num_bits >= 8)
            {
                const uint64_t msb = static_cast<uint64_t>(1) << (d_num_bits - 1);
                uint64_t crc = msb;
                int i = 1;
                do
                {
                    if (crc & msb)
                        crc = (crc << 1) ^ d_poly;
                    else
                        crc <<= 1;
                    for (int j = 0; j < i; ++j)
                        d_table[i + j] = (crc ^ d_table[j]) & d_mask;
                    i <<= 1;
                } while (i < 256);
            }
        }

        uint64_t GenericCRC::compute(uint8_t *data, unsigned int len)
        {
            if (d_num_bits == 0 || (data == nullptr && len > 0))
                return 0;

            uint64_t rem = d_initial_value;

            if (d_input_reflected)
            {
                if (d_num_bits >= 8)
                {
                    for (unsigned int i = 0; i < len; ++i)
                    {
                        uint8_t byte = data[i];
                        uint8_t idx = (rem ^ byte) & 0xff;
                        rem = d_table[idx] ^ (rem >> 8);
                    }
                }
                else
                {
                    for (unsigned int i = 0; i < len; ++i)
                    {
                        uint8_t byte = data[i];
                        for (int bit = 0; bit < 8; ++bit)
                        {
                            bool lsb = ((rem ^ (byte >> bit)) & 1ULL) != 0;
                            rem >>= 1;
                            if (lsb)
                                rem ^= d_poly;
                        }
                    }
                }
            }
            else
            {
                if (d_num_bits >= 8)
                {
                    for (unsigned int i = 0; i < len; ++i)
                    {
                        uint8_t byte = data[i];
                        uint8_t idx = ((rem >> (d_num_bits - 8)) ^ byte) & 0xff;
                        rem = (d_table[idx] ^ (rem << 8)) & d_mask;
                    }
                }
                else
                {
                    const uint64_t msb = static_cast<uint64_t>(1) << (d_num_bits - 1);
                    for (unsigned int i = 0; i < len; ++i)
                    {
                        uint8_t byte = data[i];
                        for (int bit = 7; bit >= 0; --bit)
                        {
                            bool top = (((rem & msb) != 0) != (((byte >> bit) & 1U) != 0));
                            rem = (rem << 1) & d_mask;
                            if (top)
                                rem ^= d_poly;
                        }
                    }
                }
            }

            if (d_input_reflected != d_result_reflected)
                rem = reflect(rem);

            rem = rem ^ d_final_xor;
            return rem & d_mask;
        }

        uint64_t GenericCRC::reflect(uint64_t word) const
        {
            if (d_num_bits == 0)
                return 0;
            uint64_t ret = word & 1;
            for (unsigned i = 1; i < d_num_bits; ++i)
            {
                word >>= 1;
                ret = (ret << 1) | (word & 1);
            }
            return ret;
        }
    }
}