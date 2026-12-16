/**
 * cbi-tool.c — Read/write Chrome EC CBI values via /dev/cros_ec
 *
 * Minimal standalone tool derived from ChromeOS platform/ectool.
 * No build system dependencies — just compile with:
 *   gcc -o cbi-tool cbi-tool.c
 *
 * Usage:
 *   sudo ./cbi-tool get <tag>         # Read CBI tag (e.g., 6 = fw_config)
 *   sudo ./cbi-tool set <tag> <value> <size>  # Write value to CBI tag
 *
 * For fw_config (tag 6) bit 5:
 *   sudo ./cbi-tool get 6            # Read current value
 *   sudo ./cbi-tool set 6 <val|32> 4  # Set bit 5
 *
 * Uses /dev/cros_ec ioctl (CROS_EC_DEV_IOCXCMD), compatible with
 * upstream Linux kernel cros_ec driver. No LPC port I/O needed.
 *
 * EC command codes and struct definitions from:
 *   include/ec_commands.h in chromium.googlesource.com/chromiumos/platform/ec
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>

/* ────────────────────────────────────────── */
/* Kernel ioctl interface — from cros_ec_dev.h */
/* ────────────────────────────────────────── */

#define CROS_EC_DEV_NAME  "cros_ec"
#define CROS_EC_DEV_VERSION "1.0.0"

/* Old ioctl format (kernel < 4.4) */
struct cros_ec_command_v1 {
    uint32_t version;
    uint32_t command;
    uint8_t *outdata;
    uint32_t outsize;
    uint8_t *indata;
    uint32_t insize;
    uint32_t result;
};

/* New ioctl format (kernel >= 4.4, upstream 4.0+) */
struct cros_ec_command_v2 {
    uint32_t version;
    uint32_t command;
    uint32_t outsize;
    uint32_t insize;
    uint32_t result;
    uint8_t data[0];
};

/* v1: legacy interface, magic ':' (0x3A), _IOW (struct contains in/out pointers) */
#define CROS_EC_DEV_IOCXCMD   _IOW(':', 0, struct cros_ec_command_v1)
/* v2: upstream interface, magic 0xEC, _IOWR (data buffer is in the struct) */
#define CROS_EC_DEV_IOCXCMD_V2 _IOWR(0xEC, 0, struct cros_ec_command_v2)

/* ────────────────────────────────────────── */
/* EC command codes — from ec_commands.h      */
/* ────────────────────────────────────────── */

/* Get/set CrOS Board Info */
#define EC_CMD_GET_CROS_BOARD_INFO  0x011F
#define EC_CMD_SET_CROS_BOARD_INFO  0x0120

/* Protocol version used by LPC v3 and dev interface */
#define EC_HOST_REQUEST_VERSION     3

/* Error codes from the EC */
#define EC_RES_SUCCESS              0
#define EC_RES_INVALID_COMMAND      1
#define EC_RES_ERROR                2
#define EC_RES_INVALID_PARAM        3
#define EC_RES_ACCESS_DENIED        4
#define EC_RES_INVALID_RESPONSE     5
#define EC_RES_INVALID_VERSION      6
#define EC_RES_INVALID_CHECKSUM     7
#define EC_RES_IN_PROGRESS          8
#define EC_RES_UNAVAILABLE          9
#define EC_RES_TIMEOUT              10
#define EC_RES_OVERFLOW             11
#define EC_RES_INVALID_HEADER       12
#define EC_RES_REQUEST_TRUNCATED    13
#define EC_RES_RESPONSE_TOO_BIG     14
#define EC_RES_BUS_ERROR            15
#define EC_RES_BUSY                 16
#define EC_RES_INVALID_HEADER_VERSION 17
#define EC_RES_INVALID_HEADER_CRC   18
#define EC_RES_INVALID_DATA_CRC     19
#define EC_RES_DUP_UNAVAILABLE      20

/* ────────────────────────────────────────── */
/* CBI tag enum                               */
/* ────────────────────────────────────────── */
enum cbi_data_tag {
    CBI_TAG_BOARD_VERSION = 0,
    CBI_TAG_OEM_ID = 1,
    CBI_TAG_SKU_ID = 2,
    CBI_TAG_DRAM_PART_NUM = 3,
    CBI_TAG_OEM_NAME = 4,
    CBI_TAG_MODEL_ID = 5,
    CBI_TAG_FW_CONFIG = 6,
    CBI_TAG_PCB_SUPPLIER = 7,
    CBI_TAG_SSFC = 8,
    CBI_TAG_REWORK_ID = 9,
    CBI_TAG_FACTORY_CALIBRATION_DATA = 10,
    CBI_TAG_COMMON_CONTROL = 11,
    CBI_TAG_BATTERY_CONFIG = 12,
};

/* ────────────────────────────────────────── */
/* CBI command structures                     */
/* ────────────────────────────────────────── */

