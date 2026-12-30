#pragma once

#include <cstdint>
#include <vector>

namespace ccsds
{
    namespace ccsds_tm
    {
        // Struct representing a VCDU
        struct VCDU
        {
            uint8_t version;
            uint16_t spacecraft_id;
            uint8_t vcid;
            uint32_t vcdu_counter;
            bool replay_flag;
            bool ocf_flag;
            uint8_t mc_frame_count;
            uint8_t vc_frame_count;
            bool sec_hdr_flag;
            bool sync_flag;
            bool pkt_order_flag;
            uint8_t seg_len_id;
            uint16_t first_header_pointer;
        };

        // Parse VCDU from CADU
        VCDU parseVCDU(uint8_t *cadu);

    } // namespace libccsds
} // namespace proba