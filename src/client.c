#include "tftp.h"
#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static void put_u16(unsigned char *p, uint16_t v) { v = htons(v); memcpy(p, &v, 2); }
static uint16_t get_u16(const unsigned char *p) { uint16_t v; memcpy(&v, p, 2); return ntohs(v); }
static int wait_data(int sock, unsigned char *buf, size_t cap, struct sockaddr_in *peer, socklen_t *plen) {
    fd_set set; struct timeval tv; FD_ZERO(&set); FD_SET(sock, &set);
    tv.tv_sec = TFTP_TIMEOUT_SEC; tv.tv_usec = 0;
    int ready = select(sock + 1, &set, NULL, NULL, &tv);
    if (ready <= 0) return ready;
    *plen = sizeof(*peer); return (int)recvfrom(sock, buf, cap, 0, (struct sockaddr *)peer, plen);
}
static int send_request(int sock, const struct sockaddr_in *server, uint16_t op, const char *remote) {
    unsigned char req[512]; put_u16(req, op);
    size_t n = strlen(remote);
    if (n + 9 > sizeof(req)) return -1;
    memcpy(req + 2, remote, n + 1); memcpy(req + 3 + n, "octet", 6);
    return (int)sendto(sock, req, 9 + n - 0, 0, (const struct sockaddr *)server, sizeof(*server));
}
static int download_file(int sock, const char *local) {
    FILE *fp = fopen(local, "wb"); if (!fp) { perror("fopen"); return 1; }
    unsigned char packet[TFTP_PACKET_SIZE], ack[4]; uint16_t expected = 1; int done = 0, retries = 0;
    while (!done) {
        struct sockaddr_in from; socklen_t flen; int n = wait_data(sock, packet, sizeof(packet), &from, &flen);
        if (n == 0) { if (++retries >= TFTP_MAX_RETRIES) break; continue; }
        if (n < 0) { perror("recvfrom"); break; }
        if (n >= 4 && get_u16(packet) == TFTP_ERROR) { fprintf(stderr, "Server error %u: %s\n", get_u16(packet + 2), packet + 4); break; }
        if (n < 4 || get_u16(packet) != TFTP_DATA) continue;
        uint16_t block = get_u16(packet + 2);
        if (block == expected) {
            if (fwrite(packet + 4, 1, (size_t)n - 4, fp) != (size_t)n - 4) break;
            put_u16(ack, TFTP_ACK); put_u16(ack + 2, block);
            if (sendto(sock, ack, 4, 0, (struct sockaddr *)&from, flen) < 0) break;
            expected++; retries = 0; if (n < TFTP_PACKET_SIZE) done = 1;
        } else if (block == (uint16_t)(expected - 1)) {
            put_u16(ack, TFTP_ACK); put_u16(ack + 2, block); sendto(sock, ack, 4, 0, (struct sockaddr *)&from, flen);
        }
    }
    fclose(fp); if (!done) { remove(local); fprintf(stderr, "Download failed; incomplete file removed\n"); return 1; }
    printf("Downloaded to %s\n", local); return 0;
}
static int upload_file(int sock, struct sockaddr_in peer, const char *local) {
    FILE *fp = fopen(local, "rb"); if (!fp) { perror("fopen"); return 1; }
    unsigned char packet[TFTP_PACKET_SIZE], reply[1024]; struct sockaddr_in from; socklen_t flen;
    int n = wait_data(sock, reply, sizeof(reply), &from, &flen);
    if (n < 4 || get_u16(reply) != TFTP_ACK || get_u16(reply + 2) != 0) {
        if (n >= 4 && get_u16(reply) == TFTP_ERROR) fprintf(stderr, "Server error: %s\n", reply + 4);
        else { fprintf(stderr, "No initial ACK from server\n"); }
        fclose(fp); return 1;
    }
    peer = from; uint16_t block = 1; int done = 0;
    while (!done) {
        size_t bytes = fread(packet + 4, 1, TFTP_BLOCK_SIZE, fp);
        put_u16(packet, TFTP_DATA); put_u16(packet + 2, block);
        int retries = 0, acked = 0;
        while (retries < TFTP_MAX_RETRIES && !acked) {
            sendto(sock, packet, 4 + bytes, 0, (struct sockaddr *)&peer, sizeof(peer));
            n = wait_data(sock, reply, sizeof(reply), &from, &flen);
            if (n == 0) { retries++; continue; }
            if (n < 0) { perror("recvfrom"); break; }
            if (n >= 4 && get_u16(reply) == TFTP_ERROR) { fprintf(stderr, "Server error: %s\n", reply + 4); fclose(fp); return 1; }
            if (n >= 4 && get_u16(reply) == TFTP_ACK && get_u16(reply + 2) == block) acked = 1;
        }
        if (!acked) break;
        if (bytes < TFTP_BLOCK_SIZE) done = 1;
        block++;
    }
    fclose(fp); if (!done) { fprintf(stderr, "Upload failed or timed out\n"); return 1; }
    printf("Uploaded %s successfully\n", local); return 0;
}
int main(int argc, char **argv) {
    if (argc != 5 || (strcmp(argv[1], "get") && strcmp(argv[1], "put"))) {
        fprintf(stderr, "Usage:\n  %s get <server-ip> <remote-file> <local-file>\n  %s put <server-ip> <local-file> <remote-file>\n", argv[0], argv[0]); return 1;
    }
    struct sockaddr_in server; memset(&server, 0, sizeof(server)); server.sin_family = AF_INET; server.sin_port = htons(TFTP_PORT);
    if (inet_pton(AF_INET, argv[2], &server.sin_addr) != 1) { fprintf(stderr, "Invalid IPv4 address\n"); return 1; }
    int sock = socket(AF_INET, SOCK_DGRAM, 0); if (sock < 0) { perror("socket"); return 1; }
    int is_get = strcmp(argv[1], "get") == 0;
    const char *remote = is_get ? argv[3] : argv[4]; const char *local = is_get ? argv[4] : argv[3];
    if (send_request(sock, &server, is_get ? TFTP_RRQ : TFTP_WRQ, remote) < 0) { fprintf(stderr, "Could not send request\n"); close(sock); return 1; }
    int result = is_get ? download_file(sock, local) : upload_file(sock, server, local);
    close(sock); return result;
}
