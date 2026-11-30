#include "epic_reader.h"
#include "epic_dpcm.h"
#include "logger.h"
#include "image/jpeg12_utils.h"
#include "image/io.h"

namespace dscovr
{
    namespace epic
    {
        namespace
        {
            const size_t PKT_SIZE = 1080;
            const size_t CPIO_HDR = 110; // cpio "newc": magic 070701 + 13 8-digit hex fields
            const size_t MAX_NAME = 512;
            const size_t MAX_FILE = 32 << 20;

            bool hex8(const uint8_t *p, size_t &v)
            {
                v = 0;
                for (int i = 0; i < 8; i++)
                {
                    int c = p[i], d;
                    if (c >= '0' && c <= '9')
                        d = c - '0';
                    else if (c >= 'a' && c <= 'f')
                        d = c - 'a' + 10;
                    else if (c >= 'A' && c <= 'F')
                        d = c - 'A' + 10;
                    else
                        return false;
                    v = (v << 4) | d;
                }
                return true;
            }
        } // namespace

        EPICReader::EPICReader()
        {
        }

        EPICReader::~EPICReader()
        {
        }

        // EPIC sends a cpio archive; every member starts at the beginning of a packet.
        bool EPICReader::parse_header(uint8_t *pkt, std::string &name_out, size_t &data_start, size_t &total)
        {
            if (pkt[0] != '0' || pkt[1] != '7' || pkt[2] != '0' || pkt[3] != '7' || pkt[4] != '0' || pkt[5] != '1')
                return false;

            size_t filesize, namesize;
            if (!hex8(&pkt[6 + 8 * 6], filesize) || !hex8(&pkt[6 + 8 * 11], namesize))
                return false;
            if (namesize == 0 || namesize > MAX_NAME || CPIO_HDR + namesize > PKT_SIZE || filesize > MAX_FILE)
                return false;

            std::string name((char *)&pkt[CPIO_HDR], namesize - 1); // e.g. comp/down/pri03/b1021002.j00
            if (name.find("TRAILER!!!") != std::string::npos)
                return false;
            size_t slash = name.rfind('/');
            if (slash != std::string::npos)
                name = name.substr(slash + 1);
            size_t dot = name.find('.');
            if (dot != std::string::npos)
                name = name.substr(0, dot);

            name_out = name;
            data_start = (CPIO_HDR + namesize + 3) & ~size_t(3);
            total = data_start + filesize;
            return true;
        }

        void EPICReader::finish_file()
        {
            if (wip_payload.size() < wip_total)
            {
                logger->warn("EPIC %s incomplete (%d of %d bytes), skipped", wip_name.c_str(),
                             (int)(wip_payload.size() > wip_data_start ? wip_payload.size() - wip_data_start : 0),
                             (int)(wip_total - wip_data_start));
                return;
            }

            uint8_t *data = wip_payload.data() + wip_data_start;
            size_t len = wip_total - wip_data_start;

            image::Image img;
            if (is_dpcm_jfif(data, len))
            {
                // Lossless DPCM variant (all bands except V): libjpeg would give a flat image
                std::vector<uint16_t> counts;
                int w = 0, h = 0;
                std::string err;
                if (!decode_dpcm_jfif(data, len, counts, w, h, err))
                {
                    logger->error("EPIC %s: %s", wip_name.c_str(), err.c_str());
                    return;
                }
                img = image::Image(16, w, h, 1);
                for (size_t i = 0; i < counts.size(); i++)
                    img.set(i, counts[i] << 4); // same 12 -> 16 bit scaling as decompress_jpeg12
            }
            else
            {
                // Real DCT JPEG (V band)
                img = image::decompress_jpeg12(data, (int)len);
            }

            if (img.size() == 0)
            {
                logger->error("EPIC %s: could not decode", wip_name.c_str());
                return;
            }

            image::save_img(img, directory + "/" + wip_name);
            img_c++;
        }

        void EPICReader::work(uint8_t *pkt)
        {
            std::string name;
            size_t data_start, total;
            if (parse_header(pkt, name, data_start, total))
            {
                // A new member starts: anything still pending was cut short
                if (!wip_payload.empty())
                    finish_file();
                wip_payload.clear();
                wip_name = name;
                wip_data_start = data_start;
                wip_total = total;
            }
            else if (wip_total == 0)
            {
                return; // padding after a file, or no header seen yet
            }

            wip_payload.insert(wip_payload.end(), pkt, pkt + PKT_SIZE);

            if (wip_payload.size() >= wip_total)
            {
                finish_file();
                wip_payload.clear();
                wip_total = 0;
            }
        }
    }
}
