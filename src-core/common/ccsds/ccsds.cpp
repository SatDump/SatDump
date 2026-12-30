#include "ccsds.h"
#include <cmath>
#include <cstdint>
#include <cstring>

#include <cstdio>

namespace ccsds
{
    CCSDSHeader::CCSDSHeader() {}

    CCSDSHeader::CCSDSHeader(uint8_t *rawi)
    {
        std::memcpy(raw, rawi, 6);
        version = rawi[0] >> 5;
        type = (rawi[0] >> 4) % 2;
        secondary_header_flag = (rawi[0] >> 3) % 2;
        apid = (rawi[0] % (int)pow(2, 3)) << 8 | rawi[1];
        sequence_flag = rawi[2] >> 6;
        packet_sequence_count = (rawi[2] % (int)pow(2, 6)) << 8 | rawi[3];
        packet_length = rawi[4] << 8 | rawi[5];
    }

    void CCSDSHeader::encodeHDR()
    {
        raw[0] = (version & 0b111) << 5 | (type & 0b1) << 4 | (secondary_header_flag & 0b1) << 3 | ((apid >> 8) & 0b111);
        raw[1] = apid & 0xFF;
        raw[2] = (sequence_flag & 0b11) << 6 | ((packet_sequence_count >> 8) & 0b111111);
        raw[3] = packet_sequence_count & 0xFF;
        raw[4] = packet_length >> 8;
        raw[5] = packet_length & 0xFF;
    }

    void CCSDSPacket::encodeHDR()
    {
        if (payload.empty())
            header.packet_length = 0;
        else if (payload.size() > 65536U)
            header.packet_length = 65535U;
        else
            header.packet_length = static_cast<uint16_t>(payload.size() - 1U);
        header.encodeHDR();
    }

    // Parse CCSDS header
    CCSDSHeader parseCCSDSHeader(uint8_t *header) { return CCSDSHeader(header); }

    CCSDSHeader::CCSDSHeader(const CCSDSHeader &v) noexcept
    {
        memcpy(raw, v.raw, 6);
        version = v.version;
        type = v.type;
        secondary_header_flag = v.secondary_header_flag;
        apid = v.apid;
        sequence_flag = v.sequence_flag;
        packet_sequence_count = v.packet_sequence_count;
        packet_length = v.packet_length;
    }

    CCSDSHeader &CCSDSHeader::operator=(const CCSDSHeader &v) noexcept
    {
        if (this != &v)
        {
            memcpy(raw, v.raw, 6);
            version = v.version;
            type = v.type;
            secondary_header_flag = v.secondary_header_flag;
            apid = v.apid;
            sequence_flag = v.sequence_flag;
            packet_sequence_count = v.packet_sequence_count;
            packet_length = v.packet_length;
        }
        return *this;
    };

    CCSDSPacket::CCSDSPacket(const CCSDSPacket &v) noexcept
    {
        header = v.header;
        payload = v.payload;
    }

    CCSDSPacket &CCSDSPacket::operator=(const CCSDSPacket &v) noexcept
    {
        if (this != &v)
        {
            header = v.header;
            payload = v.payload;
        }
        return *this;
    };

    bool crcCheckCCITT(CCSDSPacket &pkt)
    {
        if (pkt.payload.size() < 2)
            return false;

        uint16_t crc2 = static_cast<uint16_t>((static_cast<uint16_t>(pkt.payload[pkt.payload.size() - 2]) << 8) |
                                              static_cast<uint16_t>(pkt.payload[pkt.payload.size() - 1]));
        uint16_t crc = 0xFFFFU;

        const uint16_t CCITT_CRC_GEN = 0x1021U;
        const size_t data_len = pkt.payload.size() + 6U - 2U;
        for (size_t j = 0; j < data_len; j++)
        {
            uint8_t val = j < 6U ? pkt.header.raw[j] : pkt.payload[j - 6U];

            uint16_t dataByte = static_cast<uint16_t>(static_cast<uint16_t>(val) << 8);
            for (int i = 8; i > 0; i--)
            {
                if ((dataByte ^ crc) & 0x8000U)
                    crc = static_cast<uint16_t>((crc << 1) ^ CCITT_CRC_GEN);
                else
                    crc = static_cast<uint16_t>(crc << 1);
                dataByte = static_cast<uint16_t>(dataByte << 1);
            }
        }

        return crc == crc2;
    }

    bool crcCheckHLDC32(CCSDSPacket &pkt)
    {
        if (pkt.payload.size() < 4)
            return false;

        uint32_t crc2 = (static_cast<uint32_t>(pkt.payload[pkt.payload.size() - 4]) << 24) |
                        (static_cast<uint32_t>(pkt.payload[pkt.payload.size() - 3]) << 16) |
                        (static_cast<uint32_t>(pkt.payload[pkt.payload.size() - 2]) << 8) |
                        static_cast<uint32_t>(pkt.payload[pkt.payload.size() - 1]);
        uint32_t crc = 0xFFFFFFFFU;

        const uint32_t HDLC_CRC_GEN = 0xEDB88320U;
        const size_t data_len = pkt.payload.size() + 6U - 4U;
        for (size_t j = 0; j < data_len; j++)
        {
            uint8_t val = j < 6U ? pkt.header.raw[j] : pkt.payload[j - 6U];
            crc ^= static_cast<uint32_t>(val);
            for (int i = 0; i < 8; i++)
            {
                if (crc & 1U)
                    crc = (crc >> 1) ^ HDLC_CRC_GEN;
                else
                    crc >>= 1;
            }
        }

        return (crc ^ 0xFFFFFFFFU) == crc2;
    }

    bool crcCheckVerticalParity(CCSDSPacket &pkt)
    {
        if (pkt.payload.size() < 2)
            return false;

        uint16_t crc2 = static_cast<uint16_t>((static_cast<uint16_t>(pkt.payload[pkt.payload.size() - 2]) << 8) |
                                              static_cast<uint16_t>(pkt.payload[pkt.payload.size() - 1]));

        uint16_t checksum = 0;
        const size_t data_len = pkt.payload.size() + 6U - 2U;
        for (size_t j = 0; j < data_len; j += 2U)
        {
            uint8_t val1 = j < 6U ? pkt.header.raw[j] : pkt.payload[j - 6U];
            uint8_t val2 = 0;
            if (j + 1U < data_len)
                val2 = (j + 1U < 6U) ? pkt.header.raw[j + 1U] : pkt.payload[j + 1U - 6U];
            checksum ^= static_cast<uint16_t>((static_cast<uint16_t>(val1) << 8) | static_cast<uint16_t>(val2));
        }

        return crc2 == checksum;
    }
} // namespace ccsds