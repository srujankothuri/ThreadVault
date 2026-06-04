#ifndef THREADVAULT_H
#define THREADVAULT_H

#include <pthread.h>
#include <stddef.h>
#include <stdio.h>

#define TV_KEY_MAX 64
#define TV_VALUE_MAX 512
#define TV_BUCKETS 257
#define TV_QUEUE_CAPACITY 64
#define TV_LINE_MAX 1024

typedef struct Entry {
    char key[TV_KEY_MAX];
    char value[TV_VALUE_MAX];
    struct Entry *next;
} Entry;

typedef struct {
    Entry *buckets[TV_BUCKETS];
    pthread_rwlock_t lock;
    FILE *wal;
    pthread_mutex_t wal_lock;
    unsigned long gets;
    unsigned long sets;
    unsigned long dels;
} Store;

typedef struct {
    int fds[TV_QUEUE_CAPACITY];
    int head;
    int tail;
    int count;
    int closed;
    pthread_mutex_t mutex;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} JobQueue;

int store_init(Store *store, const char *wal_path);
void store_destroy(Store *store);
int store_set(Store *store, const char *key, const char *value, int persist);
int store_get(Store *store, const char *key, char *out, size_t out_size);
int store_del(Store *store, const char *key, int persist);
size_t store_keys(Store *store, char *out, size_t out_size);
size_t store_count(Store *store);

int queue_init(JobQueue *queue);
void queue_close(JobQueue *queue);
void queue_destroy(JobQueue *queue);
int queue_push(JobQueue *queue, int fd);
int queue_pop(JobQueue *queue, int *fd);

#endif
