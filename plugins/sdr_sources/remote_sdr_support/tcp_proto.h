#pragma once

#include "logger.h"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <thread>
#if defined(_WIN32)
#include <WS2tcpip.h>
#include <winsock2.h>
#define MSG_NOSIGNAL 0
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

// Size of the receive buffers. A packet is a 4-byte big-endian length followed
// by that many bytes, so the payload can be at most this minus 4.
#define REMOTE_SDR_RX_BUFFER_SIZE 3000000

// Receive exactly len bytes from a socket, looping over short reads.
// A receive timeout (SO_RCVTIMEO) or an interrupted call is not an error:
// - before the first byte, it returns 0 if allow_idle is set (nothing arrived);
// - in the middle of a packet, it waits again as long as keep_running is true.
// Returns len on success, -1 if the peer closed the connection, on a socket
// error, or if keep_running became false in the middle of a packet.
inline int remote_sdr_recv_exact(int sockfd, uint8_t *buf, int len, bool allow_idle, const bool &keep_running)
{
    int got = 0;
    while (got < len)
    {
        int r = recv(sockfd, (char *)buf + got, len - got, 0);
        if (r > 0)
        {
            got += r;
            continue;
        }
        if (r < 0)
        {
#if defined(_WIN32)
            int e = WSAGetLastError();
            bool again = e == WSAETIMEDOUT || e == WSAEWOULDBLOCK || e == WSAEINTR;
#else
            bool again = errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
            if (again)
            {
                if (got == 0 && allow_idle)
                    return 0;
                if (!keep_running)
                    return -1;
                continue;
            }
        }
        return -1; // r == 0: connection closed by the peer, or a socket error
    }
    return len;
}

class TCPServer
{
private:
    const int d_port;
    int serversockfd = -1;

    struct sockaddr_in clientaddr;
    int clientsockfd = -1;

    bool thread_should_run = true;
    std::thread rx_thread;
    std::mutex write_mtx;

    uint8_t *buffer_tx;

#if defined(_WIN32)
    WSADATA wsa;
#endif

public:
    std::function<void(uint8_t *, int)> callback_func;
    std::function<void()> callback_func_on_lost_client;

public:
    TCPServer(int port) : d_port(port)
    {
#if defined(_WIN32)
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
            throw std::runtime_error("Couldn't startup WSA socket!");
#endif

        serversockfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (serversockfd == -1)
            throw std::runtime_error("Socket creation failed");

#ifdef _WIN32
        int timeout = 60000;
        const char *timeout_ptr = (const char *)&timeout;
#else
        struct timeval timeout;
        timeout.tv_sec = 60;
        timeout.tv_usec = 0;
        struct timeval *timeout_ptr = &timeout;
#endif

#ifndef _WIN32
        int enable = 1;
        if (setsockopt(serversockfd, SOL_SOCKET, SO_SNDTIMEO, timeout_ptr, sizeof timeout) < 0)
            logger->trace("Problem setting send timeout on TCP socket; ignoring");

        if (setsockopt(serversockfd, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof enable) < 0)
            logger->trace("Problem setting SO_REUSEADDR on TCP socket; ignoring");

        if (setsockopt(serversockfd, SOL_SOCKET, SO_REUSEPORT, &enable, sizeof enable) < 0)
            logger->trace("Problem setting SO_REUSEPORT on TCP socket; ignoring");
#endif

        struct sockaddr_in servaddr;
        memset(&servaddr, 0, sizeof(servaddr));
        servaddr.sin_family = AF_INET;
        servaddr.sin_addr.s_addr = htonl(INADDR_ANY);
        servaddr.sin_port = htons(d_port);

        if ((bind(serversockfd, (struct sockaddr *)&servaddr, sizeof(servaddr))) != 0)
            throw std::runtime_error("Socket bind failed");
        else
            logger->trace("Socket successfully bound to TCP port %d", port);

        if ((listen(serversockfd, 5)) != 0)
            throw std::runtime_error("Listen failed");
        else
            logger->trace("Server listening");

        rx_thread = std::thread(&TCPServer::rx_thread_func, this);

        buffer_tx = new uint8_t[3000000];
    }

