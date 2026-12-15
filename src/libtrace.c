// SPDX-License-Identifier: BSD-2-Clause
// SPDX-FileCopyrightText: 2026 evil4dmin
//
// libtrace - load a library (or device) file yourself and run its init code
// with the system calls it makes traced, for libraries that freeze or crash
// the machine as soon as they are opened.
//
// The file is loaded with LoadSeg(), its RomTag is found in the code and
// InitResident() runs its init in THIS task, not in ramlib. While it runs, a
// handful of exec and expansion.library functions are patched so every call
// made by this task is printed (and optionally logged to a file) BEFORE it
// goes through. If the init hangs, the last line names the last call.
//
// Caveats: logging uses DOS, so a call made under Forbid() has its Forbid
// broken by the logging; traced code can behave a little differently. The
// library stays in memory afterwards (it is a real InitResident). Refuses to
// run if a library of that name is already in memory.

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

const char version[] = "$VER: libtrace 1.0 (15.12.2026)";

#define TEMPLATE "FILE/A,LOG/K"
enum { A_FILE, A_LOG, A_COUNT };

extern struct ExecBase *SysBase;
struct Library *ExpansionBase;

static struct Task *me;
static int busy;
static int depth;   /* nesting of traced calls, for indentation */
static STRPTR log_name;
static char line[160];

static void out(const char *s)
{
    busy++;
    PutStr((STRPTR)s);
    PutStr("\n");
    Flush(Output());
    if (log_name) {
        BPTR f = Open(log_name, MODE_READWRITE);
        if (f) {
            Seek(f, 0, OFFSET_END);
            Write(f, (APTR)s, strlen(s));
            Write(f, "\n", 1);
            Close(f);
        }
        Delay(25);
    }
    busy--;
}

/* Only calls made by this task, and not by our own logging, are traced.
   Calls made from inside a traced call (exec's OpenLibrary uses FindName)
   are indented one more step. */
static int mine(void) { return !busy && FindTask(NULL) == me; }
#define TRACE(...)                                                  \
    do {                                                            \
        if (mine()) {                                               \
            int i_ = sprintf(line, "%*s", 2 + 2 * depth, "");       \
            sprintf(line + i_, __VA_ARGS__);                        \
            out(line);                                              \
        }                                                           \
    } while (0)

static const char *str(STRPTR s) { return s ? (const char *)s : "(null)"; }

typedef struct Library *(*OpenLibrary_t)(__reg("a1") STRPTR, __reg("d0") ULONG, __reg("a6") struct Library *);
typedef BYTE (*OpenDevice_t)(__reg("a0") STRPTR, __reg("d0") ULONG, __reg("a1") struct IORequest *,
                             __reg("d1") ULONG, __reg("a6") struct Library *);
typedef APTR (*OpenResource_t)(__reg("a1") STRPTR, __reg("a6") struct Library *);
typedef struct Resident *(*FindResident_t)(__reg("a1") STRPTR, __reg("a6") struct Library *);
typedef struct Node *(*FindName_t)(__reg("a0") struct List *, __reg("a1") STRPTR, __reg("a6") struct Library *);
typedef APTR (*FindSemaphore_t)(__reg("a1") STRPTR, __reg("a6") struct Library *);
typedef void (*ObtainSemaphore_t)(__reg("a0") APTR, __reg("a6") struct Library *);
typedef ULONG (*AvailMem_t)(__reg("d1") ULONG, __reg("a6") struct Library *);
typedef APTR (*FindConfigDev_t)(__reg("a0") APTR, __reg("d0") LONG, __reg("d1") LONG, __reg("a6") struct Library *);

static OpenLibrary_t old_OpenLibrary;
static OpenDevice_t old_OpenDevice;
static OpenResource_t old_OpenResource;
static FindResident_t old_FindResident;
static FindName_t old_FindName;
static FindSemaphore_t old_FindSemaphore;
static ObtainSemaphore_t old_ObtainSemaphore;
static AvailMem_t old_AvailMem;
static FindConfigDev_t old_FindConfigDev;

