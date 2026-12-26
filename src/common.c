#include "tftp.h"
#include <arpa/inet.h>
#include <string.h>
#include <sys/socket.h>

int send_error_packet(int sock, const void *peer, unsigned int peer_len,
                      uint16_t code, const char *message)
{
    unsigned char packet[4 + 128];
    uint16_t value = htons(TFTP_ERROR);
    memcpy(packet, &value, 2);
    value = htons(code);
    memcpy(packet + 2, &value, 2);
    size_t n = strlen(message);
    if (n > sizeof(packet) - 5)
        n = sizeof(packet) - 5;
    memcpy(packet + 4, message, n);
    packet[4 + n] = '\0';
    return (int)sendto(sock, packet, 5 + n, 0,
                       (const struct sockaddr *)peer, (socklen_t)peer_len);
}
