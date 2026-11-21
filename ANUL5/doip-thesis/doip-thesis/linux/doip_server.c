/*
 * doip_server.c - plaintext DoIP server for Linux (baseline, no TLS).
 *
 * TCP + UDP on one port (default 13400), poll()-based, up to MAX_CLIENTS
 * concurrent connections. All protocol logic lives in ../core; this file
 * is only the socket glue, which is what gets replaced on ESP-IDF.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>

#include "doip.h"
#include "doip_ecu.h"

#define MAX_CLIENTS 4
#define RX_CAP      (DOIP_HDR_LEN + DOIP_MAX_PAYLOAD)
#define TX_CAP      1024

typedef struct {
    int         fd;
    size_t      len;
    uint8_t     rx[RX_CAP];
    doip_conn_t conn;
} client_t;

static volatile sig_atomic_t g_stop;
static int g_verbose;

static const doip_entity_t g_entity = {
    .logical_addr = 0x0001,
    .vin = "TESTVIN0000000001",
    .eid = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 },
    .gid = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 },
};

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static void hexdump(const char *tag, const uint8_t *b, size_t n)
{
    size_t i;

    if (!g_verbose)
        return;
    fprintf(stderr, "%s (%zu):", tag, n);
    for (i = 0; i < n && i < 48; i++)
        fprintf(stderr, " %02X", b[i]);
    if (n > 48)
        fprintf(stderr, " ...");
    fputc('\n', stderr);
}

static uint32_t entropy32(void)
{
    uint32_t v = 0;

    if (getrandom(&v, sizeof(v), 0) != (ssize_t)sizeof(v))
        v = (uint32_t)getpid() * 2654435761u;
    return v;
}

static int send_all(int fd, const uint8_t *b, size_t n)
{
    while (n > 0) {
        ssize_t w = send(fd, b, n, MSG_NOSIGNAL);

        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

static void client_close(client_t *c)
{
    if (c->fd >= 0) {
        close(c->fd);
        c->fd = -1;
        c->len = 0;
        if (g_verbose)
            fprintf(stderr, "client closed\n");
    }
}

/* Returns 0 if the connection stays open, -1 if it must be closed. */
static int client_process(client_t *c)
{
    uint8_t tx[TX_CAP];

    for (;;) {
        int fl = doip_frame_len(c->rx, c->len, DOIP_MAX_PAYLOAD);
        size_t out;

        if (fl == DOIP_FRAME_INCOMPLETE)
            return 0;

        if (fl < 0) {
            out = doip_build_generic_nack(
                tx, fl == DOIP_FRAME_TOO_LARGE ? DOIP_NACK_MSG_TOO_LARGE
                                               : DOIP_NACK_INCORRECT_PATTERN);
            send_all(c->fd, tx, out);
            return -1;
        }

        hexdump("rx", c->rx, (size_t)fl);
        out = doip_conn_handle(&c->conn, c->rx, (size_t)fl, tx, sizeof(tx));
        if (out > 0) {
            hexdump("tx", tx, out);
            if (send_all(c->fd, tx, out) < 0)
                return -1;
        }

        memmove(c->rx, c->rx + fl, c->len - (size_t)fl);
        c->len -= (size_t)fl;

        if (c->conn.close_after)
            return -1;
    }
}

static int make_tcp(const char *addr, uint16_t port)
{
    struct sockaddr_in a;
    int one = 1;
    int s = socket(AF_INET, SOCK_STREAM, 0);

    if (s < 0)
        return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (inet_pton(AF_INET, addr, &a.sin_addr) != 1)
        return -1;
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0 || listen(s, 4) < 0) {
        close(s);
        return -1;
    }
    return s;
}

static int make_udp(const char *addr, uint16_t port)
{
    struct sockaddr_in a;
    int one = 1;
    int s = socket(AF_INET, SOCK_DGRAM, 0);

    if (s < 0)
        return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));

    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (inet_pton(AF_INET, addr, &a.sin_addr) != 1)
        return -1;
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) {
        close(s);
        return -1;
    }
    return s;
}

