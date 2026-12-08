#include "webserver.h"
#include <vector>
#include <mutex>

// Webserver for stats
namespace webserver
{
    nng_http_server *http_server;
    nng_url *url;
    nng_http_handler *handler;
    nng_http_handler *handler_html;
    nng_http_handler *handler_polarplot;
    nng_http_handler *handler_fft;
    nng_http_handler *handler_schedule;

    bool is_active = false;

    std::mutex request_mutex;

    std::function<std::string()> handle_callback = []() -> std::string
    { return ""; };

    std::function<std::string(std::string)> handle_callback_html = [](std::string) -> std::string
    { return "Please use /api for JSON data"; };

    std::function<std::vector<uint8_t>()> handle_callback_polarplot = []() -> std::vector<uint8_t>
    { return {}; };

    std::function<std::vector<uint8_t>()> handle_callback_fft = []() -> std::vector<uint8_t>
    { return {}; };

    std::function<std::vector<uint8_t>()> handle_callback_schedule = []() -> std::vector<uint8_t>
    { return {}; };

    // HTTP Handler for stats
    void http_handle(nng_http *conn, void *data, nng_aio *aio)
    {
        request_mutex.lock();

        std::string jsonstr = handle_callback();

        nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
        nng_http_set_header(conn, "Content-Type", "application/json; charset=utf-8");
        nng_http_copy_body(conn, jsonstr.data(), jsonstr.size());
        nng_aio_finish(aio, NNG_OK);
        request_mutex.unlock();
    }

    // HTTP Handler for HTML
    void http_handle_html(nng_http *conn, void *data, nng_aio *aio)
    {
        request_mutex.lock();

        const char *uri = nng_http_get_uri(conn);
        std::string jsonstr = handle_callback_html(uri ? uri : std::string());

        nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
        nng_http_set_header(conn, "Content-Type", "text/html; charset=utf-8");
        nng_http_copy_body(conn, jsonstr.data(), jsonstr.size());
        nng_aio_finish(aio, NNG_OK);
        request_mutex.unlock();
    }

    bool add_polarplot_handler = false;

    // HTTP Handler for HTML
    void http_handle_polarplot(nng_http *conn, void *data, nng_aio *aio)
    {
        request_mutex.lock();

        std::vector<uint8_t> img = handle_callback_polarplot();

        nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
        nng_http_set_header(conn, "Content-Type", "image/jpeg");
        nng_http_copy_body(conn, img.data(), img.size());
        nng_aio_finish(aio, NNG_OK);
        request_mutex.unlock();
    }

    // HTTP Handler for HTML
    void http_handle_fft(nng_http *conn, void *data, nng_aio *aio)
    {
        request_mutex.lock();

        std::vector<uint8_t> img = handle_callback_fft();

        nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
        nng_http_set_header(conn, "Content-Type", "image/jpeg");
        nng_http_copy_body(conn, img.data(), img.size());
        nng_aio_finish(aio, NNG_OK);
        request_mutex.unlock();
    }

    // HTTP Handler for Schedule
    void http_handle_schedule(nng_http *conn, void *data, nng_aio *aio)
    {
        request_mutex.lock();

        std::vector<uint8_t> img = handle_callback_schedule();

        nng_http_set_status(conn, NNG_HTTP_STATUS_OK, NULL);
        nng_http_set_header(conn, "Content-Type", "image/jpeg");
        nng_http_copy_body(conn, img.data(), img.size());
        nng_aio_finish(aio, NNG_OK);
        request_mutex.unlock();
    }

    void start(std::string http_server_url)
    {
        http_server_url = "http://" + http_server_url;
        nng_url_parse(&url, http_server_url.c_str());
        nng_http_server_hold(&http_server, url);

        nng_http_handler_alloc(&handler, "/api", http_handle);
        nng_http_handler_set_method(handler, "GET");
        nng_http_server_add_handler(http_server, handler);

        nng_http_handler_alloc(&handler_html, "", http_handle_html);
        nng_http_handler_set_method(handler_html, "GET");
        nng_http_handler_set_tree(handler_html);
        nng_http_server_add_handler(http_server, handler_html);

        if (add_polarplot_handler)
        {
            nng_http_handler_alloc(&handler_polarplot, "/polarplot.jpeg", http_handle_polarplot);
            nng_http_handler_set_method(handler_polarplot, "GET");
            nng_http_server_add_handler(http_server, handler_polarplot);

            nng_http_handler_alloc(&handler_fft, "/fft.jpeg", http_handle_fft);
            nng_http_handler_set_method(handler_fft, "GET");
            nng_http_server_add_handler(http_server, handler_fft);

            nng_http_handler_alloc(&handler_schedule, "/schedule.jpeg", http_handle_schedule);
            nng_http_handler_set_method(handler_schedule, "GET");
            nng_http_server_add_handler(http_server, handler_schedule);
        }

        nng_http_server_start(http_server);
        nng_url_free(url);
        is_active = true;
    }

    void stop()
    {
        if (is_active)
        {
            nng_http_server_stop(http_server);
            nng_http_server_release(http_server);
        }
    }
};
