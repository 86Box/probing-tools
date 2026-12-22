/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box Probing Tools distribution.
 *
 *          I/O port access timing tool.
 *
 *
 *
 * Authors: RichardG, <richardg867@gmail.com>
 *
 *          Copyright 2026 RichardG.
 *
 */
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>
#include "clib_pci.h"
#include "clib_std.h"
#include "clib_sys.h"
#include "clib_term.h"

/* Accesses per sample, keep in sync with timing.asm. */
#define TSC_BLOCK 16
#define PIT_BLOCK 16
#define PIT_LOOPS 16

#define PIT_HZ        1193181.667
#define CAL_TICKS     40000 /* 33.5 ms, keeps interrupts off for less than one IRQ 0 period */
#define CAL_RUNS      5
#define MAX_SAMPLES   256
#define MAX_TARGETS   160
#define MAX_PCI_DEVS  64
#define MAX_FILTERS   16

/* Access kinds, matching the kernel tables in timing.asm. */
enum {
    KIND_NONE = 0,
    KIND_IN8,
    KIND_IN16,
    KIND_IN32,
    KIND_OUT8,
    KIND_OUT16,
    KIND_OUT32
};
#define ACC(kind) (1 << ((kind) - 1))
#define IN8       ACC(KIND_IN8)
#define IN16      ACC(KIND_IN16)
#define IN32      ACC(KIND_IN32)
#define OUT8      ACC(KIND_OUT8)
#define OUT16     ACC(KIND_OUT16)
#define OUT32     ACC(KIND_OUT32)
#define IN_ALL    (IN8 | IN16 | IN32)
#define OUT_ALL   (OUT8 | OUT16 | OUT32)

/* Target flags. */
#define F_SB_REL    0x01 /* port is relative to the Sound Blaster base */
#define F_MPU_REL   0x02 /* port is relative to the MPU-401 base */
#define F_RTC_INDEX 0x04 /* select RTC register 0Dh before each sample */
#define F_SEQ_INDEX 0x08 /* select VGA sequencer register 00h before each sample, restore after */
#define F_OUT_FIXED 0x10 /* writes use out_val instead of writing back the value read */
#define F_AT_ONLY   0x20 /* reads have side effects on pre-AT machines (PCjr port A0h) */

/* Device groups. */
enum {
    G_PIC = 0,
    G_PIT,
    G_DMA,
    G_SYS,
    G_RTC,
    G_MDA,
    G_VGA,
    G_SB,
    G_OPL,
    G_MPU,
    G_GAME,
    G_USER,
    G_PCI /* followed by one group per PCI device */
};

typedef struct {
    uint16_t    port;
    uint8_t     group;
    uint8_t     safe;    /* accesses done by default */
    uint8_t     risky;   /* accesses only done with -a */
    uint8_t     flags;
    uint8_t     out_val; /* for F_OUT_FIXED */
    const char *name;
    const char *why; /* what the risky accesses could do */
} target_t;

typedef struct {
    uint8_t  bus, dev, func, hdr;
    uint16_t ven_id, dev_id, cmd;
    uint8_t  class_id[3];
} pci_dev_t;

/* Static targets. Reads are safe unless listed in risky; writes are only
   listed where a harmless value exists (write-back or fixed value). */
