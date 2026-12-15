// SPDX-License-Identifier: BSD-2-Clause
// SPDX-FileCopyrightText: 2026 evil4dmin
//
// peek - read ONE byte, word or long from an address and print it.
//
// The address is printed BEFORE the read, so if the read hangs the machine the
// last line on screen names it. SUPER reads the way system-information tools
// do: in Supervisor mode with interrupts masked. On the A3000/A4000 some
// mainboard registers (Ramsey, for example) only answer in Supervisor mode.
//
// WARNING: reading an address nothing answers can freeze the machine. That is
// the point of the tool; save your work first.

#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>

const char version[] = "$VER: peek 1.0 (15.12.2026)";

#define TEMPLATE "ADDRESS/A,SUPER=S/S,WORD=W/S,LONG=L/S"
enum { A_ADDRESS, A_SUPER, A_WORD, A_LONG, A_COUNT };

extern struct ExecBase *SysBase;

/* Supervisor reads with IRQs masked; RTE restores the caller's SR. */
static ULONG super_byte(__reg("a1") ULONG addr, __reg("a6") struct ExecBase *eb) =
    "\tmove.l\ta5,-(sp)\n"
    "\tlea\t.sb(pc),a5\n"
    "\tjsr\t-30(a6)\n"
    "\tmove.l\t(sp)+,a5\n"
    "\tbra.b\t.sbe\n"
    ".sb:\n"
    "\tori.w\t#$0700,sr\n"
    "\tmoveq\t#0,d0\n"
    "\tnop\n"
    "\tmove.b\t(a1),d0\n"
    "\tnop\n"
    "\trte\n"
    ".sbe:";

static ULONG super_word(__reg("a1") ULONG addr, __reg("a6") struct ExecBase *eb) =
    "\tmove.l\ta5,-(sp)\n"
    "\tlea\t.sw(pc),a5\n"
    "\tjsr\t-30(a6)\n"
    "\tmove.l\t(sp)+,a5\n"
    "\tbra.b\t.swe\n"
    ".sw:\n"
    "\tori.w\t#$0700,sr\n"
    "\tmoveq\t#0,d0\n"
    "\tnop\n"
    "\tmove.w\t(a1),d0\n"
    "\tnop\n"
    "\trte\n"
    ".swe:";

static ULONG super_long(__reg("a1") ULONG addr, __reg("a6") struct ExecBase *eb) =
    "\tmove.l\ta5,-(sp)\n"
    "\tlea\t.sl(pc),a5\n"
    "\tjsr\t-30(a6)\n"
    "\tmove.l\t(sp)+,a5\n"
    "\tbra.b\t.sle\n"
    ".sl:\n"
    "\tori.w\t#$0700,sr\n"
    "\tnop\n"
    "\tmove.l\t(a1),d0\n"
    "\tnop\n"
    "\trte\n"
    ".sle:";

int main(void)
{
    LONG args[A_COUNT] = { 0 };
    struct RDArgs *rda;
    char *s, *end;
    ULONG addr, value;
    int size;
    char msg[100];

    rda = ReadArgs(TEMPLATE, args, NULL);
    if (!rda) {
        PrintFault(IoErr(), "peek");
        PutStr("usage: peek <hexaddress> [SUPER] [WORD|LONG]\n");
        return RETURN_FAIL;
    }
    s = (char *)args[A_ADDRESS];
    if (*s == '$') s++;
    else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    addr = strtoul(s, &end, 16);
    if (end == s || *end) {
        PutStr("peek: the address must be hexadecimal, e.g. DE0043 or $DE0043\n");
        FreeArgs(rda);
        return RETURN_FAIL;
    }
    size = args[A_LONG] ? 4 : args[A_WORD] ? 2 : 1;
    if (size > 1 && (addr & 1)) {
        PutStr("peek: word and long reads need an even address\n");
        FreeArgs(rda);
        return RETURN_FAIL;
    }

    sprintf(msg, "reading %s at $%08lx (%s) ...\n", size == 4 ? "long" : size == 2 ? "word" : "byte",
            addr, args[A_SUPER] ? "supervisor, IRQs masked" : "user mode");
    PutStr(msg);
    Flush(Output());
    Delay(5); /* let the console show the line before a possible hang */

    if (args[A_SUPER])
        value = size == 4 ? super_long(addr, SysBase) : size == 2 ? super_word(addr, SysBase)
                                                                 : super_byte(addr, SysBase);
    else
        value = size == 4 ? *(volatile ULONG *)addr : size == 2 ? *(volatile UWORD *)addr
                                                                : *(volatile UBYTE *)addr;

    sprintf(msg, "  $%08lx = $%0*lx\n", addr, size * 2, value);
    PutStr(msg);
    FreeArgs(rda);
    return RETURN_OK;
}
