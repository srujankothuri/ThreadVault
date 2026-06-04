#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define LINE_MAX_LEN 1024

static int connect_to_server(const char *host, int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid IPv4 address: %s\n", host);
        close(fd);
        return -1;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }
    return fd;
}

static void write_all(int fd, const char *text) {
    const char *cursor = text;
    size_t remaining = strlen(text);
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

static void usage(const char *program) {
    fprintf(stderr, "Usage:\n");
    fprintf(stderr, "  %s <host> <port>                  # interactive mode\n", program);
    fprintf(stderr, "  %s <host> <port> <command...>     # one-command mode\n", program);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        usage(argv[0]);
        return 1;
    }

    const char *host = argv[1];
    int port = atoi(argv[2]);
    if (port <= 0) {
        usage(argv[0]);
        return 1;
    }

    int fd = connect_to_server(host, port);
    if (fd < 0) {
        return 1;
    }

    char line[LINE_MAX_LEN];
    char response[LINE_MAX_LEN];

    if (argc > 3) {
        line[0] = '\0';
        for (int i = 3; i < argc; i++) {
            if (i > 3) {
                strncat(line, " ", sizeof(line) - strlen(line) - 1);
            }
            strncat(line, argv[i], sizeof(line) - strlen(line) - 1);
        }
        strncat(line, "\n", sizeof(line) - strlen(line) - 1);
        write_all(fd, line);
        if (read_line(fd, response, sizeof(response)) > 0) {
            printf("%s\n", response);
        }
        write_all(fd, "QUIT\n");
    } else {
        while (printf("threadvault> "), fflush(stdout), fgets(line, sizeof(line), stdin) != NULL) {
            write_all(fd, line);
            if (read_line(fd, response, sizeof(response)) <= 0) {
                break;
            }
            printf("%s\n", response);
            if (strncmp(line, "QUIT", 4) == 0) {
                break;
            }
        }
    }

    close(fd);
    return 0;
}
