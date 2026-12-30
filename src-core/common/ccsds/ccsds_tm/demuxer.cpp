#include "demuxer.h"
#include "mpdu.h"
#include <cstring>
#include <vector>

#define HEADER_LENGTH 6

namespace ccsds
{
    namespace ccsds_tm
    {
        Demuxer::Demuxer(int mpdu_data_size, bool hasInsertZone, int insertZoneSize, int mpdu_insert_zone, bool secondaryHeaderExtendsPkt)
            : MPDU_DATA_SIZE(mpdu_data_size), HAS_INSERT_ZONE(hasInsertZone), INSERT_ZONE_SIZE(insertZoneSize), MPDU_INSERT_ZONE(mpdu_insert_zone),
              SECONDARY_HEADER_EXTENDS_PKT(secondaryHeaderExtendsPkt)
        {
            // Init variables
            currentCCSDSPacket.header.packet_length = 0;
            currentPacketPayloadLength = 0;
            remainingPacketLength = 0;
            totalPacketLength = 0;
            inHeader = false;
            inHeaderBuffer = 0;
            abortPacket();
        }

        // Fill header and packet lengths
        void Demuxer::readPacket(uint8_t *h)
        {
            currentCCSDSPacket.payload.clear();
            workingOnPacket = true;
            currentCCSDSPacket.header = parseCCSDSHeader(h);
            currentPacketPayloadLength = currentCCSDSPacket.header.packet_length + 1 + (SECONDARY_HEADER_EXTENDS_PKT ? (currentCCSDSPacket.header.secondary_header_flag ? 8 : 0) : 0);
            totalPacketLength = currentPacketPayloadLength + HEADER_LENGTH;
            remainingPacketLength = currentPacketPayloadLength;
        }

        // Clear everything and push into packet buffer
        void Demuxer::pushPacket()
        {
            ccsdsBuffer.push_back(currentCCSDSPacket);
            currentCCSDSPacket.payload.clear();
            currentCCSDSPacket.header.packet_length = 0;
            currentPacketPayloadLength = 0;
            remainingPacketLength = 0;
            workingOnPacket = false;
        }

        // Push data into the packet
        void Demuxer::pushPayload(uint8_t *data, int length)
        {
            if (length <= 0)
                return;
            for (int i = 0; i < length; i++)
                currentCCSDSPacket.payload.push_back(data[i]);

            remainingPacketLength -= length;
        }

        // ABORT!
        void Demuxer::abortPacket()
        {
            workingOnPacket = false;
            currentCCSDSPacket.payload.clear();
            currentCCSDSPacket.header.packet_length = 0;
            currentPacketPayloadLength = 0;
            remainingPacketLength = 0;
        };

        std::vector<CCSDSPacket> Demuxer::work(uint8_t *cadu)
        {
            ccsdsBuffer.clear(); // Clear buffer from previous run

            if (cadu == nullptr || MPDU_DATA_SIZE <= 0)
                return ccsdsBuffer;

            MPDU mpdu = parseMPDU(cadu, HAS_INSERT_ZONE, INSERT_ZONE_SIZE, MPDU_INSERT_ZONE); // Parse M-PDU Header

            // This is idle
            if (mpdu.first_header_pointer == 2046)
            {
                return ccsdsBuffer;
            }

            // Sanity check, if the first header pointer points outside the data payload
            if (mpdu.first_header_pointer < 2047 && mpdu.first_header_pointer >= MPDU_DATA_SIZE)
            {
                return ccsdsBuffer;
            }

            // If we're in a header or so,
            // we may need to read with an offset
            int offset = 0;

            // We're parsing a header split across frames
            if (inHeader)
            {
                int needed = HEADER_LENGTH - inHeaderBuffer;
                int avail = (mpdu.first_header_pointer < 2047) ? static_cast<int>(mpdu.first_header_pointer) : MPDU_DATA_SIZE;
                if (needed < 0)
                {
                    inHeader = false;
                    inHeaderBuffer = 0;
                    abortPacket();
                }
                else if (mpdu.first_header_pointer < 2047 && avail < needed)
                {
                    // Truncated split header superseded by new packet header at FHP
                    inHeader = false;
                    inHeaderBuffer = 0;
                    abortPacket();
                }
                else if (avail < needed)
                {
                    // Frame is smaller than remaining header bytes; accumulate safely
                    std::memcpy(&headerBuffer[inHeaderBuffer], &mpdu.data[0], static_cast<size_t>(avail));
                    inHeaderBuffer += avail;
                    return ccsdsBuffer;
                }
                else
                {
                    inHeader = false;
                    if (needed > 0)
                        std::memcpy(&headerBuffer[inHeaderBuffer], &mpdu.data[0], static_cast<size_t>(needed));
                    offset = needed;
                    inHeaderBuffer = HEADER_LENGTH;
                    readPacket(headerBuffer);
                }
            }

            // Are we working on a packet right now? Still got stuff to write? Then do it!
            if (remainingPacketLength > 0 && workingOnPacket)
            {
                if (mpdu.first_header_pointer < 2047)
                {
                    int avail = static_cast<int>(mpdu.first_header_pointer) - offset;
                    if (avail < remainingPacketLength)
                    {
                        // Incomplete packet truncated before FHP: abort instead of stealing byte at FHP
                        abortPacket();
                    }
                    else
                    {
                        pushPayload(&mpdu.data[offset], remainingPacketLength);
                    }
                }
                else
                {
                    int avail = MPDU_DATA_SIZE - offset;
                    int toWrite = remainingPacketLength > avail ? avail : remainingPacketLength;
                    if (toWrite > 0)
                        pushPayload(&mpdu.data[offset], toWrite);
                }
            }

            // Are we done writing a packet? Push it
            if (remainingPacketLength == 0 && workingOnPacket)
            {
                pushPacket();
            }

            // Parse any new Space Packets starting at first_header_pointer
            if (mpdu.first_header_pointer < 2047)
            {
                int nextHeaderPointer = static_cast<int>(mpdu.first_header_pointer);
                while (nextHeaderPointer < MPDU_DATA_SIZE)
                {
                    if (nextHeaderPointer + HEADER_LENGTH <= MPDU_DATA_SIZE)
                    {
                        readPacket(&mpdu.data[nextHeaderPointer]);

                        int avail = MPDU_DATA_SIZE - (nextHeaderPointer + HEADER_LENGTH);
                        int toWrite = remainingPacketLength > avail ? avail : remainingPacketLength;
                        if (toWrite > 0)
                            pushPayload(&mpdu.data[nextHeaderPointer + HEADER_LENGTH], toWrite);

                        if (remainingPacketLength == 0 && workingOnPacket)
                            pushPacket();

                        nextHeaderPointer += totalPacketLength;
                    }
                    else
                    {
                        inHeader = true;
                        inHeaderBuffer = MPDU_DATA_SIZE - nextHeaderPointer;
                        std::memcpy(headerBuffer, &mpdu.data[nextHeaderPointer], static_cast<size_t>(inHeaderBuffer));
                        break;
                    }
                }
            }

            return ccsdsBuffer;
        } // namespace libccsds
    } // namespace ccsds_tm
} // namespace ccsds