static struct Library *new_OpenLibrary(__reg("a1") STRPTR n, __reg("d0") ULONG v, __reg("a6") struct Library *b)
{
    struct Library *r;
    TRACE("OpenLibrary(\"%s\", %lu)", str(n), v);
    depth++; r = old_OpenLibrary(n, v, b); depth--;
    TRACE("  -> $%08lx", (ULONG)r);
    return r;
}

static BYTE new_OpenDevice(__reg("a0") STRPTR n, __reg("d0") ULONG u, __reg("a1") struct IORequest *io,
                           __reg("d1") ULONG f, __reg("a6") struct Library *b)
{
    BYTE r;
    TRACE("OpenDevice(\"%s\", %lu)", str(n), u);
    depth++; r = old_OpenDevice(n, u, io, f, b); depth--;
    TRACE("  -> %d", r);
    return r;
}

static APTR new_OpenResource(__reg("a1") STRPTR n, __reg("a6") struct Library *b)
{
    TRACE("OpenResource(\"%s\")", str(n));
    APTR r;
    depth++; r = (APTR)old_OpenResource(n, b); depth--;
    TRACE("  -> $%08lx", (ULONG)r);
    return (void *)r;
}

static struct Resident *new_FindResident(__reg("a1") STRPTR n, __reg("a6") struct Library *b)
{
    TRACE("FindResident(\"%s\")", str(n));
    APTR r;
    depth++; r = (APTR)old_FindResident(n, b); depth--;
    TRACE("  -> $%08lx", (ULONG)r);
    return (void *)r;
}

static struct Node *new_FindName(__reg("a0") struct List *l, __reg("a1") STRPTR n, __reg("a6") struct Library *b)
{
    TRACE("FindName(\"%s\")", str(n));
    APTR r;
    depth++; r = (APTR)old_FindName(l, n, b); depth--;
    TRACE("  -> $%08lx", (ULONG)r);
    return (void *)r;
}

static APTR new_FindSemaphore(__reg("a1") STRPTR n, __reg("a6") struct Library *b)
{
    TRACE("FindSemaphore(\"%s\")", str(n));
    APTR r;
    depth++; r = (APTR)old_FindSemaphore(n, b); depth--;
    TRACE("  -> $%08lx", (ULONG)r);
    return (void *)r;
}

static void new_ObtainSemaphore(__reg("a0") APTR s, __reg("a6") struct Library *b)
{
    TRACE("ObtainSemaphore($%08lx)", (ULONG)s);
    depth++; old_ObtainSemaphore(s, b); depth--;
}

static ULONG new_AvailMem(__reg("d1") ULONG f, __reg("a6") struct Library *b)
{
    TRACE("AvailMem($%08lx)", f);
    ULONG r;
    depth++; r = old_AvailMem(f, b); depth--;
    TRACE("  -> %lu", r);
    return r;
}

static APTR new_FindConfigDev(__reg("a0") APTR o, __reg("d0") LONG m, __reg("d1") LONG p, __reg("a6") struct Library *b)
{
    TRACE("FindConfigDev(%ld, %ld)", m, p);
    APTR r;
    depth++; r = (APTR)old_FindConfigDev(o, m, p, b); depth--;
    TRACE("  -> $%08lx", (ULONG)r);
    return (void *)r;
}

#define LVO_OpenLibrary     -552
#define LVO_OpenDevice      -444
#define LVO_OpenResource    -498
#define LVO_FindResident     -96
#define LVO_FindName        -276
#define LVO_FindSemaphore   -594
#define LVO_ObtainSemaphore -564
#define LVO_AvailMem        -216
#define LVO_FindConfigDev    -72

#define PATCH(lib, fn) old_##fn = (fn##_t)SetFunction(lib, LVO_##fn, (APTR)new_##fn)
#define UNPATCH(lib, fn) SetFunction(lib, LVO_##fn, (APTR)old_##fn)

