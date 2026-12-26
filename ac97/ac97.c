/*
 * 86Box	A hypervisor and IBM PC system emulator that specializes in
 *		running old operating systems and software designed for IBM
 *		PC systems and compatibles from 1981 through fairly recent
 *		system designs based on the PCI bus.
 *
 *		This file is part of the 86Box Probing Tools distribution.
 *
 *		AC'97 audio probing tool.
 *
 *
 *
 * Authors:	RichardG, <richardg867@gmail.com>
 *
 *		Copyright 2021 RichardG.
 *
 * ┌──────────────────────────────────────────────────────────────┐
 * │ This file is UTF-8 encoded. If this text is surrounded by    │
 * │ garbage, please tell your editor to open this file as UTF-8. │
 * └──────────────────────────────────────────────────────────────┘
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#ifdef __PMODEW__
#    include <i86.h>
#endif
#include "clib_sys.h"
#include "clib_pci.h"
#include "clib_term.h"

uint8_t  first = 1, silent = 0, waking = 0, bus, dev, func;
uint16_t i, io_base, alt_io_base;
uint32_t io_status;

static uint8_t  trident_read_reg, trident_write_reg, trident_ali;
static uint16_t trident_read_busy, trident_write_flags, trident_flags;

#ifdef __PMODEW__
static volatile uint8_t *mmio;
static uint8_t           ymf_slow, crystal_rstn;
static uint32_t          nm256_status_reg, aureal_codec_base;

#    define mmio_readw(reg)       (*((volatile uint16_t *) &mmio[reg]))
#    define mmio_readl(reg)       (*((volatile uint32_t *) &mmio[reg]))
#    define mmio_writeb(reg, val) (mmio[reg] = (val))
#    define mmio_writew(reg, val) (*((volatile uint16_t *) &mmio[reg]) = (val))
#    define mmio_writel(reg, val) (*((volatile uint32_t *) &mmio[reg]) = (val))
#endif

static void
codec_probe(uint16_t (*codec_read)(uint8_t reg),
            void (*codec_write)(uint8_t reg, uint16_t val))
{
    uint8_t  cur_reg = 0;
    uint16_t regs[64], *regp = regs;
    char     buf[16];
    FILE    *f;

    /* Reset codec. */
    if (!silent)
        printf("\nResetting codec...");
    codec_write(0x00, 0xffff);
    if (!silent)
        printf(" done.\n");

    /* Set all optional registers/bits. */
    if (!silent)
        printf("Setting optional bits [Master");
    codec_write(0x02, 0xbf3f);
    if (!silent)
        printf(" AuxOut");
    codec_write(0x04, 0xbf3f);
    if (!silent)
        printf(" MonoOut");
    codec_write(0x06, 0x803f);
    if (!silent)
        printf(" PCBeep");
    codec_write(0x0a, 0x9ffe);
    if (!silent)
        printf(" Phone");
    codec_write(0x0c, 0x801f);
    if (!silent)
        printf(" Video");
    codec_write(0x14, 0x9f1f);
    if (!silent)
        printf(" AuxIn");
    codec_write(0x16, 0x9f1f);
    if (!silent)
        printf(" GP");
    codec_write(0x20, 0xf380);
    if (!silent)
        printf(" 3D");
    codec_write(0x22, 0xffff);
    if (!silent)
        printf(" PD");
    codec_write(0x26, 0xcf00); /* don't power down internal and external clks, this disables the codec */
    if (!silent)
        printf(" EAID");
    codec_write(0x28, codec_read(0x28) | 0x0030);
    if (!silent)
        printf(" EACtl");
    codec_write(0x2a, codec_read(0x2a) | 0xf800);
    if (!silent)
        printf(" C/LFE");
    codec_write(0x36, 0xbfbf);
    if (!silent)
        printf(" Surround");
    codec_write(0x38, 0xbfbf);

    /* Dump registers. */
    if (!silent) {
        printf("] then dumping registers:\n   ");
        for (i = 0x0; i <= 0xf; i += 2) {
            if (i == 0x8)
                putchar(' ');
            printf("    %X", i);
        }
        putchar('\n');
    }

    do {
        /* Print row header. */
        if (!silent)
            printf("%02X:", cur_reg);

        /* Iterate through register words on this range. */
        do {
            /* Add spacing at the halfway point. */
            if (!silent && ((cur_reg & 0x0f) == 0x08))
                putchar(' ');

            /* Read and print the word value. */
            *regp = codec_read(cur_reg);
            if (!silent)
                printf(" %04X", *regp);
            regp++;

            cur_reg += 2;
        } while (cur_reg & 0x0f);

        /* Move on to the next line. */
        if (!silent)
            putchar('\n');
    } while (cur_reg < 0x80);

    /* Generate and print dump file name. */
    sprintf(buf, "COD%02X%02X%d.BIN", bus, dev, func);
    printf("Saving codec %c%c%c%02X register dump to %s\n",
        (uint8_t) (regs[0x7d >> 1] >> 8), (uint8_t) regs[0x7d >> 1], (uint8_t) (regs[0x7e >> 1] >> 8), (uint8_t) regs[0x7e >> 1],
        buf);

    /* Write dump file. */
    f = fopen(buf, "wb");
    if (!f) {
        printf("File creation failed\n");
        return;
    }
    if (fwrite(regs, 1, sizeof(regs), f) < sizeof(regs)) {
        fclose(f);
        printf("File write failed\n");
        return;
    }
    fclose(f);
}

static uint16_t
get_io_bar(uint8_t reg, const char *name)
{
    uint16_t cmd, orig, size, ret;

    /* Determine BAR size, with I/O decoding disabled in the meantime. */
    cmd = pci_readw(bus, dev, func, 0x04);
    pci_writew(bus, dev, func, 0x04, cmd & ~0x0001);
    orig = pci_readw(bus, dev, func, reg);
    pci_writew(bus, dev, func, reg, 0xffff);
    size = ~(pci_readw(bus, dev, func, reg) & 0xfffc) + 1;
    pci_writew(bus, dev, func, reg, orig);
    pci_writew(bus, dev, func, 0x04, cmd);
    if (!size || (size & (size - 1)))
        size = 256;

    /* Get BAR, and enable I/O decoding if that wasn't already done. */
    ret = pci_get_io_bar(bus, dev, func, reg, size, name);
    if (ret && !(cmd & 0x0001))
        pci_writew(bus, dev, func, 0x04, cmd | 0x0001);

    return ret;
}

static int
io_wait(uint8_t width, uint16_t port, uint32_t mask, uint32_t val)
{
    /* Wait for the masked bits to match the specified value. */
    for (i = 1; i; i++) {
        io_status = (width == 1) ? inb(port) : ((width == 2) ? inw(port) : inl(port));
        if ((io_status & mask) == val)
            return 1;
    }

    /* Timeouts are expected while the codec is waking up. */
    if (!waking)
        printf("[!]");
    return 0;
}

