// SPDX-License-Identifier: BSD-2-Clause
// SPDX-FileCopyrightText: 2026 evil4dmin
//
// lsboards - list the expansion boards AmigaOS configured (FindConfigDev).
// A board missing here was not autoconfigured at boot, so no driver can find it.

#include <exec/types.h>
#include <libraries/configvars.h>
#include <libraries/expansionbase.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/expansion.h>
#include <proto/dos.h>
#include <stdio.h>

const char version[] = "$VER: lsboards 1.0 (15.12.2026)";

struct ExpansionBase *ExpansionBase;

int main(void)
{
    struct ConfigDev *cd = NULL;
    int n = 0;
    char line[120];

    ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 36);
    if (!ExpansionBase) {
        PutStr("lsboards: cannot open expansion.library\n");
        return RETURN_FAIL;
    }
    PutStr(" #  manuf  prod  address   size      type flags serial    bus\n");
    while ((cd = FindConfigDev(cd, -1, -1))) {
        sprintf(line, "%2d  %5u  %4u  %08lx  %08lx  %02x   %02x    %08lx  %s\n", ++n,
                (unsigned)cd->cd_Rom.er_Manufacturer, (unsigned)cd->cd_Rom.er_Product,
                (unsigned long)cd->cd_BoardAddr, (unsigned long)cd->cd_BoardSize,
                (unsigned)cd->cd_Rom.er_Type, (unsigned)cd->cd_Flags,
                (unsigned long)cd->cd_Rom.er_SerialNumber,
                (cd->cd_Rom.er_Type & ERT_TYPEMASK) == ERT_ZORROIII ? "Zorro III" : "Zorro II");
        PutStr(line);
    }
    sprintf(line, "%d board%s\n", n, n == 1 ? "" : "s");
    PutStr(line);
    CloseLibrary((struct Library *)ExpansionBase);
    return RETURN_OK;
}