static void patch(BOOL on)
{
    struct Library *eb = (struct Library *)SysBase;
    Forbid();
    if (on) {
        PATCH(eb, OpenLibrary); PATCH(eb, OpenDevice); PATCH(eb, OpenResource);
        PATCH(eb, FindResident); PATCH(eb, FindName); PATCH(eb, FindSemaphore);
        PATCH(eb, ObtainSemaphore); PATCH(eb, AvailMem);
        if (ExpansionBase) PATCH(ExpansionBase, FindConfigDev);
    } else {
        UNPATCH(eb, OpenLibrary); UNPATCH(eb, OpenDevice); UNPATCH(eb, OpenResource);
        UNPATCH(eb, FindResident); UNPATCH(eb, FindName); UNPATCH(eb, FindSemaphore);
        UNPATCH(eb, ObtainSemaphore); UNPATCH(eb, AvailMem);
        if (ExpansionBase) UNPATCH(ExpansionBase, FindConfigDev);
    }
    Permit();
}

/* Find the RomTag (RTC_MATCHWORD with rt_MatchTag pointing at itself). */
static struct Resident *find_romtag(BPTR seglist)
{
    BPTR s;
    for (s = seglist; s; s = *(BPTR *)BADDR(s)) {
        ULONG *seg = (ULONG *)BADDR(s);
        UWORD *p = (UWORD *)(seg + 1);
        UWORD *end = (UWORD *)((UBYTE *)seg + seg[-1] - 4 - sizeof(struct Resident));
        for (; p < end; p++)
            if (*p == RTC_MATCHWORD && ((struct Resident *)p)->rt_MatchTag == (struct Resident *)p)
                return (struct Resident *)p;
    }
    return NULL;
}

int main(void)
{
    LONG args[A_COUNT] = { 0 };
    struct RDArgs *rda;
    struct Resident *rt;
    struct Node *existing;
    APTR result;
    BPTR seglist;

    rda = ReadArgs(TEMPLATE, args, NULL);
    if (!rda) {
        PrintFault(IoErr(), "libtrace");
        PutStr("usage: libtrace <file> [LOG <file>]   e.g. libtrace LIBS:identify.library LOG Work:libtrace.log\n");
        return RETURN_FAIL;
    }
    me = FindTask(NULL);
    log_name = (STRPTR)args[A_LOG];

    sprintf(line, "---- libtrace %s", (char *)args[A_FILE]);
    out(line);
    seglist = LoadSeg((STRPTR)args[A_FILE]);
    if (!seglist) {
        PrintFault(IoErr(), "libtrace: LoadSeg");
        FreeArgs(rda);
        return RETURN_ERROR;
    }
    rt = find_romtag(seglist);
    if (!rt) {
        out("no RomTag found in that file");
        UnLoadSeg(seglist);
        FreeArgs(rda);
        return RETURN_ERROR;
    }
    sprintf(line, "RomTag: %s v%u, type %u, flags $%02x", str((STRPTR)rt->rt_Name), rt->rt_Version,
            rt->rt_Type, rt->rt_Flags);
    out(line);

    Forbid();
    existing = FindName(&SysBase->LibList, (STRPTR)rt->rt_Name);
    if (!existing) existing = FindName(&SysBase->DeviceList, (STRPTR)rt->rt_Name);
    Permit();
    if (existing) {
        out("already in memory; flush it (Avail FLUSH) or reboot first");
        UnLoadSeg(seglist);
        FreeArgs(rda);
        return RETURN_WARN;
    }

    ExpansionBase = OpenLibrary("expansion.library", 36);
    patch(TRUE);
    out("InitResident() - its init code runs now, traced:");
    result = InitResident(rt, seglist);
    patch(FALSE);
    if (ExpansionBase) CloseLibrary(ExpansionBase);

    sprintf(line, "InitResident() returned $%08lx%s", (ULONG)result,
            result ? " (it stays in memory)" : " (init failed)");
    out(line);
    if (!result) UnLoadSeg(seglist);
    out("---- done");
    FreeArgs(rda);
    return result ? RETURN_OK : RETURN_ERROR;
}
