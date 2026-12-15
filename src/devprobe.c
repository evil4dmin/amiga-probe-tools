// SPDX-License-Identifier: BSD-2-Clause
// SPDX-FileCopyrightText: 2026 evil4dmin
//
// devprobe - send a block device unit one command at a time, each with a
// timeout, and report what comes back. A command that never replies is
// cancelled with AbortIO() and the probe moves on, so one bad command does not
// hang the whole test. Read-only: nothing is ever written to the medium.
//
// Every step is printed BEFORE the command is sent, and optionally appended to
// a log file (closed after every line, with a short pause so it reaches the
// disk), so after a crash the last line names the command that caused it.

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/trackdisk.h>
#include <devices/scsidisk.h>
#include <devices/newstyle.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

const char version[] = "$VER: devprobe 1.0 (15.12.2026)";

#define TEMPLATE "DEVICE/A,UNIT/N/A,SKIP/N/M,TIMEOUT/N,LOG/K"
enum { A_DEVICE, A_UNIT, A_SKIP, A_TIMEOUT, A_LOG, A_COUNT };

static struct MsgPort *dev_port, *timer_port;
static struct IOStdReq *io;
static struct timerequest *tr;
static UBYTE *buf;
static LONG **skip_list;
static ULONG timeout_secs = 3;
static STRPTR log_name;
static BOOL timer_open, all_back;
static char line[200];

static void out(const char *s)
{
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
        Delay(50); /* give the file system time to write it out */
    }
}

static BOOL skipped(UWORD cmd)
{
    LONG **p;
    for (p = skip_list; p && *p; p++)
        if (**p == cmd)
            return TRUE;
    return FALSE;
}

static void set_timer(ULONG secs)
{
    tr->tr_node.io_Command = TR_ADDREQUEST;
    /* written through ULONG* to stay independent of the timeval field names */
    ((ULONG *)&tr->tr_time)[0] = secs;
    ((ULONG *)&tr->tr_time)[1] = 0;
    SendIO((struct IORequest *)tr);
}

/* Wait for io or the timer, whichever comes first. TRUE if io replied. */
static BOOL wait_io(ULONG secs)
{
    set_timer(secs);
    for (;;) {
        Wait((1UL << dev_port->mp_SigBit) | (1UL << timer_port->mp_SigBit));
        if (CheckIO((struct IORequest *)io)) {
            WaitIO((struct IORequest *)io);
            AbortIO((struct IORequest *)tr);
            WaitIO((struct IORequest *)tr);
            return TRUE;
        }
        if (CheckIO((struct IORequest *)tr)) {
            WaitIO((struct IORequest *)tr);
            return FALSE;
        }
    }
}

/* Returns FALSE if the device ignored AbortIO too: the request is then still
   owned by the device and we must stop without freeing anything. */
static BOOL run(const char *name, UWORD cmd, ULONG len, ULONG off, APTR data)
{
    if (skipped(cmd)) {
        sprintf(line, "%-20s (%5u) skipped", name, cmd);
        out(line);
        return TRUE;
    }
    sprintf(line, "%-20s (%5u) ...", name, cmd);
    out(line);
    io->io_Command = cmd;
    io->io_Length = len;
    io->io_Offset = off;
    io->io_Data = data;
    io->io_Flags = 0;
    io->io_Actual = 0;
    io->io_Error = 0;
    SendIO((struct IORequest *)io);
    if (wait_io(timeout_secs)) {
        sprintf(line, "    -> error %d, actual %lu", io->io_Error, io->io_Actual);
        out(line);
        return TRUE;
    }
    sprintf(line, "    -> NO REPLY after %lu s, calling AbortIO()", timeout_secs);
    out(line);
    AbortIO((struct IORequest *)io);
    if (wait_io(timeout_secs)) {
        sprintf(line, "    -> aborted, error %d", io->io_Error);
        out(line);
        return TRUE;
    }
    out("    -> AbortIO() ignored as well; stopping (the request is still outstanding)");
    return FALSE;
}

