/*
 * Which files a lane's engine opened, for the lane map (BENCH-TIME rule 3).
 *
 * Ported from DF2 Engine's tools/verify/openlog.c (BENCH-146, 23.09.2026), the
 * same authors and the same licence: GNU General Public License version 2
 * only, not "or any later version".
 *
 * The lane map says which lanes a change can reach. Coverage answers that for
 * source files and says nothing about data: a script, a map, a menu document,
 * a texture. This preloaded library answers it for data by writing every path
 * the process opens, successfully or not, one per line, to the file named by
 * DF3_OPENLOG. Nothing else changes: each call goes on to the real function
 * with the same arguments and returns what it returned.
 *
 * Not part of the engine build and never shipped. tools/ci/lane_queue.py
 * compiles it when it makes a map:
 *
 *     cc -shared -fPIC -O2 -o <dir>/openlog.so tools/verify/openlog.c -ldl
 *
 * and hands it to the engine alone through DF3_SMOKE_WRAP, which
 * smoke_headless.sh puts in front of the engine and nothing else.
 *
 * Paths inside a pk3 or shaders.pak are not files and are not seen; the
 * container is.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef int (*openFn)(const char*, int, ...);
typedef int (*openatFn)(int, const char*, int, ...);
typedef FILE* (*fopenFn)(const char*, const char*);

static __thread int openlog_bInside;

static void openlog_Note(const char* pPath)
{
    static openFn pRealOpen;
    const char* pOut = getenv("DF3_OPENLOG");
    char aLine[4096];
    char aResolved[4096];
    size_t len;
    int fd;

    if (!pOut || !pPath || openlog_bInside)
        return;
    openlog_bInside = 1;
    if (!pRealOpen)
        pRealOpen = (openFn)dlsym(RTLD_NEXT, "open");
    /* The run directory is temporary and the engine opens relative to it, so
       the path is resolved here, where the working directory still exists:
       through every symlink when the file is there, against the working
       directory when it is not. */
    if (realpath(pPath, aResolved))
        pPath = aResolved;
    else if (pPath[0] != '/' && getcwd(aResolved, sizeof(aResolved) - 2))
    {
        size_t cwdLen = strlen(aResolved);
        snprintf(aResolved + cwdLen, sizeof(aResolved) - cwdLen, "/%s", pPath);
        pPath = aResolved;
    }
    len = strlen(pPath);
    if (len > sizeof(aLine) - 2)
        len = sizeof(aLine) - 2;
    memcpy(aLine, pPath, len);
    aLine[len] = '\n';
    /* One write per line with O_APPEND: a line from another thread cannot land
       inside this one. */
    fd = pRealOpen(pOut, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0)
    {
        ssize_t written = write(fd, aLine, len + 1);
        (void)written;
        close(fd);
    }
    openlog_bInside = 0;
}

static mode_t openlog_Mode(int flags, va_list ap)
{
    return (flags & (O_CREAT | O_TMPFILE)) ? (mode_t)va_arg(ap, int) : 0;
}

int open(const char* pPath, int flags, ...)
{
    static openFn pReal;
    va_list ap;
    mode_t mode;

    if (!pReal)
        pReal = (openFn)dlsym(RTLD_NEXT, "open");
    va_start(ap, flags);
    mode = openlog_Mode(flags, ap);
    va_end(ap);
    openlog_Note(pPath);
    return pReal(pPath, flags, mode);
}

int open64(const char* pPath, int flags, ...)
{
    static openFn pReal;
    va_list ap;
    mode_t mode;

    if (!pReal)
        pReal = (openFn)dlsym(RTLD_NEXT, "open64");
    va_start(ap, flags);
    mode = openlog_Mode(flags, ap);
    va_end(ap);
    openlog_Note(pPath);
    return pReal(pPath, flags, mode);
}

int openat(int dirFd, const char* pPath, int flags, ...)
{
    static openatFn pReal;
    va_list ap;
    mode_t mode;

    if (!pReal)
        pReal = (openatFn)dlsym(RTLD_NEXT, "openat");
    va_start(ap, flags);
    mode = openlog_Mode(flags, ap);
    va_end(ap);
    openlog_Note(pPath);
    return pReal(dirFd, pPath, flags, mode);
}

FILE* fopen(const char* pPath, const char* pMode)
{
    static fopenFn pReal;

    if (!pReal)
        pReal = (fopenFn)dlsym(RTLD_NEXT, "fopen");
    openlog_Note(pPath);
    return pReal(pPath, pMode);
}

FILE* fopen64(const char* pPath, const char* pMode)
{
    static fopenFn pReal;

    if (!pReal)
        pReal = (fopenFn)dlsym(RTLD_NEXT, "fopen64");
    openlog_Note(pPath);
    return pReal(pPath, pMode);
}
