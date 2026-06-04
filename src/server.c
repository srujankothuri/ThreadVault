#include "threadvault.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t running = 1;
static JobQueue queue;
static Store store;
static int listen_fd = -1;

static void handle_signal(int signo) {
    (void)signo;
    running = 0;
    if (listen_fd >= 0) {
        close(listen_fd);
    }
    queue_close(&queue);
}

static ssize_t read_line(int fd, char *buf, size_t cap) {
    size_t used = 0;
    while (used + 1 < cap) {
        char ch = '\0';
        ssize_t n = read(fd, &ch, 1);
        if (n == 0) {
            break;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (ch == '\n') {
            break;
        }
        if (ch != '\r') {
            buf[used++] = ch;
        }
    }
    buf[used] = '\0';
    return (ssize_t)used;
}

static void write_response(int fd, const char *text) {
    size_t remaining = strlen(text);
    const char *cursor = text;
    while (remaining > 0) {
        ssize_t n = write(fd, cursor, remaining);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        cursor += n;
        remaining -= (size_t)n;
    }
}

static void process_command(int fd, char *line) {
    char *command = strtok(line, " \t");
    if (command == NULL) {
        write_response(fd, "ERR empty command\n");
        return;
    }

    if (strcmp(command, "SET") == 0) {
        char *key = strtok(NULL, " \t");
        char *value = strtok(NULL, "");
        if (key == NULL || value == NULL) {
            write_response(fd, "ERR usage: SET <key> <value>\n");
            return;
        }
        while (*value == ' ' || *value == '\t') {
            value++;
        }
        if (store_set(&store, key, value, 1) == 0) {
            write_response(fd, "OK\n");
        } else {
            write_response(fd, "ERR invalid key or value\n");
        }
    } else if (strcmp(command, "GET") == 0) {
        char *key = strtok(NULL, " \t");
        char value[TV_VALUE_MAX];
        if (key == NULL) {
            write_response(fd, "ERR usage: GET <key>\n");
            return;
        }
        int found = store_get(&store, key, value, sizeof(value));
        if (found > 0) {
            char response[TV_VALUE_MAX + 16];
            snprintf(response, sizeof(response), "VALUE %s\n", value);
            write_response(fd, response);
        } else if (found == 0) {
            write_response(fd, "NOT_FOUND\n");
        } else {
            write_response(fd, "ERR invalid key\n");
        }
    } else if (strcmp(command, "DEL") == 0) {
        char *key = strtok(NULL, " \t");
        if (key == NULL) {
            write_response(fd, "ERR usage: DEL <key>\n");
            return;
        }
        int deleted = store_del(&store, key, 1);
        if (deleted > 0) {
            write_response(fd, "OK\n");
        } else if (deleted == 0) {
            write_response(fd, "NOT_FOUND\n");
        } else {
            write_response(fd, "ERR invalid key\n");
        }
    } else if (strcmp(command, "KEYS") == 0) {
        char keys[TV_LINE_MAX];
        store_keys(&store, keys, sizeof(keys));
        char response[TV_LINE_MAX + 16];
        snprintf(response, sizeof(response), "KEYS %s\n", keys);
        write_response(fd, response);
    } else if (strcmp(command, "STATS") == 0) {
        char response[256];
        pthread_rwlock_rdlock(&store.lock);
        unsigned long gets = store.gets;
        unsigned long sets = store.sets;
        unsigned long dels = store.dels;
        pthread_rwlock_unlock(&store.lock);
        snprintf(response, sizeof(response), "STATS gets=%lu sets=%lu dels=%lu keys=%zu\n", gets, sets, dels, store_count(&store));
        write_response(fd, response);
    } else if (strcmp(command, "QUIT") == 0) {
        write_response(fd, "BYE\n");
    } else {
        write_response(fd, "ERR unknown command\n");
    }
}

static void handle_client(int fd) {
    char line[TV_LINE_MAX];
    while (1) {
        ssize_t n = read_line(fd, line, sizeof(line));
        if (n <= 0) {
            break;
        }
        char copy[TV_LINE_MAX];
        snprintf(copy, sizeof(copy), "%s", line);
        process_command(fd, copy);
        if (strncmp(line, "QUIT", 4) == 0) {
            break;
        }
    }
    close(fd);
}

static void *worker_main(void *arg) {
    (void)arg;
    for (;;) {
        int fd = -1;
        int ok = queue_pop(&queue, &fd);
        if (ok == 0) {
            break;
        }
        if (fd >= 0) {
            handle_client(fd);
        }
    }
    return NULL;
}

static int create_listener(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }
    if (listen(fd, 64) < 0) {
        perror("listen");
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char **argv) {
    int port = argc > 1 ? atoi(argv[1]) : 9090;
    const char *wal_path = argc > 2 ? argv[2] : "data/threadvault.log";
    int worker_count = argc > 3 ? atoi(argv[3]) : 4;
    if (port <= 0 || worker_count <= 0 || worker_count > 128) {
        fprintf(stderr, "Usage: %s [port] [wal_path] [worker_threads]\n", argv[0]);
        return 1;
    }

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    if (queue_init(&queue) != 0) {
        fprintf(stderr, "Could not initialize queue.\n");
        return 1;
    }
    if (store_init(&store, wal_path) != 0) {
        queue_destroy(&queue);
        return 1;
    }

    pthread_t *workers = calloc((size_t)worker_count, sizeof(pthread_t));
    if (workers == NULL) {
        store_destroy(&store);
        queue_destroy(&queue);
        return 1;
    }
    for (int i = 0; i < worker_count; i++) {
        pthread_create(&workers[i], NULL, worker_main, NULL);
    }

    listen_fd = create_listener(port);
    if (listen_fd < 0) {
        running = 0;
    } else {
        printf("ThreadVault server listening on port %d with %d workers.\n", port, worker_count);
        fflush(stdout);
    }

    while (running && listen_fd >= 0) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(listen_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (queue_push(&queue, client_fd) != 0) {
            close(client_fd);
        }
    }

    queue_close(&queue);
    for (int i = 0; i < worker_count; i++) {
        pthread_join(workers[i], NULL);
    }
    free(workers);
    if (listen_fd >= 0) {
        close(listen_fd);
    }
    store_destroy(&store);
    queue_destroy(&queue);
    return 0;
}