struct ec_params_get_cbi {
    uint32_t tag;
    uint32_t flag;
} __attribute__((aligned(4)));

struct ec_params_set_cbi {
    uint32_t tag;
    uint32_t flag;
    uint32_t size;
    uint8_t data[256];
} __attribute__((packed));

/* Max I/O buffer size for protocol v2 fallback */
#define EC_PROTO2_MAX_PARAM_SIZE 0xFC

/* ────────────────────────────────────────── */
/* Error helpers                              */
/* ────────────────────────────────────────── */

static const char *strresult(int i)
{
    static const char *meanings[] = {
        "SUCCESS", "INVALID_COMMAND", "ERROR", "INVALID_PARAM",
        "ACCESS_DENIED", "INVALID_RESPONSE", "INVALID_VERSION",
        "INVALID_CHECKSUM", "IN_PROGRESS", "UNAVAILABLE",
        "TIMEOUT", "OVERFLOW", "INVALID_HEADER", "REQUEST_TRUNCATED",
        "RESPONSE_TOO_BIG", "BUS_ERROR", "BUSY",
        "INVALID_HEADER_VERSION", "INVALID_HEADER_CRC",
        "INVALID_DATA_CRC", "DUP_UNAVAILABLE",
    };
    if (i < 0 || i >= (int)(sizeof(meanings)/sizeof(meanings[0])))
        return "<unknown>";
    return meanings[i];
}

/* ────────────────────────────────────────── */
/* EC communication via /dev/cros_ec          */
/* ────────────────────────────────────────── */

static int fd = -1;

static int ec_command_v1(int cmd, int version,
                         const void *outdata, int outsize,
                         void *indata, int insize)
{
    struct cros_ec_command_v1 s_cmd = {
        .command = cmd,
        .version = version,
        .result = 0xff,
        .outsize = outsize,
        .outdata = (uint8_t *)outdata,
        .insize = insize,
        .indata = (uint8_t *)indata,
    };
    int r = ioctl(fd, CROS_EC_DEV_IOCXCMD, &s_cmd);
    if (r < 0) {
        fprintf(stderr, "ioctl v1 failed: errno %d (%s), EC result %d (%s)\n",
                errno, strerror(errno), s_cmd.result,
                strresult(s_cmd.result));
        if (errno == EAGAIN && s_cmd.result == EC_RES_IN_PROGRESS) {
            s_cmd.command = EC_CMD_GET_CROS_BOARD_INFO; /* resend not needed for CBI */
        }
    }
    if (r >= 0 && s_cmd.result != EC_RES_SUCCESS)
        return -1000 - s_cmd.result;
    return r;
}

static int ec_command_v2(int cmd, int version,
                         const void *outdata, int outsize,
                         void *indata, int insize)
{
    int bufsize = sizeof(struct cros_ec_command_v2) +
                  (outsize > insize ? outsize : insize);
    struct cros_ec_command_v2 *s_cmd = malloc(bufsize);
    if (!s_cmd) return -1;

    s_cmd->command = cmd;
    s_cmd->version = version;
    s_cmd->result = 0xff;
    s_cmd->outsize = outsize;
    s_cmd->insize = insize;
    if (outdata && outsize > 0)
        memcpy(s_cmd->data, outdata, outsize);

    int r = ioctl(fd, CROS_EC_DEV_IOCXCMD_V2, s_cmd);
    if (r < 0) {
        fprintf(stderr, "ioctl v2 failed: errno %d (%s), EC result %d (%s)\n",
                errno, strerror(errno), s_cmd->result,
                strresult(s_cmd->result));
        free(s_cmd);
        return r;
    }
    if (r > 0 && indata && insize > 0)
        memcpy(indata, s_cmd->data, r < insize ? r : insize);
    if (s_cmd->result != EC_RES_SUCCESS) {
        free(s_cmd);
        return -1000 - s_cmd->result;
    }
    int ret = r;
    free(s_cmd);
    return ret;
}

/* Use v2 by default, fall back to v1 on ENOTTY */
static int (*ec_command)(int cmd, int version,
                          const void *outdata, int outsize,
                          void *indata, int insize) = NULL;

