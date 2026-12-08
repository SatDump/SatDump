#include "nng_source.h"
#include "dsp/block.h"
#include "dsp/block_helpers.h"
#include <cstddef>
#include <cstdint>
#include <exception>
#include <nng/nng.h>

namespace satdump
{
    namespace ndsp
    {
        template <typename T>
        NNGSourceBlock<T>::NNGSourceBlock()
            : Block("nng_source_" + getShortTypeName<T>(), {}, //
                    {{"out", getTypeSampleType<T>()}})
        {
        }

        template <typename T>
        NNGSourceBlock<T>::~NNGSourceBlock()
        {
        }

        template <typename T>
        void NNGSourceBlock<T>::start()
        {
            logger->info("Opening TCP socket on " + std::string("tcp://" + address + ":" + std::to_string(port)));

            nng_sub0_open(&n_sock);
            nng_sub0_socket_subscribe(n_sock, "", 0);
            nng_dialer_create(&n_dialer, n_sock, std::string("tcp://" + address + ":" + std::to_string(port)).c_str());
            nng_dialer_start(n_dialer, (int)0);

            Block::start();
        }

        template <typename T>
        void NNGSourceBlock<T>::stop(bool stop_now, bool force)
        {
            Block::stop(stop_now, force);

            nng_dialer_close(n_dialer);
            nng_socket_close(n_sock);
        }

        template <typename T>
        bool NNGSourceBlock<T>::work()
        {
            if (work_should_exit)
            {
                outputs[0].fifo->wait_enqueue(outputs[0].fifo->newBufferTerminator());
                return true;
            }

            try
            {
                nng_msg *msg = NULL;
                int rv = nng_recvmsg(n_sock, &msg, NNG_FLAG_NONBLOCK);

                if (rv == 0 && msg != NULL)
                {
                    size_t lpkt_size = nng_msg_len(msg);
                    void *data = nng_msg_body(msg);

                    auto oblk = outputs[0].fifo->newBufferSamples(lpkt_size / sizeof(T), sizeof(T));
                    oblk.size = lpkt_size / sizeof(T);
                    memcpy(oblk.template getSamples<T>(), data, oblk.size * sizeof(T));
                    outputs[0].fifo->wait_enqueue(oblk);

                    nng_msg_free(msg);
                }

                return false;
            }
            catch (std::exception &e)
            {
                logger->error("%s", e.what());
                outputs[0].fifo->wait_enqueue(outputs[0].fifo->newBufferTerminator());
                return true;
            }
        }

        template class NNGSourceBlock<complex_t>;
        template class NNGSourceBlock<float>;
        template class NNGSourceBlock<int16_t>;
        template class NNGSourceBlock<int8_t>;
        template class NNGSourceBlock<uint8_t>;
    } // namespace ndsp
} // namespace satdump