static const target_t static_targets[] = {
  // clang-format off
    { 0x020, G_PIC,  IN8 | IN16,         IN32,               0,                       0,    "PIC 1 IRR/ISR",     "also reads 22h-23h (chipset/CPU config ports)" },
    { 0x021, G_PIC,  IN8 | OUT8,         IN16 | IN32,        0,                       0,    "PIC 1 IMR",         "also reads 22h-24h (chipset/CPU config ports)" },
    { 0x0a0, G_PIC,  IN8 | IN16,         IN32,               F_AT_ONLY,               0,    "PIC 2 IRR/ISR",     "also reads A2h-A3h" },
    { 0x4d0, G_PIC,  IN8 | IN16,         IN32,               0,                       0,    "ELCR 1",            "also reads 4D2h-4D3h" },
    { 0x040, G_PIT,  IN_ALL,             0,                  0,                       0,    "PIT counter 0",     NULL },
    { 0x000, G_DMA,  IN_ALL,             0,                  0,                       0,    "DMA 1 ch0 address", NULL },
    { 0x008, G_DMA,  0,                  IN_ALL,             0,                       0,    "DMA 1 status",      "reading clears the terminal count bits" },
    { 0x0c0, G_DMA,  IN8,                IN16 | IN32,        0,                       0,    "DMA 2 ch4 address", "also reads odd ports C1h-C3h" },
    { 0x080, G_DMA,  IN_ALL | OUT8,      OUT16 | OUT32,      0,                       0,    "Page/POST",         "rewrites DMA page registers 81h-83h" },
    { 0x060, G_SYS,  0,                  IN_ALL,             0,                       0,    "Data",              "consumes pending keyboard/mouse data" },
    { 0x064, G_SYS,  IN8,                IN16 | IN32,        0,                       0,    "Status"    ,        "also reads 65h-67h" },
    { 0x061, G_SYS,  IN8,                IN16 | IN32,        0,                       0,    "NMI/Speaker",       "also reads 62h-64h (62h may alias the KBC data port)" },
    { 0x092, G_SYS,  IN8,                IN16 | IN32,        0,                       0,    "Fast A20",          "also reads 93h-95h" },
    { 0xcf9, G_SYS,  IN8,                IN16 | IN32,        0,                       0,    "TRC",               "also reads CFAh-CFCh (PCI configuration ports)" },
    { 0x070, G_RTC,  IN8 | IN16 | OUT8,  IN32,               F_RTC_INDEX | F_OUT_FIXED, 0x0d, "Index",           "also reads 72h-73h (extended CMOS or unknown)" },
    { 0x071, G_RTC,  IN8,                IN16 | IN32,        F_RTC_INDEX,             0,    "Data (reg 0Dh)",    "also reads 72h-74h (extended CMOS or unknown)" },
    { 0x3b4, G_MDA,  IN8 | IN16,         IN32,               0,                       0,    "CRTC index",        "also reads 3B6h-3B7h" },
    { 0x3ba, G_MDA,  IN8,                IN16 | IN32,        0,                       0,    "Status",            "also reads 3BBh-3BDh (light pen, LPT on MDA cards)" },
    { 0x3c4, G_VGA,  IN8 | IN16,         IN32,               F_SEQ_INDEX,             0,    "Sequencer index",   "reads 3C6h: repeated reads unlock hidden DAC regs" },
    { 0x3cc, G_VGA,  IN8 | IN16,         IN32,               0,                       0,    "Misc output",       "also reads 3CEh-3CFh" },
    { 0x3d4, G_VGA,  IN8 | IN16,         IN32,               0,                       0,    "CRTC index",        "also reads 3D6h-3D7h" },
    { 0x3da, G_VGA,  IN8,                IN16 | IN32,        0,                       0,    "Status",            "also reads 3DBh-3DDh (light pen, extensions)" },
    { 0x004, G_SB,   IN8 | IN16,         IN32,               F_SB_REL,                0,    "Mixer index",       "also reads base+6h (DSP reset) and base+7h" },
    { 0x008, G_SB,   IN8 | IN16,         IN32,               F_SB_REL,                0,    "FM status",         "also reads base+Ah (consumes a DSP data byte)" },
    { 0x00a, G_SB,   0,                  IN_ALL,             F_SB_REL,                0,    "DSP read data",     "consumes a pending DSP data byte" },
    { 0x00c, G_SB,   IN8,                IN16 | IN32,        F_SB_REL,                0,    "DSP write status",  "reads base+Eh/Fh: acknowledges DSP interrupts" },
    { 0x00e, G_SB,   0,                  IN_ALL,             F_SB_REL,                0,    "DSP read status",   "acknowledges a pending 8-bit DSP interrupt" },
    { 0x388, G_OPL,  IN_ALL,             0,                  0,                       0,    "Status",            NULL },
    { 0x001, G_MPU,  IN8,                IN16 | IN32,        F_MPU_REL,               0,    "Status",            "also reads base+2h-4h" },
    { 0x000, G_MPU,  0,                  IN_ALL,             F_MPU_REL,               0,    "Data",              "consumes pending MIDI input/command acknowledge" },
    { 0x201, G_GAME, IN_ALL | OUT8,      OUT16 | OUT32,      F_OUT_FIXED,             0xff, "Joystick",          "also writes 202h-204h" },
  // clang-format on
};

static const char *group_names[] = {
    "PIC",
    "PIT",
    "DMA",
    "KBC",
    "RTC",
    "MDA",
    "VGA",
    "SB",
    "OPL",
    "MPU-401",
    "Game port",
    "Custom",
};

static const char *kind_names[] = { "none", "in8", "in16", "in32", "out8", "out16", "out32" };

/* Timing kernels in timing.asm. */
extern uint16_t __cdecl cpu_detect(void);
extern void __cdecl     cpuid_regs(uint32_t leaf, uint32_t *regs);
extern uint16_t __cdecl pit_read(void);
extern uint16_t __cdecl pit_read_tsc(uint32_t *tsc);
extern uint32_t __cdecl tsc_block(uint16_t kind, uint16_t port, uint32_t val, uint32_t *last);
extern uint16_t __cdecl pit_block(uint16_t kind, uint16_t port, uint32_t val, uint32_t *last, uint16_t loops);

static target_t  targets[MAX_TARGETS];
static int       target_count = 0;
static pci_dev_t pci_devs[MAX_PCI_DEVS];
static int       pci_dev_count = 0;
static uint16_t  filters[MAX_FILTERS];
static int       filter_count = 0;

static uint8_t  cpu_class, has_tsc, is_v86, opt_all = 0, pit_shift = 1;
static uint16_t sb_base = 0x220, mpu_base = 0x330, piix_pmbase = 0;
static int      samples = 0, sb_from_env = 0, mpu_from_env = 0;
static double   tsc_mhz = 0.0;
static uint32_t ovh_buf[MAX_SAMPLES], acc_buf[MAX_SAMPLES];

/* PIIX family ISA I/O Recovery Timer (IORT, function 0 register 4Ch). Additional
   SYSCLKs by field value; the 16-bit tables differ between the datasheets. */
static const uint8_t rec8[8]        = { 8, 1, 2, 3, 4, 5, 6, 7 };
static const uint8_t rec16_piix[4]  = { 4, 1, 2, 3 };
static const uint8_t rec16_piix4[4] = { 3, 1, 2, 4 };
static pci_dev_t    *iort_dev  = NULL;
static const char   *iort_chip = NULL;
static uint8_t       iort_orig, iort_changed = 0, opt_keep = 0;
static int           opt_rec8 = -1, opt_rec16 = -1; /* additional SYSCLKs, 0 = disabled, -1 = unchanged */

