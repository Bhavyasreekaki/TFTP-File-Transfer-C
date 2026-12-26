# TFTP File Transfer in C

A learning implementation of a basic Trivial File Transfer Protocol (TFTP) client and server using C and UDP sockets on Linux.

## Features

- Read Request (RRQ) to download a file from the server
- Write Request (WRQ) to upload a file to the server
- DATA, ACK and ERROR packet handling
- 512-byte data blocks and octet (binary) transfer mode
- Basic timeout/retry handling
- Server-side filename checks to prevent directory traversal

## Project structure

```text
TFTP-File-Transfer-C/
├── include/tftp.h
├── src/client.c
├── src/server.c
├── src/common.c
├── Makefile
└── README.md
```

## Build on Ubuntu

```bash
sudo apt update
sudo apt install build-essential
make
```

## Run

Start the server in the directory that contains files to share:

```bash
./tftp_server
```

The server listens on UDP port `6969`. This non-privileged port is used for local learning and testing rather than the standard TFTP port 69.

In another terminal, download a file from the server:

```bash
./tftp_client get 127.0.0.1 sample.txt downloaded.txt
```

Upload a local file to the server:

```bash
./tftp_client put 127.0.0.1 upload.txt received.txt
```

For testing on two machines, replace `127.0.0.1` with the server's IPv4 address and allow UDP port 6969 through the firewall.

## Current scope and limitations

- Supports IPv4, UDP and octet mode only.
- The server handles one transfer at a time.
- The server uses its current working directory as the transfer directory; use simple filenames without directory paths.
- This is an educational implementation, not a hardened production TFTP service. It does not implement every RFC 1350 edge case or advanced security controls.
- Test only on a trusted local network. TFTP has no authentication or encryption.

## Protocol overview

| Opcode | Packet | Purpose |
|---:|---|---|
| 1 | RRQ | Request to read/download a file |
| 2 | WRQ | Request to write/upload a file |
| 3 | DATA | Carries a file data block |
| 4 | ACK | Acknowledges a data block |
| 5 | ERROR | Reports a transfer error |

## Learning checklist

- [ ] Understand UDP socket creation and `bind()` on the server.
- [ ] Understand `sendto()` and `recvfrom()`.
- [ ] Trace RRQ and WRQ packet layouts.
- [ ] Explain 512-byte DATA blocks and block-number ACKs.
- [ ] Test successful upload and download.
- [ ] Test a missing remote file and a missing local file.
- [ ] Review timeout and retry behavior.
