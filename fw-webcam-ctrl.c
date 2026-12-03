#include <errno.h>
#include <float.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <time.h>
#include <unistd.h>
#include <webcam.h>

#define PROG "fw-webcam-ctrl"
#define BUF_LEN (sizeof(struct inotify_event) * 10)

static double
monotime(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double) t.tv_sec + ((double) t.tv_nsec / 1000000000);
}

static bool
load_webcam_controls(CHandle device, const char *filename)
{
    printf("[" PROG "] Loading webcam controls from file %s\n", filename);
    if (c_load_controls(device, filename) != C_SUCCESS) {
        fprintf(stderr, "Error loading webcam controls from file %s\n", filename);
        return false;
    }
    return true;
}

int
main(int argc, char *argv[])
{
    CHandle device = 0;
    int inotify_fd = 0;

    // make stdout and stderr line buffered
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IOLBF, 0);

    if (argc != 3) {
        printf("Usage: %s WEBCAM_DEVICE CONTROLS_FILE\n", argv[0]);
        return 2;
    }

    char *device_path = argv[1];
    char *controls_path = argv[2];

    printf("[" PROG "] Initializing libwebcam library (ignore invalid V4L2 controls)\n");
    if (c_init() != C_SUCCESS) {
        fprintf(stderr, "Error initializing libwebcam library\n");
        goto fail;
    }

    printf("[" PROG "] Opening webcam device %s\n", device_path);
    if ((device = c_open_device(device_path)) == 0) {
        fprintf(stderr, "Error opening webcam device %s\n", device_path);
        goto fail;
    }

    if ((inotify_fd = inotify_init()) < 0) {
        perror("Error initializing inotify");
        goto fail;
    }

    if (inotify_add_watch(inotify_fd, device_path, IN_OPEN) < 0) {
        fprintf(
            stderr, "Error adding inotify watch for event IN_OPEN on path %s: %s\n",
            device_path, strerror(errno));
        goto fail;
    }

    if (inotify_add_watch(inotify_fd, controls_path, IN_MODIFY) < 0) {
        fprintf(
            stderr, "Error adding inotify watch for event IN_MODIFY on path %s: %s\n",
            controls_path, strerror(errno));
        goto fail;
    }

    char buf[BUF_LEN];
    ssize_t num_read;
    struct inotify_event *event;
    double last_load_time = -DBL_MAX;

    for (;;) {
        if ((num_read = read(inotify_fd, buf, BUF_LEN)) == 0) {
            fprintf(stderr, "Error reading from inotify fd: Zero bytes read\n");
            goto fail;
        }

        if (num_read < 0) {
            perror("Error reading from inotify fd");
            goto fail;
        }

        event = (struct inotify_event *) buf;
        if (monotime() - last_load_time >= 1) {
            if (event->mask & IN_OPEN) {
                printf("[" PROG "] Received inotify event IN_OPEN for path %s\n", device_path);
                printf("[" PROG "] Waiting 5 seconds to load webcam controls\n");
                sleep(5);
            } else if (event->mask & IN_MODIFY) {
                printf("[" PROG "] Received inotify event IN_MODIFY for path %s\n", controls_path);
                sleep(1);
            }
            if (!load_webcam_controls(device, controls_path)) { goto fail; }
            last_load_time = monotime();
        }
    }

    if (device) { c_close_device(device); }
    c_cleanup();

    return 0;

fail:
    fprintf(stderr, "ABORTING!\n");
    if (device) { c_close_device(device); }
    c_cleanup();
    return 1;
}
