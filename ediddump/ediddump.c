/*
 * 86Box	A hypervisor and IBM PC system emulator that specializes in
 *		running old operating systems and software designed for IBM
 *		PC systems and compatibles from 1981 through fairly recent
 *		system designs based on the PCI bus.
 *
 *		This file is part of the 86Box Probing Tools distribution.
 *
 *		Monitor EDID dumping tool.
 *
 *
 *
 * Authors:	RichardG, <richardg867@gmail.com>
 *
 *		Copyright 2026 RichardG.
 *
 * ┌──────────────────────────────────────────────────────────────┐
 * │ This file is UTF-8 encoded. If this text is surrounded by    │
 * │ garbage, please tell your editor to open this file as UTF-8. │
 * └──────────────────────────────────────────────────────────────┘
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#    include <windows.h>
#else
#    include <i86.h>
#    include "clib_pci.h"
#    include "clib_sys.h"
#endif
#include "clib_term.h"

#define EDID_BLOCK_SIZE 128
#define EDID_MAX_BLOCKS 256

static uint8_t edid[EDID_BLOCK_SIZE * EDID_MAX_BLOCKS];
static int     found = 0;

/* EDID output functions. */
static int
edid_checksum(const uint8_t *block)
{
    int     i;
    uint8_t sum = 0;

    for (i = 0; i < EDID_BLOCK_SIZE; i++)
        sum += block[i];
    return !sum;
}

static int
edid_header(const uint8_t *block)
{
    return !memcmp(block, "\x00\xff\xff\xff\xff\xff\xff\x00", 8);
}

static void
edid_print_string(const char *name, const uint8_t *p)
{
    int i;

    printf("%s: ", name);
    for (i = 0; (i < 13) && (p[i] != 0x0a) && p[i]; i++)
        putchar(((p[i] >= 0x20) && (p[i] <= 0x7e)) ? p[i] : '?');
    printf("\n");
}

static void
edid_decode(void)
{
    int            i, htotal, vtotal, hactive, vactive;
    uint32_t       clock, refresh;
    const uint8_t *p;

    /* Print manufacturer, product and serial number. */
    i = (edid[8] << 8) | edid[9];
    printf("Manufacturer: %c%c%c  Product: %02X%02X  Serial: %02X%02X%02X%02X\n",
           '@' + ((i >> 10) & 0x1f), '@' + ((i >> 5) & 0x1f), '@' + (i & 0x1f),
           edid[11], edid[10],
           edid[15], edid[14], edid[13], edid[12]);

    /* Print manufacture date. Week 255 indicates a model year instead. */
    if (edid[16] == 0xff)
        printf("Model year: %d", 1990 + edid[17]);
    else if (edid[16])
        printf("Manufactured: week %d of %d", edid[16], 1990 + edid[17]);
    else
        printf("Manufactured: %d", 1990 + edid[17]);

    /* Print EDID version, input type and size. */
    printf("  EDID version: %d.%d  Input: %s", edid[18], edid[19], (edid[20] & 0x80) ? "digital" : "analog");
    if (edid[21] && edid[22])
        printf("  Size: %dx%d cm", edid[21], edid[22]);
    printf("\n");

    /* Print descriptors. */
    for (p = &edid[54]; p < &edid[126]; p += 18) {
        clock = ((uint32_t) p[0] | (p[1] << 8)) * 10;
        if (clock) {
            /* Detailed timing. */
            hactive = p[2] | ((p[4] & 0xf0) << 4);
            htotal  = hactive + (p[3] | ((p[4] & 0x0f) << 8));
            vactive = p[5] | ((p[7] & 0xf0) << 4);
            vtotal  = vactive + (p[6] | ((p[7] & 0x0f) << 8));
            refresh = (htotal && vtotal) ? ((clock * 1000) / (htotal * vtotal)) : 0;
            printf("Detailed timing: %dx%d%s at %d Hz (%d.%02d MHz)\n",
                   hactive, vactive, (p[17] & 0x80) ? " interlaced" : "", (int) refresh,
                   (int) (clock / 1000), (int) ((clock % 1000) / 10));
        } else {
            switch (p[3]) {
                case 0xfc:
                    edid_print_string("Monitor name", &p[5]);
                    break;

                case 0xfd:
                    printf("Range limits: %d-%d Hz vertical, %d-%d KHz horizontal\n", p[5], p[6], p[7], p[8]);
                    break;

                case 0xfe:
                    edid_print_string("Text", &p[5]);
                    break;

                case 0xff:
                    edid_print_string("Serial number", &p[5]);
                    break;
            }
        }
    }
}

static void
edid_output(int blocks, const char *file_name)
{
    int   i, size = blocks * EDID_BLOCK_SIZE;
    FILE *f;

    found++;

    /* Print hex dump. */
    for (i = 0; i < size; i++) {
        if (!(i & 0x0f))
            printf("%04X:", i);
        else if (!(i & 0x07))
            putchar(' ');
        printf(" %02X", edid[i]);
        if ((i & 0x0f) == 0x0f)
            printf("\n");
    }

    /* Print information, or a warning if this data does not look right. */
    if (edid_header(edid))
        edid_decode();
    else
        printf("WARNING: Invalid EDID header!\n");
    for (i = 0; i < blocks; i++) {
        if (!edid_checksum(&edid[i * EDID_BLOCK_SIZE]))
            printf("WARNING: Invalid checksum on block %d!\n", i);
    }
    if (edid_header(edid) && (blocks <= edid[126]))
        printf("WARNING: Only %d of %d blocks could be read!\n", blocks, edid[126] + 1);

    /* Write dump file. */
    printf("Saving EDID to %s\n", file_name);
    f = fopen(file_name, "wb");
    if (!f) {
        printf("File creation failed\n");
        return;
    }
    if (fwrite(edid, 1, size, f) < size)
        printf("File write failed\n");
    fclose(f);
}

#ifdef _WIN32
/* Windows registry functions. */
static DWORD (WINAPI *locate_devnode)(DWORD *devinst, const char *id, ULONG flags) = NULL;