static int
comp_ui32(const void *elem1, const void *elem2)
{
    uint32_t a = *((uint32_t *) elem1);
    uint32_t b = *((uint32_t *) elem2);
    return ((a < b) ? -1 : ((a > b) ? 1 : 0));
}

static uint32_t
port_read(uint8_t kind, uint16_t port)
{
    switch (kind) {
        case KIND_IN8:
        case KIND_OUT8:
            return inb(port);

        case KIND_IN16:
        case KIND_OUT16:
            return inw(port);

        default:
            return inl(port);
    }
}

static uint16_t
target_port(const target_t *t)
{
    if (t->flags & F_SB_REL)
        return sb_base + t->port;
    else if (t->flags & F_MPU_REL)
        return mpu_base + t->port;
    return t->port;
}

/* Index setup around each sample, done with interrupts disabled. */
static uint8_t
target_pre(const target_t *t)
{
    uint8_t ret = 0;
    if (t->flags & F_RTC_INDEX) {
        outb(0x70, 0x0d); /* status register D, NMI enabled */
    } else if (t->flags & F_SEQ_INDEX) {
        ret = inb(0x3c4);
        outb(0x3c4, 0x00);
    }
    return ret;
}

static void
target_post(const target_t *t, uint8_t saved)
{
    if (t->flags & F_SEQ_INDEX)
        outb(0x3c4, saved);
}

/* Measure one access kind on one target. Returns 0 on success, with the per-sample
   timer units per block (sorted) in acc_buf, and the last value read or written. */
static int
measure(const target_t *t, uint8_t kind, uint32_t *value)
{
    int      i;
    uint8_t  saved;
    uint16_t port = target_port(t);
    uint32_t val = 0, last = 0, ovh_last, ovh_med;

    if ((kind >= KIND_OUT8) && (t->flags & F_OUT_FIXED))
        val = t->out_val;

    for (i = -1; i < samples; i++) { /* sample -1 warms up caches and is discarded */
        cli();
        saved = target_pre(t);
        if ((kind >= KIND_OUT8) && !(t->flags & F_OUT_FIXED))
            val = port_read(kind, port); /* write back the current contents */
        if (has_tsc) {
            ovh_last = tsc_block(KIND_NONE, port, val, &last);
            acc_buf[(i < 0) ? 0 : i] = tsc_block(kind, port, val, &last);
        } else {
            ovh_last = pit_block(KIND_NONE, port, val, &last, PIT_LOOPS) >> pit_shift;
            acc_buf[(i < 0) ? 0 : i] = pit_block(kind, port, val, &last, PIT_LOOPS) >> pit_shift;
        }
        target_post(t, saved);
        sti();
        if (i >= 0)
            ovh_buf[i] = ovh_last;
    }

    /* Subtract the median overhead from every sample. */
    qsort(ovh_buf, samples, sizeof(ovh_buf[0]), comp_ui32);
    ovh_med = ovh_buf[samples >> 1];
    for (i = 0; i < samples; i++) {
        if (acc_buf[i] > ovh_med)
            acc_buf[i] -= ovh_med;
        else
            acc_buf[i] = 0;
    }
    qsort(acc_buf, samples, sizeof(acc_buf[0]), comp_ui32);

    switch (kind) {
        case KIND_IN8:
        case KIND_OUT8:
            last &= 0xff;
            break;

        case KIND_IN16:
        case KIND_OUT16:
            last &= 0xffff;
            break;
    }
    *value = last;
    return 0;
}

/* Push everything written so far out to the disk: the report (standard output,
   if redirected to a file), DOS buffers and SMARTDRV's write-behind cache. This
   way, earlier reports survive if the new recovery time or an access done with
   -a crashes the machine. */
static void
flush_disks(void)
{
    union REGS r;

    if (((_osmajor << 8) | _osminor) >= 0x031e) /* commit file needs DOS 3.30 */
        _dos_commit(1);                          /* fails harmlessly on devices */
    memset(&r, 0, sizeof(r));
    r.h.ah = 0x0d; /* disk reset: flush DOS buffers */
    intdos(&r, &r);
    r.w.ax = 0x4a10; /* SMARTDRV 4.00+ installation check */
    r.w.bx = 0x0000;
    r.w.cx = 0xebab;
    int86(0x2f, &r, &r);
    if (r.w.ax == 0xbabe) {
        r.w.ax = 0x4a10; /* commit cache */
        r.w.bx = 0x0001;
        int86(0x2f, &r, &r);
    }
}

