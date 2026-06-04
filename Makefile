CC=gcc
CFLAGS=-std=c11 -Wall -Wextra -Wpedantic -O2 -D_XOPEN_SOURCE=700 -Iinclude
LDFLAGS=-pthread
SERVER=threadvault-server
CLIENT=threadvault-client
SERVER_SRC=src/server.c src/store.c src/job_queue.c
CLIENT_SRC=src/client.c

all: $(SERVER) $(CLIENT)

$(SERVER): $(SERVER_SRC) include/threadvault.h
	$(CC) $(CFLAGS) -o $(SERVER) $(SERVER_SRC) $(LDFLAGS)

$(CLIENT): $(CLIENT_SRC)
	$(CC) $(CFLAGS) -o $(CLIENT) $(CLIENT_SRC)

test: all
	bash tests/smoke_test.sh

clean:
	rm -f $(SERVER) $(CLIENT) *.o data/*.log

.PHONY: all test clean
