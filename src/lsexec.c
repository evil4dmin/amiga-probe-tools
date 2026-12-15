// SPDX-License-Identifier: BSD-2-Clause
// SPDX-FileCopyrightText: 2026 evil4dmin
//
// lsexec - list the libraries, devices and resources currently in memory, with
// version and open count. Without arguments it lists all three.

#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

const char version[] = "$VER: lsexec 1.0 (15.12.2026)";

#define TEMPLATE "LIBRARIES=L/S,DEVICES=D/S,RESOURCES=R/S"
enum { A_LIBS, A_DEVS, A_RES, A_COUNT };

#define MAX_ENTRIES 128

struct entry {
    char name[40];
    UWORD version, revision, opencnt;
    BOOL is_lib;
};

static struct entry entries[MAX_ENTRIES];
extern struct ExecBase *SysBase;

static void list(const char *title, struct List *l, BOOL libbase)
{
    struct Node *nd;
    int n = 0, i;
    char line[100];

    /* Copy under Forbid, print afterwards (printing may Wait()). */
    Forbid();
    for (nd = l->lh_Head; nd->ln_Succ && n < MAX_ENTRIES; nd = nd->ln_Succ) {
        struct entry *e = &entries[n++];
        strncpy(e->name, nd->ln_Name ? nd->ln_Name : "?", sizeof e->name - 1);
        e->name[sizeof e->name - 1] = 0;
        e->is_lib = libbase;
        if (libbase) {
            struct Library *lib = (struct Library *)nd;
            e->version = lib->lib_Version;
            e->revision = lib->lib_Revision;
            e->opencnt = lib->lib_OpenCnt;
        }
    }
    Permit();

    sprintf(line, "== %s (%d)\n", title, n);
    PutStr(line);
    for (i = 0; i < n; i++) {
        if (entries[i].is_lib)
            sprintf(line, "  %-32s %3u.%-5u open %u\n", entries[i].name, entries[i].version,
                    entries[i].revision, entries[i].opencnt);
        else
            sprintf(line, "  %s\n", entries[i].name);
        PutStr(line);
    }
}

int main(void)
{
    LONG args[A_COUNT] = { 0 };
    struct RDArgs *rda;
    BOOL all;

    rda = ReadArgs(TEMPLATE, args, NULL);
    if (!rda) {
        PrintFault(IoErr(), "lsexec");
        return RETURN_FAIL;
    }
    all = !args[A_LIBS] && !args[A_DEVS] && !args[A_RES];
    if (all || args[A_LIBS]) list("libraries", &SysBase->LibList, TRUE);
    if (all || args[A_DEVS]) list("devices", &SysBase->DeviceList, TRUE);
    /* resource nodes are not all Library structures: names only */
    if (all || args[A_RES]) list("resources", &SysBase->ResourceList, FALSE);
    FreeArgs(rda);
    return RETURN_OK;
}
