#pragma once

#include "../base/remote_handler_backend.h"
#include "core/exception.h"
#include "logger.h"
#include "nlohmann/json.hpp"
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include <nng/nng.h>
#include <nng/http.h>

namespace satdump
{
    namespace handlers
    {
        class TestHttpBackend : public RemoteHandlerBackend
        {
        private:
            std::shared_ptr<RemoteHandlerBackend> bkd2;

            nng_http_server *http_server;
            nng_http_handler *handler_api;
            nng_http_handler *handler_apiG;
            nng_http_handler *handler_apiP;
            nng_socket socket;

        private:
            // HTTP Handler for stats
            static void http_handle(nng_http *conn, void *data, nng_aio *aio)
            {
                nlohmann::json output;

                TestHttpBackend *tthis = (TestHttpBackend *)data;

                output = tthis->bkd2->get_cfg_list();

                std::string jsonstr = output.dump();

                nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
                nng_http_set_header(conn, "Content-Type", "application/json; charset=utf-8");
                nng_http_copy_body(conn, jsonstr.data(), jsonstr.size());
                nng_aio_finish(aio, NNG_OK);
            }

            // HTTP Handler for commands
            static void http_handleG(nng_http *conn, void *data, nng_aio *aio)
            {
                TestHttpBackend *tthis = (TestHttpBackend *)data;

                void *ptr = NULL;
                size_t ptrl = 0;
                nng_http_get_body(conn, &ptr, &ptrl);
                //  logger->info("Got : %s", (char *)ptr);

                nlohmann::ordered_json output;

                output = tthis->bkd2->get_cfg(std::string((char *)ptr, ptrl));

                std::string jsonstr = output.dump();

                nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
                nng_http_set_header(conn, "Content-Type", "application/json; charset=utf-8");
                nng_http_copy_body(conn, jsonstr.data(), jsonstr.size());
                nng_aio_finish(aio, NNG_OK);
            }

            // HTTP Handler for commands
            static void http_handleP(nng_http *conn, void *data, nng_aio *aio)
            {
                TestHttpBackend *tthis = (TestHttpBackend *)data;

                void *ptr = NULL;
                size_t ptrl = 0;
                nng_http_get_body(conn, &ptr, &ptrl);
                // logger->info("Got : %s", (char *)ptr);

                nlohmann::json input;
                nlohmann::ordered_json output;

                try
                {
                    input = nlohmann::json::parse(std::string((char *)ptr, ptrl));
                    output["res"] = tthis->bkd2->set_cfg(input);
                }
                catch (std::exception &e)
                {
                    output["res"] = 2;
                    output["err"] = e.what();
                    output["input"] = std::string((char *)ptr, ptrl);
                }

                std::string jsonstr = output.dump();

                nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
                nng_http_set_header(conn, "Content-Type", "application/json; charset=utf-8");
                nng_http_copy_body(conn, jsonstr.data(), jsonstr.size());
                nng_aio_finish(aio, NNG_OK);
            }

        public:
            TestHttpBackend(std::shared_ptr<RemoteHandlerBackend> bkd2) : bkd2(bkd2)
            {
                nng_init(NULL);

                bkd2->set_stream_rx_handler(
                    [this](std::string v, uint8_t *dat, size_t sz)
                    {
                        // logger->info("Stream " + v);
                        push_stream_data(v, dat, sz);

                        uint32_t fftsz = sz;

                        std::vector<uint8_t> send_buf;
                        send_buf.push_back(v.size());
                        send_buf.insert(send_buf.end(), v.begin(), v.begin() + v.size());
                        send_buf.push_back((fftsz >> 24) & 0xFF);
                        send_buf.push_back((fftsz >> 16) & 0xFF);
                        send_buf.push_back((fftsz >> 8) & 0xFF);
                        send_buf.push_back((fftsz >> 0) & 0xFF);
                        send_buf.insert(send_buf.end(), dat, dat + sz);
                        nng_send(socket, send_buf.data(), send_buf.size(), NNG_FLAG_NONBLOCK);
                    });

                std::string http_server_url = "http://0.0.0.0:8080";

                nng_url *url;
                {
                    nng_url_parse(&url, http_server_url.c_str());
                    nng_http_server_hold(&http_server, url);
                }

                {
                    nng_http_handler_alloc(&handler_api, "/list", http_handle);
                    nng_http_handler_set_data(handler_api, this, 0);
                    nng_http_handler_set_method(handler_api, "GET");
                    nng_http_server_add_handler(http_server, handler_api);
                }

                {
                    nng_http_handler_alloc(&handler_apiP, "/get", http_handleG);
                    nng_http_handler_set_data(handler_apiP, this, 0);
                    nng_http_handler_set_method(handler_apiP, "POST");
                    nng_http_handler_collect_body(handler_apiP, true, (size_t)-1);
                    nng_http_server_add_handler(http_server, handler_apiP);
                }

                {
                    nng_http_handler_alloc(&handler_apiP, "/set", http_handleP);
                    nng_http_handler_set_data(handler_apiP, this, 0);
                    nng_http_handler_set_method(handler_apiP, "POST");
                    nng_http_handler_collect_body(handler_apiP, true, (size_t)-1);
                    nng_http_server_add_handler(http_server, handler_apiP);
                }

                {

                    int rv = 0;
                    if (rv = nng_bus0_open(&socket); rv != 0)
                    {
                        printf("pair open error\n");
                    }

                    if (rv = nng_listen(socket, "ws://0.0.0.0:8080/ws", nullptr, 0); rv != 0)
                    {
                        printf("server listen error\n");
                    }
                }

                nng_url_free(url);

                nng_http_server_start(http_server);
            }

            ~TestHttpBackend() {}

            nlohmann::ordered_json _get_cfg_list() { return bkd2->get_cfg_list(); }
            nlohmann::ordered_json _get_cfg(std::string key) { return bkd2->get_cfg(key); }
            cfg_res_t _set_cfg(std::string key, nlohmann::ordered_json v) { return bkd2->set_cfg(key, v); }
        };
    } // namespace handlers
} // namespace satdump