static void
print_row(const target_t *t, uint8_t kind)
{
    uint16_t    port = target_port(t);
    uint32_t    value, med, min;
    double      unit_ns, per;
    char        buf[16];
    const char *note = NULL;

    printf("%04X %-5s ", port, kind_names[kind]);

    /* Determine whether this access can be done. */
    if ((kind == KIND_IN32 || kind == KIND_OUT32) && (cpu_class < 3)) {
        printf("n/a: 32-bit I/O needs a 386 or newer\n");
        return;
    }
    if (!(t->safe & ACC(kind))) {
        if (t->flags & F_AT_ONLY)
            note = "side effects on PCjr";
        else
            note = t->why;
        if (!opt_all) {
            printf("skipped (-a): %s\n", note);
            return;
        }
    } else if ((t->flags & F_AT_ONLY) && (cpu_class < 2)) {
        note = "side effects on PCjr";
        if (!opt_all) {
            printf("skipped (-a): %s\n", note);
            return;
        }
    }

    /* An access with side effects may hang the machine. Put the report on the
       disk with this row unfinished, and again once the row is complete, so
       that an unfinished last row identifies the access responsible. */
    if (note)
        flush_disks();

    measure(t, kind, &value);
    med = acc_buf[samples >> 1];
    min = acc_buf[0];

    switch (kind) {
        case KIND_IN8:
        case KIND_OUT8:
            sprintf(buf, "%02X", (unsigned int) value);
            break;

        case KIND_IN16:
        case KIND_OUT16:
            sprintf(buf, "%04X", (unsigned int) value);
            break;

        default:
            sprintf(buf, "%08lX", (unsigned long) value);
            break;
    }
    printf("%8s ", buf);

    if (has_tsc) {
        unit_ns = 1000.0 / tsc_mhz;
        per     = TSC_BLOCK;
        printf("%7.1f %7.1f ", med / per, min / per);
    } else {
        unit_ns = 1000000000.0 / PIT_HZ;
        per     = PIT_BLOCK * PIT_LOOPS;
        printf("      -       - ");
    }
    printf("%8.1f %8.1f  %s", med * unit_ns / per, min * unit_ns / per, t->name);
    if (note)
        printf(" *");
    putchar('\n');
    if (note)
        flush_disks();
}

static int
filter_match(uint16_t port)
{
    int i;
    if (!filter_count)
        return 1;
    for (i = 0; i < filter_count; i++) {
        if (filters[i] == port)
            return 1;
    }
    return 0;
}

static int
add_target(uint16_t port, uint8_t group, uint8_t safe, uint8_t risky, const char *name, const char *why)
{
    target_t *t;
    if (target_count >= MAX_TARGETS)
        return 0;
    t = &targets[target_count++];
    memset(t, 0, sizeof(target_t));
    t->port  = port;
    t->group = group;
    t->safe  = safe;
    t->risky = risky;
    t->name  = name;
    t->why   = why;
    return 1;
}

/* Detection helpers. These only perform reads which are measured anyway. */
static uint8_t
read_stable(uint16_t port, uint8_t *changed)
{
    int     i;
    uint8_t first, val;

    *changed = 0;
    first    = inb(port);
    for (i = 0; i < 1000; i++) {
        val = inb(port);
        if (val != first)
            *changed = 1;
    }
    return first;
}

static void
print_presence(uint8_t group)
{
    union REGS r;
    uint8_t    val, val2, changed;

    printf("\n%s", (group < G_PCI) ? group_names[group] : "PCI");
    switch (group) {
        case G_PIC:
            cli();
            val  = inb(0x4d0);
            val2 = inb(0x4d1);
            sti();
            printf("\n  ELCR = %02X%02Xh", val2, val);
            if ((val == 0xff) && (val2 == 0xff))
                printf(": not present (pre-PCI?)");
            break;

        case G_SYS:
            val = inb(0x64);
            printf("\n  KBC status = %02Xh", val);
            if (val == 0xff)
                printf(": no AT KBC?");
            break;

        case G_RTC:
            cli();
            outb(0x70, 0x0d);
            val = inb(0x71);
            sti();
            printf("\n  Register 0Dh = %02Xh", val);
            if (val == 0xff)
                printf(": no RTC?");
            else
                printf(" (VRT %s)", (val & 0x80) ? "set" : "clear");
            break;

        case G_MDA:
            val = read_stable(0x3ba, &changed);
            if (changed) {
                printf("\n  3BAh toggling: MDA present");
            } else {
                printf("\n  3BAh = %02Xh: ");
                if (val == 0xff)
                    printf("no MDA");
                else
                    printf("unknown state");
            }
            break;

        case G_VGA:
            memset(&r, 0, sizeof(r));
            r.w.ax = 0x1a00;
            int86(0x10, &r, &r);
            if (r.h.al == 0x1a) {
                printf("\n  INT 10h/1A00h display combination: active %02Xh, alternate %02Xh", r.h.bl, r.h.bh);
                printf("\n  (01h MDA, 02h CGA, 04h/05h EGA color/mono, 07h/08h VGA mono/color)");
            } else {
                printf("\n  INT 10h/1A00h not supported: no VGA BIOS");
            }
            break;

        case G_SB:
            if (sb_from_env)
                printf("\n  BLASTER = %s", getenv("BLASTER"));
            else
                printf("\n  BLASTER not set, assuming base %03Xh", sb_base);
            val  = inb(sb_base + 0x0c);
            val2 = inb(sb_base + 0x04);
            printf("\n  %03Xh = %02Xh, %03Xh = %02Xh: ", sb_base + 0x0c, val, sb_base + 0x04, val2);
            if ((val == 0xff) && (val2 == 0xff))
                printf("no SB?");
            else
                printf("something responds");
            break;

        case G_OPL:
            val = inb(0x388);
            printf("\n  388h = %02Xh", val);
            if (val == 0xff)
                printf(": no OPL?");
            break;

        case G_MPU:
            printf("\n  Base %03Xh (%s)", mpu_base, mpu_from_env ? "from BLASTER P" : "default");
            val = inb(mpu_base + 1);
            printf("\n  %03Xh = %02Xh: ", mpu_base + 1, val);
            if (val == 0xff)
                printf("no MPU?");
            else
                printf("something responds");
            break;

        case G_GAME:
            val = inb(0x201);
            printf("\n  201h = %02Xh: ", val);
            if (val == 0xff)
                printf("no game port or joystick");
            else
                printf("game port present");
            break;

        default:
            break;
    }
    putchar('\n');
}

