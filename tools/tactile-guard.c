/*
 * tactile-guard: keep a driver process running and measure how fast touch
 * comes back after it dies.
 *
 *   tactile-guard [-n restarts] [-w path] [-l logfile] [-d] -- command [args...]
 *
 * It starts the command, and whenever it exits or crashes, starts it again.
 * With -w, it times each recovery from the moment the old process died to
 * the moment `path` exists again; for Tactile that is /dev/tactile/stats,
 * which the driver registers only after mtouch_driver_attach() succeeded.
 * On QNX a dead process's resource manager paths vanish with it, so the path
 * reappearing means the new driver is serving touch.
 *
 * -d is for a command that puts itself in the background, as mtouch does on
 * QNX 8.0 (its launcher returns at once with status 0). The guard then
 * ignores that return and takes the command to be running for as long as
 * the -w path exists, checking every millisecond.
 *
 * This is the microkernel demo: the touch driver runs in its own process,
 * so a crash in it takes down nothing else (Screen and apps keep running),
 * and a restart is a process launch, not a reboot.
 *
 * Plain POSIX: also builds and is tested on Linux (tests/test_guard.sh).
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static pid_t launch(char **argv)
{
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[0], argv);
        fprintf(stderr, "tactile-guard: exec %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    return pid;
}

/* Wait until path exists, up to timeout_ms. Returns elapsed ms or -1. */
static double wait_path(const char *path, double since, double timeout_ms)
{
    struct stat st;
    struct timespec tick = { 0, 200000 };   /* 0.2 ms */

    while (now_ms() - since < timeout_ms) {
        if (stat(path, &st) == 0)
            return now_ms() - since;
        nanosleep(&tick, NULL);
    }
    return -1;
}

static void describe(int status, char *buf, size_t len)
{
    if (WIFSIGNALED(status))
        snprintf(buf, len, "killed by signal %d (%s)", WTERMSIG(status), strsignal(WTERMSIG(status)));
    else
        snprintf(buf, len, "exited with status %d", WEXITSTATUS(status));
}

/* Block until path is gone: the process that registered it has died. */
static void wait_gone(const char *path)
{
    struct stat st;
    struct timespec tick = { 0, 1000000 };  /* 1 ms */

    while (stat(path, &st) == 0)
        nanosleep(&tick, NULL);
}

/* -d: supervise a self-daemonising command through the path it registers. */
static int guard_daemon(char **cmd, const char *watch, long max_restarts, FILE *log)
{
    double sum = 0, worst = 0, since = now_ms();
    long restarts = 0, timed = 0;

    for (;;) {
        int status;
        pid_t pid = launch(cmd);
        double ms;

        while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
            ;                               /* the launcher; the daemon lives on */
        ms = wait_path(watch, since, 10000);
        if (ms < 0) {
            fprintf(log, "guard: %s did not appear within 10 s; giving up\n", watch);
            return 1;
        }
        if (restarts == 0) {
            fprintf(log, "guard: started %s; %s present after %.1f ms\n", cmd[0], watch, ms);
        } else {
            timed++;
            sum += ms;
            if (ms > worst)
                worst = ms;
            fprintf(log, "guard: touch back after %.1f ms (%s present)\n", ms, watch);
        }
        wait_gone(watch);
        since = now_ms();
        if (max_restarts >= 0 && restarts >= max_restarts) {
            fprintf(log, "guard: %s is gone; restart limit reached\n", watch);
            break;
        }
        restarts++;
        fprintf(log, "guard: %s is gone, the driver process died; restart %ld\n", watch, restarts);
    }
    if (timed)
        fprintf(log, "guard: %ld restarts, recovery mean %.1f ms, worst %.1f ms\n",
                restarts, sum / timed, worst);
    return 0;
}

int main(int argc, char **argv)
{
    const char *watch = NULL, *logpath = NULL;
    long max_restarts = -1;     /* forever */
    double sum = 0, worst = 0;
    long restarts = 0, timed = 0;
    FILE *log = stdout;
    int opt, daemon_mode = 0;

    while ((opt = getopt(argc, argv, "n:w:l:d")) != -1) {
        switch (opt) {
        case 'n': max_restarts = strtol(optarg, NULL, 0); break;
        case 'w': watch = optarg; break;
        case 'l': logpath = optarg; break;
        case 'd': daemon_mode = 1; break;
        default:
            fprintf(stderr, "usage: %s [-n restarts] [-w path] [-l log] [-d] -- command [args]\n", argv[0]);
            return 2;
        }
    }
    if (optind >= argc) {
        fprintf(stderr, "tactile-guard: no command given\n");
        return 2;
    }
    if (logpath && !(log = fopen(logpath, "a"))) {
        perror(logpath);
        return 1;
    }
    setvbuf(log, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    if (daemon_mode) {
        if (!watch) {
            fprintf(stderr, "tactile-guard: -d needs -w path\n");
            return 2;
        }
        return guard_daemon(argv + optind, watch, max_restarts, log);
    }

    pid_t pid = launch(argv + optind);
    fprintf(log, "guard: started %s as pid %d\n", argv[optind], (int)pid);
    for (;;) {
        int status;
        char why[96];

        if (waitpid(pid, &status, 0) == -1) {
            if (errno == EINTR)
                continue;
            perror("waitpid");
            return 1;
        }
        double died = now_ms();
        describe(status, why, sizeof(why));
        if (max_restarts >= 0 && restarts >= max_restarts) {
            fprintf(log, "guard: pid %d %s; restart limit reached\n", (int)pid, why);
            break;
        }
        pid_t old = pid;
        pid = launch(argv + optind);
        restarts++;
        fprintf(log, "guard: pid %d %s; restart %ld as pid %d\n",
                (int)old, why, restarts, (int)pid);
        if (watch) {
            double ms = wait_path(watch, died, 10000);
            if (ms < 0) {
                fprintf(log, "guard: %s did not come back within 10 s\n", watch);
            } else {
                timed++;
                sum += ms;
                if (ms > worst)
                    worst = ms;
                fprintf(log, "guard: touch back after %.1f ms (%s present)\n", ms, watch);
            }
        }
    }
    if (timed)
        fprintf(log, "guard: %ld restarts, recovery mean %.1f ms, worst %.1f ms\n",
                restarts, sum / timed, worst);
    return 0;
}
