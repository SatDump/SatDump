#include "ccsds_time.h"

namespace ccsds
{
    time_t parseCCSDSTime(CCSDSPacket &pkt, int offset, int ms_scale)
    {
        if (pkt.payload.size() < 6 || ms_scale == 0)
            return static_cast<time_t>(-1);

        uint16_t days = static_cast<uint16_t>((static_cast<uint16_t>(pkt.payload[0]) << 8) | pkt.payload[1]);
        uint32_t milliseconds_of_day = (static_cast<uint32_t>(pkt.payload[2]) << 24) |
                                       (static_cast<uint32_t>(pkt.payload[3]) << 16) |
                                       (static_cast<uint32_t>(pkt.payload[4]) << 8) |
                                       static_cast<uint32_t>(pkt.payload[5]);

        int64_t total_days = static_cast<int64_t>(offset) + static_cast<int64_t>(days);
        return static_cast<time_t>(total_days * 86400LL + static_cast<int64_t>(milliseconds_of_day) / static_cast<int64_t>(ms_scale));
    }

    double parseCCSDSTimeFull(CCSDSPacket &pkt, int offset, int ms_scale, int us_of_ms_scale)
    {
        if (pkt.payload.size() < 8 || ms_scale == 0 || us_of_ms_scale == 0)
            return -1.0;

        uint16_t days = static_cast<uint16_t>((static_cast<uint16_t>(pkt.payload[0]) << 8) | pkt.payload[1]);
        uint32_t milliseconds_of_day = (static_cast<uint32_t>(pkt.payload[2]) << 24) |
                                       (static_cast<uint32_t>(pkt.payload[3]) << 16) |
                                       (static_cast<uint32_t>(pkt.payload[4]) << 8) |
                                       static_cast<uint32_t>(pkt.payload[5]);
        uint16_t microseconds_of_millisecond = static_cast<uint16_t>((static_cast<uint16_t>(pkt.payload[6]) << 8) | pkt.payload[7]);

        double total_days = static_cast<double>(static_cast<int64_t>(offset) + static_cast<int64_t>(days));
        return total_days * 86400.0 + static_cast<double>(milliseconds_of_day) / static_cast<double>(ms_scale) +
               static_cast<double>(microseconds_of_millisecond) / static_cast<double>(us_of_ms_scale);
    }

    double parseCCSDSTimeFullRaw(uint8_t *data, int offset, int ms_scale, int us_of_ms_scale)
    {
        if (data == nullptr || ms_scale == 0 || us_of_ms_scale == 0)
            return -1.0;

        uint16_t days = static_cast<uint16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
        uint32_t milliseconds_of_day = (static_cast<uint32_t>(data[2]) << 24) |
                                       (static_cast<uint32_t>(data[3]) << 16) |
                                       (static_cast<uint32_t>(data[4]) << 8) |
                                       static_cast<uint32_t>(data[5]);
        uint16_t microseconds_of_millisecond = static_cast<uint16_t>((static_cast<uint16_t>(data[6]) << 8) | data[7]);

        double total_days = static_cast<double>(static_cast<int64_t>(offset) + static_cast<int64_t>(days));
        return total_days * 86400.0 + static_cast<double>(milliseconds_of_day) / static_cast<double>(ms_scale) +
               static_cast<double>(microseconds_of_millisecond) / static_cast<double>(us_of_ms_scale);
    }

    double parseCCSDSTimeFullRawUnsegmented(uint8_t *data, int offset, double ms_scale)
    {
        if (data == nullptr)
            return -1.0;

        uint8_t seconds_to_convert = data[1] & 0b1111111;
        uint32_t seconds_since_epoch = (static_cast<uint32_t>(data[2]) << 24) |
                                       (static_cast<uint32_t>(data[3]) << 16) |
                                       (static_cast<uint32_t>(data[4]) << 8) |
                                       static_cast<uint32_t>(data[5]);
        uint16_t subsecond_time = static_cast<uint16_t>((static_cast<uint16_t>(data[6]) << 8) | data[7]);

        return static_cast<double>(offset) * 86400.0 +
               (static_cast<double>(seconds_since_epoch) - static_cast<double>(seconds_to_convert)) +
               static_cast<double>(subsecond_time) * ms_scale;
    }
}