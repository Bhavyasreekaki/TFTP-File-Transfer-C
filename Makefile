CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -std=c11 -Iinclude

.PHONY: all clean
all: tftp_server tftp_client

tftp_server: src/server.c src/common.c include/tftp.h
	$(CC) $(CFLAGS) src/server.c src/common.c -o tftp_server

tftp_client: src/client.c include/tftp.h
	$(CC) $(CFLAGS) src/client.c -o tftp_client

clean:
	rm -f tftp_server tftp_client
