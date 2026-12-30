#include "vcdu.h"
#include <cstdint>
#include <cmath>

namespace ccsds
{
    namespace ccsds_tm
    {
        // Parse VCDU from CADU
        VCDU parseVCDU(uint8_t *cadu)
        {
            uint8_t version = cadu[4] >> 6;
            uint16_t spacecraft_id = static_cast<uint16_t>(((cadu[4] & 0b111111) << 4) | (cadu[5] >> 4));
            uint8_t vcid = (cadu[5] >> 1) & 7;
            bool ocf_flag = (cadu[5] & 1) != 0;
            uint8_t mc_frame_count = cadu[6];
            uint8_t vc_frame_count = cadu[7];
            bool sec_hdr_flag = (cadu[8] & 0x80) != 0;
            bool sync_flag = (cadu[8] & 0x40) != 0;
            bool pkt_order_flag = (cadu[8] & 0x20) != 0;
            uint8_t seg_len_id = (cadu[8] >> 3) & 0x03;
            uint16_t first_header_pointer = static_cast<uint16_t>(((cadu[8] & 0x07) << 8) | cadu[9]);
            uint32_t vcdu_counter = vc_frame_count;
            bool replay_flag = false;
            return {version, spacecraft_id, vcid, vcdu_counter, replay_flag,
                    ocf_flag, mc_frame_count, vc_frame_count,
                    sec_hdr_flag, sync_flag, pkt_order_flag, seg_len_id, first_header_pointer};
        }
    } // namespace libccsds
} // namespace proba