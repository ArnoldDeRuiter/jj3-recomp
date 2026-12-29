/* A USB stick mounted after webOS made the app's jail is an empty folder in it. On a rooted TV Homebrew Channel can bind it. */
#pragma once
#include <dlfcn.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <webos-helpers/libhelpers.h>

static sem_t webos_usb_done;

static bool webos_usb_reply(LSHandle *handle, LSMessage *message, void *data)
{
    (void)handle, (void)message, (void)data;
    sem_post(&webos_usb_done);
    return true;
}

/* Asks for the stick and waits at most 3 seconds. 0 if there is nobody to ask. */
static int webos_usb_bind(void)
{
    static HContext context;
    typedef int (*service_call)(const char *, const char *, HContext *);
    char payload[1024];
    const char *app = getenv("APPID");
    void *helpers = dlopen("libhelpers.so.2", RTLD_NOW);
    service_call call = helpers ? (service_call)dlsym(helpers, "HLunaServiceCall") : NULL;
    /* The name goes into a root shell: only what an app id can hold. */
    if (!call || !app || !*app || (strspn)(app, "abcdefghijklmnopqrstuvwxyz0123456789.-") != strlen(app)) return 0;
    snprintf(payload, sizeof payload, "{\"command\":\""
        "cd /var/palm/jail/%s/tmp/usb || exit; J=${PWD%%/tmp/usb}; M=/proc/self/mountinfo; "
        "for j in $(grep -o ' '$J'/tmp/usb/[^ ]*' $M); do grep -q ' '${j#$J}' ' $M || umount -l $j; done; "
        "for m in $(grep -o ' /tmp/usb/[^ /]*/[^ /]* ' $M); do "
        "[ $(stat -c %%d $m) = $(stat -c %%d $J$m || echo 0) ] || { mkdir -p $J$m; mount --bind $m $J$m; }; done"
        "\"}", app);
    sem_init(&webos_usb_done, 0, 0);
    context.pub = 1, context.callback = webos_usb_reply;
    if (call("luna://org.webosbrew.hbchannel.service/exec", payload, &context)) return 0;
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 3;
    const int late = sem_timedwait(&webos_usb_done, &until);
    fprintf(stderr, "USB stick: Homebrew Channel %s\n", late ? "did not answer" : "answered");
    return !late;
}