static void
print_pci_presence(const pci_dev_t *d)
{
    uint16_t legsup;

    printf("\nPCI %02X:%02X.%d [%04X:%04X] class %02X%02X%02X, I/O decoding %s",
           d->bus, d->dev, d->func, d->ven_id, d->dev_id,
           d->class_id[2], d->class_id[1], d->class_id[0], (d->cmd & 0x0001) ? "on" : "OFF");
    if ((d->ven_id == 0x8086) && ((d->dev_id == 0x7020) || (d->dev_id == 0x7112))) {
        legsup = pci_readw(d->bus, d->dev, d->func, 0xc0);
        printf("\n  USB LEGSUP = %04Xh: port 60h/64h SMI traps %s", legsup, (legsup & 0x000f) ? "ON" : "off");
        if (legsup & 0x000f)
            printf("\n  (60h/64h timings include SMM)");
    }
    putchar('\n');
}

/* PCI BAR policy: only touch the first port of BARs whose devices are known
   to have harmless reads there; everything else needs -a. */
static int
pci_bar_safe(const pci_dev_t *d, int bar)
{
    switch (d->class_id[2]) {
        case 0x01: /* mass storage */
            return (d->class_id[1] == 0x01) && (bar == 4); /* IDE bus master registers only */

        case 0x03: /* display */
            return 1;

        case 0x04: /* multimedia */
            return (d->class_id[1] == 0x01) || (d->class_id[1] == 0x03); /* audio */

        case 0x07: /* communication */
            return d->class_id[1] == 0x01; /* parallel */

        case 0x0c: /* serial bus */
            return (d->class_id[1] == 0x03) || (d->class_id[1] == 0x05); /* USB, SMBus */

        default:
            return 0;
    }
}

static void
pci_callback(uint8_t bus, uint8_t dev, uint8_t func, uint16_t ven_id, uint16_t dev_id)
{
    pci_dev_t *d;
    if (pci_dev_count >= MAX_PCI_DEVS)
        return;
    d         = &pci_devs[pci_dev_count++];
    d->bus    = bus;
    d->dev    = dev;
    d->func   = func;
    d->ven_id = ven_id;
    d->dev_id = dev_id;
    d->cmd    = pci_readw(bus, dev, func, 0x04);
    d->hdr    = pci_readb(bus, dev, func, 0x0e) & 0x7f;
    d->class_id[0] = pci_readb(bus, dev, func, 0x09);
    d->class_id[1] = pci_readb(bus, dev, func, 0x0a);
    d->class_id[2] = pci_readb(bus, dev, func, 0x0b);
}

static void
pci_add_targets(void)
{
    static const char *bar_names[] = { "BAR0 first port", "BAR1 first port", "BAR2 first port",
                                       "BAR3 first port", "BAR4 first port", "BAR5 first port" };
    int        i, bar, bars;
    uint32_t   val;
    pci_dev_t *d;

    for (i = 0; i < pci_dev_count; i++) {
        d = &pci_devs[i];
        switch (d->hdr) {
            case 0x00:
                bars = 6;
                break;

            case 0x01:
                bars = 2;
                break;

            default:
                bars = 0;
                break;
        }
        for (bar = 0; bar < bars; bar++) {
            val = pci_readl(d->bus, d->dev, d->func, 0x10 + (bar << 2));
            if (!(val & 0x00000001) || (val == 0xffffffff) || !(val & 0x0000fffc))
                continue;
            if (!(d->cmd & 0x0001))
                add_target(val & 0xfffc, G_PCI + i, 0, IN_ALL, bar_names[bar], "I/O decoding disabled, may reach another device");
            else if (pci_bar_safe(d, bar))
                add_target(val & 0xfffc, G_PCI + i, IN_ALL, 0, bar_names[bar], NULL);
            else
                add_target(val & 0xfffc, G_PCI + i, 0, IN_ALL, bar_names[bar], "unknown device, reads may have side effects");
        }

        /* PIIX4 ACPI: the PM I/O space is not a standard BAR. */
        if ((d->ven_id == 0x8086) && (d->dev_id == 0x7113) && (pci_readb(d->bus, d->dev, d->func, 0x80) & 0x01)) {
            piix_pmbase = pci_readw(d->bus, d->dev, d->func, 0x40) & 0xffc0;
            if (piix_pmbase)
                add_target(piix_pmbase + 8, G_PCI + i, IN_ALL, 0, "PIIX4 PM timer", NULL);
        }
    }
}

/* Find the PIIX family ISA bridge holding IORT. Bit layout from the 82371FB/SB
   (PIIX/PIIX3) and 82371AB/EB (PIIX4/PIIX4E) datasheets. */
static void
iort_find(void)
{
    int        i;
    pci_dev_t *d;

    for (i = 0; i < pci_dev_count; i++) {
        d = &pci_devs[i];
        if ((d->ven_id != 0x8086) || (d->func != 0))
            continue;
        switch (d->dev_id) {
            case 0x122e:
                iort_chip = "PIIX";
                break;

            case 0x7000:
                iort_chip = "PIIX3";
                break;

            case 0x7110:
                iort_chip = "PIIX4";
                break;
        }
        if (iort_chip) {
            iort_dev = d;
            return;
        }
    }
}

static const uint8_t *
iort_rec16(void)
{
    return (iort_dev->dev_id == 0x7110) ? rec16_piix4 : rec16_piix;
}

