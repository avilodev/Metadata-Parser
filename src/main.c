#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "metadata.h"
#include "parser.h"
 
typedef struct WorkerArg {
    const char   *path;
    int           rc;
    const char   *parser_name;
    MetadataList  metadata;
    int           spawned;
} WorkerArg;

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s <file> [file ...]\n", prog);
}

static void *worker_main(void *arg) {
    WorkerArg *w = (WorkerArg *)arg;
    metadata_init(&w->metadata);
    w->parser_name = NULL;
    w->rc = parser_dispatch(w->path, &w->metadata, &w->parser_name);
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 1;
    }

    int        n       = argc - 1;
    pthread_t *threads = calloc((size_t)n, sizeof(pthread_t));
    WorkerArg *args    = calloc((size_t)n, sizeof(WorkerArg));
    if (!threads || !args) {
        log_errorf("out of memory");
        free(threads);
        free(args);
        return 2;
    }

    for (int i = 0; i < n; i++) {
        args[i].path = argv[i + 1];
        args[i].rc   = -1;
        if (pthread_create(&threads[i], NULL, worker_main, &args[i]) == 0) {
            args[i].spawned = 1;
        } else {
            log_errorf("pthread_create failed for '%s'", args[i].path);
            metadata_init(&args[i].metadata);
            args[i].parser_name = "ERROR";
        }
    }

    int failures = 0;
    for (int i = 0; i < n; i++) {
        if (args[i].spawned) pthread_join(threads[i], NULL);

        const char *tag = args[i].parser_name ? args[i].parser_name : "UNKNOWN";
        printf("=== %s  [%s] ===\n", args[i].path, tag);

        if (args[i].rc == 0) {
            metadata_print(&args[i].metadata);
        } else {
            printf("  (no metadata extracted)\n");
            failures++;
        }
        putchar('\n');

        metadata_free(&args[i].metadata);
    }

    free(threads);
    free(args);
    return failures ? 3 : 0;
}
