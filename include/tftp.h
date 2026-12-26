#ifndef TFTP_H
#define TFTP_H

#include <stdint.h>

#define TFTP_PORT 6969
#define TFTP_BLOCK_SIZE 512
#define TFTP_PACKET_SIZE 516
#define TFTP_TIMEOUT_SEC 3
#define TFTP_MAX_RETRIES 5

enum {
    TFTP_RRQ = 1,
    TFTP_WRQ = 2,
    TFTP_DATA = 3,
    TFTP_ACK = 4,
    TFTP_ERROR = 5
};

int send_error_packet(int sock, const void *peer, unsigned int peer_len,
                      uint16_t code, const char *message);

#endif