static void
print_iort_decode(uint8_t iort)
{
    const uint8_t *rec16 = iort_rec16();

    if (iort & 0x40)
        printf("  8-bit:  enabled, 3.5 + %d = %d.5 SYSCLKs\n", rec8[(iort >> 3) & 7], 3 + rec8[(iort >> 3) & 7]);
    else
        printf("  8-bit:  disabled, 3.5 SYSCLKs (programmed +%d ignored)\n", rec8[(iort >> 3) & 7]);
    if (iort & 0x04)
        printf("  16-bit: enabled, 3.5 + %d = %d.5 SYSCLKs\n", rec16[iort & 3], 3 + rec16[iort & 3]);
    else
        printf("  16-bit: disabled, 3.5 SYSCLKs (programmed +%d ignored)\n", rec16[iort & 3]);
    printf("  DMA reserved page aliasing (DMAAC=%d): ", !!(iort & 0x80));
    if (!(iort & 0x80))
        printf("90h-9Fh aliased to 80h-8Fh, only writes forwarded to ISA\n");
    else if (iort_dev->dev_id == 0x122e)
        printf("off for 80h, 84h-86h, 88h, 8Ch-8Eh, reads and writes forwarded to ISA\n");
    else
        printf("off, 90h-9Fh reads and writes forwarded to ISA\n");
}

/* Apply -8/-16 to an IORT value, leaving all other bits alone. Disabling a
   recovery time only clears its enable bit, keeping the programmed count. */
static uint8_t
iort_encode(uint8_t iort)
{
    int            i;
    const uint8_t *rec16 = iort_rec16();

    if (opt_rec8 == 0) {
        iort &= ~0x40;
    } else if (opt_rec8 > 0) {
        for (i = 0; rec8[i] != opt_rec8; i++)
            ;
        iort = (iort & ~0x78) | 0x40 | (i << 3);
    }
    if (opt_rec16 == 0) {
        iort &= ~0x04;
    } else if (opt_rec16 > 0) {
        for (i = 0; rec16[i] != opt_rec16; i++)
            ;
        iort = (iort & ~0x07) | 0x04 | i;
    }
    return iort;
}

static void
iort_write(uint8_t iort)
{
    pci_writeb(iort_dev->bus, iort_dev->dev, iort_dev->func, 0x4c, iort);
}

static uint8_t
iort_read(void)
{
    return pci_readb(iort_dev->bus, iort_dev->dev, iort_dev->func, 0x4c);
}

static void
iort_exit(void)
{
    if (iort_changed) {
        if (opt_keep) {
            printf("\nISA I/O recovery: IORT left at %02Xh (-k), originally %02Xh\n", iort_read(), iort_orig);
        } else {
            iort_write(iort_orig);
            iort_changed = 0;
            printf("\nISA I/O recovery: IORT restored to %02Xh\n", iort_read());
        }
    }
    flush_disks();
}

static void
sigint_handler(int sig)
{
    printf("\nInterrupted\n");
    exit(3); /* restores IORT through iort_exit */
}

static void
bios_puts(const char *s)
{
    union REGS r;

    while (*s) {
        r.h.ah = 0x0e;
        r.h.al = *s++;
        r.w.bx = 0x0007;
        int86(0x10, &r, &r);
    }
}

/* DOS critical error handler, so that IORT is restored if the program is aborted.
   Only BIOS calls are made, as standard output may be the report file. */
static int __far
harderr_handler(unsigned deverr, unsigned errcode, unsigned __far *devhdr)
{
    union REGS r;

    for (;;) {
        bios_puts("\r\nCritical error: Abort, Retry, Fail? ");
        r.h.ah = 0x00;
        int86(0x16, &r, &r);
        switch (r.h.al | 0x20) {
            case 'a':
                if (iort_changed && !opt_keep) {
                    iort_write(iort_orig);
                    bios_puts("\r\nISA I/O recovery timer restored");
                }
                bios_puts("\r\n");
                return _HARDERR_ABORT;

            case 'r':
                bios_puts("\r\n");
                return _HARDERR_RETRY;

            case 'f':
                bios_puts("\r\n");
                return _HARDERR_FAIL;
        }
    }
}

/* Show IORT, and apply -8/-16 if given. */
static void
iort_setup(void)
{
    uint8_t iort, cur;

    if (!iort_dev) {
        printf("ISA I/O recovery: not found (no PIIX, PIIX3 or PIIX4 ISA bridge)\n");
        return;
    }

    iort_orig = iort_read();
    printf("ISA I/O recovery: %s %02X:%02X.%d IORT (4Ch) = %02Xh", iort_chip,
           iort_dev->bus, iort_dev->dev, iort_dev->func, iort_orig);
    if ((opt_rec8 < 0) && (opt_rec16 < 0)) {
        printf("\n");
        print_iort_decode(iort_orig);
        return;
    }

    /* Make sure everything so far, including earlier reports, is on the disk
       before changing the recovery time. */
    iort = iort_encode(iort_orig);
    printf(" originally, %s on exit\n", opt_keep ? "left changed (-k)" : "restored");
    printf("  Setting %02Xh (", iort);
    if (opt_rec8 == 0)
        printf("8-bit disabled");
    else if (opt_rec8 > 0)
        printf("8-bit +%d", opt_rec8);
    if ((opt_rec8 >= 0) && (opt_rec16 >= 0))
        printf(", ");
    if (opt_rec16 == 0)
        printf("16-bit disabled");
    else if (opt_rec16 > 0)
        printf("16-bit +%d", opt_rec16);
    printf(")\n");
    flush_disks();

    iort_changed = 1;
    _harderr(harderr_handler);
    iort_write(iort);
    cur = iort_read();
    printf("ISA I/O recovery in effect: IORT (4Ch) = %02Xh\n", cur);
    if (cur != iort)
        printf("  WARNING: wrote %02Xh, reads back as %02Xh\n", iort, cur);
    print_iort_decode(cur);
}