static int
codec_wake(uint16_t (*codec_read)(uint8_t reg))
{
    int      tries;
    uint16_t id;

    /* Wait for the codec to respond with a valid vendor ID. */
    printf("Waking codec up... ");
    waking = 1;
    for (tries = 0; tries < 20; tries++) {
        id = codec_read(0x7c);
        if (id && (id != 0xffff))
            break;
        delay(50);
    }
    waking = 0;
    if (tries >= 20) {
        printf("timed out!\n");
        return 0;
    }
    printf("done.\n");
    return 1;
}

static void
print_controller(const char *name, uint16_t dev_id)
{
    printf("Found %s %04X revision %02X at bus %02X device %02X function %d\n", name, dev_id, pci_readb(bus, dev, func, 0x08), bus, dev, func);
    printf("Subsystem ID [%04X:%04X]\n", pci_readw(bus, dev, func, 0x2c), pci_readw(bus, dev, func, 0x2e));
}

static void
audiopci_codec_wait(multi_t *regval)
{
    /* Wait for WIP to be cleared. */
    for (i = 1; i; i++) {
        regval->u32 = inl(io_base | 0x14);
        if (!(regval->u16[1] & 0x4000))
            break;
    }
    if (!i)
        printf("[!]");
}

static uint16_t
audiopci_codec_read(uint8_t reg)
{
    multi_t regval;

    /* Wait for WIP to be cleared. */
    audiopci_codec_wait(&regval);

    /* Set address and read flag. */
    regval.u8[2] = reg | 0x80;

    /* Perform read. */
    outl(io_base | 0x14, regval.u32);

    /* Wait for WIP to be cleared. */
    audiopci_codec_wait(&regval);

    /* Return value read by audiopci_codec_wait. */
    return regval.u16[0];
}

static void
audiopci_codec_write(uint8_t reg, uint16_t val)
{
    multi_t regval;

    /* Wait for WIP to be cleared. */
    audiopci_codec_wait(&regval);

    /* Set address and data. */
    regval.u8[2]  = reg;
    regval.u16[0] = val;

    /* Perform write. */
    outl(io_base | 0x14, regval.u32);

    /* Wait for WIP to be cleared. */
    audiopci_codec_wait(&regval);
}

static void
audiopci_probe(uint16_t dev_id)
{
    uint8_t rev;

    /* Get revision. */
    rev = pci_readb(bus, dev, func, 0x08);

    /* Print controller information. */
    printf("Found AudioPCI %04X revision %02X at bus %02X device %02X function %d\n", dev_id, rev, bus, dev, func);
    printf("Subsystem ID [%04X:%04X]\n", pci_readw(bus, dev, func, 0x2c), pci_readw(bus, dev, func, 0x2e));

    /* Get I/O BAR. */
    io_base = pci_get_io_bar(bus, dev, func, 0x10, 64, "Main");
    if (!io_base)
        return;

    /* Reset codec. */
    if (((dev_id == 0x1371) && ((rev == 0x07) || (rev == 0x08))) || (dev_id == 0x5880)) {
        /* CT5880-specific codec wakeup routine. */
        outl(io_base | 0x04, 0x20000000);
        delay(20); /* drivers agree on 20ms */
    }
    outl(io_base, 0x00004000);
    delay(1); /* drivers agree on 20us */
    outl(io_base, 0x00000000);

    printf("GPIO readout [%02X]\n", inb(io_base | 0x02));

    /* Perform codec probe. */
    codec_probe(audiopci_codec_read, audiopci_codec_write);
}

static void
emu10k1_codec_wait()
{
    /* Wait for AC97ADDRESS_READY to be set. */
    for (i = 1; i; i++) {
        if (inb(io_base | 0x1e) & 0x80)
            break;
    }
    if (!i && !waking)
        printf("[!]");
}

static uint16_t
emu10k1_codec_read(uint8_t reg)
{
    /* Wait for AC97ADDRESS_READY to be set. */
    emu10k1_codec_wait();

    /* Set address. */
    outb(io_base | 0x1e, reg);

    /* Perform read. */
    return inw(io_base | 0x1c);
}

static void
emu10k1_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for AC97ADDRESS_READY to be set. */
    emu10k1_codec_wait();

    /* Set address. */
    outb(io_base | 0x1e, reg);

    /* Perform write. */
    outw(io_base | 0x1c, val);
}

static uint16_t
ca0106_codec_read(uint8_t reg)
{
    /* Same as EMU10K1, but without AC97ADDRESS_READY. */
    outb(io_base | 0x1e, reg);
    return inw(io_base | 0x1c);
}

static void
ca0106_codec_write(uint8_t reg, uint16_t val)
{
    outb(io_base | 0x1e, reg);
    outw(io_base | 0x1c, val);
}

