#include "mpdu.h"
#include <cstdint>
#include <cmath>

namespace ccsds
{
    namespace ccsds_tm
    {
        // Parse MPDU from CADU
        MPDU parseMPDU(uint8_t *cadu, bool hasVCDUInsertZone, int insertZoneSize, int mpdu_insert_zone)
        {
            if (cadu == nullptr)
                return {2047, nullptr};

            int iz = (hasVCDUInsertZone && insertZoneSize > 0) ? insertZoneSize : 0;
            int miz = (mpdu_insert_zone > 0) ? mpdu_insert_zone : 0;
            uint16_t first_header_pointer = static_cast<uint16_t>(((cadu[8 + iz] & 0b111) << 8) | cadu[9 + iz]);

            return {first_header_pointer, &cadu[10 + iz + miz]};
        }

    } // namespace libccsds
} // namespace proba