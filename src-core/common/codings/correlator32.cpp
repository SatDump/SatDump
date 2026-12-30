#include "correlator32.h"

uint32_t rotate_64(uint32_t word, uint32_t p)
{
    uint32_t i = word & 0xaaaaaaaa;
    uint32_t q = word & 0x55555555;

    switch (p)
    {
    case PHASE_0:
        break;
    case PHASE_90:
        word = ((i ^ 0xaaaaaaaa) >> 1) | (q << 1);
        break;
    case PHASE_180:
        word = word ^ 0xffffffff;
        break;
    case PHASE_270:
        word = (i >> 1) | ((q ^ 0x55555555) << 1);
        break;
    default:
        break;
    }

    return ((word & 0x55555555) << 1) | ((word & 0xAAAAAAAA) >> 1);
}

int corr_64(uint32_t v1, uint32_t v2)
{
    int cor = 0;
    uint32_t diff = v1 ^ v2;
    for (; diff; cor++)
        diff &= diff - 1;
    return 32 - cor;
}

uint32_t swapIQ(uint32_t in)
{
    uint32_t i = in & 0xaaaaaaaa;
    uint32_t q = in & 0x55555555;
    return (i >> 1) | (q << 1);
}

Correlator32::Correlator32(constellation_t mod, uint32_t syncword) : d_modulation(mod)
{
    hard_buf = new uint8_t[8192 * 20]();

    if (d_modulation == BPSK)
    {
        // Generate syncwords
        syncwords[0] = syncword;
        syncwords[1] = syncword ^ 0xFFFFFFFFFF;
    }
    else if (d_modulation == QPSK)
    {
        // Generate syncwords
        for (int i = 0; i < 4; i++)
            syncwords[i] = rotate_64(syncword, (phase_t)i);

        // Generate rotated syncwords
        for (int i = 4; i < 8; i++)
            syncwords[i] = rotate_64((swapIQ(syncword) ^ 0xFFFFFFFFFF), (phase_t)(i - 4));
    }
}

Correlator32::~Correlator32()
{
    delete[] hard_buf;
}

int Correlator32::correlate(int8_t *soft_input, phase_t &phase, bool &swap, int &cor, int length)
{
    if (soft_input == nullptr || length < 32)
    {
        cor = 0;
        phase = PHASE_0;
        swap = false;
        return 0;
    }

    int correlation = 0, offset = 0;
    uint32_t current = 0;
    for (int i = 0; i < 32; i++)
        current = (current << 1) | static_cast<uint32_t>(soft_input[i] >= 0);

    if (d_modulation == BPSK)
    {
        // Check pos 0
        for (int p = 0; p < 2; p++)
        {
            int corr = corr_64(syncwords[p], current);
            if (corr > 27)
            {
                cor = corr;
                phase = p ? PHASE_180 : PHASE_0;
                swap = false;
                return 0;
            }
        }

        // Check all valid 32-bit windows [0 .. length - 32]
        for (int off = 0; off <= length - 32; off++)
        {
            for (int p = 0; p < 2; p++)
            {
                int corr = corr_64(syncwords[p], current);
                if (corr > correlation)
                {
                    correlation = corr;
                    offset = off;
                    phase = p ? PHASE_180 : PHASE_0;
                    swap = false;
                }
            }

            if (off + 32 < length)
                current = (current << 1) | static_cast<uint32_t>(soft_input[off + 32] >= 0);
        }
    }
    else if (d_modulation == QPSK)
    {
        // Check pos 0
        for (int p = 0; p < 8; p++)
        {
            int corr = corr_64(syncwords[p], current);
            if (corr > 27)
            {
                cor = corr;
                phase = (phase_t)(p % 4);
                swap = (p / 4) == 0;
                return 0;
            }
        }

        // Check all valid QPSK symbol-aligned 32-bit windows [0 .. length - 32]
        for (int off = 0; off <= length - 32; off += 2)
        {
            for (int p = 0; p < 8; p++)
            {
                int corr = corr_64(syncwords[p], current);
                if (corr > correlation)
                {
                    correlation = corr;
                    offset = off;
                    phase = (phase_t)(p % 4);
                    swap = (p / 4) == 0;
                }
            }

            if (off + 33 < length)
            {
                current = (current << 2) |
                          (static_cast<uint32_t>(soft_input[off + 32] >= 0) << 1) |
                          static_cast<uint32_t>(soft_input[off + 33] >= 0);
            }
        }
    }

    cor = correlation;
    return offset;
}