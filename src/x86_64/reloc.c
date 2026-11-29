#ifdef __cplusplus
#   error "This file is C, not C++."
#endif

#include <stdbool.h>
#include <stdint.h>
#include <efi/efidef.h>
#include <efi/efierr.h>

#include "../elf.h"

// A relocation target need not be aligned (a pointer in a packed structure),
// and not every processor can store a word at an unaligned address. It may
// hold an object of any type, hence __may_alias__.
struct unaligned_addr {
    uint64_t value;
} __attribute__((__packed__, __may_alias__));

// The convention _start calls this with, whatever the user's compiler flags.
// _start hands its status to the firmware unchanged.
__attribute__((__ms_abi__)) efi_status picoefi_relocate(
    uintptr_t image_base,
    const struct elf64_dyn *dynamic,
    uintptr_t data_start,
    uintptr_t data_end
);

// This runs before the image is relocated, so it depends on no relocated
// value: no function pointers, no initialised pointers, no calls, and no
// tables, which compilers make for a switch or for a chain of comparisons of
// one value.
__attribute__((__ms_abi__)) efi_status picoefi_relocate(
    uintptr_t image_base,
    const struct elf64_dyn *dynamic,
    uintptr_t data_start,
    uintptr_t data_end
) {
    bool has_table = false;
    bool has_size = false;
    bool has_entry_size = false;
    bool has_relr_table = false;
    bool has_relr_size = false;
    bool has_relr_entry_size = false;
    uint64_t table = 0;
    uint64_t size = 0;
    uint64_t entry_size = 0;
    uint64_t relr_table = 0;
    uint64_t relr_size = 0;
    uint64_t relr_entry_size = 0;
    uint64_t data_lo;
    uint64_t data_hi;
    uint64_t next;
    uint64_t offset;
    uint64_t other_offset;
    uint64_t last = 0;

    // _start passes the bounds of the data, which is all that relocations may
    // change.
    if (data_start < image_base || data_end < data_start
     || (uintptr_t)dynamic < data_start || (uintptr_t)dynamic > data_end
     || ((uintptr_t)dynamic & (__alignof__(struct elf64_dyn) - 1)) != 0) {
        return EFI_LOAD_ERROR;
    }
    data_lo = data_start - image_base;
    data_hi = data_end - image_base;

    for (; ; dynamic++) {
        // Read anew by every test, so that the tests cannot become a jump
        // table.
        volatile int64_t tag;

        // DT_NULL must come before the data ends.
        if (data_end - (uintptr_t)dynamic < sizeof(struct elf64_dyn)) {
            return EFI_LOAD_ERROR;
        }
        tag = dynamic->d_tag;
        if (tag == DT_NULL) {
            break;
        }
        if (tag == DT_RELA && !has_table) {
            table = dynamic->d_un.d_ptr;
            has_table = true;
        } else if (tag == DT_RELASZ && !has_size) {
            size = dynamic->d_un.d_val;
            has_size = true;
        } else if (tag == DT_RELAENT && !has_entry_size) {
            entry_size = dynamic->d_un.d_val;
            has_entry_size = true;
        } else if (tag == DT_RELR && !has_relr_table) {
            relr_table = dynamic->d_un.d_ptr;
            has_relr_table = true;
        } else if (tag == DT_RELRSZ && !has_relr_size) {
            relr_size = dynamic->d_un.d_val;
            has_relr_size = true;
        } else if (tag == DT_RELRENT && !has_relr_entry_size) {
            relr_entry_size = dynamic->d_un.d_val;
            has_relr_entry_size = true;
        } else if (tag == DT_PLTRELSZ) {
            // LLD 7 and 8 give a PLT table even where it is empty.
            if (dynamic->d_un.d_val != 0) {
                return EFI_LOAD_ERROR;
            }
        } else if (tag != DT_RELACOUNT && tag != DT_HASH && tag != DT_GNU_HASH
                && tag != DT_STRTAB && tag != DT_SYMTAB && tag != DT_STRSZ
                && tag != DT_SYMENT && tag != DT_PLTGOT && tag != DT_DEBUG
                && tag != DT_SYMBOLIC && tag != DT_BIND_NOW && tag != DT_FLAGS
                && tag != DT_FLAGS_1 && tag != DT_INIT && tag != DT_FINI
                && tag != DT_INIT_ARRAY && tag != DT_INIT_ARRAYSZ && tag != DT_FINI_ARRAY
                && tag != DT_FINI_ARRAYSZ && tag != DT_PREINIT_ARRAY && tag != DT_PREINIT_ARRAYSZ
                && tag != DT_JMPREL && tag != DT_PLTREL) {
            // Any other tag, or a table given twice, may mean relocations not
            // applied here.
            return EFI_LOAD_ERROR;
        }
    }

    // Either table may be left out, but not in part, and must lie aligned
    // before the data.
    if (has_table != has_size || has_table != has_entry_size
     || (has_table
      && (entry_size != sizeof(struct elf64_rela) || size > data_lo || table > data_lo - size
       || ((image_base + table) & (__alignof__(struct elf64_rela) - 1)) != 0))) {
        return EFI_LOAD_ERROR;
    }
    if (has_relr_table != has_relr_size || has_relr_table != has_relr_entry_size
     || (has_relr_table
      && (relr_entry_size != sizeof(uint64_t)
       || relr_size > data_lo
       || relr_table > data_lo - relr_size
       || ((image_base + relr_table) & (__alignof__(uint64_t) - 1)) != 0))) {
        return EFI_LOAD_ERROR;
    }

    // Every entry is checked before any is applied, so that a refused image is
    // left as it was.
    if (has_table) {
        next = data_lo;
        for (offset = 0; size - offset >= entry_size; offset += entry_size) {
            const struct elf64_rela *entry = (const struct elf64_rela *)(image_base + table
                                                                       + offset);
            uint64_t type = ELF64_R_TYPE(entry->r_info);

            if (type == R_X86_64_NONE) {
                continue;
            }
            // Relative only, each in the data and after the last, as linkers
            // sort them.
            if (type != R_X86_64_RELATIVE || ELF64_R_SYM(entry->r_info) != 0
             || entry->r_offset < next || entry->r_offset > data_hi - sizeof(uint64_t)) {
                return EFI_LOAD_ERROR;
            }
            next = entry->r_offset + sizeof(uint64_t);
        }
        // A partial last entry, found without a division, which may be a
        // library call.
        if (offset != size) {
            return EFI_LOAD_ERROR;
        }
    }
    // An even RELR entry is the address of a word to relocate, and an odd one
    // is a bitmap of the words after the last that an entry covered, bit n
    // standing for the nth. Nor may a word overlap the other table's, which is
    // walked alongside.
    if (has_relr_table) {
        next = data_lo;
        other_offset = 0;
        for (offset = 0; relr_size - offset >= relr_entry_size; offset += relr_entry_size) {
            uint64_t entry = *(const uint64_t *)(image_base + relr_table + offset);
            uint64_t word;
            uint64_t bits;

            if ((entry & 1) == 0) {
                word = entry;
                bits = 1;
                last = entry;
            } else {
                // A bitmap carries on from an address in the data, so it
                // cannot come first.
                if (offset == 0 || last >= data_hi) {
                    return EFI_LOAD_ERROR;
                }
                word = last + sizeof(uint64_t);
                bits = entry >> 1;
                last += (sizeof(uint64_t) * 8 - 1) * sizeof(uint64_t);
            }
            for (; bits != 0; bits >>= 1, word += sizeof(uint64_t)) {
                if ((bits & 1) == 0) {
                    continue;
                }
                if (word < next || word > data_hi - sizeof(uint64_t)) {
                    return EFI_LOAD_ERROR;
                }
                next = word + sizeof(uint64_t);
                for (; has_table && size - other_offset >= entry_size;
                     other_offset += entry_size) {
                    const struct elf64_rela *other = (const struct elf64_rela *)(image_base + table
                                                                               + other_offset);

                    if (ELF64_R_TYPE(other->r_info) != R_X86_64_NONE
                     && other->r_offset + sizeof(uint64_t) > word) {
                        if (other->r_offset < next) {
                            return EFI_LOAD_ERROR;
                        }
                        break;
                    }
                }
            }
        }
        if (offset != relr_size) {
            return EFI_LOAD_ERROR;
        }
    }

    if (has_table) {
        for (offset = 0; size - offset >= entry_size; offset += entry_size) {
            const struct elf64_rela *entry = (const struct elf64_rela *)(image_base + table
                                                                       + offset);

            if (ELF64_R_TYPE(entry->r_info) == R_X86_64_RELATIVE) {
                struct unaligned_addr *target = (struct unaligned_addr *)(image_base
                                                                        + entry->r_offset);

                target->value = image_base + (uintptr_t)entry->r_addend;
            }
        }
    }
    if (has_relr_table) {
        for (offset = 0; relr_size - offset >= relr_entry_size; offset += relr_entry_size) {
            uint64_t entry = *(const uint64_t *)(image_base + relr_table + offset);
            uint64_t word;
            uint64_t bits;

            if ((entry & 1) == 0) {
                word = entry;
                bits = 1;
                last = entry;
            } else {
                word = last + sizeof(uint64_t);
                bits = entry >> 1;
                last += (sizeof(uint64_t) * 8 - 1) * sizeof(uint64_t);
            }
            for (; bits != 0; bits >>= 1, word += sizeof(uint64_t)) {
                if ((bits & 1) != 0) {
                    struct unaligned_addr *target = (struct unaligned_addr *)(image_base + word);

                    target->value += image_base;
                }
            }
        }
    }
    return EFI_SUCCESS;
}
