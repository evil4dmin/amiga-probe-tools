# amiga-probe-tools

Small AmigaOS command-line tools for finding out *what exactly* hangs or crashes
a machine: a device command, a library's init code, or a single hardware
register. They came out of chasing freezes on an A4000T with a TerribleFire
TF4060, and each one prints what it is about to do **before** doing it, so
after a hang the last line on screen (or in the log file) names the culprit.

All tools are plain 68000 code for AmigaOS 2.0 and later, built with vbcc.

| Tool | What it does | Can it hang the machine? |
|---|---|---|
| `devprobe` | Sends a block device unit one command at a time, each with a timeout | Only if the driver crashes on a command |
| `libtrace` | Loads a library/device file and traces the system calls its init code makes | Yes, if the init hangs; that is what it is for |
| `peek` | Reads one byte/word/long from an address, optionally in Supervisor mode | Yes, if nothing answers at that address |
| `lsboards` | Lists the expansion boards AmigaOS configured | No |
| `lsdev` | Lists DOS devices with the exec driver and unit behind each | No |
| `lsexec` | Lists libraries, devices and resources in memory with versions | No |

**Save your work before using `devprobe`, `libtrace` or `peek` on a misbehaving
system.** They are meant to be run until something breaks.

## devprobe

```
devprobe <device> <unit> [SKIP <cmd> ...] [TIMEOUT <secs>] [LOG <file>]
```

Opens the unit and sends these commands, one at a time, each with a timeout
(default 3 s). A command that doesn't reply is cancelled with `AbortIO()`, and
the probe moves on. Nothing is written to the medium.

`TD_CHANGENUM`, `TD_CHANGESTATE`, `TD_PROTSTATUS`, `TD_GETDRIVETYPE`,
`TD_GETNUMTRACKS`, `TD_GETGEOMETRY`, `NSCMD_DEVICEQUERY`, `CMD_READ` of block 0,
`HD_SCSICMD` INQUIRY, `TD_MOTOR` off, `CMD_UPDATE`, `TD_SEEK` to 0.

If a command crashes the machine, run again with `SKIP <number>` (the number is
shown in brackets) to test the rest. `LOG` appends every line to a file, closed
and given time to reach the disk after each line. Put the log on a drive that
is *not* behind the driver you are testing.

The floppy drive of an A4000T, no disk inserted (error 29 is
`TDERR_DiskChanged`, -3 is `IOERR_NOCMD`):

```
1> devprobe trackdisk.device 0
---- devprobe trackdisk.device unit 0, timeout 3 s
    opened
TD_CHANGENUM         (   13) ...
    -> error 0, actual 0
TD_CHANGESTATE       (   14) ...
    -> error 0, actual 255
TD_PROTSTATUS        (   15) ...
    -> error 29, actual 0
TD_GETDRIVETYPE      (   18) ...
    -> error 0, actual 1
TD_GETNUMTRACKS      (   19) ...
    -> error 0, actual 160
TD_GETGEOMETRY       (   22) ...
    -> error 0, actual 0
    geometry: 1760 x 512 bytes, 80 cyl, 2 heads, 11 sectors/track, type 0
NSCMD_DEVICEQUERY    (16384) ...
    -> error 0, actual 16
CMD_READ block 0     (    2) ...
    -> error 29, actual 0
HD_SCSICMD INQUIRY   (   28) ...
    -> error -3, actual 0
TD_MOTOR off         (    9) ...
    -> error 0, actual 0
CMD_UPDATE           (    4) ...
    -> error 0, actual 0
TD_SEEK 0            (   10) ...
    -> error 0, actual 0
---- done
```

On the same machine's IDE driver, `TD_CHANGENUM` crashed the machine and, with
that skipped, `CMD_READ` from a second opener never got a reply. A command
that doesn't reply in time looks like this:

```
CMD_READ block 0     (    2) ...
    -> NO REPLY after 3 s, calling AbortIO()
```

If a device ignores `AbortIO()` too, devprobe stops and leaves the request (and
its memory) with the device rather than freeing memory the driver still owns.

## libtrace

```
libtrace <file> [LOG <file>]
```