    ~TCPServer()
    {
        thread_should_run = false;
        if (rx_thread.joinable())
            rx_thread.join();

        delete[] buffer_tx;
    }

public:
    void wait_client()
    {
        try
        {
            logger->trace("Waiting for client!");
            struct sockaddr_in nclientaddr;
            int len = sizeof(nclientaddr);
            int nclientsockfd = accept(serversockfd, (struct sockaddr *)&nclientaddr, (socklen_t *)&len);
            if (nclientsockfd < 0)
                throw std::runtime_error("Server accept failed");
            else
                logger->trace("Server accepted the client");

            if (clientsockfd != -1)
            {
                uint8_t refused = 0x00;
                send(nclientsockfd, (char *)&refused, 1, 0);
                logger->trace("Still got client! Refusing request.");
#if defined(_WIN32)
                closesocket(nclientsockfd);
#else
                close(nclientsockfd);
#endif
            }
            else
            {
                uint8_t accepted = 0xFF;
                send(nclientsockfd, (char *)&accepted, 1, 0);
                clientaddr = nclientaddr;
                clientsockfd = nclientsockfd;
            }
        }
        catch (std::exception &e)
        {
            logger->error("Failed accepting client. %s", e.what());
        }
    }

public:
    void rx_thread_func()
    {
        uint8_t *buffer = new uint8_t[REMOTE_SDR_RX_BUFFER_SIZE];
        struct timeval timeout;

        while (thread_should_run)
        {
            if (clientsockfd != -1)
            {
                fd_set socket_set;
                FD_ZERO(&socket_set);
                FD_SET(clientsockfd, &socket_set);
                timeout.tv_sec = 60; // select() may modify it
                timeout.tv_usec = 0;
                if (select(clientsockfd + 1, &socket_set, nullptr, nullptr, &timeout) == 0)
                {
                    // Prevent timeout from hanging loop
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }

                // Length header: 4 bytes, possibly split over several TCP segments
                int r = remote_sdr_recv_exact(clientsockfd, buffer, 4, true, thread_should_run);
                if (r == 0)
                    continue;
                if (r < 0)
                {
                    closeconn();
                    continue;
                }

                uint32_t payload_size = uint32_t(buffer[0]) << 24 | uint32_t(buffer[1]) << 16 | uint32_t(buffer[2]) << 8 | uint32_t(buffer[3]);
                if (payload_size > REMOTE_SDR_RX_BUFFER_SIZE - 4)
                {
                    logger->error("Reported packet size too large (%u). Closing connection!", payload_size);
                    closeconn();
                    continue;
                }

                // Payload: an incomplete packet is never passed on, since the
                // next read would then start in the middle of the data
                if (payload_size > 0 && remote_sdr_recv_exact(clientsockfd, buffer + 4, payload_size, false, thread_should_run) < 0)
                {
                    logger->error("Client connection lost in the middle of a packet. Closing connection!");
                    closeconn();
                    continue;
                }

                callback_func(buffer + 4, payload_size);
            }
            else
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
        delete[] buffer;
    }

public:
    int swrite(uint8_t *buff, int len)
    {
        int r = -1;
        write_mtx.lock();
        if (clientsockfd != -1)
        {
            buffer_tx[0] = (len >> 24) & 0xFF;
            buffer_tx[1] = (len >> 16) & 0xFF;
            buffer_tx[2] = (len >> 8) & 0xFF;
            buffer_tx[3] = len & 0xFF;
            memcpy(&buffer_tx[4], buff, len);
            // write(clientsockfd, buffer_tx, len + 4);
            r = send(clientsockfd, (char *)buffer_tx, len + 4, MSG_NOSIGNAL);
            // logger->critical("HEADESENTR %d %d", len, buff2.size());
        }
        write_mtx.unlock();
        return r;
    }

public:
    void closeconn()
    {
        logger->trace("Server lost client");
#if defined(_WIN32)
        closesocket(clientsockfd);
#else
        close(clientsockfd);
#endif
        clientsockfd = -1;
        callback_func_on_lost_client();
    }
};

class TCPClient
{
private:
    const int d_port;
    int clientsockfd = -1;

    bool thread_should_run = true;
    std::thread rx_thread;
    std::mutex write_mtx;

