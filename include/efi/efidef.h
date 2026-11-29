#ifndef EFI_EFIDEF_H
#define EFI_EFIDEF_H 1

#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 199901L)
#   error "PicoEFI needs C99 or later."
#endif

#include <stddef.h>
#include <stdint.h>

#if !defined(__x86_64__) && !defined(__amd64__) && !defined(__i386__) && !defined(__aarch64__) \
 && !defined(__arm__) && !defined(__riscv) && !defined(__loongarch__)
#   error "PicoEFI does not support the target architecture."
#endif

#ifndef EFI_API
#   if defined(__x86_64__) || defined(__amd64__)
#       define EFI_API __attribute__((__ms_abi__))
#   elif defined(__i386__)
        // Plain cdecl, whatever -mrtd or -mregparm the rest of the program
        // uses. regparm(0) comes first: Clang 9 crashes on the other order
        // when a macro supplies it.
#       define EFI_API __attribute__((__regparm__(0), __cdecl__))
#   elif defined(__arm__)
        // Base standard: floating-point values go in core registers, whatever
        // the program's float ABI.
#       define EFI_API __attribute__((__pcs__("aapcs")))
#   else
        // The platform's standard calling convention is the UEFI one.
#       define EFI_API
#   endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__SIZEOF_INT128__)
__extension__ typedef __int128 efi_int128;
__extension__ typedef unsigned __int128 efi_uint128;
#else
// No 128-bit integer type on 32-bit targets.
typedef struct {
    uint64_t lo;
    uint64_t hi;
} __attribute__((__aligned__(16))) efi_int128;

typedef struct {
    uint64_t lo;
    uint64_t hi;
} __attribute__((__aligned__(16))) efi_uint128;
#endif

typedef size_t efi_status;

#define EFI_ERROR_MASK (~((efi_status)-1 >> 1))
#define EFI_ERR(a) ((efi_status)(EFI_ERROR_MASK | (a)))
#define EFI_ERR_OEM(a) ((efi_status)(~((efi_status)-1 >> 2) | (a)))

typedef void *efi_handle;
typedef void *efi_event;
typedef uint64_t efi_lba;
typedef size_t efi_tpl;

struct efi_mac_address {
    uint8_t addr[32];
};

struct efi_ipv4_address {
    uint8_t addr[4];
};

struct efi_ipv6_address {
    uint8_t addr[16];
};

union efi_ip_address {
    uint32_t addr[4];
    struct efi_ipv4_address v4;
    struct efi_ipv6_address v6;
};

// Natural 4-byte alignment: the specification's 64-bit boundary is about
// buffers, not the type.
struct efi_guid {
    uint32_t data1;
    uint16_t data2;
    uint16_t data3;
    uint8_t data4[8];
};

struct efi_time {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint8_t pad1;
    uint32_t nanosecond;
    int16_t time_zone;
    uint8_t daylight;
    uint8_t pad2;
};

#define EFI_TIME_ADJUST_DAYLIGHT 0x01
#define EFI_TIME_IN_DAYLIGHT 0x02

#define EFI_UNSPECIFIED_TIMEZONE 0x07ff

typedef uint64_t efi_physical_address;
typedef uint64_t efi_virtual_address;

#define EFI_ALLOCATE_ANY_PAGES ((uint32_t)0)
#define EFI_ALLOCATE_MAX_ADDRESS ((uint32_t)1)
#define EFI_ALLOCATE_ADDRESS ((uint32_t)2)
#define EFI_MAX_ALLOCATE_TYPE ((uint32_t)3)

#define EFI_RESERVED_MEMORY_TYPE ((uint32_t)0)
#define EFI_LOADER_CODE ((uint32_t)1)
#define EFI_LOADER_DATA ((uint32_t)2)
#define EFI_BOOT_SERVICES_CODE ((uint32_t)3)
#define EFI_BOOT_SERVICES_DATA ((uint32_t)4)
#define EFI_RUNTIME_SERVICES_CODE ((uint32_t)5)
#define EFI_RUNTIME_SERVICES_DATA ((uint32_t)6)
#define EFI_CONVENTIONAL_MEMORY ((uint32_t)7)
#define EFI_UNUSABLE_MEMORY ((uint32_t)8)
#define EFI_ACPI_RECLAIM_MEMORY ((uint32_t)9)
#define EFI_ACPI_MEMORY_NVS ((uint32_t)10)
#define EFI_MEMORY_MAPPED_IO ((uint32_t)11)
#define EFI_MEMORY_MAPPED_IO_PORT_SPACE ((uint32_t)12)
#define EFI_PAL_CODE ((uint32_t)13)
#define EFI_PERSISTENT_MEMORY ((uint32_t)14)
#define EFI_UNACCEPTED_MEMORY_TYPE ((uint32_t)15)
#define EFI_MAX_MEMORY_TYPE ((uint32_t)16)

