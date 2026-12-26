#include "tftp.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static uint16_t get_opcode(const unsigned char *p) {
    uint16_t v; memcpy(&v, p, 2); return ntohs(v);
}
static uint16_t get_block(const unsigned char *p) {
    uint16_t v; memcpy(&v, p, 2); return ntohs(v);
}
static void put_u16(unsigned char *p, uint16_t v) {
    v = htons(v); memcpy(p, &v, 2);
}
static int wait_packet(int sock, unsigned char *buf, size_t cap,
                       struct sockaddr_in *peer, socklen_t *peer_len) {
    fd_set set; struct timeval tv;
    FD_ZERO(&set); FD_SET(sock, &set);
    tv.tv_sec = TFTP_TIMEOUT_SEC; tv.tv_usec = 0;
    int ready = select(sock + 1, &set, NULL, NULL, &tv);
    if (ready <= 0) return ready;
    *peer_len = sizeof(*peer);
    return (int)recvfrom(sock, buf, cap, 0, (struct sockaddr *)peer, peer_len);
}
static int same_peer(const struct sockaddr_in *a, const struct sockaddr_in *b) {
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}
static int parse_request(unsigned char *packet, int len, char *filename, size_t fcap) {
    if (len < 4 || packet[len - 1] != '\0') return -1;
    char *name = (char *)packet + 2;
    size_t available = (size_t)len - 2;
    char *zero = memchr(name, '\0', available);
    if (!zero || zero == name) return -1;
    size_t n = (size_t)(zero - name);
    if (n >= fcap) return -1;
    memcpy(filename, name, n); filename[n] = '\0';
    char *mode = zero + 1;
    if (mode >= (char *)packet + len - 1) return -1;
    char *mode_end = memchr(mode, '\0', (size_t)((char *)packet + len - mode));
    if (!mode_end || strcasecmp(mode, "octet") != 0) return -1;
    /* Keep file access inside the server's current directory. */
    if (strstr(filename, "..") || strchr(filename, '/') || strchr(filename, '\\')) return -1;
    return 0;
}
static void handle_read(int sock, const struct sockaddr_in *client,
                        const char *filename) {
    FILE *fp = fopen(filename, "rb");
    if (!fp) { send_error_packet(sock, client, sizeof(*client), 1, "File not found"); return; }
    unsigned char packet[TFTP_PACKET_SIZE], reply[516];
    uint16_t block = 1; int done = 0;
    while (!done) {
        size_t n = fread(packet + 4, 1, TFTP_BLOCK_SIZE, fp);
        put_u16(packet, TFTP_DATA); put_u16(packet + 2, block);
        int retries = 0, acknowledged = 0;
        while (retries < TFTP_MAX_RETRIES && !acknowledged) {
            if (sendto(sock, packet, 4 + n, 0, (const struct sockaddr *)client, sizeof(*client)) < 0) break;
            struct sockaddr_in peer; socklen_t plen; int r = wait_packet(sock, reply, sizeof(reply), &peer, &plen);
            if (r < 0) { perror("recvfrom"); break; }
            if (r == 0) { retries++; continue; }
            if (!same_peer(&peer, client)) continue;
            if (r >= 4 && get_opcode(reply) == TFTP_ACK && get_block(reply + 2) == block) acknowledged = 1;
            else if (r >= 4 && get_opcode(reply) == TFTP_ERROR) { fclose(fp); return; }
        }
        if (!acknowledged) { fprintf(stderr, "Read transfer timed out\n"); break; }
        if (n < TFTP_BLOCK_SIZE) done = 1;
        block++;
    }
    fclose(fp);
    if (done) printf("Sent %s successfully\n", filename);
}
static void handle_write(int sock, const struct sockaddr_in *client,
                         const char *filename) {
    FILE *fp = fopen(filename, "wb");
    if (!fp) { send_error_packet(sock, client, sizeof(*client), 2, "Cannot create file"); return; }
    unsigned char packet[TFTP_PACKET_SIZE], ack[4];
    uint16_t expected = 1; int done = 0, retries = 0;
    put_u16(ack, TFTP_ACK); put_u16(ack + 2, 0);
    sendto(sock, ack, 4, 0, (const struct sockaddr *)client, sizeof(*client));
    while (!done) {
        struct sockaddr_in peer; socklen_t plen; int r = wait_packet(sock, packet, sizeof(packet), &peer, &plen);
        if (r < 0) { perror("recvfrom"); break; }
        if (r == 0) {
            if (++retries >= TFTP_MAX_RETRIES) break;
            sendto(sock, ack, 4, 0, (const struct sockaddr *)client, sizeof(*client));
            continue;
        }
        if (!same_peer(&peer, client) || r < 4) continue;
        if (get_opcode(packet) == TFTP_ERROR) break;
        if (get_opcode(packet) != TFTP_DATA) continue;
        uint16_t block = get_block(packet + 2);
        if (block == expected) {
            if (fwrite(packet + 4, 1, (size_t)r - 4, fp) != (size_t)r - 4) break;
            put_u16(ack + 2, block);
            if (sendto(sock, ack, 4, 0, (const struct sockaddr *)client, sizeof(*client)) < 0) break;
            expected++; retries = 0;
            if (r < TFTP_PACKET_SIZE) done = 1;
        } else if (block == (uint16_t)(expected - 1)) {
            sendto(sock, ack, 4, 0, (const struct sockaddr *)client, sizeof(*client));
        }
    }
    fclose(fp);
    if (done) printf("Received %s successfully\n", filename);
    else { remove(filename); fprintf(stderr, "Write transfer failed; incomplete file removed\n"); }
}
int main(int argc, char **argv) {
    int port = TFTP_PORT;
    if (argc > 2) { fprintf(stderr, "Usage: %s [port]\n", argv[0]); return 1; }
    if (argc == 2) { port = atoi(argv[1]); if (port < 1024 || port > 65535) { fprintf(stderr, "Use a port from 1024 to 65535\n"); return 1; } }
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) { perror("socket"); return 1; }
    struct sockaddr_in addr; memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_ANY); addr.sin_port = htons((uint16_t)port);
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) { perror("bind"); close(sock); return 1; }
    printf("TFTP server listening on UDP port %d (octet mode)\n", port);
    for (;;) {
        unsigned char packet[1024]; struct sockaddr_in client; socklen_t clen = sizeof(client);
        int n = (int)recvfrom(sock, packet, sizeof(packet), 0, (struct sockaddr *)&client, &clen);
        if (n < 0) { if (errno == EINTR) continue; perror("recvfrom"); continue; }
        if (n < 4) { send_error_packet(sock, &client, sizeof(client), 4, "Illegal TFTP operation"); continue; }
        uint16_t op = get_opcode(packet); char filename[256];
        if ((op != TFTP_RRQ && op != TFTP_WRQ) || parse_request(packet, n, filename, sizeof(filename)) < 0) {
            send_error_packet(sock, &client, sizeof(client), 4, "Invalid request; use octet mode and a simple filename"); continue;
        }
        if (op == TFTP_RRQ) handle_read(sock, &client, filename);
        else handle_write(sock, &client, filename);
    }
    close(sock); return 0;
}