    uint8_t *buffer_tx;

#if defined(_WIN32)
    WSADATA wsa;
#endif

public:
    std::function<void(uint8_t *, int)> callback_func;
    bool readOne = false;
    // Set when the reception thread has stopped (connection lost, invalid
    // packet or readOne), so that the user can reconnect
    std::atomic<bool> rx_stopped{false};

public:
    TCPClient(char *address, int port) : d_port(port)
    {
#if defined(_WIN32)
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
            throw std::runtime_error("Couldn't startup WSA socket!");
#endif

        clientsockfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (clientsockfd == -1)
            throw std::runtime_error("Socket creation failed");

#ifdef _WIN32
        int timeout = 10000;
        const char *timeout_ptr = (const char *)&timeout;
#else
        struct timeval timeout;
        timeout.tv_sec = 10;
        timeout.tv_usec = 0;
        struct timeval *timeout_ptr = &timeout;
#endif
        if (setsockopt(clientsockfd, SOL_SOCKET, SO_SNDTIMEO, timeout_ptr, sizeof timeout) < 0)
            logger->trace("Problem setting send timeout on TCP socket; ignoring");
        if (setsockopt(clientsockfd, SOL_SOCKET, SO_RCVTIMEO, timeout_ptr, sizeof timeout) < 0)
            logger->trace("Problem setting receive timeout on TCP socket; ignoring");

        struct sockaddr_in servaddr;
        memset(&servaddr, 0, sizeof(servaddr));
        servaddr.sin_family = AF_INET;
        servaddr.sin_addr.s_addr = inet_addr(address);
        servaddr.sin_port = htons(d_port);

        if (connect(clientsockfd, (struct sockaddr *)&servaddr, sizeof(servaddr)) != 0)
            throw std::runtime_error("Connection with the server failed");

        uint8_t response = 0;
        if (recv(clientsockfd, (char *)&response, 1, 0) == -1)
            throw std::runtime_error("Receive from the server failed");

        if (response != 0xFF)
            throw std::runtime_error("Server refused client!");

        rx_thread = std::thread(&TCPClient::rx_thread_func, this);

        buffer_tx = new uint8_t[3000000];
    }

    ~TCPClient()
    {
        thread_should_run = false;
        if (rx_thread.joinable())
            rx_thread.join();
#if defined(_WIN32)
        closesocket(clientsockfd);
#else
        close(clientsockfd);
#endif

        delete[] buffer_tx;
    }

public:
    void rx_thread_func()
    {
        uint8_t *buffer = new uint8_t[REMOTE_SDR_RX_BUFFER_SIZE];
        while (thread_should_run)
        {
            if (clientsockfd != -1)
            {
                // Length header: 4 bytes, possibly split over several TCP
                // segments. Nothing within the receive timeout: just wait again.
                int r = remote_sdr_recv_exact(clientsockfd, buffer, 4, true, thread_should_run);
                if (r == 0)
                    continue;
                if (r < 0)
                {
                    if (thread_should_run && !readOne)
                        logger->error("Remote SDR: connection to the server lost");
                    break;
                }

                uint32_t payload_size = uint32_t(buffer[0]) << 24 | uint32_t(buffer[1]) << 16 | uint32_t(buffer[2]) << 8 | uint32_t(buffer[3]);
                if (payload_size > REMOTE_SDR_RX_BUFFER_SIZE - 4)
                {
                    // The stream is out of step: reading on would overflow the
                    // buffer or hand garbage to the callback
                    logger->error("Remote SDR: invalid packet size %u from the server, stopping reception", payload_size);
                    break;
                }

                // Payload: an incomplete packet is never passed on, since the
                // next read would then start in the middle of the data
                if (payload_size > 0 && remote_sdr_recv_exact(clientsockfd, buffer + 4, payload_size, false, thread_should_run) < 0)
                {
                    if (thread_should_run)
                        logger->error("Remote SDR: connection lost in the middle of a packet, stopping reception");
                    break;
                }

                callback_func(buffer + 4, payload_size);

                if (readOne)
                    break;
            }
            else
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
        rx_stopped = true;
        delete[] buffer;
    }

public:
    int swrite(uint8_t *buff, int len)
    {
        write_mtx.lock();
        buffer_tx[0] = (len >> 24) & 0xFF;
        buffer_tx[1] = (len >> 16) & 0xFF;
        buffer_tx[2] = (len >> 8) & 0xFF;
        buffer_tx[3] = len & 0xFF;
        memcpy(&buffer_tx[4], buff, len);
        // write(clientsockfd, buffer_tx, len + 4);
        int ret = send(clientsockfd, (char *)buffer_tx, len + 4, MSG_NOSIGNAL);
        //  logger->critical("HEADESENTR %d %d", len, buff2.size());
        write_mtx.unlock();
        return ret;
    }

public:
    void closeconn() { readOne = true; }
};