int main(int argc, char **argv)
{
    static client_t clients[MAX_CLIENTS];
    const char *bind_addr = "0.0.0.0";
    uint16_t port = 13400;
    int tcp, udp, i, opt;

    while ((opt = getopt(argc, argv, "a:p:vh")) != -1) {
        switch (opt) {
        case 'a': bind_addr = optarg; break;
        case 'p': port = (uint16_t)atoi(optarg); break;
        case 'v': g_verbose = 1; break;
        default:
            fprintf(stderr, "usage: %s [-a bind_addr] [-p port] [-v]\n", argv[0]);
            return opt == 'h' ? 0 : 2;
        }
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    tcp = make_tcp(bind_addr, port);
    udp = make_udp(bind_addr, port);
    if (tcp < 0 || udp < 0) {
        perror("socket setup");
        return 1;
    }
    for (i = 0; i < MAX_CLIENTS; i++)
        clients[i].fd = -1;

    fprintf(stderr, "DoIP server (plaintext) on %s:%u, logical address 0x%04X\n",
            bind_addr, port, g_entity.logical_addr);

    while (!g_stop) {
        struct pollfd pfd[2 + MAX_CLIENTS];
        int idx[MAX_CLIENTS];
        int n = 0, k;

        pfd[n++] = (struct pollfd){ .fd = tcp, .events = POLLIN };
        pfd[n++] = (struct pollfd){ .fd = udp, .events = POLLIN };
        for (i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd >= 0) {
                idx[n - 2] = i;
                pfd[n++] = (struct pollfd){ .fd = clients[i].fd, .events = POLLIN };
            }
        }

        if (poll(pfd, (nfds_t)n, 500) < 0) {
            if (errno == EINTR)
                continue;
            perror("poll");
            break;
        }

        if (pfd[1].revents & POLLIN) {                 /* UDP: discovery */
            uint8_t rx[64], tx[TX_CAP];
            struct sockaddr_in from;
            socklen_t fl = sizeof(from);
            ssize_t r = recvfrom(udp, rx, sizeof(rx), 0,
                                 (struct sockaddr *)&from, &fl);

            if (r > 0) {
                size_t o = doip_handle_udp(&g_entity, rx, (size_t)r, tx, sizeof(tx));

                hexdump("udp rx", rx, (size_t)r);
                if (o > 0) {
                    hexdump("udp tx", tx, o);
                    sendto(udp, tx, o, 0, (struct sockaddr *)&from, fl);
                }
            }
        }

        if (pfd[0].revents & POLLIN) {                 /* TCP: new connection */
            int fd = accept(tcp, NULL, NULL);

            if (fd >= 0) {
                int one = 1;

                for (i = 0; i < MAX_CLIENTS && clients[i].fd >= 0; i++)
                    ;
                if (i == MAX_CLIENTS) {
                    close(fd);
                } else {
                    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                    clients[i].fd = fd;
                    clients[i].len = 0;
                    doip_conn_init(&clients[i].conn, &g_entity, entropy32());
                    if (g_verbose)
                        fprintf(stderr, "client connected (slot %d)\n", i);
                }
            }
        }

        for (k = 2; k < n; k++) {                      /* TCP: data */
            client_t *c = &clients[idx[k - 2]];

            if (!(pfd[k].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;

            ssize_t r = recv(c->fd, c->rx + c->len, RX_CAP - c->len, 0);

            if (r <= 0) {
                client_close(c);
                continue;
            }
            c->len += (size_t)r;
            if (client_process(c) < 0)
                client_close(c);
        }
    }

    for (i = 0; i < MAX_CLIENTS; i++)
        client_close(&clients[i]);
    close(tcp);
    close(udp);
    return 0;
}
