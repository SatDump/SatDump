#include "mpdu.h"
#include <cstdint>
#include <cmath>

namespace ccsds
{
    namespace ccsds_aos
    {
        // Parse MPDU from CADU
        MPDU parseMPDU(uint8_t *cadu, bool hasVCDUInsertZone, int insertZoneSize)
        {
            if (cadu == nullptr)
                return {2047, nullptr};

            int iz = (hasVCDUInsertZone && insertZoneSize > 0) ? insertZoneSize : 0;
            uint16_t first_header_pointer = static_cast<uint16_t>(((cadu[10 + iz] & 0b111) << 8) | cadu[11 + iz]);
            return {first_header_pointer, &cadu[12 + iz]};
        }

    } // namespace libccsds
}