For a library or device that freezes the machine as soon as anything opens it.
libtrace loads the file with `LoadSeg()`, finds its RomTag, and runs its init
code with `InitResident()` in its own task instead of ramlib. While the init
runs, these functions are patched so every call *made by that task* is printed
before it goes through: `OpenLibrary`, `OpenDevice`, `OpenResource`,
`FindResident`, `FindName`, `FindSemaphore`, `ObtainSemaphore`, `AvailMem` and
expansion.library's `FindConfigDev`.

A library that loads fine (output from an A4000T):

```
1> libtrace LIBS:mathieeesingtrans.library LOG RAM:lt.log
---- libtrace LIBS:mathieeesingtrans.library
RomTag: mathieeesingtrans.library v45, type 9, flags $01
InitResident() - its init code runs now, traced:
  OpenLibrary("mathieeesingbas.library", 0)
    FindName("mathieeesingbas.library")
      -> $08011c48
    -> $084ec068
  OpenResource("fpsp.resource")
    -> $080120b8
InitResident() returned $084f9d08 (it stays in memory)
---- done
```

Calls made from inside a traced call (exec's `OpenLibrary` uses `FindName`)
are indented one step further.

And the case it was written for: an identify.library build whose init froze an
A4000T. This is the end of the log from libtrace's prototype (its output
format was a little different):

```
FindConfigDev 1803/-1
FindConfigDev 2011/82
FindConfigDev 5001/200
FindConfigDev 5192/2
FindConfigDev 9222/-1
FindConfigDev 1977/103
FindConfigDev 5016/5
FindConfigDev 5016/8
FindConfigDev 5016/7
FindResident A4000 bonus
<freeze>
```

The last line tells you where to look; a disassembler does the rest (in this
example the next thing the code did was read a SCSI chip register with
interrupts masked).

Notes:
- The library stays in memory if its init succeeds; this is a real
  `InitResident()`. libtrace refuses to run if a library or device of that
  name is already in memory (`Avail FLUSH` or reboot first).
- Logging uses DOS. A call made under `Forbid()` gets that Forbid broken while
  the line is printed, so the traced code can behave slightly differently.
- Only these few functions are traced. Direct hardware access shows up as "the
  last traced call, then nothing".

## peek

```
peek <hexaddress> [SUPER] [WORD|LONG]
```

Reads one byte (or word/long) and prints it. The address may be written as
`DE0043`, `$DE0043` or `0xDE0043`. `SUPER` (`S`) reads the way system
information tools usually do: in Supervisor mode, with interrupts masked. On
the A3000/A4000 some mainboard registers only answer in Supervisor mode:

```
1> peek DE0043
reading byte at $00de0043 (user mode) ...
  $00de0043 = $ff
1> peek DE0043 S
reading byte at $00de0043 (supervisor, IRQs masked) ...
  $00de0043 = $0f          <- Ramsey revision F
```

If nothing answers at an address and the board doesn't end the cycle with a
bus error, the read never finishes and the machine freezes. The line naming the
address is already on screen when that happens.

## lsboards, lsdev, lsexec

```
1> lsboards
 #  manuf  prod  address   size      type flags serial    bus
 1   5080   148  00e90000  00010000  c1   02    00000fdc  Zorro II
 2   4626   100  40000000  00010000  82   02    0000000c  Zorro III
...
7 boards
1> lsdev
device      driver                    unit   flags
...
RAM         -
CON         -
...
DH0         ehide.device                 0   0
DF0         trackdisk.device             0   0
DH1         ehide.device                 0   0
1> lsexec DEVICES
== devices (9)
  gameport.device                   47.1     open 1
  timer.device                      46.1     open 28
  keyboard.device                   47.1     open 2
...
```

`lsexec` takes `LIBRARIES` (`L`), `DEVICES` (`D`) and `RESOURCES` (`R`);
without arguments it lists all three.

## Building

Needs [vbcc](http://sun.hasenbraten.de/vbcc/) with the `m68k-amigaos` target and
the NDK headers it ships with.

```
export VBCC=/path/to/vbcc
make
```

The binaries end up in `bin/`. `make lha` packs them with this README into
`amiga-probe-tools.lha` (needs `lha`).

## License

BSD-2-Clause, see [LICENSE](LICENSE).