static int init_cros_ec(void)
{
    char device[64] = "/dev/";
    strncat(device, CROS_EC_DEV_NAME, sizeof(device) - 6);

    fd = open(device, O_RDWR);
    if (fd < 0) {
        perror("open /dev/cros_ec");
        return 1;
    }

    /* Version check */
    char version[80] = {0};
    int r = read(fd, version, sizeof(version) - 1);
    if (r <= 0) {
        fprintf(stderr, "Failed to read EC version\n");
        close(fd);
        return 2;
    }
    version[r] = '\0';
    char *nl = strchr(version, '\n');
    if (nl) *nl = '\0';
    if (strcmp(version, CROS_EC_DEV_VERSION) != 0) {
        fprintf(stderr, "EC version mismatch: got '%s', expected '%s'\n",
                version, CROS_EC_DEV_VERSION);
        close(fd);
        return 3;
    }

    /* Probe for v2 ioctl */
    struct cros_ec_command_v1 probe = {
        .command = 0x0001, /* EC_CMD_HELLO */
        .result = 0xff,
        .outsize = 0,
        .insize = 0,
    };
    r = ioctl(fd, CROS_EC_DEV_IOCXCMD, &probe);
    if (r < 0 && errno == ENOTTY) {
        ec_command = ec_command_v2;
    } else {
        ec_command = ec_command_v1;
        /* For v1, we need to reopen since probe may have dirtied state */
        close(fd);
        fd = open(device, O_RDWR);
        if (fd < 0) {
            perror("reopen /dev/cros_ec");
            return 1;
        }
    }

    return 0;
}

/* ────────────────────────────────────────── */
/* Main: CBI get/set                          */
/* ────────────────────────────────────────── */

static void usage(void)
{
    fprintf(stderr,
        "Usage: cbi-tool get <tag>\n"
        "       cbi-tool set <tag> <value> <size>\n"
        "\n"
        "CBI tags:\n"
        "  0  BOARD_VERSION    1  OEM_ID\n"
        "  2  SKU_ID           3  DRAM_PART_NUM\n"
        "  4  OEM_NAME         5  MODEL_ID\n"
        "  6  FW_CONFIG        7  PCB_SUPPLIER\n"
        "  8  SSFC             9  REWORK_ID\n"
        "\n"
        "Example (set fw_config bit 5):\n"
        "  sudo cbi-tool get 6\n"
        "  sudo cbi-tool set 6 <current|32> 4\n"
    );
}

int main(int argc, char *argv[])
{
    if (argc < 3) {
        usage();
        return 1;
    }

    int tag = atoi(argv[2]);
    if (tag < 0 || tag > 12) {
        fprintf(stderr, "Invalid tag: %d (must be 0-12)\n", tag);
        return 1;
    }

    if (init_cros_ec() != 0) {
        fprintf(stderr,
            "Failed to initialize /dev/cros_ec.\n"
            "Try: lsmod | grep cros_ec; dmesg | grep cros\n");
        return 1;
    }

    if (strcmp(argv[1], "get") == 0) {
        struct ec_params_get_cbi p = { .tag = tag, .flag = 0 };
        uint8_t buf[256] = {0};

        int rv = ec_command(EC_CMD_GET_CROS_BOARD_INFO, 0,
                           &p, sizeof(p), buf, sizeof(buf));
        if (rv < 0) {
            fprintf(stderr, "CBI get failed: %d\n", rv);
            close(fd);
            return 1;
        }

        printf("Tag %d: as uint64: ", tag);
        uint64_t val = 0;
        for (int i = 0; i < rv && i < 8; i++)
            val |= (uint64_t)buf[i] << (i * 8);
        printf("%llu (0x%llx)\n", (unsigned long long)val,
               (unsigned long long)val);
        printf("Raw bytes (%d): ", rv);
        for (int i = 0; i < rv; i++)
            printf("%02x ", buf[i]);
        printf("\n");
        printf("Binary: ");
        for (int i = 0; i < rv; i++) {
            for (int b = 0; b < 8; b++)
                printf("%d", (buf[i] >> b) & 1);
            printf(" ");
        }
        printf("\n");

    } else if (strcmp(argv[1], "set") == 0) {
        if (argc < 5) {
            fprintf(stderr, "Usage: cbi-tool set <tag> <value> <size>\n");
            close(fd);
            return 1;
        }

        uint64_t value = strtoull(argv[3], NULL, 0);
        int size = atoi(argv[4]);
        if (size < 1 || size > 8) {
            fprintf(stderr, "Size must be 1-8 (got %d)\n", size);
            close(fd);
            return 1;
        }

        struct ec_params_set_cbi p = {0};
        p.tag = tag;
        p.flag = 0;
        p.size = size;
        for (int i = 0; i < size; i++)
            p.data[i] = (value >> (i * 8)) & 0xff;

        int rv = ec_command(EC_CMD_SET_CROS_BOARD_INFO, 0,
                           &p, sizeof(p.tag) + sizeof(p.flag) + sizeof(p.size) + size,
                           NULL, 0);
        if (rv < 0) {
            fprintf(stderr, "CBI set failed: %d\n", rv);
            fprintf(stderr, "Make sure: 1) wp=on is NOT active, 2) you have root\n");
            close(fd);
            return 1;
        }

        printf("Successfully wrote tag %d = %llu (0x%llx), size=%d\n",
               tag, (unsigned long long)value,
               (unsigned long long)value, size);
        printf("Reboot for the change to take effect.\n");

    } else {
        usage();
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}
