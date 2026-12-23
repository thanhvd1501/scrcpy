#include "common.h"

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "present_samples.h"
#include "util/thread.h"

static void
make_path(char *path, size_t len) {
    snprintf(path, len, "test-present-%" PRItick "-%u.jsonl",
             sc_tick_now(), sc_thread_get_id());
}

static void
read_output(const char *path, char *output, size_t len) {
    FILE *file = fopen(path, "rb");
    assert(file);
    size_t count = fread(output, 1, len - 1, file);
    assert(feof(file));
    assert(!ferror(file));
    output[count] = '\0';
    assert(!fclose(file));
}

static void
test_independent_samples(void) {
    char path[128];
    make_path(path, sizeof(path));
    struct sc_present_samples *samples = sc_present_samples_open_test(path, 4);
    assert(samples);
    assert(!sc_present_samples_open(path));
    assert(sc_present_samples_conflicts_with_file(samples, path));
    char alias[136];
    snprintf(alias, sizeof(alias), "./%s", path);
    assert(sc_present_samples_conflicts_with_file(samples, alias));
    sc_present_samples_record_at_test(samples, 0, 1000);
    sc_present_samples_record_at_test(samples, 0, 2000);
    sc_present_samples_record_at_test(samples, 1, 3000);
    char output[1024];
    read_output(path, output, sizeof(output));
    assert(!*output); // no I/O during playback, including no header
    assert(sc_present_samples_close(samples));
    read_output(path, output, sizeof(output));
    assert(!strcmp(output,
           "{\"v\":1,\"event\":\"present\",\"clock\":\"host\",\"session\":1,\"epoch\":0,\"t_us\":1000}\n"
           "{\"v\":1,\"event\":\"present\",\"clock\":\"host\",\"session\":1,\"epoch\":0,\"t_us\":2000}\n"
           "{\"v\":1,\"event\":\"present\",\"clock\":\"host\",\"session\":1,\"epoch\":1,\"t_us\":3000}\n"
           "{\"v\":1,\"event\":\"summary\",\"clock\":\"host\",\"written\":3,\"dropped\":0}\n"));
    assert(!remove(path));
}

static void
test_overflow(void) {
    char path[128];
    make_path(path, sizeof(path));
    struct sc_present_samples *samples = sc_present_samples_open_test(path, 2);
    assert(samples);
    sc_present_samples_record_at_test(samples, 0, 1000);
    sc_present_samples_record_at_test(samples, 1, 2000);
    sc_present_samples_record_at_test(samples, 2, 3000);
    assert(!sc_present_samples_close(samples));
    char output[1024];
    read_output(path, output, sizeof(output));
    assert(strstr(output, "\"written\":2,\"dropped\":1"));
    assert(!strstr(output, "\"epoch\":2"));
    assert(!remove(path));
}

static void
test_disabled_and_empty(void) {
    sc_present_samples_record(NULL, 0);
    assert(sc_present_samples_close(NULL));
    char path[128];
    make_path(path, sizeof(path));
    struct sc_present_samples *samples = sc_present_samples_open_test(path, 1);
    assert(samples && sc_present_samples_close(samples));
    char output[256];
    read_output(path, output, sizeof(output));
    assert(!strcmp(output, "{\"v\":1,\"event\":\"summary\",\"clock\":\"host\","
                           "\"written\":0,\"dropped\":0}\n"));
    assert(!remove(path));
}

int
main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;
    test_independent_samples();
    test_overflow();
    test_disabled_and_empty();
    return 0;
}