#define EFI_MEMORY_UC 0x0000000000000001
#define EFI_MEMORY_WC 0x0000000000000002
#define EFI_MEMORY_WT 0x0000000000000004
#define EFI_MEMORY_WB 0x0000000000000008
#define EFI_MEMORY_UCE 0x0000000000000010
#define EFI_MEMORY_WP 0x0000000000001000
#define EFI_MEMORY_RP 0x0000000000002000
#define EFI_MEMORY_XP 0x0000000000004000
#define EFI_MEMORY_NV 0x0000000000008000
#define EFI_MEMORY_MORE_RELIABLE 0x0000000000010000
#define EFI_MEMORY_RO 0x0000000000020000
#define EFI_MEMORY_SP 0x0000000000040000
#define EFI_MEMORY_CPU_CRYPTO 0x0000000000080000
#define EFI_MEMORY_HOT_PLUGGABLE 0x0000000000100000
#define EFI_MEMORY_RUNTIME 0x8000000000000000
#define EFI_MEMORY_ISA_VALID 0x4000000000000000
#define EFI_MEMORY_ISA_MASK 0x0ffff00000000000

#define EFI_MEMORY_DESCRIPTOR_VERSION 1

struct efi_memory_descriptor {
    uint32_t type;
    efi_physical_address physical_start;
    efi_virtual_address virtual_start;
    uint64_t number_of_pages;
    uint64_t attribute;
};

// UEFI aligns 64-bit fields to 8 bytes, which the IA-32 ABI does only with
// -malign-double.
#if (defined(__cplusplus) && __cplusplus >= 201103L) \
 || (!defined(__cplusplus) && defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L)
static_assert(
    sizeof(struct efi_memory_descriptor) == 40, "Build with -malign-double on IA-32 (32-bit x86)."
);
#elif !defined(__cplusplus) && defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(
    sizeof(struct efi_memory_descriptor) == 40, "Build with -malign-double on IA-32 (32-bit x86)."
);
#endif

#define EFI_OS_INDICATIONS_BOOT_TO_FW_UI 0x0000000000000001
#define EFI_OS_INDICATIONS_TIMESTAMP_REVOCATION 0x0000000000000002
#define EFI_OS_INDICATIONS_FILE_CAPSULE_DELIVERY_SUPPORTED 0x0000000000000004
#define EFI_OS_INDICATIONS_FMP_CAPSULE_SUPPORTED 0x0000000000000008
#define EFI_OS_INDICATIONS_CAPSULE_RESULT_VAR_SUPPORTED 0x0000000000000010
#define EFI_OS_INDICATIONS_START_OS_RECOVERY 0x0000000000000020
#define EFI_OS_INDICATIONS_START_PLATFORM_RECOVERY 0x0000000000000040
#define EFI_OS_INDICATIONS_JSON_CONFIG_DATA_REFRESH 0x0000000000000080

struct efi_managed_network_config_data {
    uint32_t received_queue_timeout_value;
    uint32_t transmit_queue_timeout_value;
    uint16_t protocol_type_filter;
    uint8_t enable_unicast_receive;
    uint8_t enable_multicast_receive;
    uint8_t enable_broadcast_receive;
    uint8_t enable_promiscuous_receive;
    uint8_t flush_queues_on_reset;
    uint8_t enable_receive_timestamps;
    uint8_t disable_background_polling;
};

#define EFI_PAGE_SIZE 4096
#define EFI_PAGE_MASK 0xfff
#define EFI_PAGE_SHIFT 12

// Rounds up without computing a + EFI_PAGE_MASK, which could overflow.
#define EFI_SIZE_TO_PAGES(a) (((a) >> EFI_PAGE_SHIFT) + (((a) & EFI_PAGE_MASK) != 0 ? 1 : 0))

#define EFI_SIGNATURE_16(A, B) ((uint16_t)((uint8_t)(A) | ((uint8_t)(B) << 8)))
#define EFI_SIGNATURE_32(A, B, C, D) \
    ((uint32_t)(EFI_SIGNATURE_16(A, B) | ((uint32_t)EFI_SIGNATURE_16(C, D) << 16)))
#define EFI_SIGNATURE_64(A, B, C, D, E, F, G, H) \
    ((uint64_t)(EFI_SIGNATURE_32(A, B, C, D) | ((uint64_t)EFI_SIGNATURE_32(E, F, G, H) << 32)))

#ifdef __cplusplus
}
#endif

#endif
