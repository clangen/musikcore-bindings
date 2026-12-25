#include <musikcore/musikcore.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

/* run the real server in a separate process so the client can also use local playback. */
static bool scanned;
static bool done;

static void check(mc_result result) {
    if (result != MC_OK) {
        fprintf(stderr, "test server failed with mc_result %d\n", result);
        exit(1);
    }
}

static void on_scan(void* data, const mc_indexer_event* event) {
    if (event->type == MC_INDEXER_FINISHED) {
        scanned = true;
    }
}

static mc_result stop(void* data) {
    done = true;
    return MC_OK;
}

static void* wait_for_close(void* context) {
    getchar();
    check(mc_context_post_async(context, stop, NULL));
    return NULL;
}

int main(int argc, char** argv) {
    if (argc != 3) {
        return 1;
    }
    mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
    options.flags = MC_CONTEXT_START_LOCAL;
    options.plugin_directory = argv[1];
    mc_context* context = NULL;
    check(mc_context_create(&options, &context, NULL));

    mc_subscription* listener = NULL;
    check(mc_indexer_register_listener(context, on_scan, NULL, &listener));
    check(mc_indexer_add_path(context, argv[2]));
    check(mc_indexer_schedule(context, MC_INDEXER_SCAN_LOCAL));
    while (!scanned) {
        check(mc_context_wait_and_dispatch(context));
    }
    mc_unregister_listener(&listener);

    pthread_t input;
    if (pthread_create(&input, NULL, wait_for_close, context)) {
        return 1;
    }
    puts("ready");
    fflush(stdout);
    while (!done) {
        check(mc_context_wait_and_dispatch(context));
    }
    if (pthread_join(input, NULL)) {
        return 1;
    }
    check(mc_context_destroy(&context));
    return 0;
}
