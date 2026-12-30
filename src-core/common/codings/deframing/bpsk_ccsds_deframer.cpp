#include "bpsk_ccsds_deframer.h"
#include <cstdint>
#include <cstring>

namespace deframing
{
    BPSK_CCSDS_Deframer::BPSK_CCSDS_Deframer(int cadu_size, uint32_t sync) : CADU_ASM(sync),
                                                                             CADU_ASM_INV(sync ^ 0xFFFFFFFF),
                                                                             CADU_SIZE(cadu_size)
    {
        if (CADU_SIZE >= CADU_ASM_SIZE)
        {
            int pad = CADU_PADDING > 0 ? CADU_PADDING : 0;
            frame_buffer_size = (CADU_SIZE + pad + 7) / 8 + 8;
            frame_buffer = new uint8_t[frame_buffer_size]();
        }
        else
        {
            frame_buffer_size = 0;
            frame_buffer = nullptr;
        }
    }

    BPSK_CCSDS_Deframer::~BPSK_CCSDS_Deframer()
    {
        delete[] frame_buffer;
    }

    int BPSK_CCSDS_Deframer::getState()
    {
        return d_state;
    }

    int BPSK_CCSDS_Deframer::work(uint8_t *input, int size, uint8_t *output)
    {
        if (CADU_SIZE < CADU_ASM_SIZE || frame_buffer == nullptr || input == nullptr || output == nullptr || size <= 0)
            return 0;

        int eff_pad = CADU_PADDING > 0 ? CADU_PADDING : 0;
        int out_bytes = (CADU_SIZE + eff_pad) / 8;
        int needed_bytes = (CADU_SIZE + eff_pad + 7) / 8 + 8;
        if (needed_bytes > frame_buffer_size)
        {
            uint8_t *new_buf = new uint8_t[needed_bytes]();
            memcpy(new_buf, frame_buffer, static_cast<size_t>(frame_buffer_size));
            delete[] frame_buffer;
            frame_buffer = new_buf;
            frame_buffer_size = needed_bytes;
        }
        int frame_count = 0;

        for (int ibit = 0; ibit < size; ibit++) // We work bit-per-bit
        {
            shifter = shifter << 1 | input[ibit];

            if (in_frame)
            {
                write_bit(input[ibit] ^ bit_inversion);

                if (bit_of_frame == CADU_SIZE) // Write frame out
                {
                    memcpy(&output[frame_count * out_bytes], frame_buffer, static_cast<size_t>(out_bytes));
                    frame_count++;
                }
                else if (bit_of_frame == CADU_SIZE + CADU_ASM_SIZE - 1) // Skip to the next ASM
                {
                    in_frame = false;
                }

                continue;
            }

            bool matched = false;
            if (d_state == STATE_NOSYNC)
            {
                if (shifter == CADU_ASM) //(compare_32(shifter, CADU_ASM) < d_state)
                {
                    bit_inversion = false;
                    reset_frame();
                    matched = true;
                    d_state = STATE_SYNCING;
                    d_good_asm = d_invalid_asm = 0;
                }
                else if (shifter == CADU_ASM_INV) //(compare_32(shifter, CADU_ASM_INV) < d_state)
                {
                    bit_inversion = true;
                    reset_frame();
                    matched = true;
                    d_state = STATE_SYNCING;
                    d_good_asm = d_invalid_asm = 0;
                }
            }
            else if (d_state == STATE_SYNCING)
            {
                if (compare_32(shifter, bit_inversion ? CADU_ASM_INV : CADU_ASM) < d_state)
                {
                    reset_frame();
                    matched = true;
                    d_invalid_asm = 0;
                    d_good_asm++;

                    if (d_good_asm > 10)
                        d_state = STATE_SYNCED;
                }
                else
                {
                    d_invalid_asm++;
                    d_good_asm = 0;

                    if (d_invalid_asm > 2)
                    {
                        d_state = STATE_NOSYNC;
                    }
                }
            }
            else if (d_state == STATE_SYNCED)
            {
                if (compare_32(shifter, bit_inversion ? CADU_ASM_INV : CADU_ASM) < d_state)
                {
                    reset_frame();
                    matched = true;
                }
                else
                {
                    d_good_asm = d_invalid_asm = 0;
                    d_state = STATE_NOSYNC; // Reset to hard NOSYNC, so we correct for a possible new inversion state
                }
            }

            if (matched)
            {
                if (bit_of_frame == CADU_SIZE)
                {
                    memcpy(&output[frame_count * out_bytes], frame_buffer, static_cast<size_t>(out_bytes));
                    frame_count++;
                    in_frame = false;
                }
                else
                {
                    in_frame = true;
                }
            }
        }

        return frame_count;
    }

    void BPSK_CCSDS_Deframer::write_bit(uint8_t b)
    {
        int byte_idx = bit_of_frame / 8;
        if (byte_idx >= 0 && byte_idx < frame_buffer_size)
            frame_buffer[byte_idx] = static_cast<uint8_t>((frame_buffer[byte_idx] << 1) | (b & 1U));
        bit_of_frame++;
    }

    void BPSK_CCSDS_Deframer::reset_frame()
    {
        if (CADU_SIZE < CADU_ASM_SIZE)
            return;
        int eff_pad = CADU_PADDING > 0 ? CADU_PADDING : 0;
        int out_bytes = (CADU_SIZE + eff_pad) / 8;
        int needed_bytes = (CADU_SIZE + eff_pad + 7) / 8 + 8;
        if (needed_bytes > frame_buffer_size)
        {
            delete[] frame_buffer;
            frame_buffer = new uint8_t[needed_bytes]();
            frame_buffer_size = needed_bytes;
        }
        memset(frame_buffer, 0, static_cast<size_t>(out_bytes));
        frame_buffer[0] = CADU_ASM >> 24;
        frame_buffer[1] = CADU_ASM >> 16;
        frame_buffer[2] = CADU_ASM >> 8;
        frame_buffer[3] = CADU_ASM >> 0;
        bit_of_frame = CADU_ASM_SIZE;
    }
}