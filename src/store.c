#include "threadvault.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static unsigned long hash_key(const char *key) {
    unsigned long hash = 5381;
    int ch;
    while ((ch = *key++) != '\0') {
        hash = ((hash << 5) + hash) + (unsigned long)ch;
    }
    return hash % TV_BUCKETS;
}

static int valid_key(const char *key) {
    size_t len = strlen(key);
    return len > 0 && len < TV_KEY_MAX && strchr(key, ' ') == NULL && strchr(key, '\t') == NULL;
}

static int append_wal(Store *store, const char *op, const char *key, const char *value) {
    pthread_mutex_lock(&store->wal_lock);
    if (value == NULL) {
        fprintf(store->wal, "%s %s\n", op, key);
    } else {
        fprintf(store->wal, "%s %s %s\n", op, key, value);
    }
    fflush(store->wal);
    pthread_mutex_unlock(&store->wal_lock);
    return 0;
}

int store_set(Store *store, const char *key, const char *value, int persist) {
    if (!valid_key(key) || strlen(value) >= TV_VALUE_MAX) {
        return -1;
    }

    unsigned long bucket = hash_key(key);
    pthread_rwlock_wrlock(&store->lock);
    Entry *entry = store->buckets[bucket];
    while (entry != NULL) {
        if (strcmp(entry->key, key) == 0) {
            strncpy(entry->value, value, TV_VALUE_MAX - 1);
            entry->value[TV_VALUE_MAX - 1] = '\0';
            store->sets++;
            pthread_rwlock_unlock(&store->lock);
            if (persist) {
                append_wal(store, "SET", key, value);
            }
            return 0;
        }
        entry = entry->next;
    }

    Entry *created = calloc(1, sizeof(Entry));
    if (created == NULL) {
        pthread_rwlock_unlock(&store->lock);
        return -1;
    }
    strncpy(created->key, key, TV_KEY_MAX - 1);
    strncpy(created->value, value, TV_VALUE_MAX - 1);
    created->next = store->buckets[bucket];
    store->buckets[bucket] = created;
    store->sets++;
    pthread_rwlock_unlock(&store->lock);

    if (persist) {
        append_wal(store, "SET", key, value);
    }
    return 0;
}

int store_get(Store *store, const char *key, char *out, size_t out_size) {
    if (!valid_key(key)) {
        return -1;
    }
    unsigned long bucket = hash_key(key);
    pthread_rwlock_rdlock(&store->lock);
    Entry *entry = store->buckets[bucket];
    while (entry != NULL) {
        if (strcmp(entry->key, key) == 0) {
            snprintf(out, out_size, "%s", entry->value);
            store->gets++;
            pthread_rwlock_unlock(&store->lock);
            return 1;
        }
        entry = entry->next;
    }
    store->gets++;
    pthread_rwlock_unlock(&store->lock);
    return 0;
}

int store_del(Store *store, const char *key, int persist) {
    if (!valid_key(key)) {
        return -1;
    }
    unsigned long bucket = hash_key(key);
    pthread_rwlock_wrlock(&store->lock);
    Entry *prev = NULL;
    Entry *entry = store->buckets[bucket];
    while (entry != NULL) {
        if (strcmp(entry->key, key) == 0) {
            if (prev == NULL) {
                store->buckets[bucket] = entry->next;
            } else {
                prev->next = entry->next;
            }
            free(entry);
            store->dels++;
            pthread_rwlock_unlock(&store->lock);
            if (persist) {
                append_wal(store, "DEL", key, NULL);
            }
            return 1;
        }
        prev = entry;
        entry = entry->next;
    }
    store->dels++;
    pthread_rwlock_unlock(&store->lock);
    return 0;
}

size_t store_keys(Store *store, char *out, size_t out_size) {
    size_t written = 0;
    if (out_size == 0) {
        return 0;
    }
    out[0] = '\0';
    pthread_rwlock_rdlock(&store->lock);
    for (int i = 0; i < TV_BUCKETS; i++) {
        for (Entry *entry = store->buckets[i]; entry != NULL; entry = entry->next) {
            int needed = snprintf(out + written, out_size - written, "%s%s", written == 0 ? "" : " ", entry->key);
            if (needed < 0 || (size_t)needed >= out_size - written) {
                pthread_rwlock_unlock(&store->lock);
                return written;
            }
            written += (size_t)needed;
        }
    }
    pthread_rwlock_unlock(&store->lock);
    return written;
}

size_t store_count(Store *store) {
    size_t count = 0;
    pthread_rwlock_rdlock(&store->lock);
    for (int i = 0; i < TV_BUCKETS; i++) {
        for (Entry *entry = store->buckets[i]; entry != NULL; entry = entry->next) {
            count++;
        }
    }
    pthread_rwlock_unlock(&store->lock);
    return count;
}

static void replay_line(Store *store, char *line) {
    char *op = strtok(line, " \t\r\n");
    char *key = strtok(NULL, " \t\r\n");
    char *value = strtok(NULL, "\r\n");
    if (op == NULL || key == NULL) {
        return;
    }
    if (strcmp(op, "SET") == 0 && value != NULL) {
        while (*value == ' ' || *value == '\t') {
            value++;
        }
        store_set(store, key, value, 0);
    } else if (strcmp(op, "DEL") == 0) {
        store_del(store, key, 0);
    }
}

int store_init(Store *store, const char *wal_path) {
    memset(store, 0, sizeof(*store));
    if (pthread_rwlock_init(&store->lock, NULL) != 0) {
        return -1;
    }
    if (pthread_mutex_init(&store->wal_lock, NULL) != 0) {
        pthread_rwlock_destroy(&store->lock);
        return -1;
    }

    FILE *replay = fopen(wal_path, "r");
    if (replay != NULL) {
        char line[TV_LINE_MAX];
        while (fgets(line, sizeof(line), replay) != NULL) {
            replay_line(store, line);
        }
        fclose(replay);
    }

    store->wal = fopen(wal_path, "a");
    if (store->wal == NULL) {
        perror("fopen wal");
        pthread_mutex_destroy(&store->wal_lock);
        pthread_rwlock_destroy(&store->lock);
        return -1;
    }
    return 0;
}

void store_destroy(Store *store) {
    for (int i = 0; i < TV_BUCKETS; i++) {
        Entry *entry = store->buckets[i];
        while (entry != NULL) {
            Entry *next = entry->next;
            free(entry);
            entry = next;
        }
    }
    if (store->wal != NULL) {
        fclose(store->wal);
    }
    pthread_mutex_destroy(&store->wal_lock);
    pthread_rwlock_destroy(&store->lock);
}