static void
ca0106_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller("CA0106", dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    printf("GPIO readout [%04X]\n", inw(io_base | 0x18));

    /* Only some of these cards have an AC'97 codec. */
    if (!codec_wake(ca0106_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(ca0106_codec_read, ca0106_codec_write);
}

static void
emu10k1_probe(uint16_t dev_id)
{
    uint8_t rev;

    /* Get revision. */
    rev = pci_readb(bus, dev, func, 0x08);

    /* Print controller information. */
    printf("Found EMU10K%s revision %02X at bus %02X device %02X function %d\n", (dev_id == 0x0002) ? "1" : ((dev_id == 0x0006) ? "1X" : ((dev_id == 0x0008) ? "2.5" : "2")), rev, bus, dev, func);
    printf("Subsystem ID [%04X:%04X]\n", pci_readw(bus, dev, func, 0x2c), pci_readw(bus, dev, func, 0x2e));

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    printf("GPIO readout [%X]", inb(io_base | 0x15) & 0x7c);
    if (dev_id != 0x0002) /* EMU10K1X and EMU10K2 GPIO where EMU10K1 had the MPU-401 */
        printf(" [%04X]", inw(io_base | 0x18));
    printf("\n");

    /* Only some EMU10K2.5 cards have an AC'97 codec. */
    if ((dev_id == 0x0008) && !codec_wake(emu10k1_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(emu10k1_codec_read, emu10k1_codec_write);
}

static void
via_codec_wait(multi_t *regval, uint16_t additional)
{
    uint16_t mask = 0x0100;

    /* Wait for Controller Busy to be cleared and additional bits to be set. */
    mask |= additional;
    for (i = 1; i; i++) {
        regval->u32 = inl(io_base | 0x80);
        if ((regval->u16[1] & mask) == additional)
            break;
    }
    if (!i)
        printf("[!]");
}

static uint16_t
via_codec_read(uint8_t reg)
{
    multi_t regval;

    /* Wait for Controller Busy to be cleared. */
    via_codec_wait(&regval, 0);

    /* Clear codec ID and Primary Valid. */
    regval.u8[3] = 0x02;

    /* Set address and read flag. */
    regval.u8[2] = reg | 0x80;

    /* Perform read. */
    outl(io_base | 0x80, regval.u32);

    /* Wait for Controller Busy to be cleared and Primary Valid to be set. */
    via_codec_wait(&regval, 0x0200);

    /* Return value read by via_codec_wait. */
    return regval.u16[0];
}

static void
via_codec_write(uint8_t reg, uint16_t val)
{
    multi_t regval;

    /* Wait for Controller Busy to be cleared. */
    via_codec_wait(&regval, 0);

    /* Clear codec ID and Primary Valid. */
    regval.u8[3] = 0x02;

    /* Set address and data. */
    regval.u8[2]  = reg;
    regval.u16[0] = val;

    /* Perform write. */
    outl(io_base | 0x80, regval.u32);

    /* Wait for Controller Busy to be cleared. */
    via_codec_wait(&regval, 0);
}

static void
via_probe(uint16_t dev_id)
{
    uint8_t rev, base_rev;

    /* Print controller information. */
    rev      = pci_readb(bus, dev, func, 0x08);
    base_rev = pci_readb(bus, dev, 0, 0x08);
    printf("Found VIA %04X revision %02X (base %02X) at bus %02X device %02X function %d\n", dev_id, rev, base_rev, bus, dev, func);

    /* Get SGD I/O BAR. */
    io_base = pci_get_io_bar(bus, dev, func, 0x10, 256, "SGD");
    if (!io_base)
        return;

    /* Set up AC-Link interface. */
    printf("Waking codec up... ");
    pci_writeb(bus, dev, func, 0x41, (dev_id == 0x3058) ? 0xc4 : 0xc0);
    for (i = 1; i; i++) {
        if (pci_readb(bus, dev, func, 0x40) & 0x01)
            break;
    }
    if (!i) {
        printf("timed out!\n");
        return;
    }
    printf("done.\n");

    /* Test Codec Shadow I/O BAR on 686. */
    if (dev_id == 0x3058) {
        alt_io_base = pci_get_io_bar(bus, dev, func, 0x1c, 256, "Codec Shadow");

        /* Perform tests if the BAR is set. */
        if (alt_io_base) {
            /* Reset codec. */
            via_codec_write(0x00, 0xffff);

            /* Test shadow behavior. */
            printf("Testing Codec Shadow:");

            i = via_codec_read(0x02);
            printf(" Read[%04X %04X]", i, inw(alt_io_base | 0x02));

            via_codec_write(0x02, 0xffff);
            printf("  Write[%04X %04X]", 0xffff, inw(alt_io_base | 0x02));

            via_codec_write(0x02, 0xffff);
            i = via_codec_read(0x02);
            printf("  WriteRead[%04X %04X]", i, inw(alt_io_base | 0x02));

            outw(alt_io_base | 0x02, 0x0000);
            i = inw(alt_io_base | 0x02);
            printf("\n                      DirectWrite[%04X %04X]", i, via_codec_read(0x02));
        }

        printf("\n");
    }

    /* Perform codec probe. */
    codec_probe(via_codec_read, via_codec_write);
}

static void
intel_codec_wait()
{
    /* Wait for CAS to be cleared. */
    for (i = 1; i; i++) {
        if (!(inb(alt_io_base | 0x34) & 0x01))
            break;
    }
    if (!i)
        printf("[!]");
}

static uint16_t
intel_codec_read(uint8_t reg)
{
    /* Wait for CAS to be cleared. */
    intel_codec_wait();

    /* Perform read. */
    return inw(io_base | reg);
}

static void
intel_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for CAS to be cleared. */
    intel_codec_wait();

    /* Perform write. */
    outw(io_base | reg, val);
}

static void
intel_probe(const char *name, uint16_t dev_id)
{
    uint8_t rev;
    uint32_t globcnt;

    /* Print controller information. */
    rev = pci_readb(bus, dev, func, 0x08);
    printf("Found %s %04X revision %02X at bus %02X device %02X function %d\n", name, dev_id, rev, bus, dev, func);

    /* Enable the I/O BARs on ICH4 and newer, which use memory BARs by default. */
    if ((dev_id == 0x24c5) || (dev_id == 0x24d5) || (dev_id == 0x25a6) || (dev_id == 0x266e) || (dev_id == 0x2698) || (dev_id == 0x27de))
        pci_writeb(bus, dev, func, 0x41, pci_readb(bus, dev, func, 0x41) | 0x01);

    /* Get Mixer I/O BAR. */
    io_base = get_io_bar(0x10, "Mixer");
    if (!io_base)
        return;

    /* Get Bus Master I/O BAR. */
    alt_io_base = get_io_bar(0x14, "Bus Master");
    if (!alt_io_base)
        return;

    /* Set up AC-Link interface. */
    printf("Waking codec up... ");
    globcnt = inl(alt_io_base | 0x2c) & ~0x00000008;
    outl(alt_io_base | 0x2c, globcnt & ~0x00000002);
    globcnt = inl(alt_io_base | 0x2c);
    for (i = 1; i; i++) /* unknown delay required */
        inb(0xeb);
    outl(alt_io_base | 0x2c, globcnt | 0x00000002);
    for (i = 1; i; i++) {
        if (inl(alt_io_base | 0x30) & 0x00000100)
            break;
    }
    if (!i) {
        printf("timed out!\n");
        return;
    }
    printf("done.\n");

    /* Perform codec probe. */
    codec_probe(intel_codec_read, intel_codec_write);
}

static uint16_t
ali5455_codec_read(uint8_t reg)
{
    /* Wait for the semaphore and for Codec Ready to be set. */
    if (!io_wait(4, io_base | 0x3c, 0x80000000, 0) || !io_wait(1, io_base | 0x38, 0x08, 0x08))
        return 0xffff;

    /* Set address and read flag. */
    outw(io_base | 0x22, reg | 0x0080);

    /* Wait for Read OK to be set. */
    if (!io_wait(1, io_base | 0x38, 0x02, 0x02))
        return 0xffff;

    return inw(io_base | 0x24);
}

static void
ali5455_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for the semaphore and for Codec Ready to be set. */
    if (!io_wait(4, io_base | 0x3c, 0x80000000, 0) || !io_wait(1, io_base | 0x38, 0x08, 0x08))
        return;

    /* Set data and address. */
    outw(io_base | 0x20, val);
    outw(io_base | 0x22, reg);

    /* Wait for Write OK to be set. */
    io_wait(1, io_base | 0x38, 0x01, 0x01);
}

static void
ali5455_probe(uint16_t dev_id)
{
    uint32_t regval;

    /* Print controller information. */
    print_controller("ALi", dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    /* Set up AC-Link interface through a cold or warm reset. */
    regval = inl(io_base);
    outl(io_base, (regval | ((regval & 0x00000002) ? 0x00000001 : 0x00000002)) & ~0x80000000);
    delay(20);
    outl(io_base | 0x34, inl(io_base | 0x34) | 0x00000080); /* primary codec */
    delay(1);
    outl(io_base, 0x80000000); /* controller reset */
    if (!codec_wake(ali5455_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(ali5455_codec_read, ali5455_codec_write);
}

static void
trident_codec_wait()
{
    uint32_t stimer;

    /* ALi requires at least one sample to go by between accesses. */
    if (trident_ali) {
        stimer = inl(io_base | 0xc8);
        for (i = 0; i < 1000; i++) {
            if (inl(io_base | 0xc8) != stimer)
                break;
        }
    }
}

static uint16_t
trident_codec_read(uint8_t reg)
{
    /* Wait for any previous access to finish. */
    if (!io_wait(4, io_base | trident_read_reg, trident_read_busy, 0))
        return 0xffff;
    trident_codec_wait();

    /* Set address and read flag. */
    outl(io_base | trident_read_reg, trident_flags | reg);
    trident_codec_wait();

    /* Wait for the read to finish. */
    if (!io_wait(4, io_base | trident_read_reg, trident_read_busy, 0))
        return 0xffff;

    /* Return value read by io_wait. */
    return io_status >> 16;
}

static void
trident_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for any previous access to finish. */
    if (!io_wait(4, io_base | trident_write_reg, trident_flags & 0x8800, 0))
        return;
    trident_codec_wait();

    /* Set data, address and write flag. */
    outl(io_base | trident_write_reg, ((uint32_t) val << 16) | trident_write_flags | trident_flags | reg);
}

static void
trident_probe(const char *name, uint16_t dev_id)
{
    uint32_t regval;

    /* Print controller information. */
    print_controller(name, dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    /* Set register layout. SiS and ALi are derivatives of the 4DWave-DX. */
    trident_read_reg    = 0x44;
    trident_read_busy   = 0x8000;
    trident_write_reg   = 0x40;
    trident_write_flags = 0;
    trident_flags       = 0x8000;
    trident_ali         = 0;

    /* Reset controller and codec. */
    if (dev_id == 0x5451) { /* ALi M5451 */
        trident_ali = 1;
        if (pci_readb(bus, dev, func, 0x08) == 0x02) {
            trident_read_reg    = 0x40;
            trident_write_flags = 0x0100;
        }

        regval = pci_readl(bus, dev, func, 0x44) | 0x000c0000;
        pci_writel(bus, dev, func, 0x44, regval);
        delay(1);
        pci_writel(bus, dev, func, 0x44, regval & ~0x00040000);
        delay(5);
    } else {
        pci_writeb(bus, dev, func, 0x46, (dev_id == 0x2001) ? 0x01 : 0x04);
        delay(1);
        pci_writeb(bus, dev, func, 0x46, 0x00);
        delay(1);

        if (dev_id == 0x2001) { /* 4DWave-NX */
            trident_read_reg  = 0x48;
            trident_read_busy = 0x0c00;
            trident_write_reg = 0x44;
            trident_flags     = 0x0800;

            outl(io_base | 0x40, 0x00000001);
            delay(1);
            outl(io_base | 0x40, 0x00000000);
            delay(1);
            outl(io_base | 0x40, 0x00000002);
        } else if (dev_id == 0x7018) { /* SiS */
            trident_flags = 0xc000;

            outb(io_base | 0x4c, 0x00);
            outl(io_base | 0x48, 0x000f4002);
            delay(1);
            outl(io_base | 0x48, 0x000f4000);
            delay(2);
        } else { /* 4DWave-DX */
            outl(io_base | 0x48, 0x00000001);
            delay(1);
            outl(io_base | 0x48, 0x00000000);
            outl(io_base | 0x48, 0x0000004a);
        }
    }
    if (!codec_wake(trident_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(trident_codec_read, trident_codec_write);
}

static uint16_t
sis7019_codec_access(uint32_t cmd)
{
    uint16_t ret = 0xffff;

    /* Get the semaphore. */
    if (!io_wait(2, io_base | 0x54, 0x0001, 0))
        return ret;

    /* Wait for Busy to be cleared and Codec Ready to be set. */
    if (io_wait(2, io_base | 0x58, 0x0101, 0x0100)) {
        /* Perform access. */
        outl(io_base | 0x50, cmd);
        for (i = 0; i < 20; i++) /* busy flag takes some time to be set */
            inb(0xeb);

        /* Wait for Busy to be cleared. */
        if (io_wait(2, io_base | 0x58, 0x0001, 0))
            ret = inl(io_base | 0x50) >> 16;
    }

    /* Release the semaphore. */
    outl(io_base | 0x54, 0x00000000);

    return ret;
}

static uint16_t
sis7019_codec_read(uint8_t reg)
{
    return sis7019_codec_access(((uint16_t) reg << 8) | 0x09);
}

static void
sis7019_codec_write(uint8_t reg, uint16_t val)
{
    sis7019_codec_access(((uint32_t) val << 16) | ((uint16_t) reg << 8) | 0x08);
}

static void
sis7019_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller("SiS", dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    /* Reset controller. */
    outl(io_base, 0x00000001);
    delay(1);
    outl(io_base, 0x00000000);

    /* Reset codec. */
    if (io_wait(2, io_base | 0x54, 0x0001, 0)) {
        outl(io_base | 0x50, 0x00000004);
        delay(1);
        io_wait(2, io_base | 0x58, 0x0001, 0);
        outl(io_base | 0x54, 0x00000000);
    }
    if (!codec_wake(sis7019_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(sis7019_codec_read, sis7019_codec_write);
}

static uint16_t
ess_codec_read(uint8_t reg)
{
    /* Wait for Busy to be cleared. */
    if (!io_wait(1, io_base | 0x30, 0x01, 0))
        return 0xffff;

    /* Set address and read flag. */
    outb(io_base | 0x30, reg | 0x80);

    /* Wait for Busy to be cleared. */
    if (!io_wait(1, io_base | 0x30, 0x01, 0))
        return 0xffff;

    return inw(io_base | 0x32);
}

static void
ess_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for Busy to be cleared. */
    if (!io_wait(1, io_base | 0x30, 0x01, 0))
        return;

    /* Set data and address. */
    outw(io_base | 0x32, val);
    outb(io_base | 0x30, reg);
}

static void
ess_probe(uint16_t dev_id)
{
    uint8_t  maestro3 = (dev_id & 0xff80) == 0x1980;
    uint16_t gpio_dir;

    /* Print controller information. */
    print_controller("ESS", dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    /* Route the ring bus on Maestro 1/2, as Maestro 3/Allegro does that by itself. */
    if (!maestro3) {
        outw(io_base | 0x34, 0xc090);
        delay(1);
    }

    /* Direct accesses to the primary codec. */
    if (maestro3)
        outw(io_base | 0x38, inw(io_base | 0x38) & ~0x0003);
    outw(io_base | 0x3a, inw(io_base | 0x3a) & ~0x0003);
    outw(io_base | 0x3c, inw(io_base | 0x3c) & ~0x0003);

    /* Disable AC-Link, then reset codec through GPIO 0. */
    outw(io_base | 0x36, maestro3 ? 0x2000 : 0x0000);
    delay(1);
    gpio_dir = inw(io_base | 0x68);
    if (maestro3 || (pci_readw(bus, dev, func, 0x58) & 0x0001))
        gpio_dir |= 0x0010;
    outw(io_base | 0x64, 0xfffe);
    outw(io_base | 0x60, 0x0000);
    outw(io_base | 0x68, gpio_dir | 0x0001);
    delay(50);
    outw(io_base | 0x60, 0x0001);
    delay(1);

    /* Enable AC-Link. */
    outw(io_base | 0x36, 0x3000);
    outw(io_base | 0x64, 0xffff);
    delay(500); /* these codecs take a long time to wake up */
    if (!codec_wake(ess_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(ess_codec_read, ess_codec_write);
}

static uint16_t
fm801_codec_read(uint8_t reg)
{
    /* Wait for Busy to be cleared. */
    if (!io_wait(2, io_base | 0x2a, 0x0200, 0))
        return 0xffff;

    /* Set address and read flag. */
    outw(io_base | 0x2a, reg | 0x0080);

    /* Wait for Busy to be cleared and Valid to be set. */
    if (!io_wait(2, io_base | 0x2a, 0x0300, 0x0100))
        return 0xffff;

    return inw(io_base | 0x2c);
}

static void
fm801_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for Busy to be cleared. */
    if (!io_wait(2, io_base | 0x2a, 0x0200, 0))
        return;

    /* Set data and address. */
    outw(io_base | 0x2c, val);
    outw(io_base | 0x2a, reg);

    /* Wait for Busy to be cleared. */
    io_wait(2, io_base | 0x2a, 0x0200, 0);
}

static void
fm801_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller("ForteMedia FM801", dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    printf("GPIO readout [%04X]\n", inw(io_base | 0x52));

    /* Reset codec. */
    outw(io_base | 0x22, 0x0060);
    inw(io_base | 0x22);
    delay(1);
    outw(io_base | 0x22, 0x0000);
    delay(1);
    if (!codec_wake(fm801_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(fm801_codec_read, fm801_codec_write);
}

static uint16_t
als300_codec_read(uint8_t reg)
{
    /* Wait for Busy to be cleared. */
    if (!io_wait(1, io_base | 0x06, 0x80, 0))
        return 0xffff;

    /* Set address and read flag. */
    outl(io_base, ((uint32_t) reg << 24) | 0x80000000);

    /* Wait for Data Available to be set. */
    if (!io_wait(1, io_base | 0x06, 0x40, 0x40))
        return 0xffff;

    return inw(io_base | 0x04);
}

static void
als300_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for Busy to be cleared. */
    if (!io_wait(1, io_base | 0x06, 0x80, 0))
        return;

    /* Set address and data. */
    outl(io_base, ((uint32_t) reg << 24) | val);
}

static void
als300_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller("Avance Logic", dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    if (!codec_wake(als300_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(als300_codec_read, als300_codec_write);
}

static uint16_t
cs5535_codec_read(uint8_t reg)
{
    /* Set address, read flag and New Command. */
    outl(io_base | 0x0c, ((uint32_t) reg << 24) | 0x80010000);

    /* Wait for New Command to be cleared, then for this register's status to be received. */
    if (!io_wait(4, io_base | 0x0c, 0x00010000, 0) || !io_wait(4, io_base | 0x08, 0xff020000, ((uint32_t) reg << 24) | 0x00020000))
        return 0xffff;

    /* Return value read by io_wait. */
    return io_status;
}

static void
cs5535_codec_write(uint8_t reg, uint16_t val)
{
    /* Set address, data and New Command. */
    outl(io_base | 0x0c, ((uint32_t) reg << 24) | 0x00010000 | val);

    /* Wait for New Command to be cleared. */
    io_wait(4, io_base | 0x0c, 0x00010000, 0);
}

static void
cs5535_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller((dev_id == 0x002e) ? "Geode CS5535" : "Geode CS5536", dev_id);

    /* Get I/O BAR. */
    io_base = get_io_bar(0x10, "Main");
    if (!io_base)
        return;

    if (!codec_wake(cs5535_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(cs5535_codec_read, cs5535_codec_write);
}

static uint16_t
envy24_codec_read(uint8_t reg)
{
    /* Wait for Read and Write to be cleared, and Codec Ready to be set. */
    if (!io_wait(1, io_base + 1, 0x38, 0x08))
        return 0xffff;

    /* Set address and read flag. */
    outb(io_base, reg);
    outb(io_base + 1, (io_status & ~0x03) | 0x10);

    /* Wait for Read to be cleared. */
    if (!io_wait(1, io_base + 1, 0x10, 0))
        return 0xffff;

    return inw(io_base + 2);
}

static void
envy24_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for Read and Write to be cleared, and Codec Ready to be set. */
    if (!io_wait(1, io_base + 1, 0x38, 0x08))
        return;

    /* Set address, data and write flag. */
    outb(io_base, reg);
    outw(io_base + 2, val);
    outb(io_base + 1, (io_status & ~0x03) | 0x20);

    /* Wait for Write to be cleared. */
    io_wait(1, io_base + 1, 0x20, 0);
}

static void
envy24_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller((dev_id == 0x1712) ? "Envy24" : "Envy24HT", dev_id);

    /* Many of these cards have I2S converters instead of an AC'97 codec. */
    if (dev_id == 0x1712) {
        /* Reset and look for a codec on the consumer interface. */
        io_base = get_io_bar(0x10, "Main");
        if (io_base) {
            io_base |= 0x08;
            outb(io_base + 1, 0x40);
            delay(1);
            outb(io_base + 1, 0x00);
            delay(1);
            if (codec_wake(envy24_codec_read))
                goto probe;
        }

        /* Look for a codec on the professional interface. */
        io_base = get_io_bar(0x1c, "Multi-Track");
        if (!io_base)
            return;
        io_base |= 0x04;
    } else {
        /* Reset codec on the professional interface, which is the only one. */
        io_base = get_io_bar(0x14, "Multi-Track");
        if (!io_base)
            return;
        io_base |= 0x04;
        outb(io_base + 1, inb(io_base + 1) | 0x80);
        delay(5);
        outb(io_base + 1, inb(io_base + 1) & ~0x80);
    }
    if (!codec_wake(envy24_codec_read))
        return;

probe:
    /* Perform codec probe. */
    codec_probe(envy24_codec_read, envy24_codec_write);
}

#ifdef __PMODEW__ /* memory mapped controllers are only supported on DOS */
static int
get_mem_bar(uint8_t reg, uint32_t size, const char *name)
{
    union REGS regs;
    uint16_t   cmd;
    uint32_t   base;

    /* Get BAR. */
    base = pci_get_mem_bar(bus, dev, func, reg, size, name);
    if (!base)
        return 0;

    /* Enable memory decoding if that wasn't already done. */
    cmd = pci_readw(bus, dev, func, 0x04);
    if (!(cmd & 0x0002))
        pci_writew(bus, dev, func, 0x04, cmd | 0x0002);

    /* Map physical memory through DPMI, as paging is enabled if a memory manager is present. */
    memset(&regs, 0, sizeof(regs));
    regs.w.ax = 0x0800;
    regs.w.bx = base >> 16;
    regs.w.cx = base;
    regs.w.si = size >> 16;
    regs.w.di = size;
    int386(0x31, &regs, &regs);
    if (regs.w.cflag) {
        printf("Failed to map %s memory BAR.\n", name);
        return 0;
    }
    mmio = (volatile uint8_t *) (((uint32_t) regs.w.bx << 16) | regs.w.cx);

    return 1;
}

static int
mmio_wait(uint8_t width, uint32_t reg, uint32_t mask, uint32_t val)
{
    /* Same as io_wait, but for memory mapped registers. */
    for (i = 1; i; i++) {
        io_status = (width == 2) ? mmio_readw(reg) : mmio_readl(reg);
        if ((io_status & mask) == val)
            return 1;
    }
    if (!waking)
        printf("[!]");
    return 0;
}

static void
mmio_wait_long(uint32_t reg, uint32_t mask, uint16_t ms)
{
    /* Wait for any of the masked bits to be set. Timeouts are left for codec_wake to deal with. */
    for (; ms; ms--) {
        if (mmio_readl(reg) & mask)
            break;
        delay(1);
    }
}

static uint16_t
atiixp_codec_read(uint8_t reg)
{
    /* Wait for any previous access to finish. */
    if (!mmio_wait(4, 0x0c, 0x00000100, 0))
        return 0xffff;

    /* Set address and read flag. */
    mmio_writel(0x0c, ((uint32_t) reg << 9) | 0x00000104);

    /* Wait for the command to be sent, then for data to be received. */
    if (!mmio_wait(4, 0x0c, 0x00000100, 0) || !mmio_wait(4, 0x10, 0x00000100, 0x00000100))
        return 0xffff;

    /* Return value read by mmio_wait. */
    return io_status >> 16;
}

static void
atiixp_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for any previous access to finish. */
    if (!mmio_wait(4, 0x0c, 0x00000100, 0))
        return;

    /* Set address and data. */
    mmio_writel(0x0c, ((uint32_t) val << 16) | ((uint32_t) reg << 9) | 0x00000100);
}

static void
atiixp_probe(uint16_t dev_id)
{
    int tries;

    /* Print controller information. */
    print_controller("ATI IXP", dev_id);

    /* Get memory BAR. */
    if (!get_mem_bar(0x10, 256, "Main"))
        return;

    /* Power up and reset controller. */
    mmio_writel(0x08, mmio_readl(0x08) & ~0x00000001);
    delay(1);
    mmio_writel(0x08, mmio_readl(0x08) | 0x20000000);
    mmio_readl(0x08);
    delay(1);
    mmio_writel(0x08, mmio_readl(0x08) & ~0x20000000);

    /* Reset codec until AC-Link becomes active. */
    for (tries = 0; tries < 10; tries++) {
        if (mmio_readl(0x08) & 0x10000000)
            break;
        mmio_writel(0x08, (mmio_readl(0x08) & ~0x80000000) | 0x40000000);
        mmio_readl(0x08);
        delay(1);
        mmio_writel(0x08, mmio_readl(0x08) | 0x80000000);
        delay(1);
    }
    mmio_writel(0x08, mmio_readl(0x08) | 0xc0000000);
    if (!codec_wake(atiixp_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(atiixp_codec_read, atiixp_codec_write);
}

static uint16_t
ymf_codec_read(uint8_t reg)
{
    /* Wait for Busy to be cleared. */
    if (!mmio_wait(2, 0x66, 0x8000, 0))
        return 0xffff;

    /* Set address and read flag. */
    mmio_writew(0x62, reg | 0x8000);

    /* Wait for Busy to be cleared. */
    if (!mmio_wait(2, 0x66, 0x8000, 0))
        return 0xffff;

    /* Early YMF744 revisions need some extra time. */
    if (ymf_slow) {
        for (i = 0; i < 600; i++)
            mmio_readw(0x64);
    }

    return mmio_readw(0x64);
}

static void
ymf_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for Busy to be cleared. */
    if (!mmio_wait(2, 0x66, 0x8000, 0))
        return;

    /* Set address and data. */
    mmio_writel(0x60, ((uint32_t) reg << 16) | val);
}

static void
ymf_probe(uint16_t dev_id)
{
    uint8_t ctrl;

    /* Print controller information. */
    print_controller("Yamaha DS-1", dev_id);

    /* Get memory BAR. */
    if (!get_mem_bar(0x10, 32768, "Main"))
        return;
    ymf_slow = (dev_id == 0x0010) && (pci_readb(bus, dev, func, 0x08) < 0x02);

    /* Reset codec, then power everything up. */
    ctrl = pci_readb(bus, dev, func, 0x48) & ~0x03;
    pci_writeb(bus, dev, func, 0x48, ctrl);
    pci_writeb(bus, dev, func, 0x48, ctrl | 0x03);
    delay(1);
    pci_writeb(bus, dev, func, 0x48, ctrl);
    pci_writew(bus, dev, func, 0x4a, 0x0000);
    pci_writew(bus, dev, func, 0x4e, 0x0000);
    if (!codec_wake(ymf_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(ymf_codec_read, ymf_codec_write);
}

static uint16_t
crystal_codec_read(uint8_t reg)
{
    /* Clear any previous status. */
    mmio_readl(0x47c);

    /* Set address. */
    mmio_writel(0x46c, reg);
    mmio_writel(0x470, 0);

    /* Send read command, making sure Dynamic Command Valid is toggled on CS46xx. */
    if (crystal_rstn)
        mmio_writel(0x460, 0x00000017);
    mmio_writel(0x460, 0x0000001e | crystal_rstn);

    /* Wait for Dynamic Command Valid to be cleared and Valid Status to be set. */
    if (!mmio_wait(4, 0x460, 0x00000008, 0) || !mmio_wait(4, 0x464, 0x00000002, 0x00000002))
        return 0xffff;

    return mmio_readl(0x47c);
}

static void
crystal_codec_write(uint8_t reg, uint16_t val)
{
    /* Set address and data. */
    mmio_writel(0x46c, reg);
    mmio_writel(0x470, val);

    /* Send write command, making sure Dynamic Command Valid is toggled on CS46xx. */
    if (crystal_rstn)
        mmio_writel(0x460, 0x00000007);
    mmio_writel(0x460, 0x0000000e | crystal_rstn);

    /* Wait for Dynamic Command Valid to be cleared. */
    mmio_wait(4, 0x460, 0x00000008, 0);
}

static void
cs4281_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller("Crystal CS4281", dev_id);

    /* Get memory BAR. */
    if (!get_mem_bar(0x10, 4096, "Main"))
        return;
    crystal_rstn = 0; /* codec reset is on another register */

    /* Exit full power down, select AC'97 mode and power up the sound system. */
    mmio_writel(0x3e4, mmio_readl(0x3e4) & ~0x00004000);
    mmio_writel(0x3f0, 0x00000001);
    mmio_writel(0x3e0, 0x00004281);
    mmio_writel(0x740, 0x0000007e);

    /* Stop clocks and serial port, then reset codec. */
    mmio_writel(0x400, 0x00000000);
    mmio_writel(0x420, 0x00000000);
    mmio_writel(0x460, 0x00000000);
    delay(1);
    mmio_writel(0x3ec, 0x00000000);
    delay(1);
    mmio_writel(0x3ec, 0x00000001);
    delay(50);

    /* Start serial port and clocks. */
    mmio_writel(0x420, 0x00010003);
    mmio_writel(0x400, 0x00000010);
    delay(50);
    mmio_writel(0x400, 0x00000030);
    mmio_wait_long(0x400, 0x01000000, 1000);

    /* Enable sync, wait for Codec Ready to be set, then start sending frames. */
    mmio_writel(0x460, 0x00000002);
    mmio_wait_long(0x464, 0x00000001, 1000);
    mmio_writel(0x460, 0x00000006);
    if (!codec_wake(crystal_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(crystal_codec_read, crystal_codec_write);
}

static void
cs46xx_probe(uint16_t dev_id)
{
    /* Print controller information. */
    print_controller("Crystal CS46xx", dev_id);

    /* Get memory BAR. */
    if (!get_mem_bar(0x10, 4096, "Main"))
        return;
    crystal_rstn = 1;

    /* Stop clocks and serial port, then set up a host controlled AC-Link. */
    mmio_writel(0x400, 0x00000000);
    mmio_writel(0x420, 0x00000000);
    mmio_writel(0x4d8, 0x0000000b);

    /* Reset primary and secondary codecs, then enable sync. */
    mmio_writel(0x460, 0x00000000);
    mmio_writel(0x4e0, 0x00000000);
    delay(1);
    mmio_writel(0x460, 0x00000001);
    mmio_writel(0x4e0, 0x00000001);
    mmio_writel(0x460, 0x00000003);
    mmio_writel(0x4e0, 0x00000003);
    delay(10);

    /* Configure and start PLL from the codec's clock. */
    mmio_writel(0x420, 0x00000002);
    mmio_writel(0x40c, 0x0000007e);
    mmio_writel(0x408, 0x0000003a);
    mmio_writel(0x404, 0x00000008);
    mmio_writel(0x400, 0x00000010);
    delay(100);
    mmio_writel(0x400, 0x00000030);

    /* Start serial port. */
    mmio_writel(0x44c, 0x00000001);
    mmio_writel(0x428, 0x00000003);
    mmio_writel(0x42c, 0x00000003);
    mmio_writel(0x420, 0x00000003);
    delay(5);

    /* Wait for Codec Ready to be set, then start sending frames. */
    mmio_wait_long(0x464, 0x00000001, 1500);
    mmio_writel(0x460, 0x00000007);
    mmio_writel(0x4e0, 0x00000007);
    if (!codec_wake(crystal_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(crystal_codec_read, crystal_codec_write);
}

static uint16_t
nm256_codec_read(uint8_t reg)
{
    /* Wait for Busy to be cleared. */
    if (!mmio_wait(2, nm256_status_reg, 0x0800, 0))
        return 0xffff;

    /* Perform read. */
    return mmio_readw(0x600 + reg);
}

static void
nm256_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for Busy to be cleared. */
    if (!mmio_wait(2, nm256_status_reg, 0x0800, 0))
        return;

    /* Perform write. */
    mmio_writew(0x600 + reg, val);
    delay(1);
}

static void
nm256_probe(uint16_t dev_id)
{
    multi_t subsys;

    /* Print controller information. */
    print_controller("NeoMagic MagicMedia 256", dev_id);

    /* Get memory BAR. */
    if (!get_mem_bar(0x14, 4096, "Control"))
        return;

    /* The 256AV can have an ISA codec instead of AC'97, and has its status flags on a different register. */
    if (dev_id == 0x8005) {
        if ((mmio_readw(0xa06) & 0x0050) != 0x0040) {
            printf("No AC'97 codec present.\n");
            return;
        }
        nm256_status_reg = 0xa04;
    } else {
        nm256_status_reg = 0xa06;
    }

    /* Reset codec, while skipping steps which are known to lock up some laptops. */
    subsys.u32 = pci_readl(bus, dev, func, 0x2c);
    mmio_writeb(0x6c0, 0x01);
    if ((subsys.u32 != 0x8041104d) && (subsys.u32 != 0x00801028) && (subsys.u32 != 0x00911028)) /* Sony PCG-F305, Dell Latitude LS and CSx */
        mmio_writeb(0x6cc, 0x87);
    if (subsys.u32 != 0x00911028) { /* Dell Latitude CSx */
        mmio_writeb(0x6cc, 0x80);
        mmio_writeb(0x6cc, 0x00);
    }
    if (!codec_wake(nm256_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(nm256_codec_read, nm256_codec_write);
}

static uint16_t
aureal_codec_read(uint8_t reg)
{
    /* Wait for Ready to be set. */
    if (!mmio_wait(4, aureal_codec_base + 0x104, 0x00000100, 0x00000100))
        return 0xffff;

    /* Set address. */
    mmio_writel(aureal_codec_base + 0x108, (uint32_t) reg << 16);
    for (i = 0; i < 100; i++) /* address takes some time to be cleared */
        inb(0xeb);

    /* Wait for data from this address to be received. */
    if (!mmio_wait(4, aureal_codec_base + 0x108, 0x007f0000, (uint32_t) reg << 16))
        return 0xffff;

    /* Return value read by mmio_wait. */
    return io_status;
}

static void
aureal_codec_write(uint8_t reg, uint16_t val)
{
    /* Wait for Ready to be set. */
    if (!mmio_wait(4, aureal_codec_base + 0x104, 0x00000100, 0x00000100))
        return;

    /* Set address, data and write flag. */
    mmio_writel(aureal_codec_base + 0x108, ((uint32_t) reg << 16) | 0x00800000 | val);
    mmio_readl(aureal_codec_base + 0x108);
}

static void
aureal_probe(uint16_t dev_id)
{
    static const uint16_t reset_seq[] = { 0x00a8, 0x80a8, 0x80e8, 0x80a8, 0x00a8, 0x00e8 };
    uint32_t              ctrl_reg, j;

    /* Print controller information. */
    print_controller((dev_id == 0x0001) ? "Aureal Vortex" : ((dev_id == 0x0002) ? "Aureal Vortex 2" : "Aureal Vortex Advantage"), dev_id);

    /* Get memory BAR. The original Vortex has a different register layout. */
    if (!get_mem_bar(0x10, (dev_id == 0x0001) ? 131072 : 262144, "Main"))
        return;
    if (dev_id == 0x0001) {
        aureal_codec_base = 0x11880;
        ctrl_reg          = 0x1280c;
    } else {
        aureal_codec_base = 0x29080;
        ctrl_reg          = 0x2a00c;
    }

    /* Reset controller. */
    mmio_writel(ctrl_reg, 0xffffffff);
    delay(5);
    mmio_writel(ctrl_reg, mmio_readl(ctrl_reg) & ~0x00200000);
    delay(5);

    /* Reset codec. */
    for (j = 0; j < 32; j++) {
        mmio_writel(aureal_codec_base + (j << 2), 0 - j);
        delay(2);
    }
    for (j = 0; j < (sizeof(reset_seq) / sizeof(reset_seq[0])); j++) {
        mmio_writel(aureal_codec_base + 0x104, reset_seq[j]);
        delay(2);
    }
    for (j = 0; j < 32; j++) {
        mmio_writel(aureal_codec_base + (j << 2), 0 - j);
        delay(5);
    }
    mmio_writel(aureal_codec_base + 0x104, 0x000000e8);
    delay(1);

    /* Enable codec channels. */
    mmio_writel(aureal_codec_base + 0x110, mmio_readl(aureal_codec_base + 0x110) | ((dev_id == 0x0001) ? 0x00000300 : 0x00003300));
    if (dev_id == 0x0002)
        mmio_writel(ctrl_reg, mmio_readl(ctrl_reg) | 0x01000000);
    if (!codec_wake(aureal_codec_read))
        return;

    /* Perform codec probe. */
    codec_probe(aureal_codec_read, aureal_codec_write);
}
#endif

static void
print_spacer()
{
    if (first)
        first = 0;
    else if (silent)
        printf("\n");
    else
        printf("\n\n");
}

static void
pci_scan_callback(uint8_t this_bus, uint8_t this_dev, uint8_t this_func,
                  uint16_t ven_id, uint16_t dev_id)
{
    bus  = this_bus;
    dev  = this_dev;
    func = this_func;

    if ((ven_id == 0x1274) && (dev_id != 0x5000)) {
        print_spacer();
        audiopci_probe(dev_id);
    } else if ((ven_id == 0x1102) && ((dev_id == 0x0002) || (dev_id == 0x0004) || (dev_id == 0x0006) || (dev_id == 0x0008))) {
        print_spacer();
        emu10k1_probe(dev_id);
    } else if ((ven_id == 0x1102) && (dev_id == 0x0007)) {
        print_spacer();
        ca0106_probe(dev_id);
    } else if ((ven_id == 0x1106) && ((dev_id == 0x3058) || (dev_id == 0x3059))) {
        print_spacer();
        via_probe(dev_id);
    } else if ((ven_id == 0x8086) && ((dev_id == 0x2415) || (dev_id == 0x2425) || (dev_id == 0x2445) || (dev_id == 0x2485) || (dev_id == 0x24c5) || (dev_id == 0x24d5) || (dev_id == 0x25a6) || (dev_id == 0x266e) || (dev_id == 0x2698) || (dev_id == 0x27de) || (dev_id == 0x7195))) {
        print_spacer();
        intel_probe("Intel", dev_id);
    } else if ((ven_id == 0x10de) && ((dev_id == 0x01b1) || (dev_id == 0x003a) || (dev_id == 0x006a) || (dev_id == 0x0059) || (dev_id == 0x008a) || (dev_id == 0x00da) || (dev_id == 0x00ea) || (dev_id == 0x026b))) {
        print_spacer();
        intel_probe("nForce", dev_id);
    } else if ((ven_id == 0x1022) && ((dev_id == 0x7445) || (dev_id == 0x746d))) {
        print_spacer();
        intel_probe("AMD", dev_id);
    } else if ((ven_id == 0x1039) && (dev_id == 0x7012)) {
        print_spacer();
        intel_probe("SiS", dev_id);
    } else if ((ven_id == 0x10b9) && (dev_id == 0x5455)) {
        print_spacer();
        ali5455_probe(dev_id);
    } else if ((ven_id == 0x10b9) && (dev_id == 0x5451)) {
        print_spacer();
        trident_probe("ALi", dev_id);
    } else if ((ven_id == 0x1023) && ((dev_id == 0x2000) || (dev_id == 0x2001))) {
        print_spacer();
        trident_probe("Trident 4DWave", dev_id);
    } else if ((ven_id == 0x1039) && (dev_id == 0x7018)) {
        print_spacer();
        trident_probe("SiS", dev_id);
    } else if ((ven_id == 0x1039) && (dev_id == 0x7019)) {
        print_spacer();
        sis7019_probe(dev_id);
    } else if (((ven_id == 0x1285) && (dev_id == 0x0100)) || ((ven_id == 0x125d) && ((dev_id == 0x1968) || (dev_id == 0x1978) || (dev_id == 0x1988) || (dev_id == 0x1989) || (dev_id == 0x1990) || (dev_id == 0x1992) || (dev_id == 0x1998) || (dev_id == 0x1999) || (dev_id == 0x199a) || (dev_id == 0x199b)))) {
        /* The modem function on some of these can have the same ID. */
        if (pci_readw(bus, dev, func, 0x0a) == 0x0401) {
            print_spacer();
            ess_probe(dev_id);
        }
    } else if (((ven_id == 0x1319) && (dev_id == 0x0801)) || ((ven_id == 0x5213) && (dev_id == 0x0510))) {
        print_spacer();
        fm801_probe(dev_id);
    } else if ((ven_id == 0x4005) && ((dev_id == 0x0300) || (dev_id == 0x0308))) {
        print_spacer();
        als300_probe(dev_id);
    } else if (((ven_id == 0x100b) && (dev_id == 0x002e)) || ((ven_id == 0x1022) && (dev_id == 0x2093))) {
        print_spacer();
        cs5535_probe(dev_id);
    } else if ((ven_id == 0x1412) && ((dev_id == 0x1712) || (dev_id == 0x1724))) {
        print_spacer();
        envy24_probe(dev_id);
    }
#ifdef __PMODEW__
    else if ((ven_id == 0x1002) && ((dev_id == 0x4341) || (dev_id == 0x4361) || (dev_id == 0x4370) || (dev_id == 0x4382))) {
        print_spacer();
        atiixp_probe(dev_id);
    } else if ((ven_id == 0x1073) && ((dev_id == 0x0004) || (dev_id == 0x000a) || (dev_id == 0x000c) || (dev_id == 0x000d) || (dev_id == 0x0010) || (dev_id == 0x0012))) {
        print_spacer();
        ymf_probe(dev_id);
    } else if ((ven_id == 0x1013) && (dev_id == 0x6005)) {
        print_spacer();
        cs4281_probe(dev_id);
    } else if ((ven_id == 0x1013) && ((dev_id == 0x6001) || (dev_id == 0x6003) || (dev_id == 0x6004))) {
        print_spacer();
        cs46xx_probe(dev_id);
    } else if ((ven_id == 0x10c8) && ((dev_id == 0x8005) || (dev_id == 0x8006) || (dev_id == 0x8016))) {
        print_spacer();
        nm256_probe(dev_id);
    } else if ((ven_id == 0x12eb) && ((dev_id == 0x0001) || (dev_id == 0x0002) || (dev_id == 0x0003))) {
        print_spacer();
        aureal_probe(dev_id);
    }
#endif
}

int
main(int argc, char **argv)
{
    uint8_t dev, func;

    /* Disable stdout buffering. */
    term_unbuffer_stdout();

#if defined(__GNUC__) && !defined(__POSIX_UEFI__) && !defined(_WIN32)
    /* Request port I/O access, which Linux does not allow by default. */
    if (iopl(3)) {
        printf("Port I/O access denied. Please run this tool as root.\n");
        return 1;
    }
#endif

    /* Initialize PCI, and exit in case of failure. */
    if (!pci_init())
        return 1;

    /* Set silent mode. */
    if ((argc > 1) && !strcmp(argv[1], "-s"))
        silent = 1;

    /* Scan PCI bus 0. */
    pci_scan_bus(0, pci_scan_callback);

    return 0;
}