static void
parse_blaster(void)
{
    char    *env = getenv("BLASTER"), *p;
    uint16_t val;

    if (!env)
        return;
    sb_from_env = 1;
    for (p = env; *p; p++) {
        if ((p != env) && (p[-1] != ' '))
            continue;
        if ((*p == 'A') || (*p == 'a') || (*p == 'P') || (*p == 'p')) {
            val = (uint16_t) strtoul(p + 1, NULL, 16);
            if (!val)
                continue;
            if ((*p == 'A') || (*p == 'a')) {
                sb_base = val;
            } else {
                mpu_base     = val;
                mpu_from_env = 1;
            }
        }
    }
}

static void
calibrate(void)
{
    int      i, j, odd = 0;
    uint16_t prev, cur;
    uint32_t elapsed, t0, t1;
    double   runs[CAL_RUNS], tmp;

    /* Channel 0 counts down by 2 per clock in mode 3 (the BIOS default), so all
       latched counts are even. Any odd count means mode 2 or similar. */
    cli();
    for (i = 0; i < 256; i++) {
        if (pit_read() & 1)
            odd = 1;
    }
    sti();
    pit_shift = odd ? 0 : 1;

    if (!has_tsc)
        return;

    /* Count TSC ticks over CAL_TICKS PIT clocks, several times. */
    for (i = 0; i < CAL_RUNS; i++) {
        cli();
        prev    = pit_read_tsc(&t0);
        elapsed = 0;
        while (elapsed < CAL_TICKS) {
            cur = pit_read_tsc(&t1);
            elapsed += (uint16_t) (prev - cur) >> pit_shift;
            prev = cur;
        }
        sti();
        runs[i] = (double) (t1 - t0) * PIT_HZ / (double) elapsed / 1000000.0;
    }

    /* Use the median run. */
    for (i = 0; i < CAL_RUNS; i++) {
        for (j = i + 1; j < CAL_RUNS; j++) {
            if (runs[j] < runs[i]) {
                tmp     = runs[i];
                runs[i] = runs[j];
                runs[j] = tmp;
            }
        }
    }
    tsc_mhz = runs[CAL_RUNS >> 1];
    printf("TSC: %.3f MHz (PIT-calibrated, median of %d runs of %.1f ms, range %.3f-%.3f)\n",
           tsc_mhz, CAL_RUNS, CAL_TICKS * 1000.0 / PIT_HZ, runs[0], runs[CAL_RUNS - 1]);
}

static void
print_cpu(uint16_t cpu)
{
    uint32_t regs[4], vendor[4];

    printf("CPU: ");
    if (cpu & 0x100) {
        cpuid_regs(0, regs);
        vendor[0] = regs[1];
        vendor[1] = regs[3];
        vendor[2] = regs[2];
        vendor[3] = 0;
        printf("CPUID \"%s\"", (char *) vendor);
        if (regs[0]) {
            cpuid_regs(1, regs);
            printf(" family %lX model %lX stepping %lX",
                   (unsigned long) ((regs[0] >> 8) & 0x0f),
                   (unsigned long) ((regs[0] >> 4) & 0x0f),
                   (unsigned long) (regs[0] & 0x0f));
        }
        printf(", %s\n", has_tsc ? "TSC" : "no TSC");
        return;
    }
    switch (cpu_class) {
        case 0:
            printf("8086/8088/80186 class");
            break;

        case 2:
            printf("286 class");
            break;

        case 3:
            printf("386 class");
            break;

        case 4:
            printf("486 class");
            break;

        default:
            printf("family %d", cpu_class);
            break;
    }
    printf(" without CPUID, no TSC\n");
}

