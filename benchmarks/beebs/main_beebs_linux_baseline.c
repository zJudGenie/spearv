/*
 * Baseline Linux Userspace Runner for BEEBS Benchmarks
 *
 * Runs each BEEBS benchmark as a normal Linux U-mode process (no enclave),
 * using the same out-of-process warm-up and per-trial fork+execv methodology
 * as Keystone's beebs-runner.
 */

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "support.h"

#ifndef BENCH_NAME
#define BENCH_NAME "beebs"
#endif

#ifndef BENCH_ITERS
#define BENCH_ITERS 1
#endif

static int get_trials(void) {
    const char *env = getenv("TRIALS");
    if (!env || !*env) {
        return 3;
    }
    int t = atoi(env);
    return (t > 0) ? t : 3;
}

static inline uint64_t get_cycles(void) {
    uint64_t cycle;
    asm volatile("rdcycle %0" : "=r"(cycle));
    return cycle;
}

static int silence_stdout(void) {
    int fd = open("/dev/null", O_WRONLY);
    if (fd < 0) {
        return 0;
    }
    int ok = (dup2(fd, STDOUT_FILENO) >= 0);
    close(fd);
    return ok;
}

static int run_once(void) {
    initialise_board();
    initialise_benchmark();

    uint64_t start_cycles = get_cycles();
    int result = 0;
    if (BENCH_ITERS > 0) {
        initialise_benchmark();
        result = benchmark();
    }
    uint64_t split_cycles = get_cycles();

    for (int _iter = 1; _iter < BENCH_ITERS; _iter++) {
        initialise_benchmark();
        result = benchmark();
    }
    uint64_t end_cycles = get_cycles();

    int correct = verify_benchmark(result);
    uint64_t first_touch = split_cycles - start_cycles;
    uint64_t steady = (BENCH_ITERS > 1) ? (end_cycles - split_cycles) : 0;
    uint64_t total_cycles = end_cycles - start_cycles;

    printf("[BEEBS] iters=%d start_cycles=%lu split_cycles=%lu end_cycles=%lu "
           "first_touch_cycles=%lu steady_cycles=%lu bench_cycles=%lu\n",
           BENCH_ITERS,
           (unsigned long)start_cycles,
           (unsigned long)split_cycles,
           (unsigned long)end_cycles,
           (unsigned long)first_touch,
           (unsigned long)steady,
           (unsigned long)total_cycles);
    fflush(stdout);

    return (correct == 1) ? 0 : 1;
}

static int run_plain_child(const char *self_path, int quiet) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return 0;
    }
    if (pid == 0) {
        if (quiet && !silence_stdout()) {
            _exit(126);
        }
        char *const args[] = {
            (char *)self_path,
            "--run-once",
            NULL,
        };
        execv(self_path, args);
        perror("execv");
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        return 0;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "--run-once") == 0) {
        return run_once();
    }

    int trials = get_trials();

    /* Out-of-process warm-up (populates page cache without warming L1/TLB) */
    if (!run_plain_child(argv[0], 1)) {
        fprintf(stderr, "[FAIL] ./beebs-%s: plain warm-up failed\n", BENCH_NAME);
        return 1;
    }

    for (int t = 1; t <= trials; t++) {
        printf("[MODE] PLAIN ./beebs-%s trial=%d/%d\n", BENCH_NAME, t, trials);
        fflush(stdout);
        if (!run_plain_child(argv[0], 0)) {
            fprintf(stderr, "[FAIL] ./beebs-%s: plain trial %d/%d failed\n",
                    BENCH_NAME, t, trials);
            return 1;
        }
    }

    return 0;
}
