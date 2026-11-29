/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdio.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static void park_forever(void) {
    for (;;) {
        pause();
    }
}

static int ensure_mount(const char *source, const char *target, const char *fstype) {
    if (mkdir(target, 0755) != 0 && errno != EEXIST) {
        printf("VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"mkdir_%s\",\"errno\":%d}\n", target, errno);
        return -1;
    }
    if (mount(source, target, fstype, 0, NULL) != 0) {
        printf("VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"mount_%s\",\"errno\":%d}\n", target, errno);
        return -1;
    }
    return 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    if (ensure_mount("proc", "/proc", "proc") != 0 ||
        ensure_mount("sysfs", "/sys", "sysfs") != 0 ||
        ensure_mount("devtmpfs", "/dev", "devtmpfs") != 0) {
        park_forever();
    }

    printf("[vzlab] launching /user_app\n");
    pid_t pid = fork();
    if (pid < 0) {
        printf("VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"fork_user_app\",\"errno\":%d}\n", errno);
        park_forever();
    }
    if (pid == 0) {
        char *const app_argv[] = {"/user_app", NULL};
        execv("/user_app", app_argv);
        printf("VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"execv_user_app\",\"errno\":%d}\n", errno);
        _exit(127);
    }

    for (;;) {
        int status = 0;
        pid_t rc = waitpid(-1, &status, 0);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == ECHILD) {
                break;
            }
            fprintf(stderr, "[vzlab] waitpid failed: errno=%d\n", errno);
            break;
        }
        if (rc == pid) {
            if (WIFEXITED(status)) {
                printf("[vzlab] /user_app exited status=%d\n", WEXITSTATUS(status));
            } else if (WIFSIGNALED(status)) {
                printf("VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"user_app_signal\",\"signal\":%d}\n",
                       WTERMSIG(status));
            }
        }
    }

    park_forever();
    return 0;
}
