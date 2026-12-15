// SPDX-License-Identifier: BSD-2-Clause
// SPDX-FileCopyrightText: 2026 evil4dmin
//
// lsdev - list the DOS devices with the exec device driver and unit behind
// each one (from its FileSysStartupMsg). Handlers without a driver (CON:,
// RAM:, network file systems...) show as "-".

#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>

const char version[] = "$VER: lsdev 1.0 (15.12.2026)";

#define MAX_ENTRIES 64

struct entry {
    char name[32];
    char device[40];
    ULONG unit, flags;
    BOOL has_device;
};

static struct entry entries[MAX_ENTRIES];

static void bcpl_copy(char *dst, int size, BSTR b)
{
    UBYTE *s = (UBYTE *)BADDR(b);
    int len = s ? s[0] : 0;
    if (len > size - 1) len = size - 1;
    if (len) CopyMem(s + 1, dst, len);
    dst[len] = 0;
}

int main(void)
{
    struct DosList *dl;
    int n = 0, i;
    char line[120];

    /* Copy everything while the list is locked; print afterwards. */
    dl = LockDosList(LDF_DEVICES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_DEVICES)) && n < MAX_ENTRIES) {
        struct entry *e = &entries[n++];
        struct FileSysStartupMsg *fssm = (struct FileSysStartupMsg *)BADDR(dl->dol_misc.dol_handler.dol_Startup);
        bcpl_copy(e->name, sizeof e->name, dl->dol_Name);
        e->has_device = FALSE;
        /* dol_Startup is also used for small integers and plain strings */
        if ((ULONG)fssm > 0x400 && TypeOfMem(fssm) && fssm->fssm_Device && TypeOfMem(BADDR(fssm->fssm_Device))) {
            bcpl_copy(e->device, sizeof e->device, fssm->fssm_Device);
            e->unit = fssm->fssm_Unit;
            e->flags = fssm->fssm_Flags;
            e->has_device = e->device[0] != 0;
        }
    }
    UnLockDosList(LDF_DEVICES | LDF_READ);

    PutStr("device      driver                    unit   flags\n");
    for (i = 0; i < n; i++) {
        if (entries[i].has_device)
            sprintf(line, "%-10s  %-24s  %4lu   %lx\n", entries[i].name, entries[i].device,
                    entries[i].unit, entries[i].flags);
        else
            sprintf(line, "%-10s  -\n", entries[i].name);
        PutStr(line);
    }
    return RETURN_OK;
}