int
main(int argc, char **argv)
{
    int      i, j, last_group;
    uint8_t  kind;
    uint16_t cpu, port;
    char    *ch;

    /* Disable stdout buffering. */
    term_unbuffer_stdout();

    /* Restore IORT and flush the report on exit, including Ctrl-C/Ctrl-Break. */
    atexit(iort_exit);
    signal(SIGINT, sigint_handler);

    /* Parse parameters. */
    for (i = 1; i < argc; i++) {
        if ((argv[i][0] == '-') || (argv[i][0] == '/')) {
            switch (argv[i][1] | 0x20) {
                case 'a':
                    opt_all = 1;
                    break;

                case '8':
                    if (!argv[i][2] && ((i + 1) < argc) && (argv[i + 1][0] >= '0') && (argv[i + 1][0] <= '8') && !argv[i + 1][1]) {
                        opt_rec8 = argv[++i][0] - '0';
                        break;
                    }
                    goto usage;

                case '1':
                    if ((argv[i][2] == '6') && !argv[i][3] && ((i + 1) < argc) && (argv[i + 1][0] >= '0') && (argv[i + 1][0] <= '4') && !argv[i + 1][1]) {
                        opt_rec16 = argv[++i][0] - '0';
                        break;
                    }
                    goto usage;

                case 'k':
                    opt_keep = 1;
                    break;

                case 's':
                    if (((i + 1) < argc) && (atoi(argv[i + 1]) > 0)) {
                        samples = atoi(argv[++i]);
                        if (samples > MAX_SAMPLES)
                            samples = MAX_SAMPLES;
                        break;
                    }
                    goto usage;

                default:
                    goto usage;
            }
        } else if ((filter_count < MAX_FILTERS) && parse_hex_u16(argv[i], &port)) {
            filters[filter_count++] = port;
        } else {
            goto usage;
        }
    }

    if (0) {
usage:
        ch = strrchr(argv[0], '\\');
        if (!(ch++)) {
            ch = strrchr(argv[0], '/');
            if (!(ch++))
                ch = argv[0];
        }
        printf("%s [-a] [-s samples] [-8 n] [-16 n] [-k] [port...]\n", ch);
        printf("\n");
        printf("Measures the time taken by 8, 16 and 32-bit reads (and harmless writes) of\n");
        printf("legacy device ports, sound, video and game ports, and the first port of\n");
        printf("each PCI I/O BAR. Save the results with: %s > ISATIME.TXT\n", ch);
        printf("\n");
        printf("-a  Also perform accesses which may have side effects, such as consuming\n");
        printf("    input data, acknowledging interrupts or touching neighboring ports.\n");
        printf("-s  Number of samples per measurement (default 64 with TSC, 32 without).\n");
        printf("-8  Set the PIIX/PIIX3/PIIX4 8-bit ISA I/O recovery time for this run: 1-8\n");
        printf("    SYSCLKs added to the 3.5 minimum, or 0 to disable the added time.\n");
        printf("-16 Same for 16-bit ISA I/O: 1-4 SYSCLKs added, or 0 to disable.\n");
        printf("-k  Leave the -8/-16 setting in place on exit instead of restoring it.\n");
        printf("port  Only measure the given hexadecimal ports. Ports not in the built-in\n");
        printf("      list are measured as reads with -a only.");
        term_final_linebreak();
        return 1;
    }

    /* Identify CPU. */
    cpu       = cpu_detect();
    cpu_class = cpu & 0xff;
    has_tsc   = !!(cpu & 0x200);
    is_v86    = !!(cpu & 0x400);
    if (!samples)
        samples = has_tsc ? 64 : 32;

    printf("ISATIME - I/O port access timing\n");
    print_cpu(cpu);
    if (is_v86) {
        printf("WARNING: The CPU is in virtual 8086 mode (EMM386, QEMM, Windows...). Port\n");
        printf("         accesses may be trapped and interrupts may not really be disabled.\n");
        printf("         Boot without a memory manager for meaningful results.\n");
    }

    /* Calibrate timer. */
    calibrate();
    printf("PIT channel 0: counting %s per clock\n", pit_shift ? "2 (mode 3)" : "1 (mode 2?)");
    if (has_tsc)
        printf("Method: CPUID+RDTSC around %d unrolled accesses, minus the same without accesses\n", TSC_BLOCK);
    else
        printf("Method: no TSC, PIT channel 0 around %d accesses (%d unrolled x %d loops), minus\n        the empty loop; resolution %.1f ns per access, cycles not available\n",
               PIT_BLOCK * PIT_LOOPS, PIT_BLOCK, PIT_LOOPS, 1000000000.0 / PIT_HZ / (PIT_BLOCK * PIT_LOOPS));
    printf("Samples: %d per access, interrupts disabled during each; median and minimum shown\n", samples);
    if (opt_all)
        printf("WARNING: -a given, performing accesses which may have side effects\n");

    /* Gather targets. */
    parse_blaster();
    for (i = 0; i < (sizeof(static_targets) / sizeof(static_targets[0])); i++) {
        if (target_count < MAX_TARGETS)
            targets[target_count++] = static_targets[i];
    }
    if (cpu_class >= 3) { /* clib PCI access uses 32-bit I/O */
        if (pci_init()) {
            printf("PCI: configuration mechanism #%d\n", pci_mechanism);
            pci_scan_bus(0, pci_callback);
            pci_add_targets();
            iort_find();
        }
    } else {
        printf("PCI: not probed (needs a 386 or newer)\n");
    }
    if (cpu_class >= 3)
        iort_setup();
    if (((opt_rec8 >= 0) || (opt_rec16 >= 0)) && !iort_dev) {
        printf("ERROR: -8/-16 need a PIIX, PIIX3 or PIIX4 ISA bridge, nothing changed\n");
        return 2;
    }

    /* Add user-specified ports not in the list. */
    for (i = 0; i < filter_count; i++) {
        for (j = 0; j < target_count; j++) {
            if (target_port(&targets[j]) == filters[i])
                break;
        }
        if (j == target_count)
            add_target(filters[i], G_USER, 0, IN_ALL, "User port", "unknown port");
    }

    /* Measure. */
    printf("\nPort Acc      Value cyc.med cyc.min   ns.med   ns.min  Register\n");
    last_group = -1;
    for (i = 0; i < target_count; i++) {
        if (!filter_match(target_port(&targets[i])))
            continue;
        if (targets[i].group != last_group) {
            last_group = targets[i].group;
            if (last_group >= G_PCI)
                print_pci_presence(&pci_devs[last_group - G_PCI]);
            else
                print_presence(last_group);
        }
        for (kind = KIND_IN8; kind <= KIND_OUT32; kind++) {
            if ((targets[i].safe | targets[i].risky) & ACC(kind))
                print_row(&targets[i], kind);
        }
    }

    if (opt_all)
        printf("\n* = access with possible side effects, performed because of -a\n");

    return 0;
}