static void probe(void)
{
    struct DriveGeometry dg;
    struct SCSICmd sc;
    static UBYTE inquiry[6] = { 0x12, 0, 0, 0, 36, 0 };
    UBYTE sense[32];

    if (!run("TD_CHANGENUM", TD_CHANGENUM, 0, 0, NULL)) return;
    if (!run("TD_CHANGESTATE", TD_CHANGESTATE, 0, 0, NULL)) return;
    if (!run("TD_PROTSTATUS", TD_PROTSTATUS, 0, 0, NULL)) return;
    if (!run("TD_GETDRIVETYPE", TD_GETDRIVETYPE, 0, 0, NULL)) return;
    if (!run("TD_GETNUMTRACKS", TD_GETNUMTRACKS, 0, 0, NULL)) return;

    memset(&dg, 0, sizeof dg);
    if (!run("TD_GETGEOMETRY", TD_GETGEOMETRY, sizeof dg, 0, &dg)) return;
    if (!skipped(TD_GETGEOMETRY) && io->io_Error == 0) {
        sprintf(line, "    geometry: %lu x %lu bytes, %lu cyl, %lu heads, %lu sectors/track, type %u",
                dg.dg_TotalSectors, dg.dg_SectorSize, dg.dg_Cylinders, dg.dg_Heads,
                dg.dg_TrackSectors, dg.dg_DeviceType);
        out(line);
    }

    memset(buf, 0, 64);
    if (!run("NSCMD_DEVICEQUERY", NSCMD_DEVICEQUERY, sizeof(struct NSDeviceQueryResult), 0, buf)) return;

    if (!run("CMD_READ block 0", CMD_READ, 512, 0, buf)) return;

    memset(&sc, 0, sizeof sc);
    memset(buf, 0, 64);
    sc.scsi_Data = (UWORD *)buf;
    sc.scsi_Length = 36;
    sc.scsi_Command = inquiry;
    sc.scsi_CmdLength = sizeof inquiry;
    sc.scsi_Flags = SCSIF_READ | SCSIF_AUTOSENSE;
    sc.scsi_SenseData = sense;
    sc.scsi_SenseLength = sizeof sense;
    if (!run("HD_SCSICMD INQUIRY", HD_SCSICMD, sizeof sc, 0, &sc)) return;
    if (!skipped(HD_SCSICMD) && io->io_Error == 0) {
        sprintf(line, "    inquiry: status %u, %lu bytes, vendor '%.8s' product '%.16s' rev '%.4s'",
                sc.scsi_Status, sc.scsi_Actual, buf + 8, buf + 16, buf + 32);
        out(line);
    }

    if (!run("TD_MOTOR off", TD_MOTOR, 0, 0, NULL)) return;
    if (!run("CMD_UPDATE", CMD_UPDATE, 0, 0, NULL)) return;
    if (!run("TD_SEEK 0", TD_SEEK, 0, 0, NULL)) return;
    all_back = TRUE; /* every request came back: safe to close */
    out("---- done");
}

int main(void)
{
    LONG args[A_COUNT] = { 0 };
    struct RDArgs *rda;
    int rc = RETURN_OK;

    rda = ReadArgs(TEMPLATE, args, NULL);
    if (!rda) {
        PrintFault(IoErr(), "devprobe");
        PutStr("usage: devprobe <device> <unit> [SKIP <cmd> ...] [TIMEOUT <secs>] [LOG <file>]\n");
        return RETURN_FAIL;
    }
    skip_list = (LONG **)args[A_SKIP];
    if (args[A_TIMEOUT])
        timeout_secs = *(LONG *)args[A_TIMEOUT];
    log_name = (STRPTR)args[A_LOG];

    dev_port = CreateMsgPort();
    timer_port = CreateMsgPort();
    io = (struct IOStdReq *)CreateIORequest(dev_port, sizeof(struct IOExtTD));
    tr = (struct timerequest *)CreateIORequest(timer_port, sizeof(struct timerequest));
    buf = AllocMem(4096, MEMF_PUBLIC | MEMF_CLEAR);
    if (!dev_port || !timer_port || !io || !tr || !buf) {
        PutStr("devprobe: out of memory\n");
        rc = RETURN_FAIL;
        goto done;
    }
    if (OpenDevice("timer.device", UNIT_VBLANK, (struct IORequest *)tr, 0)) {
        PutStr("devprobe: cannot open timer.device\n");
        rc = RETURN_FAIL;
        goto done;
    }
    timer_open = TRUE;

    sprintf(line, "---- devprobe %s unit %ld, timeout %lu s", (char *)args[A_DEVICE],
            *(LONG *)args[A_UNIT], timeout_secs);
    out(line);
    if (OpenDevice((STRPTR)args[A_DEVICE], *(LONG *)args[A_UNIT], (struct IORequest *)io, 0)) {
        sprintf(line, "OpenDevice failed, error %d", io->io_Error);
        out(line);
        rc = RETURN_ERROR;
        goto done;
    }
    out("    opened");
    probe();
    if (all_back) {
        CloseDevice((struct IORequest *)io);
    } else {
        /* A request is still outstanding: leave io, its port and buf alone. */
        rc = RETURN_WARN;
        io = NULL;
        dev_port = NULL;
        buf = NULL;
    }

done:
    if (timer_open) CloseDevice((struct IORequest *)tr);
    if (tr) DeleteIORequest((struct IORequest *)tr);
    if (io) DeleteIORequest((struct IORequest *)io);
    if (timer_port) DeleteMsgPort(timer_port);
    if (dev_port) DeleteMsgPort(dev_port);
    if (buf) FreeMem(buf, 4096);
    FreeArgs(rda);
    return rc;
}