static int
registry_read(HKEY root, const char *path, const char *id, const char *instance)
{
    /* The EDID is on the device's own key on 9x, or under Device Parameters on NT. */
    static const char *subkeys[] = { "%s\\%s\\%s", "%s\\%s\\%s\\Device Parameters" };
    char               buf[1024];
    int                i;
    HKEY               key;
    DWORD              type, size;
    LONG               ret;

    for (i = 0; i < (sizeof(subkeys) / sizeof(subkeys[0])); i++) {
        if ((strlen(path) + strlen(id) + strlen(instance) + 32) > sizeof(buf))
            continue;
        sprintf(buf, subkeys[i], path, id, instance);
        if (RegOpenKeyExA(root, buf, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
            continue;

        memset(edid, 0, sizeof(edid));
        size = sizeof(edid);
        ret  = RegQueryValueExA(key, "EDID", NULL, &type, edid, &size);
        RegCloseKey(key);
        if ((ret == ERROR_SUCCESS) && (type == REG_BINARY) && (size >= EDID_BLOCK_SIZE))
            return size / EDID_BLOCK_SIZE;
    }

    return 0;
}

static int
registry_probe(HKEY root, const char *path, int all)
{
    char     id[256], instance[512], buf[1024], file_name[13];
    int      blocks, connected, count, suffix, i, disconnected = 0;
    HKEY     root_key, id_key;
    DWORD    id_index, instance_index, size, devinst;
    FILETIME time;

    if (RegOpenKeyExA(root, path, 0, KEY_ENUMERATE_SUB_KEYS, &root_key) != ERROR_SUCCESS)
        return 0;

    /* Go through all monitor IDs. */
    for (id_index = 0;; id_index++) {
        size = sizeof(id);
        if (RegEnumKeyExA(root_key, id_index, id, &size, NULL, NULL, NULL, &time) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExA(root_key, id, 0, KEY_ENUMERATE_SUB_KEYS, &id_key) != ERROR_SUCCESS)
            continue;

        /* Go through all instances of this monitor ID. */
        suffix = 0;
        for (instance_index = 0;; instance_index++) {
            size = sizeof(instance);
            if (RegEnumKeyExA(id_key, instance_index, instance, &size, NULL, NULL, NULL, &time) != ERROR_SUCCESS)
                break;

            /* Read EDID, which some monitors don't have. */
            blocks = registry_read(root, path, id, instance);
            if (!blocks)
                continue;

            /* The registry also contains monitors which were connected before. */
            connected = 1;
            if (locate_devnode) {
                sprintf(buf, "%s\\%s\\%s", strrchr(path, '\\') + 1, id, instance);
                connected = !locate_devnode(&devinst, buf, 0);
            }
            if (!connected && !all) {
                disconnected++;
                continue;
            }

            /* Generate a file name from the monitor ID. */
            for (count = i = 0; id[i] && (count < 7); i++) {
                if (((id[i] >= '0') && (id[i] <= '9')) || ((id[i] >= 'A') && (id[i] <= 'Z')) || ((id[i] >= 'a') && (id[i] <= 'z')))
                    file_name[count++] = id[i];
            }
            sprintf(&file_name[count], (suffix && (suffix < 10)) ? "%d.BIN" : ".BIN", suffix);
            suffix++;

            printf("%sFound monitor %s%s\n", found ? "\n" : "", id, connected ? "" : " (not connected)");
            edid_output(blocks, file_name);
        }
        RegCloseKey(id_key);
    }
    RegCloseKey(root_key);

    return disconnected;
}

static int
run(int mode)
{
    int     disconnected;
    HMODULE cfgmgr32;

    if ((mode == 'v') || (mode == 'd')) {
        printf("VBE and direct video card access are available only in DOS.\n");
        return 1;
    }

    /* This function is used to tell which monitors are currently connected. */
    cfgmgr32 = LoadLibraryA("cfgmgr32.dll");
    if (cfgmgr32)
        locate_devnode = (void *) GetProcAddress(cfgmgr32, "CM_Locate_DevNodeA");

    /* Only one of these exists depending on the Windows version. */
    disconnected = registry_probe(HKEY_LOCAL_MACHINE, "Enum\\MONITOR", mode == 'a'); /* 9x */
    disconnected += registry_probe(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Enum\\DISPLAY", mode == 'a'); /* NT */

    if (!found)
        printf("No EDID data was found for any connected monitor.\n");
    if (disconnected)
        printf("%s%d monitor%s not currently connected. Specify -a to dump all monitors.\n", found ? "\n" : "", disconnected, (disconnected == 1) ? " is" : "s are");

    return !found;
}
#else
/* Register access methods for DDC buses. */
enum {
    ACCESS_CRTC = 0, /* VGA CRTC index/data */
    ACCESS_SEQ,      /* VGA sequencer index/data */
    ACCESS_GDC,      /* VGA graphics controller index/data, with IGS bank switching */
    ACCESS_XR,       /* Chips & Technologies index/data, with separate direction and data registers */
    ACCESS_DISPI,    /* Bochs VBE index/data */
    ACCESS_IO8,      /* I/O BAR */
    ACCESS_IO32,
    ACCESS_MEM8, /* memory BAR */
    ACCESS_MEM32,
    ACCESS_MGA /* Matrox RAMDAC index/data on memory BAR */
};

typedef struct {
    uint8_t  access;
    uint32_t write_reg, read_reg; /* these can be overridden */
    uint32_t scl_high, scl_low;   /* bits to set on write_reg if SCL is high or low respectively */
    uint32_t sda_high, sda_low;   /* same for SDA */
    uint32_t set, clear;          /* bits to always set or clear on write_reg */
    uint32_t scl_in, sda_in;      /* SCL and SDA status bits on read_reg, SCL is optional */
} ddc_bus_t;

static const ddc_bus_t bus_s3_crtc       = { ACCESS_CRTC, 0xaa, 0xaa, 0x01, 0x00, 0x02, 0x00, 0x10, 0x00, 0x04, 0x08 };
static const ddc_bus_t bus_s3_mmio       = { ACCESS_MEM8, 0xff20, 0xff20, 0x01, 0x00, 0x02, 0x00, 0x10, 0x00, 0x04, 0x08 };
static const ddc_bus_t bus_savage2000    = { ACCESS_MEM32, 0xff20, 0xff20, 0x01, 0x00, 0x02, 0x00, 0x20, 0x00, 0x08, 0x10 };
static const ddc_bus_t bus_banshee       = { ACCESS_IO32, 0x78, 0x78, 0x00080000, 0x00, 0x00100000, 0x00, 0x00040000, 0x00, 0x00200000, 0x00400000 };
static const ddc_bus_t bus_mga           = { ACCESS_MGA, 0x2a, 0x2b, 0x00, 0x08, 0x00, 0x02, 0x00, 0x00, 0x08, 0x02 };
static const ddc_bus_t bus_mga_millennium = { ACCESS_MGA, 0x2a, 0x2b, 0x00, 0x10, 0x00, 0x04, 0x00, 0x00, 0x10, 0x04 };
static const ddc_bus_t bus_mga_secondary = { ACCESS_MGA, 0x2a, 0x2b, 0x00, 0x04, 0x00, 0x01, 0x00, 0x00, 0x04, 0x01 };
static const ddc_bus_t bus_tgui          = { ACCESS_CRTC, 0x37, 0x37, 0x00, 0x04, 0x00, 0x08, 0x00, 0xf3, 0x02, 0x01 };
static const ddc_bus_t bus_blade         = { ACCESS_CRTC, 0x37, 0x37, 0x02, 0x00, 0x00, 0x08, 0x00, 0xf5, 0x40, 0x01 };
static const ddc_bus_t bus_sis           = { ACCESS_SEQ, 0x11, 0x11, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x02 };
static const ddc_bus_t bus_cirrus        = { ACCESS_SEQ, 0x08, 0x08, 0x01, 0x00, 0x02, 0x00, 0x40, 0x00, 0x04, 0x80 };
static const ddc_bus_t bus_chips         = { ACCESS_XR, 0x62, 0x63, 0x08, 0x00, 0x04, 0x00, 0x00, 0x00, 0x08, 0x04 };
static const ddc_bus_t bus_mach64_dac    = { ACCESS_IO32, 0xc4, 0xc4, 0x00, 0x20000000, 0x00, 0x10000000, 0x00, 0x06000000, 0x04000000, 0x02000000 };
static const ddc_bus_t bus_mach64_gpio   = { ACCESS_IO32, 0x78, 0x78, 0x00, 0x20000000, 0x00, 0x10000000, 0x00, 0x00003000, 0x00002000, 0x00001000 };
static const ddc_bus_t bus_mach64_xl     = { ACCESS_IO32, 0xa8, 0xa8, 0x00, 0x40000000, 0x00, 0x20000000, 0x00, 0x00006000, 0x00004000, 0x00002000 };
static const ddc_bus_t bus_mach64_lt     = { ACCESS_IO32, 0xa8, 0xa8, 0x00, 0x20000000, 0x00, 0x40000000, 0x00, 0x00006000, 0x00002000, 0x00004000 };
static const ddc_bus_t bus_rage128       = { ACCESS_MEM32, 0x68, 0x68, 0x00, 0x00040000, 0x00, 0x00020000, 0x06000000, 0x00000006, 0x00000400, 0x00000200 };
static const ddc_bus_t bus_radeon        = { ACCESS_MEM32, 0x60, 0x60, 0x00, 0x00020000, 0x00, 0x00010000, 0x00, 0x00000003, 0x00000200, 0x00000100 };
static const ddc_bus_t bus_nvidia        = { ACCESS_CRTC, 0x3f, 0x3e, 0x20, 0x00, 0x10, 0x00, 0x01, 0x0e, 0x04, 0x08 };
static const ddc_bus_t bus_intel         = { ACCESS_MEM32, 0x5010, 0x5010, 0x00, 0x0002, 0x00, 0x0200, 0x0505, 0x1818, 0x0010, 0x1000 };
static const ddc_bus_t bus_via           = { ACCESS_SEQ, 0x26, 0x26, 0x20, 0x00, 0x10, 0x00, 0x01, 0x0e, 0x08, 0x04 };
static const ddc_bus_t bus_cyberpro      = { ACCESS_GDC, 0xb0, 0xb0, 0x00, 0x01, 0x00, 0x10, 0x00, 0x00, 0x04, 0x40 };
static const ddc_bus_t bus_verite        = { ACCESS_IO8, 0x84, 0x84, 0x40, 0x00, 0x00, 0x20, 0x00, 0x80, 0x00, 0x80 };
static const ddc_bus_t bus_bochs         = { ACCESS_DISPI, 0x0b, 0x0b, 0x01, 0x00, 0x02, 0x00, 0x80, 0x00, 0x04, 0x08 };

static uint8_t           bus, dev, func;
static int               bus_index;
static uint16_t          io_base, crtc_port;
static volatile uint8_t *mmio;
static ddc_bus_t         ddc;
static uint32_t          ddc_saved, ddc_saved_data;

/* Read an entire EDID through the specified block reading function. */
static int
edid_read(int (*read_block)(int block))
{
    int i, blocks, tries, valid;

    blocks = 1;
    for (i = 0; i < blocks; i++) {
        /* Try reading each block a few times. */
        valid = 0;
        for (tries = 0; tries < 3; tries++) {
            /* Some BIOSes ignore the block number and always return the first one. */
            if (!read_block(i) || (i && edid_header(&edid[i * EDID_BLOCK_SIZE])))
                continue;

            valid = 1;
            if (edid_checksum(&edid[i * EDID_BLOCK_SIZE]) && (i || edid_header(edid)))
                break;
        }
        if (!valid)
            break;

        if (!i) {
            /* A floating or stuck bus is not a valid EDID. */
            for (tries = 1; tries < EDID_BLOCK_SIZE; tries++) {
                if (edid[tries] != edid[0])
                    break;
            }
            if (tries >= EDID_BLOCK_SIZE)
                return 0;

            /* Read extension blocks if there are any. */
            if (edid_header(edid) && edid_checksum(edid))
                blocks += edid[126];
        }
    }

    return i;
}

/* VBE functions. */
#pragma pack(push, 1)
static struct {
    uint32_t edi, esi, ebp, unused, ebx, edx, ecx, eax;
    uint16_t flags, es, ds, fs, gs, ip, cs, sp, ss;
} dpmi_regs;
#pragma pack(pop)
static uint16_t vbe_segment;

static int
vbe_ddc_call(uint8_t subfunc, uint16_t block)
{
    union REGS   regs;
    struct SREGS seg_regs;

    /* Call real mode VBE/DDC function through DPMI, with a larger stack than
       the one provided by the extender, as this can be a complex operation. */
    memset(&dpmi_regs, 0, sizeof(dpmi_regs));
    dpmi_regs.eax = 0x4f15;
    dpmi_regs.ebx = subfunc;
    dpmi_regs.edx = block;
    dpmi_regs.ss  = vbe_segment;
    dpmi_regs.sp  = 4096;
    if (subfunc) {
        dpmi_regs.es  = vbe_segment + (4096 >> 4);
        dpmi_regs.edi = 0x0000;
    }

    memset(&regs, 0, sizeof(regs));
    segread(&seg_regs);
    regs.w.ax   = 0x0300;
    regs.w.bx   = 0x0010;
    seg_regs.es = FP_SEG(&dpmi_regs);
    regs.x.edi  = FP_OFF(&dpmi_regs);
    int386x(0x31, &regs, &regs, &seg_regs);

    return !regs.w.cflag && ((dpmi_regs.eax & 0xffff) == 0x004f);
}

static int
vbe_read_block(int block)
{
    uint8_t *buf = (uint8_t *) (((uint32_t) vbe_segment << 4) + 4096);

    memset(buf, 0, EDID_BLOCK_SIZE);
    if (!vbe_ddc_call(0x01, block))
        return 0;
    memcpy(&edid[block * EDID_BLOCK_SIZE], buf, EDID_BLOCK_SIZE);

    return 1;
}

static int
vbe_probe(void)
{
    int        ret = 0;
    uint16_t   selector;
    union REGS regs;

    /* Allocate real mode memory for a stack and buffer. */
    memset(&regs, 0, sizeof(regs));
    regs.w.ax = 0x0100;
    regs.w.bx = (4096 + EDID_BLOCK_SIZE) >> 4;
    int386(0x31, &regs, &regs);
    if (regs.w.cflag) {
        printf("Failed to allocate real mode memory for VBE. (AX=%04X)\n", regs.w.ax);
        return 0;
    }
    vbe_segment = regs.w.ax;
    selector    = regs.w.dx;

    /* Check for DDC support. */
    printf("Checking for VBE DDC... ");
    if (vbe_ddc_call(0x00, 0)) {
        printf("supported.%s%s\n", (dpmi_regs.ebx & 0x01) ? " [DDC1]" : "", (dpmi_regs.ebx & 0x02) ? " [DDC2]" : "");

        /* Read EDID. */
        ret = edid_read(vbe_read_block);
        if (ret)
            edid_output(ret, "EDIDVBE.BIN");
        else
            printf("No EDID received from the monitor.\n");
    } else {
        printf("not supported.\n");
    }

    /* Free real mode memory. */
    memset(&regs, 0, sizeof(regs));
    regs.w.ax = 0x0101;
    regs.w.dx = selector;
    int386(0x31, &regs, &regs);

    return ret;
}

/* Register access functions. */
static uint8_t
index_read(uint16_t port, uint8_t reg)
{
    outb(port, reg);
    return inb(port + 1);
}

static void
index_write(uint16_t port, uint8_t reg, uint8_t val)
{
    outb(port, reg);
    outb(port + 1, val);
}

static uint32_t
reg_read(uint32_t reg)
{
    uint8_t ret;

    switch (ddc.access) {
        case ACCESS_CRTC:
            return index_read(crtc_port, reg);

        case ACCESS_SEQ:
            return index_read(0x3c4, reg);

        case ACCESS_GDC:
            /* Only select the extended register bank while it's needed. */
            index_write(0x3ce, 0xbf, 0x01);
            ret = index_read(0x3ce, reg);
            index_write(0x3ce, 0xbf, 0x00);
            return ret;

        case ACCESS_XR:
            return index_read(0x3d6, reg);

        case ACCESS_DISPI:
            outw(0x1ce, reg);
            return inw(0x1cf);

        case ACCESS_IO8:
            return inb(io_base + reg);

        case ACCESS_IO32:
            return inl(io_base + reg);

        case ACCESS_MEM8:
            return mmio[reg];

        case ACCESS_MEM32:
            return *((volatile uint32_t *) &mmio[reg]);

        case ACCESS_MGA:
            mmio[0x3c00] = reg;
            return mmio[0x3c0a];
    }

    return 0xffffffff;
}

static void
reg_write(uint32_t reg, uint32_t val)
{
    switch (ddc.access) {
        case ACCESS_CRTC:
            index_write(crtc_port, reg, val);
            break;

        case ACCESS_SEQ:
            index_write(0x3c4, reg, val);
            break;

        case ACCESS_GDC:
            index_write(0x3ce, 0xbf, 0x01);
            index_write(0x3ce, reg, val);
            index_write(0x3ce, 0xbf, 0x00);
            break;

        case ACCESS_XR:
            index_write(0x3d6, reg, val);
            break;

        case ACCESS_DISPI:
            outw(0x1ce, reg);
            outw(0x1cf, val);
            break;

        case ACCESS_IO8:
            outb(io_base + reg, val);
            break;

        case ACCESS_IO32:
            outl(io_base + reg, val);
            break;

        case ACCESS_MEM8:
            mmio[reg] = val;
            break;

        case ACCESS_MEM32:
            *((volatile uint32_t *) &mmio[reg]) = val;
            break;

        case ACCESS_MGA:
            mmio[0x3c00] = reg;
            mmio[0x3c0a] = val;
            break;
    }
}

/* DDC bus functions. */
static void
ddc_delay(void)
{
    int i;

    /* Each read from an unused ISA port takes around 1 us. */
    for (i = 0; i < 8; i++)
        inb(0xeb);
}

static void
ddc_set(int scl, int sda)
{
    int      i;
    uint32_t val;

    /* Always start from the original value, as reading the register back
       can return the state of the bus instead of what was written. */
    val = ddc_saved & ~(ddc.scl_high | ddc.scl_low | ddc.sda_high | ddc.sda_low | ddc.clear);
    val |= ddc.set | (scl ? ddc.scl_high : ddc.scl_low) | (sda ? ddc.sda_high : ddc.sda_low);

    switch (ddc.access) {
        case ACCESS_XR:
            /* Enable both outputs, set both lines, then let go of SDA if it's
               high. The 86Box emulation of this only acts on data writes. */
            i = ddc_saved | ddc.scl_high | ddc.sda_high;
            reg_write(ddc.write_reg, i);
            val = ddc_saved_data & ~(ddc.scl_high | ddc.sda_high);
            val |= (scl ? ddc.scl_high : 0) | (sda ? ddc.sda_high : 0);
            reg_write(ddc.read_reg, val);
            if (sda)
                reg_write(ddc.write_reg, i & ~ddc.sda_high);
            break;

        case ACCESS_MGA:
            /* Make sure enabled outputs are always driven low. */
            reg_write(ddc.read_reg, 0x00);
            reg_write(ddc.write_reg, val);
            break;

        default:
            reg_write(ddc.write_reg, val);
            if (ddc.access == ACCESS_MEM32)
                reg_read(ddc.write_reg); /* flush posted write */
            break;
    }
    ddc_delay();

    /* Wait for the monitor to let go of SCL if required. */
    if (scl && ddc.scl_in && (ddc.access != ACCESS_XR)) {
        for (i = 0; (i < 1000) && !(reg_read(ddc.read_reg) & ddc.scl_in); i++)
            ddc_delay();
    }
}

static int
ddc_get_sda(void)
{
    return !!(reg_read(ddc.read_reg) & ddc.sda_in);
}

static void
ddc_start(void)
{
    /* This also works as a repeated start. */
    ddc_set(0, 1);
    ddc_set(1, 1);
    ddc_set(1, 0);
    ddc_set(0, 0);
}

static void
ddc_stop(void)
{
    ddc_set(0, 0);
    ddc_set(1, 0);
    ddc_set(1, 1);
}

static int
ddc_write_byte(uint8_t val)
{
    int i, ack;

    /* Send bits. */
    for (i = 0; i < 8; i++) {
        ddc_set(0, val & 0x80);
        ddc_set(1, val & 0x80);
        ddc_set(0, val & 0x80);
        val <<= 1;
    }

    /* Receive acknowledgement. */
    ddc_set(0, 1);
    ddc_set(1, 1);
    ack = !ddc_get_sda();
    ddc_set(0, 1);

    return ack;
}

static uint8_t
ddc_read_byte(int ack)
{
    int     i;
    uint8_t val = 0;

    /* Receive bits. */
    ddc_set(0, 1);
    for (i = 0; i < 8; i++) {
        ddc_set(1, 1);
        val = (val << 1) | ddc_get_sda();
        ddc_set(0, 1);
    }

    /* Send acknowledgement. */
    ddc_set(0, !ack);
    ddc_set(1, !ack);
    ddc_set(0, !ack);

    return val;
}

static int
ddc_read_block(int block)
{
    int      i;
    uint8_t *buf = &edid[block * EDID_BLOCK_SIZE];

    /* Select segment for any blocks beyond the first two. */
    if (block >= 2) {
        ddc_start();
        if (!ddc_write_byte(0x60) || !ddc_write_byte(block >> 1))
            goto fail;
    }

    /* Set address. */
    ddc_start();
    if (!ddc_write_byte(0xa0) || !ddc_write_byte((block & 1) ? EDID_BLOCK_SIZE : 0))
        goto fail;

    /* Read data. */
    ddc_start();
    if (!ddc_write_byte(0xa1))
        goto fail;
    for (i = 0; i < EDID_BLOCK_SIZE; i++)
        buf[i] = ddc_read_byte(i < (EDID_BLOCK_SIZE - 1));
    ddc_stop();
    return 1;

fail:
    ddc_stop();
    return 0;
}

static void
ddc_probe(const ddc_bus_t *template, uint32_t write_reg, uint32_t read_reg)
{
    int  i, blocks;
    char file_name[13];

    printf("Probing DDC bus %d... ", bus_index);

    /* Save current state. */
    ddc           = *template;
    ddc.write_reg = write_reg;
    ddc.read_reg  = read_reg;
    ddc_saved     = reg_read(ddc.write_reg);
    if ((ddc.access == ACCESS_XR) || (ddc.access == ACCESS_MGA))
        ddc_saved_data = reg_read(ddc.read_reg);

    /* Finish any transfer which was left incomplete, also
       switching the monitor from DDC1 to DDC2 if required. */
    ddc_set(1, 1);
    for (i = 0; i < 9; i++) {
        ddc_set(0, 1);
        ddc_set(1, 1);
    }
    ddc_stop();
    ddc_delay();

    /* Read EDID if the bus is not stuck. */
    blocks = ddc_get_sda() ? edid_read(ddc_read_block) : -1;

    /* Restore state. */
    if ((ddc.access == ACCESS_XR) || (ddc.access == ACCESS_MGA))
        reg_write(ddc.read_reg, ddc_saved_data);
    reg_write(ddc.write_reg, ddc_saved);

    if (blocks > 0) {
        printf("monitor found.\n");
        sprintf(file_name, "ED%02X%02X%d%d.BIN", bus, dev, func, bus_index);
        edid_output(blocks, file_name);
    } else if (blocks < 0) {
        printf("not responding.\n");
    } else {
        printf("no monitor found.\n");
    }

    bus_index++;
}

/* Video card functions. */
static int
map_bar(uint8_t reg, uint32_t offset, uint32_t size)
{
    uint16_t cmd;
    uint32_t bar;

    /* Read BAR register. */
    bar = pci_readl(bus, dev, func, reg);
    if ((bar & 0x00000001) || (bar == 0xffffffff) || !(bar & 0xfffffff0) || (((bar & 0x00000006) == 0x00000004) && pci_readl(bus, dev, func, reg + 4))) {
        printf("Invalid or unassigned memory BAR! (%08X)\n", bar);
        return 0;
    }

    /* Enable memory decoding if that wasn't already done. */
    cmd = pci_readw(bus, dev, func, 0x04);
    if (!(cmd & 0x0002))
        pci_writew(bus, dev, func, 0x04, cmd | 0x0002);

    /* Map registers. */
    mmio = mem_map((bar & 0xfffffff0) + offset, size);
    if (!mmio) {
        printf("Failed to map registers at %08X!\n", (bar & 0xfffffff0) + offset);
        return 0;
    }

    return 1;
}

static int
check_vga(void)
{
    /* Legacy VGA ports only reach the card which has I/O enabled. */
    if (!(pci_readw(bus, dev, func, 0x04) & 0x0001)) {
        printf("This is not the active VGA card.\n");
        return 0;
    }

    crtc_port = (inb(0x3cc) & 0x01) ? 0x3d4 : 0x3b4;
    return 1;
}

static void
s3_probe(uint16_t dev_id)
{
    uint8_t sr08, sr0d, cr38, cr39, cr53, cr5c;

    if (!check_vga())
        return;

    /* Unlock extended registers. */
    sr08 = index_read(0x3c4, 0x08);
    index_write(0x3c4, 0x08, 0x06);
    cr38 = index_read(crtc_port, 0x38);
    index_write(crtc_port, 0x38, 0x48);
    cr39 = index_read(crtc_port, 0x39);
    index_write(crtc_port, 0x39, 0xa5);

    switch (dev_id) {
        case 0x8a20: /* Savage3D */
        case 0x8a21: /* Savage3D/MV */
        case 0x8a22: /* Savage4 */
        case 0x8a25: /* ProSavage PM */
        case 0x8a26: /* ProSavage KM */
        case 0x8c10: /* Savage/MX-MV */
        case 0x8c11: /* Savage/MX */
        case 0x8c12: /* Savage/IX-MV */
        case 0x8c13: /* Savage/IX */
        case 0x8c22: /* SuperSavage */
        case 0x8c24:
        case 0x8c26:
        case 0x8c2a:
        case 0x8c2b:
        case 0x8c2c:
        case 0x8c2d:
        case 0x8c2e:
        case 0x8c2f:
        case 0x8d01: /* Twister */
        case 0x8d02: /* TwisterK */
        case 0x8d03: /* ProSavageDDR */
        case 0x8d04: /* ProSavageDDR-K */
            ddc_probe(&bus_s3_crtc, 0xb1, 0xb1);
            ddc_probe(&bus_s3_crtc, 0xa0, 0xa0);
            break;

        case 0x9102: /* Savage2000 */
            if (map_bar(0x10, 0, 0x10000))
                ddc_probe(&bus_savage2000, 0xff20, 0xff20);
            break;

        case 0x8a13: /* Trio3D/1X or 2X */
            ddc_probe(&bus_s3_crtc, 0xaa, 0xaa);
            break;

        case 0x8811: /* Trio64V+ shares its ID with Trio32 and Trio64, which don't have a serial port */
            if ((index_read(crtc_port, 0x2e) != 0x11) || !(index_read(crtc_port, 0x2f) & 0x40)) {
                printf("This chip does not have a DDC bus.\n");
                break;
            }
            /* fall-through */

        default:
            /* Enable new MMIO. */
            if (!map_bar(0x10, 0x1000000, 0x10000))
                break;
            cr53 = index_read(crtc_port, 0x53);
            index_write(crtc_port, 0x53, cr53 | 0x08);

            /* Some cards have a multiplexer to switch the bus between the monitor and feature connector. */
            sr0d = index_read(0x3c4, 0x0d);
            index_write(0x3c4, 0x0d, (sr0d & ~0x03) | (((dev_id == 0x8a10) || (dev_id == 0x8a11) || (dev_id == 0x8a12) || (dev_id == 0x8c01)) ? 0x01 : 0x00));
            cr5c = index_read(crtc_port, 0x5c);
            index_write(crtc_port, 0x5c, cr5c | 0x03);

            ddc_probe(&bus_s3_mmio, 0xff20, 0xff20);

            index_write(crtc_port, 0x5c, cr5c);
            index_write(0x3c4, 0x0d, sr0d);
            index_write(crtc_port, 0x53, cr53);
            break;
    }

    index_write(crtc_port, 0x39, cr39);
    index_write(crtc_port, 0x38, cr38);
    index_write(0x3c4, 0x08, sr08);
}

static void
banshee_probe(uint16_t dev_id)
{
    io_base = pci_get_io_bar(bus, dev, func, 0x18, 256, "Main");
    if (io_base)
        ddc_probe(&bus_banshee, 0x78, 0x78);
}

static void
mga_probe(uint16_t dev_id)
{
    uint8_t rev = pci_readb(bus, dev, func, 0x08), bar;

    /* The control aperture was moved to the second BAR on newer chips. */
    if (dev_id == 0x0519)
        bar = 0x10;
    else if ((dev_id == 0x051a) || (dev_id == 0x051e))
        bar = (rev <= 0x02) ? 0x10 : 0x14;
    else
        bar = 0x14;
    if (!map_bar(bar, 0, 0x4000))
        return;

    if ((dev_id == 0x0519) || (dev_id == 0x051b) || (dev_id == 0x051f)) {
        ddc_probe(&bus_mga_millennium, 0x2a, 0x2b);
    } else {
        ddc_probe(&bus_mga, 0x2a, 0x2b);
        if ((dev_id == 0x0525) || (dev_id == 0x2527)) /* dual head */
            ddc_probe(&bus_mga_secondary, 0x2a, 0x2b);
    }
}

static void
trident_probe(uint16_t dev_id)
{
    uint8_t sr0e, sr11 = 0;
    int     old = (dev_id == 0x9440) || (dev_id == 0x9660) || (dev_id == 0x9320);

    if (!check_vga())
        return;

    /* Switch to new mode, then unlock extended registers. Bit 1 is
       part of the bank number, and has to be inverted on writes. */
    index_read(0x3c4, 0x0b);
    sr0e = index_read(0x3c4, 0x0e) ^ 0x02;
    index_write(0x3c4, 0x0e, sr0e | 0x80);
    if (!old) {
        sr11 = index_read(0x3c4, 0x11);
        index_write(0x3c4, 0x11, 0x92);
    }

    ddc_probe(old ? &bus_tgui : &bus_blade, 0x37, 0x37);

    if (!old)
        index_write(0x3c4, 0x11, sr11);
    index_write(0x3c4, 0x0e, sr0e);
}

static void
sis_probe(uint16_t dev_id)
{
    uint8_t   locked;
    ddc_bus_t template = bus_sis;

    if (!check_vga())
        return;

    /* Unlock extended registers. */
    locked = index_read(0x3c4, 0x05) != 0xa1;
    index_write(0x3c4, 0x05, 0x86);

    /* The upper bits must be cleared on some chips. */
    if ((dev_id == 0x6330) || (dev_id == 0x0020) || (dev_id == 0x0040))
        template.clear = 0xf0;
    ddc_probe(&template, 0x11, 0x11);

    if (locked)
        index_write(0x3c4, 0x05, 0x00);
}

static void
cirrus_probe(uint16_t dev_id)
{
    uint8_t locked;

    if (!check_vga())
        return;

    /* Unlock extended registers. */
    locked = index_read(0x3c4, 0x06) != 0x12;
    index_write(0x3c4, 0x06, 0x12);

    ddc_probe(&bus_cirrus, 0x08, 0x08);

    if (locked)
        index_write(0x3c4, 0x06, 0x00);
}

static void
chips_probe(uint16_t dev_id)
{
    if (check_vga())
        ddc_probe(&bus_chips, 0x62, 0x63);
}

static void
mach64_probe(uint16_t dev_id)
{
    uint8_t   access;
    uint32_t  lcd_index;
    ddc_bus_t template;

    /* Use block I/O if available, otherwise look for the memory mapped registers
       on their own BAR, or at the end of the 8 MB aperture on older chips. */
    if (pci_readw(bus, dev, func, 0x14) & 0x0001) {
        io_base = pci_get_io_bar(bus, dev, func, 0x14, 256, "Block");
        if (!io_base)
            return;
        access = ACCESS_IO32;
    } else {
        if (pci_readl(bus, dev, func, 0x18) & 0xfffffff0) {
            if (!map_bar(0x18, 0x400, 0x400))
                return;
        } else {
            if (!map_bar(0x10, 0x7ffc00, 0x400))
                return;
        }
        access = ACCESS_MEM32;
    }

    switch (dev_id) {
        case 0x474c: /* Rage XL/XC */
        case 0x474d:
        case 0x474e:
        case 0x474f:
        case 0x4752:
        case 0x4753:
        case 0x4c42: /* Rage LT Pro */
        case 0x4c44:
        case 0x4c49:
        case 0x4c50:
        case 0x4c51:
        case 0x4c4d: /* Rage Mobility */
        case 0x4c4e:
        case 0x4c52:
        case 0x4c53:
            /* The bus is on the LCD registers, with SCL and SDA swapped between XL and LT Pro. */
            ddc.access = access;
            lcd_index  = reg_read(0xa4);
            reg_write(0xa4, (lcd_index & ~0x0000003f) | 0x00000007);
            if ((dev_id & 0xff00) == 0x4700) {
                template        = bus_mach64_xl;
                template.access = access;
                ddc_probe(&template, 0xa8, 0xa8);
            } else {
                template        = bus_mach64_lt;
                template.access = access;
                ddc_probe(&template, 0xa8, 0xa8);
                if ((dev_id != 0x4c42) && (dev_id != 0x4c44) && (dev_id != 0x4c49) && (dev_id != 0x4c50) && (dev_id != 0x4c51)) {
                    /* The order on Mobility chips is not known. */
                    template        = bus_mach64_xl;
                    template.access = access;
                    ddc_probe(&template, 0xa8, 0xa8);
                }
            }
            ddc.access = access;
            reg_write(0xa4, lcd_index);
            break;

        case 0x4354: /* CT */
        case 0x4554: /* ET */
        case 0x4754: /* GT, with Rage II having the same ID */
        case 0x4c54: /* LT */
        case 0x5654: /* VT */
            if ((dev_id != 0x4754) || !(pci_readb(bus, dev, func, 0x08) & 0x07)) {
                template        = bus_mach64_dac;
                template.access = access;
                ddc_probe(&template, 0xc4, 0xc4);
                if (dev_id != 0x5654)
                    break;
            }
            /* fall-through */

        default:
            template        = bus_mach64_gpio;
            template.access = access;
            ddc_probe(&template, 0x78, 0x78);
            break;
    }
}

static void
rage128_probe(uint16_t dev_id)
{
    if (map_bar(0x18, 0, 0x1000))
        ddc_probe(&bus_rage128, 0x68, 0x68);
}

static void
radeon_probe(uint16_t dev_id)
{
    if (!map_bar(0x18, 0, 0x1000))
        return;

    ddc_probe(&bus_radeon, 0x60, 0x60); /* VGA */
    ddc_probe(&bus_radeon, 0x64, 0x64); /* DVI */
    ddc_probe(&bus_radeon, 0x68, 0x68); /* MONID */
    ddc_probe(&bus_radeon, 0x6c, 0x6c); /* CRT2 */
}

static void
nvidia_probe(uint16_t dev_id)
{
    if (!check_vga())
        return;

    /* Unlock extended registers. */
    if ((dev_id == 0x0018) || (dev_id == 0x0019))
        index_write(0x3c4, 0x06, 0x57);
    else
        index_write(crtc_port, 0x1f, 0x57);

    ddc_probe(&bus_nvidia, 0x3f, 0x3e);
    ddc_probe(&bus_nvidia, 0x37, 0x36);
    if ((dev_id != 0x0018) && (dev_id != 0x0019))
        ddc_probe(&bus_nvidia, 0x51, 0x50);
}

static void
intel_probe(uint16_t dev_id)
{
    int i810 = ((dev_id & 0xff00) == 0x7100) || ((dev_id & 0xff00) == 0x1100);

    /* The memory mapped registers were moved to the first BAR on the 915. */
    if (!map_bar((i810 || (dev_id == 0x3577) || (dev_id == 0x2562) || (dev_id == 0x3582) || (dev_id == 0x358e) || (dev_id == 0x2572)) ? 0x14 : 0x10, 0, 0x8000))
        return;

    ddc_probe(&bus_intel, 0x5010, 0x5010); /* GPIOA */
    ddc_probe(&bus_intel, 0x5014, 0x5014); /* GPIOB */
    if (!i810)
        ddc_probe(&bus_intel, 0x5018, 0x5018); /* GPIOC */
    ddc_probe(&bus_intel, 0x501c, 0x501c);     /* GPIOD, or GPIOC on i810 */
}

static void
via_probe(uint16_t dev_id)
{
    uint8_t sr10;

    if (!check_vga())
        return;

    /* Unlock extended registers. */
    sr10 = index_read(0x3c4, 0x10);
    index_write(0x3c4, 0x10, 0x01);

    ddc_probe(&bus_via, 0x26, 0x26);
    ddc_probe(&bus_via, 0x31, 0x31);

    index_write(0x3c4, 0x10, sr10);
}

static void
cyberpro_probe(uint16_t dev_id)
{
    if (check_vga())
        ddc_probe(&bus_cyberpro, 0xb0, 0xb0);
}

static void
verite_probe(uint16_t dev_id)
{
    io_base = pci_get_io_bar(bus, dev, func, 0x14, 256, "Main");
    if (io_base)
        ddc_probe(&bus_verite, 0x84, 0x84);
}

static void
bochs_probe(uint16_t dev_id)
{
    ddc.access = ACCESS_DISPI;
    if ((reg_read(0x00) & 0xfff0) != 0xb0c0)
        printf("Bochs VBE interface not found.\n");
    else
        ddc_probe(&bus_bochs, 0x0b, 0x0b);
}

/* PCI device ranges for each supported video card. */
static const struct {
    uint16_t    ven_id, dev_first, dev_last;
    const char *name;
    void (*probe)(uint16_t dev_id);
} cards[] = {
    { 0x1002, 0x4354, 0x4354, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4554, 0x4554, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4742, 0x4742, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4744, 0x4744, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4749, 0x4749, "ATI Mach64", mach64_probe },
    { 0x1002, 0x474c, 0x4757, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4759, 0x475a, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4c42, 0x4c42, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4c44, 0x4c44, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4c47, 0x4c47, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4c49, 0x4c49, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4c4d, 0x4c4e, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4c50, 0x4c54, "ATI Mach64", mach64_probe },
    { 0x1002, 0x5654, 0x5656, "ATI Mach64", mach64_probe },
    { 0x1002, 0x4c45, 0x4c46, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x4d46, 0x4d46, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x4d4c, 0x4d4c, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x5041, 0x5058, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x5245, 0x5247, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x524b, 0x524c, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x5345, 0x5348, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x534b, 0x534e, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x5446, 0x5446, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x544c, 0x544c, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x5452, 0x5455, "ATI Rage 128", rage128_probe },
    { 0x1002, 0x3150, 0x3150, "ATI Radeon", radeon_probe },
    { 0x1002, 0x3154, 0x3154, "ATI Radeon", radeon_probe },
    { 0x1002, 0x3e50, 0x3e50, "ATI Radeon", radeon_probe },
    { 0x1002, 0x3e54, 0x3e54, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4136, 0x4137, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4144, 0x414b, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4150, 0x4154, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4156, 0x4156, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4237, 0x4237, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4242, 0x4243, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4336, 0x4337, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4437, 0x4437, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4966, 0x4967, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4a48, 0x4a4e, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4a50, 0x4a50, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4c57, 0x4c5a, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4c64, 0x4c67, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4e44, 0x4e4b, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4e50, 0x4e54, "ATI Radeon", radeon_probe },
    { 0x1002, 0x4e56, 0x4e56, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5144, 0x5148, "ATI Radeon", radeon_probe },
    { 0x1002, 0x514c, 0x514d, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5157, 0x515a, "ATI Radeon", radeon_probe },
    { 0x1002, 0x515e, 0x515e, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5460, 0x5460, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5464, 0x5464, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5548, 0x554b, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5551, 0x5552, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5554, 0x5554, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5834, 0x5835, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5955, 0x5955, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5960, 0x5962, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5964, 0x5964, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5975, 0x5975, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5a62, 0x5a62, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5b60, 0x5b60, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5b62, 0x5b65, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5c61, 0x5c61, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5c63, 0x5c63, "ATI Radeon", radeon_probe },
    { 0x1002, 0x5d57, 0x5d57, "ATI Radeon", radeon_probe },
    { 0x1002, 0x7834, 0x7835, "ATI Radeon", radeon_probe },
    { 0x1013, 0x00a0, 0x00a0, "Cirrus Logic", cirrus_probe },
    { 0x1013, 0x00a4, 0x00a4, "Cirrus Logic", cirrus_probe },
    { 0x1013, 0x00a8, 0x00a8, "Cirrus Logic", cirrus_probe },
    { 0x1013, 0x00ac, 0x00ac, "Cirrus Logic", cirrus_probe },
    { 0x1013, 0x00b8, 0x00b8, "Cirrus Logic", cirrus_probe },
    { 0x1013, 0x00bc, 0x00bc, "Cirrus Logic", cirrus_probe },
    { 0x1023, 0x8400, 0x8400, "Trident", trident_probe },
    { 0x1023, 0x8420, 0x8420, "Trident", trident_probe },
    { 0x1023, 0x8500, 0x8500, "Trident", trident_probe },
    { 0x1023, 0x8520, 0x8520, "Trident", trident_probe },
    { 0x1023, 0x8600, 0x8600, "Trident", trident_probe },
    { 0x1023, 0x8620, 0x8620, "Trident", trident_probe },
    { 0x1023, 0x8820, 0x8820, "Trident", trident_probe },
    { 0x1023, 0x9320, 0x9320, "Trident", trident_probe },
    { 0x1023, 0x9388, 0x9388, "Trident", trident_probe },
    { 0x1023, 0x9397, 0x9397, "Trident", trident_probe },
    { 0x1023, 0x939a, 0x939a, "Trident", trident_probe },
    { 0x1023, 0x9440, 0x9440, "Trident", trident_probe },
    { 0x1023, 0x9520, 0x9520, "Trident", trident_probe },
    { 0x1023, 0x9525, 0x9525, "Trident", trident_probe },
    { 0x1023, 0x9540, 0x9540, "Trident", trident_probe },
    { 0x1023, 0x9660, 0x9660, "Trident", trident_probe },
    { 0x1023, 0x9750, 0x9750, "Trident", trident_probe },
    { 0x1023, 0x9850, 0x9850, "Trident", trident_probe },
    { 0x1023, 0x9880, 0x9880, "Trident", trident_probe },
    { 0x1023, 0x9910, 0x9910, "Trident", trident_probe },
    { 0x1023, 0x9930, 0x9930, "Trident", trident_probe },
    { 0x102b, 0x0519, 0x051b, "Matrox", mga_probe },
    { 0x102b, 0x051e, 0x051f, "Matrox", mga_probe },
    { 0x102b, 0x0520, 0x0521, "Matrox", mga_probe },
    { 0x102b, 0x0525, 0x0525, "Matrox", mga_probe },
    { 0x102b, 0x0532, 0x0532, "Matrox", mga_probe },
    { 0x102b, 0x1000, 0x1001, "Matrox", mga_probe },
    { 0x102b, 0x2527, 0x2527, "Matrox", mga_probe },
    { 0x102c, 0x00c0, 0x00c0, "Chips & Technologies", chips_probe },
    { 0x102c, 0x0c30, 0x0c30, "Chips & Technologies", chips_probe },
    { 0x1039, 0x0300, 0x0300, "SiS", sis_probe },
    { 0x1039, 0x0310, 0x0310, "SiS", sis_probe },
    { 0x1039, 0x0315, 0x0315, "SiS", sis_probe },
    { 0x1039, 0x0325, 0x0325, "SiS", sis_probe },
    { 0x1039, 0x0330, 0x0330, "SiS", sis_probe },
    { 0x1039, 0x5300, 0x5300, "SiS", sis_probe },
    { 0x1039, 0x5315, 0x5315, "SiS", sis_probe },
    { 0x1039, 0x6300, 0x6300, "SiS", sis_probe },
    { 0x1039, 0x6306, 0x6306, "SiS", sis_probe },
    { 0x1039, 0x6325, 0x6326, "SiS", sis_probe },
    { 0x1039, 0x6330, 0x6330, "SiS", sis_probe },
    { 0x10de, 0x0020, 0x002f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0040, 0x004f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0090, 0x009f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x00a0, 0x00a0, "NVIDIA", nvidia_probe },
    { 0x10de, 0x00c0, 0x00cf, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0100, 0x011f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0120, 0x012f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0140, 0x018f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x01a0, 0x01af, "NVIDIA", nvidia_probe },
    { 0x10de, 0x01d0, 0x01df, "NVIDIA", nvidia_probe },
    { 0x10de, 0x01f0, 0x01ff, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0200, 0x022f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0240, 0x025f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0280, 0x029f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0300, 0x034f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x0390, 0x039f, "NVIDIA", nvidia_probe },
    { 0x10de, 0x03d0, 0x03df, "NVIDIA", nvidia_probe },
    { 0x10ea, 0x2000, 0x2000, "IGS CyberPro", cyberpro_probe },
    { 0x10ea, 0x2010, 0x2010, "IGS CyberPro", cyberpro_probe },
    { 0x10ea, 0x5000, 0x5000, "IGS CyberPro", cyberpro_probe },
    { 0x1106, 0x1122, 0x1122, "VIA UniChrome", via_probe },
    { 0x1106, 0x3108, 0x3108, "VIA UniChrome", via_probe },
    { 0x1106, 0x3118, 0x3118, "VIA UniChrome", via_probe },
    { 0x1106, 0x3122, 0x3122, "VIA UniChrome", via_probe },
    { 0x1106, 0x3157, 0x3157, "VIA UniChrome", via_probe },
    { 0x1106, 0x3225, 0x3225, "VIA UniChrome", via_probe },
    { 0x1106, 0x3230, 0x3230, "VIA UniChrome", via_probe },
    { 0x1106, 0x3343, 0x3344, "VIA UniChrome", via_probe },
    { 0x1106, 0x3371, 0x3371, "VIA UniChrome", via_probe },
    { 0x1106, 0x5122, 0x5122, "VIA UniChrome", via_probe },
    { 0x1106, 0x7122, 0x7122, "VIA UniChrome", via_probe },
    { 0x1106, 0x7205, 0x7205, "VIA UniChrome", via_probe },
    { 0x1163, 0x0001, 0x0001, "Rendition Verite", verite_probe },
    { 0x1163, 0x2000, 0x2000, "Rendition Verite", verite_probe },
    { 0x121a, 0x0003, 0x0005, "3dfx", banshee_probe },
    { 0x121a, 0x0009, 0x0009, "3dfx", banshee_probe },
    { 0x1234, 0x1111, 0x1111, "Bochs", bochs_probe },
    { 0x12d2, 0x0018, 0x0019, "NVIDIA", nvidia_probe },
    { 0x18ca, 0x0020, 0x0020, "XGI", sis_probe },
    { 0x18ca, 0x0040, 0x0040, "XGI", sis_probe },
    { 0x5333, 0x5631, 0x5631, "S3", s3_probe },
    { 0x5333, 0x8811, 0x8812, "S3", s3_probe },
    { 0x5333, 0x8814, 0x8814, "S3", s3_probe },
    { 0x5333, 0x883d, 0x883d, "S3", s3_probe },
    { 0x5333, 0x8901, 0x8901, "S3", s3_probe },
    { 0x5333, 0x8904, 0x8904, "S3", s3_probe },
    { 0x5333, 0x8a01, 0x8a01, "S3", s3_probe },
    { 0x5333, 0x8a10, 0x8a13, "S3", s3_probe },
    { 0x5333, 0x8a20, 0x8a22, "S3", s3_probe },
    { 0x5333, 0x8a25, 0x8a26, "S3", s3_probe },
    { 0x5333, 0x8c01, 0x8c01, "S3", s3_probe },
    { 0x5333, 0x8c10, 0x8c13, "S3", s3_probe },
    { 0x5333, 0x8c22, 0x8c22, "S3", s3_probe },
    { 0x5333, 0x8c24, 0x8c24, "S3", s3_probe },
    { 0x5333, 0x8c26, 0x8c26, "S3", s3_probe },
    { 0x5333, 0x8c2a, 0x8c2f, "S3", s3_probe },
    { 0x5333, 0x8d01, 0x8d04, "S3", s3_probe },
    { 0x5333, 0x9102, 0x9102, "S3", s3_probe },
    { 0x8086, 0x7800, 0x7800, "Intel i740", chips_probe },
    { 0x8086, 0x1102, 0x1102, "Intel", intel_probe },
    { 0x8086, 0x1112, 0x1112, "Intel", intel_probe },
    { 0x8086, 0x1132, 0x1132, "Intel", intel_probe },
    { 0x8086, 0x2562, 0x2562, "Intel", intel_probe },
    { 0x8086, 0x2572, 0x2572, "Intel", intel_probe },
    { 0x8086, 0x2582, 0x2582, "Intel", intel_probe },
    { 0x8086, 0x2592, 0x2592, "Intel", intel_probe },
    { 0x8086, 0x2772, 0x2772, "Intel", intel_probe },
    { 0x8086, 0x27a2, 0x27a2, "Intel", intel_probe },
    { 0x8086, 0x27ae, 0x27ae, "Intel", intel_probe },
    { 0x8086, 0x29a2, 0x29a2, "Intel", intel_probe },
    { 0x8086, 0x2a02, 0x2a02, "Intel", intel_probe },
    { 0x8086, 0x3577, 0x3577, "Intel", intel_probe },
    { 0x8086, 0x3582, 0x3582, "Intel", intel_probe },
    { 0x8086, 0x358e, 0x358e, "Intel", intel_probe },
    { 0x8086, 0x7121, 0x7121, "Intel", intel_probe },
    { 0x8086, 0x7123, 0x7123, "Intel", intel_probe },
    { 0x8086, 0x7125, 0x7125, "Intel", intel_probe }
};

static void
pci_scan_callback(uint8_t this_bus, uint8_t this_dev, uint8_t this_func,
                  uint16_t ven_id, uint16_t dev_id)
{
    int i;

    bus  = this_bus;
    dev  = this_dev;
    func = this_func;

    /* Ignore anything that is not a video card, noting that
       secondary cards can have a non-VGA display class. */
    if ((pci_readb(bus, dev, func, 0x0b) != 0x03) && pci_readw(bus, dev, func, 0x0a) != 0x0001)
        return;

    for (i = 0; i < (sizeof(cards) / sizeof(cards[0])); i++) {
        if ((ven_id == cards[i].ven_id) && (dev_id >= cards[i].dev_first) && (dev_id <= cards[i].dev_last))
            break;
    }

    printf("\nFound %s video card [%04X:%04X] at bus %02X device %02X function %d\n",
           (i < (sizeof(cards) / sizeof(cards[0]))) ? cards[i].name : "unknown", ven_id, dev_id, bus, dev, func);
    if (i < (sizeof(cards) / sizeof(cards[0]))) {
        bus_index = 0;
        cards[i].probe(dev_id);
    } else {
        printf("Direct access is not supported on this card.\n");
    }
}

static int
run(int mode)
{
    if (mode == 'a') {
        printf("Listing monitors which are not connected is available only in Windows.\n");
        return 1;
    }

    /* Try VBE. */
    if ((mode != 'd') && !vbe_probe() && !mode)
        mode = 'd';

    /* Try direct access. */
    if ((mode == 'd') && pci_init()) {
        pci_scan_bus(0, pci_scan_callback);
        if (!found)
            printf("\nNo EDID data was found.\n");
    }

    return !found;
}
#endif

int
main(int argc, char **argv)
{
    int mode = 0;

    /* Disable stdout buffering. */
    term_unbuffer_stdout();

    /* Parse parameters. */
    if (argc > 1) {
        if ((argv[1][0] == '-') || (argv[1][0] == '/'))
            mode = argv[1][1] | 0x20;
        if ((argc > 2) || ((mode != 'v') && (mode != 'd') && (mode != 'a')) || argv[1][2]) {
#ifdef _WIN32
            printf("EDIDDUMP [-a]\n");
            printf("∟ Dump EDID data obtained by Windows from connected monitors. Specify -a to\n");
            printf("  include monitors which are not currently connected.\n");
#else
            printf("EDIDDUMP [-v|-d]\n");
            printf("∟ Dump monitor EDID data. Specify -v to only try VBE, or -d to only try direct\n");
            printf("  video card access. By default, direct access is only tried if VBE fails.\n");
#endif
            return 1;
        }
    }

    return run(mode);
}
