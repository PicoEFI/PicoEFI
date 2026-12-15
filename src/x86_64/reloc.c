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
    bool has_plt_table = false;
    bool has_plt_size = false;
    bool has_plt_kind = false;
    bool has_symbols = false;
    bool has_symbol_size = false;
    bool has_relr_table = false;
    bool has_relr_size = false;
    bool has_relr_entry_size = false;
    bool has_previous;
    uint64_t table = 0;
    uint64_t size = 0;
    uint64_t entry_size = 0;
    uint64_t plt_table = 0;
    uint64_t plt_size = 0;
    uint64_t plt_kind = 0;
    uint64_t symbols = 0;
    uint64_t symbol_size = 0;
    uint64_t relr_table = 0;
    uint64_t relr_size = 0;
    uint64_t relr_entry_size = 0;
    uint64_t data_lo;
    uint64_t data_hi;
    uint64_t count = 0;
    uint64_t plt_count = 0;
    uint64_t total;
    uint64_t next;
    uint64_t offset;
    uint64_t i;
    uint64_t run;
    uint64_t run_end;
    uint64_t other;
    uint64_t cursor;
    uint64_t previous = 0;
    uint64_t last = 0;
    const struct elf64_rela *entries;
    const struct elf64_rela *plt_entries;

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
        } else if (tag == DT_JMPREL && !has_plt_table) {
            plt_table = dynamic->d_un.d_ptr;
            has_plt_table = true;
        } else if (tag == DT_PLTRELSZ && !has_plt_size) {
            plt_size = dynamic->d_un.d_val;
            has_plt_size = true;
        } else if (tag == DT_PLTREL && !has_plt_kind) {
            plt_kind = dynamic->d_un.d_val;
            has_plt_kind = true;
        } else if (tag == DT_SYMTAB && !has_symbols) {
            symbols = dynamic->d_un.d_ptr;
            has_symbols = true;
        } else if (tag == DT_SYMENT && !has_symbol_size) {
            symbol_size = dynamic->d_un.d_val;
            has_symbol_size = true;
        } else if (tag == DT_RELR && !has_relr_table) {
            relr_table = dynamic->d_un.d_ptr;
            has_relr_table = true;
        } else if (tag == DT_RELRSZ && !has_relr_size) {
            relr_size = dynamic->d_un.d_val;
            has_relr_size = true;
        } else if (tag == DT_RELRENT && !has_relr_entry_size) {
            relr_entry_size = dynamic->d_un.d_val;
            has_relr_entry_size = true;
        } else if (tag != DT_RELACOUNT && tag != DT_HASH && tag != DT_GNU_HASH
                && tag != DT_STRTAB && tag != DT_STRSZ && tag != DT_PLTGOT
                && tag != DT_DEBUG && tag != DT_SYMBOLIC && tag != DT_BIND_NOW
                && tag != DT_FLAGS && tag != DT_FLAGS_1 && tag != DT_INIT
                && tag != DT_FINI && tag != DT_INIT_ARRAY && tag != DT_INIT_ARRAYSZ
                && tag != DT_FINI_ARRAY && tag != DT_FINI_ARRAYSZ && tag != DT_PREINIT_ARRAY
                && tag != DT_PREINIT_ARRAYSZ && tag != DT_RPATH && tag != DT_RUNPATH) {
            // Any other tag, or a table given twice, may mean relocations not
            // applied here.
            return EFI_LOAD_ERROR;
        }
    }

    // Each table may be left out, but not in part, and must lie aligned before
    // the data. The PLT table may also be empty, as LLD 7 and 8 leave it, or
    // lie within the other, which some linkers count it in, where it is walked
    // as part of that.
    if (has_table != has_size || has_table != has_entry_size
     || (has_table
      && (entry_size != sizeof(struct elf64_rela) || size > data_lo || table > data_lo - size
       || ((image_base + table) & (__alignof__(struct elf64_rela) - 1)) != 0))) {
        return EFI_LOAD_ERROR;
    }
    if (plt_size != 0
     && (!has_plt_table || plt_kind != DT_RELA
      || plt_size > data_lo || plt_table > data_lo - plt_size
      || ((image_base + plt_table) & (__alignof__(struct elf64_rela) - 1)) != 0)) {
        return EFI_LOAD_ERROR;
    }
    if (plt_size != 0 && plt_table < table + size && table < plt_table + plt_size) {
        if (plt_table < table || plt_size > size || plt_table - table > size - plt_size) {
            return EFI_LOAD_ERROR;
        }
        plt_size = 0;
    }
    if (has_relr_table != has_relr_size || has_relr_table != has_relr_entry_size
     || (has_relr_table
      && (relr_entry_size != sizeof(uint64_t)
       || relr_size > data_lo
       || relr_table > data_lo - relr_size
       || ((image_base + relr_table) & (__alignof__(uint64_t) - 1)) != 0))) {
        return EFI_LOAD_ERROR;
    }

    // The entries, counted without a division, which may be a library call. A
    // partial last entry is refused.
    for (offset = 0; size - offset >= sizeof(struct elf64_rela); count++) {
        offset += sizeof(struct elf64_rela);
    }
    if (offset != size) {
        return EFI_LOAD_ERROR;
    }
    for (offset = 0; plt_size - offset >= sizeof(struct elf64_rela); plt_count++) {
        offset += sizeof(struct elf64_rela);
    }
    if (offset != plt_size) {
        return EFI_LOAD_ERROR;
    }
    entries = (const struct elf64_rela *)(image_base + table);
    plt_entries = (const struct elf64_rela *)(image_base + plt_table);
    total = count + plt_count;

    // Every entry is checked before any is applied, so that a refused image is
    // left as it was. The PLT table is walked as if it followed the other.
    // Each entry changes a word of the data, and is relative, or names a
    // symbol that the image defines, or a weak one that it leaves undefined,
    // which is then 0. No other undefined symbol, nor a thread-local or an
    // indirect one, can be relocated here.
    for (i = 0; i < total; i++) {
        const struct elf64_rela *entry = i < count ? &entries[i] : &plt_entries[i - count];
        // Read anew by every test, as the tag is.
        volatile uint64_t type = ELF64_R_TYPE(entry->r_info);
        uint64_t symbol = ELF64_R_SYM(entry->r_info);
        const struct elf64_sym *named;

        if (type == R_X86_64_NONE) {
            continue;
        }
        if (entry->r_offset < data_lo || entry->r_offset > data_hi - sizeof(uint64_t)) {
            return EFI_LOAD_ERROR;
        }
        if (type == R_X86_64_RELATIVE) {
            if (symbol != 0) {
                return EFI_LOAD_ERROR;
            }
        } else if (type == R_X86_64_64 || type == R_X86_64_GLOB_DAT
                || type == R_X86_64_JUMP_SLOT) {
            if (symbol == 0) {
                continue;
            }
            if (symbol_size != sizeof(struct elf64_sym)
             || symbols > data_lo
             || data_lo - symbols < sizeof(struct elf64_sym)
             || symbol * sizeof(struct elf64_sym) > data_lo - symbols - sizeof(struct elf64_sym)
             || ((image_base + symbols) & (__alignof__(struct elf64_sym) - 1)) != 0) {
                return EFI_LOAD_ERROR;
            }
            named = (const struct elf64_sym *)(image_base + symbols) + symbol;
            if ((named->st_shndx == SHN_UNDEF && ELF64_ST_BIND(named->st_info) != STB_WEAK)
             || ELF64_ST_TYPE(named->st_info) == STT_TLS
             || ELF64_ST_TYPE(named->st_info) == STT_GNU_IFUNC) {
                return EFI_LOAD_ERROR;
            }
        } else {
            return EFI_LOAD_ERROR;
        }
    }

    // An even RELR entry is the address of a word to relocate, and an odd one
    // is a bitmap of the words after the last that an entry covered, bit n
    // standing for the nth.
    if (has_relr_table) {
        next = data_lo;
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
            }
        }
        if (offset != relr_size) {
            return EFI_LOAD_ERROR;
        }
    }

    // Nor may two entries change the same byte. LLD before 9 leaves the tables
    // out of order, and other linkers put symbolic entries after relative
    // ones, so the entries are taken in runs of rising addresses, each walked
    // alongside every later run, and alongside the words of the RELR table,
    // which rise, stepping past the lower address each time.
    for (run = 0; run < total; run = run_end) {
        has_previous = false;
        for (run_end = run; run_end < total; run_end++) {
            const struct elf64_rela *entry;

            entry = run_end < count ? &entries[run_end] : &plt_entries[run_end - count];
            if (ELF64_R_TYPE(entry->r_info) == R_X86_64_NONE) {
                continue;
            }
            if (has_previous && entry->r_offset < previous) {
                break;
            }
            if (has_previous && entry->r_offset - previous < sizeof(uint64_t)) {
                return EFI_LOAD_ERROR;
            }
            previous = entry->r_offset;
            has_previous = true;
        }
        for (other = run_end; other < total; ) {
            has_previous = false;
            for (cursor = run; other < total; other++) {
                const struct elf64_rela *entry;

                entry = other < count ? &entries[other] : &plt_entries[other - count];
                if (ELF64_R_TYPE(entry->r_info) == R_X86_64_NONE) {
                    continue;
                }
                if (has_previous && entry->r_offset < previous) {
                    break;
                }
                previous = entry->r_offset;
                has_previous = true;
                for (; cursor < run_end; cursor++) {
                    const struct elf64_rela *mine;

                    mine = cursor < count ? &entries[cursor] : &plt_entries[cursor - count];
                    if (ELF64_R_TYPE(mine->r_info) == R_X86_64_NONE) {
                        continue;
                    }
                    if (mine->r_offset >= previous) {
                        if (mine->r_offset - previous < sizeof(uint64_t)) {
                            return EFI_LOAD_ERROR;
                        }
                        break;
                    }
                    if (previous - mine->r_offset < sizeof(uint64_t)) {
                        return EFI_LOAD_ERROR;
                    }
                }
            }
        }
        cursor = run;
        for (other = 0; has_relr_table && other < relr_size; other += relr_entry_size) {
            uint64_t entry = *(const uint64_t *)(image_base + relr_table + other);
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
                if ((bits & 1) == 0) {
                    continue;
                }
                for (; cursor < run_end; cursor++) {
                    const struct elf64_rela *mine;

                    mine = cursor < count ? &entries[cursor] : &plt_entries[cursor - count];
                    if (ELF64_R_TYPE(mine->r_info) == R_X86_64_NONE) {
                        continue;
                    }
                    if (mine->r_offset >= word) {
                        if (mine->r_offset - word < sizeof(uint64_t)) {
                            return EFI_LOAD_ERROR;
                        }
                        break;
                    }
                    if (word - mine->r_offset < sizeof(uint64_t)) {
                        return EFI_LOAD_ERROR;
                    }
                }
            }
        }
    }

    for (i = 0; i < total; i++) {
        const struct elf64_rela *entry = i < count ? &entries[i] : &plt_entries[i - count];
        // Read anew by every test, as the tag is.
        volatile uint64_t type = ELF64_R_TYPE(entry->r_info);
        uint64_t symbol = ELF64_R_SYM(entry->r_info);
        uintptr_t value = 0;
        struct unaligned_addr *target;
        const struct elf64_sym *named;

        if (type == R_X86_64_NONE) {
            continue;
        }
        target = (struct unaligned_addr *)(image_base + entry->r_offset);
        if (symbol != 0) {
            named = (const struct elf64_sym *)(image_base + symbols) + symbol;
            if (named->st_shndx == SHN_ABS) {
                value = named->st_value;
            } else if (named->st_shndx != SHN_UNDEF) {
                value = image_base + named->st_value;
            }
        }
        if (type == R_X86_64_RELATIVE) {
            target->value = image_base + (uintptr_t)entry->r_addend;
        } else if (type == R_X86_64_64) {
            target->value = value + (uintptr_t)entry->r_addend;
        } else {
            target->value = value;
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
