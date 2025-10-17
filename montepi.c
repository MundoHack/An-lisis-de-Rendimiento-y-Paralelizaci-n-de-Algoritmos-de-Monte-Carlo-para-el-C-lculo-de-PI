// montepi.c (Optimized Version)
// Compile: gcc -O3 -pthread -std=c11 -lm -o montepi montepi_optimized.c
// Author: Modified for performance.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>

// Cache line size, assuming 64 bytes for modern CPUs
#define CACHE_LINE_SIZE 64

typedef enum { ALG_DARTBOARD=0, ALG_NEEDLE=1 } algorithm_t;
typedef enum { MODE_SERIAL=0, MODE_THREADS=1, MODE_FORKS=2 } run_mode_t;

typedef struct {
    uint64_t trials;
    double L; // needle length
    double D; // line separation
    int workers; // threads or processes
    algorithm_t alg;
    run_mode_t mode;
} config_t;

static inline double now_seconds(){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* ---------- Random helper: drand48_r for serial mode ---------- */
struct rng_state_legacy {
    struct drand48_data dr;
};

static void rng_seed_legacy(struct rng_state_legacy *r, unsigned long seed){
    srand48_r(seed, &r->dr);
}

static double rng_d_legacy(struct rng_state_legacy *r){
    double v;
    drand48_r(&r->dr, &v);
    return v;
}

/* ---------- OPTIMIZATION 1: High-performance PRNG for parallel workers ---------- */
// Using xorshift64* - very fast, good quality, no locks needed.
struct rng_state_fast {
    uint64_t state;
};

static void rng_seed_fast(struct rng_state_fast *r, uint64_t seed){
    // Seed must be non-zero
    r->state = (seed == 0) ? 0xdeadbeefcafebabe : seed;
}

static double rng_d_fast(struct rng_state_fast *r){
    uint64_t x = r->state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    r->state = x;
    return (double)(x * 0x2710000000000001) / (double)UINT64_MAX;
}

/* ---------- Serial implementations (using original RNG for fair comparison) ---------- */

static uint64_t dartboard_serial(uint64_t trials, struct rng_state_legacy *r){
    uint64_t inside = 0;
    for(uint64_t i=0;i<trials;i++){
        double x = rng_d_legacy(r);
        double y = rng_d_legacy(r);
        double dx = x - 0.5;
        double dy = y - 0.5;
        if (dx*dx + dy*dy <= 0.25) inside++;
    }
    return inside;
}

static uint64_t needle_serial(uint64_t trials, double L, double D, struct rng_state_legacy *r){
    uint64_t crosses = 0;
    for(uint64_t i=0;i<trials;i++){
        double y_center = rng_d_legacy(r) * (D/2.0);
        double theta = rng_d_legacy(r) * (M_PI/2.0);
        if (y_center <= (L/2.0) * sin(theta)) crosses++;
    }
    return crosses;
}

/* ---------- Worker implementations (using FAST RNG) ---------- */

static uint64_t dartboard_worker(uint64_t trials, struct rng_state_fast *r){
    uint64_t inside = 0;
    for(uint64_t i=0;i<trials;i++){
        double x = rng_d_fast(r);
        double y = rng_d_fast(r);
        double dx = x - 0.5;
        double dy = y - 0.5;
        if (dx*dx + dy*dy <= 0.25) inside++;
    }
    return inside;
}

static uint64_t needle_worker(uint64_t trials, double L, double D, struct rng_state_fast *r){
    uint64_t crosses = 0;
    for(uint64_t i=0;i<trials;i++){
        double y_center = rng_d_fast(r) * (D/2.0);
        double theta = rng_d_fast(r) * (M_PI/2.0);
        if (y_center <= (L/2.0) * sin(theta)) crosses++;
    }
    return crosses;
}


/* ---------- Thread worker ---------- */

/*
 * OPTIMIZATION 2: Prevent False Sharing.
 * By placing local_count first and adding padding, we ensure that the result
 * counter for each thread resides on a separate cache line. This prevents
 * threads from invalidating each other's caches when they update their counts.
 */
typedef struct {
    uint64_t local_count;
    char padding[CACHE_LINE_SIZE - sizeof(uint64_t)];
    // --- Other thread data below ---
    config_t cfg;
    uint64_t trials_chunk;
    uint64_t seed;
} thread_arg_t;


static void *thread_func(void *argp){
    thread_arg_t *arg = (thread_arg_t*)argp;
    struct rng_state_fast r;
    rng_seed_fast(&r, arg->seed);

    if (arg->cfg.alg == ALG_DARTBOARD){
        arg->local_count = dartboard_worker(arg->trials_chunk, &r);
    } else {
        arg->local_count = needle_worker(arg->trials_chunk, arg->cfg.L, arg->cfg.D, &r);
    }
    return NULL;
}

/* ---------- Top-level run functions ---------- */

static void run_serial(config_t *cfg){
    double t0 = now_seconds();
    struct rng_state_legacy r;
    rng_seed_legacy(&r, (unsigned long)(time(NULL) ^ getpid()));

    uint64_t count = 0;
    if (cfg->alg == ALG_DARTBOARD){
        count = dartboard_serial(cfg->trials, &r);
        double pi_est = 4.0 * (double)count / (double)cfg->trials;
        double t1 = now_seconds();
        printf("Algorithm: Dartboard (serial)\n");
        printf("Trials: %llu  Inside: %llu\n", (unsigned long long)cfg->trials, (unsigned long long)count);
        printf("Estimated PI: %.10f  Error: %.10e\n", pi_est, fabs(pi_est - M_PI));
        printf("Elapsed: %.6f s\n", t1 - t0);
    } else {
        count = needle_serial(cfg->trials, cfg->L, cfg->D, &r);
        double pi_est = (2.0 * cfg->L * (double)cfg->trials) / (cfg->D * (double)count);
        double t1 = now_seconds();
        printf("Algorithm: Buffon Needle (serial)\n");
        printf("Trials: %llu  Crosses: %llu\n", (unsigned long long)cfg->trials, (unsigned long long)count);
        printf("Estimated PI (from counts): %.10f  Error: %.10e\n", pi_est, fabs(pi_est - M_PI));
        printf("Elapsed: %.6f s\n", t1 - t0);
    }
}

static void run_threads(config_t *cfg){
    double t0 = now_seconds();
    int workers = cfg->workers;
    pthread_t *threads = malloc(sizeof(pthread_t) * workers);
    thread_arg_t *args = calloc(workers, sizeof(thread_arg_t));
    uint64_t base = cfg->trials / workers;
    uint64_t rem = cfg->trials % workers;

    for(int i=0;i<workers;i++){
        args[i].cfg = *cfg;
        args[i].trials_chunk = base + (i < rem ? 1 : 0);
        args[i].local_count = 0;
        args[i].seed = (uint64_t)time(NULL) ^ (uint64_t)(getpid() + i*7919);
        pthread_create(&threads[i], NULL, thread_func, &args[i]);
    }

    uint64_t total_count = 0;
    for(int i=0;i<workers;i++){
        pthread_join(threads[i], NULL);
        total_count += args[i].local_count;
    }
    double t1 = now_seconds();

    if (cfg->alg == ALG_DARTBOARD){
        double pi_est = 4.0 * (double)total_count / (double)cfg->trials;
        printf("Algorithm: Dartboard (threads=%d)\n", workers);
        printf("Trials: %llu  Inside total: %llu\n", (unsigned long long)cfg->trials, (unsigned long long)total_count);
        printf("Estimated PI: %.10f  Error: %.10e\n", pi_est, fabs(pi_est - M_PI));
        printf("Elapsed: %.6f s\n", t1 - t0);
    } else {
        double pi_est = (2.0 * cfg->L * (double)cfg->trials) / (cfg->D * (double)total_count);
        printf("Algorithm: Buffon Needle (threads=%d)\n", workers);
        printf("Trials: %llu  Crosses total: %llu\n", (unsigned long long)cfg->trials, (unsigned long long)total_count);
        printf("Estimated PI (from counts): %.10f  Error: %.10e\n", pi_est, fabs(pi_est - M_PI));
        printf("Elapsed: %.6f s\n", t1 - t0);
    }

    free(threads);
    free(args);
}

static void run_forks(config_t *cfg){
    double t0 = now_seconds();
    int workers = cfg->workers;
    size_t bytes = sizeof(uint64_t) * workers;
    uint64_t *shared = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (shared == MAP_FAILED){
        perror("mmap");
        return;
    }

    uint64_t base = cfg->trials / workers;
    uint64_t rem = cfg->trials % workers;

    for(int i=0;i<workers;i++){
        pid_t pid = fork();
        if (pid == 0){ // Child process
            struct rng_state_fast r;
            rng_seed_fast(&r, (uint64_t)time(NULL) ^ (uint64_t)(getpid() * 4807));
            uint64_t mytrials = base + (i < rem ? 1 : 0);
            uint64_t local_count = 0;

            if (cfg->alg == ALG_DARTBOARD){
                local_count = dartboard_worker(mytrials, &r);
            } else {
                local_count = needle_worker(mytrials, cfg->L, cfg->D, &r);
            }
            shared[i] = local_count;
            _exit(0);
        }
    }

    // Parent waits for all children
    for(int i=0;i<workers;i++){
        wait(NULL);
    }

    uint64_t total_count = 0;
    for(int i=0;i<workers;i++) total_count += shared[i];
    double t1 = now_seconds();

    if (cfg->alg == ALG_DARTBOARD){
        double pi_est = 4.0 * (double)total_count / (double)cfg->trials;
        printf("Algorithm: Dartboard (forks=%d)\n", workers);
        printf("Trials: %llu  Inside total: %llu\n", (unsigned long long)cfg->trials, (unsigned long long)total_count);
        printf("Estimated PI: %.10f  Error: %.10e\n", pi_est, fabs(pi_est - M_PI));
        printf("Elapsed: %.6f s\n", t1 - t0);
    } else {
        double pi_est = (2.0 * cfg->L * (double)cfg->trials) / (cfg->D * (double)total_count);
        printf("Algorithm: Buffon Needle (forks=%d)\n", workers);
        printf("Trials: %llu  Crosses total: %llu\n", (unsigned long long)cfg->trials, (unsigned long long)total_count);
        printf("Estimated PI (from counts): %.10f  Error: %.10e\n", pi_est, fabs(pi_est - M_PI));
        printf("Elapsed: %.6f s\n", t1 - t0);
    }

    munmap(shared, bytes);
}

/* ---------- CLI parsing ---------- */

static void print_usage(char *prog){
    fprintf(stderr,
        "Usage: %s [options]\n"
        "Options:\n"
        "  -a <dart|needle>          algorithm (default: dart)\n"
        "  -m <serial|threads|forks> mode (default: serial)\n"
        "  -n <trials>               total number of trials (default: 100000000)\n"
        "  -w <workers>              number of threads/processes (default: 4)\n"
        "  -L <length>               needle length L (default: 1.0)\n"
        "  -D <dist>                 distance between lines D (default: 2.0)\n"
        "  -h                        show help\n",
        prog);
}

int main(int argc, char **argv){
    config_t cfg;
    // OPTIMIZATION 3: Increased default workload for meaningful benchmarks
    cfg.trials = 100000000;
    cfg.L = 1.0;
    cfg.D = 2.0;
    cfg.workers = 4;
    cfg.alg = ALG_DARTBOARD;
    cfg.mode = MODE_SERIAL;

    int opt;
    while((opt = getopt(argc, argv, "a:m:n:w:L:D:h")) != -1){
        switch(opt){
            case 'a':
                if (strcmp(optarg,"dart")==0) cfg.alg = ALG_DARTBOARD;
                else if (strcmp(optarg,"needle")==0) cfg.alg = ALG_NEEDLE;
                else { fprintf(stderr,"Unknown alg %s\n", optarg); print_usage(argv[0]); return 1; }
                break;
            case 'm':
                if (strcmp(optarg,"serial")==0) cfg.mode = MODE_SERIAL;
                else if (strcmp(optarg,"threads")==0) cfg.mode = MODE_THREADS;
                else if (strcmp(optarg,"forks")==0) cfg.mode = MODE_FORKS;
                else { fprintf(stderr,"Unknown mode %s\n", optarg); print_usage(argv[0]); return 1; }
                break;
            case 'n':
                cfg.trials = (uint64_t)atoll(optarg);
                break;
            case 'w':
                cfg.workers = atoi(optarg);
                break;
            case 'L':
                cfg.L = atof(optarg);
                break;
            case 'D':
                cfg.D = atof(optarg);
                break;
            case 'h':
            default:
                print_usage(argv[0]); return 0;
        }
    }

    if (cfg.trials == 0){ fprintf(stderr,"Trials must be > 0\n"); return 1; }
    if (cfg.workers <= 0) cfg.workers = 1;

    if (cfg.mode == MODE_SERIAL){
        run_serial(&cfg);
    } else if (cfg.mode == MODE_THREADS){
        run_threads(&cfg);
    } else if (cfg.mode == MODE_FORKS){
        run_forks(&cfg);
    }

    return 0;
}