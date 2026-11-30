#pragma once

#include <cstdint>
#include <vector>
#include "image/image.h"
#include <string>

namespace dscovr
{
    namespace epic
    {
        class EPICReader
        {
        private:
            std::vector<uint8_t> wip_payload;
            std::string wip_name;     // base name of the file being received, e.g. b1021002
            size_t wip_data_start = 0; // offset of the file data in wip_payload
            size_t wip_total = 0;      // header + name + padding + file size; 0 = no file in progress

            static bool parse_header(uint8_t *pkt, std::string &name, size_t &data_start, size_t &total);
            void finish_file();

        public:
            EPICReader();
            ~EPICReader();

            std::string directory;
            int img_c = 0;

            void work(uint8_t *pkt);
        };
    }
}
