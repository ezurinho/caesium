#include "inject/pe_map.hpp"

#include <cstring>
#include <functional>

namespace cae::inject::pe {

namespace {
constexpr size_t kMaxImageBytes = 256u * 1024u * 1024u;
constexpr size_t kMaxSections = 96;
constexpr size_t kMaxImportModules = 512;
constexpr size_t kMaxThunksPerModule = 65536;
bool add_overflow(uint32_t a, uint32_t b, uint32_t& sum) {
    const uint64_t wide = static_cast<uint64_t>(a) + b;
    if (wide > 0xffffffffull) return true;
    sum = static_cast<uint32_t>(wide);
    return false;
}
}  // namespace

uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
uint64_t rd64(const uint8_t* p) {
    return static_cast<uint64_t>(rd32(p)) | (static_cast<uint64_t>(rd32(p + 4)) << 32);
}
void wr64(uint8_t* p, uint64_t value) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>((value >> (8 * i)) & 0xff);
}

bool parse(const uint8_t* data, size_t size, Image& out, std::string& error) {
    out = Image{};
    error.clear();
    if (!data || size < 0x40) {
        error = "file too small for a DOS header";
        return false;
    }
    if (data[0] != 'M' || data[1] != 'Z') {
        error = "missing MZ signature";
        return false;
    }
    const uint32_t pe_offset = rd32(data + 0x3c);
    if (pe_offset < 0x40 || pe_offset > size || size - pe_offset < 24) {
        error = "PE header offset out of range";
        return false;
    }
    const uint8_t* nt = data + pe_offset;
    if (nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) {
        error = "missing PE signature";
        return false;
    }
    out.machine = rd16(nt + 4);
    if (out.machine != 0x8664) {
        error = "not an x64 image (machine " + std::to_string(out.machine) + ")";
        return false;
    }
    const uint16_t nsec = rd16(nt + 6);
    if (nsec == 0 || nsec > kMaxSections) {
        error = "bad section count";
        return false;
    }
    const uint16_t opt_size = rd16(nt + 20);
    if (opt_size < 240 || size - pe_offset < 24u + opt_size) {
        error = "optional header truncated";
        return false;
    }
    out.characteristics = rd16(nt + 22);
    const uint8_t* opt = nt + 24;
    if (rd16(opt) != 0x20b) {
        error = "not a PE32+ optional header";
        return false;
    }
    out.entry_rva = rd32(opt + 16);
    out.image_base = rd64(opt + 24);
    out.size_of_image = rd32(opt + 56);
    out.size_of_headers = rd32(opt + 60);
    if (out.size_of_image == 0 || out.size_of_image > kMaxImageBytes ||
        out.size_of_headers == 0 || out.size_of_headers > out.size_of_image ||
        out.size_of_headers > size) {
        error = "bad SizeOfImage or SizeOfHeaders";
        return false;
    }
    const uint32_t dir_count = rd32(opt + 108);
    if (dir_count > 16) {
        error = "too many data directories";
        return false;
    }
    for (uint32_t i = 0; i < dir_count && i < 16; ++i) {
        out.dirs[i].rva = rd32(opt + 112 + i * 8);
        out.dirs[i].size = rd32(opt + 116 + i * 8);
    }
    const size_t table_end = pe_offset + 24u + opt_size + static_cast<size_t>(nsec) * 40u;
    if (table_end > size || table_end > out.size_of_headers) {
        error = "section table out of range";
        return false;
    }
    const uint8_t* st = nt + 24 + opt_size;
    for (uint16_t i = 0; i < nsec; ++i) {
        const uint8_t* s = st + static_cast<size_t>(i) * 40u;
        Section sec;
        std::memcpy(sec.name, s, 8);
        sec.name[8] = '\0';
        sec.virtual_size = rd32(s + 8);
        sec.virtual_address = rd32(s + 12);
        sec.raw_size = rd32(s + 16);
        sec.raw_offset = rd32(s + 20);
        sec.characteristics = rd32(s + 36);
        const uint32_t extent = sec.virtual_size > 0 ? sec.virtual_size : sec.raw_size;
        uint32_t end = 0;
        if (add_overflow(sec.virtual_address, extent, end) || end > out.size_of_image) {
            error = "section outside the image";
            return false;
        }
        if (sec.raw_size > 0 &&
            (sec.raw_offset > size || sec.raw_size > size - sec.raw_offset)) {
            error = "section raw data outside the file";
            return false;
        }
        for (const auto& prev : out.sections) {
            const uint32_t prev_extent = prev.virtual_size > 0 ? prev.virtual_size : prev.raw_size;
            uint32_t prev_end = 0;
            add_overflow(prev.virtual_address, prev_extent, prev_end);
            if (sec.virtual_address < prev_end && prev.virtual_address < end) {
                error = "sections overlap in memory";
                return false;
            }
        }
        out.sections.push_back(sec);
    }
    out.num_sections = nsec;
    return true;
}

bool layout(const uint8_t* data, size_t size, const Image& image, std::vector<uint8_t>& out,
            std::string& error) {
    error.clear();
    out.assign(image.size_of_image, 0);
    if (image.size_of_headers > size || image.size_of_headers > out.size()) {
        error = "headers larger than file";
        return false;
    }
    std::memcpy(out.data(), data, image.size_of_headers);
    for (const auto& sec : image.sections) {
        if (sec.raw_size == 0) continue;
        if (sec.raw_offset > size || sec.raw_size > size - sec.raw_offset ||
            sec.virtual_address > out.size() || sec.raw_size > out.size() - sec.virtual_address) {
            error = "section does not fit the mapped image";
            return false;
        }
        std::memcpy(out.data() + sec.virtual_address, data + sec.raw_offset, sec.raw_size);
    }
    return true;
}

bool relocate(std::vector<uint8_t>& image, const Image& info, uint64_t mapped_base,
              int& fixed, std::string& error) {
    fixed = 0;
    error.clear();
    const DataDir dir = info.dirs[kReloc];
    if (dir.size == 0) {
        // No relocations: only acceptable when mapped at the preferred base.
        if (mapped_base != info.image_base) {
            error = "image has no relocations and cannot move from its preferred base";
            return false;
        }
        return true;
    }
    const int64_t delta = static_cast<int64_t>(mapped_base) - static_cast<int64_t>(info.image_base);
    uint32_t at = dir.rva;
    const uint32_t end = dir.rva + dir.size;
    if (end < dir.rva || end > image.size()) {
        error = "relocation directory outside the image";
        return false;
    }
    int blocks = 0;
    while (at < end) {
        if (end - at < 8) {
            error = "truncated relocation block";
            return false;
        }
        const uint32_t page = rd32(image.data() + at);
        const uint32_t block_size = rd32(image.data() + at + 4);
        if (block_size < 8 || block_size > end - at || (block_size & 1u) != 0) {
            error = "bad relocation block size";
            return false;
        }
        const uint32_t count = (block_size - 8) / 2;
        for (uint32_t i = 0; i < count; ++i) {
            const uint16_t entry = rd16(image.data() + at + 8 + i * 2);
            const uint16_t type = static_cast<uint16_t>(entry >> 12);
            const uint16_t off = static_cast<uint16_t>(entry & 0x0fff);
            if (type == 0) continue;
            if (type != 10) {
                error = "unsupported relocation type " + std::to_string(type);
                return false;
            }
            uint32_t target = 0;
            if (add_overflow(page, off, target) || target > image.size() - 8) {
                error = "relocation target outside the image";
                return false;
            }
            uint8_t* slot = image.data() + target;
            const uint64_t value = rd64(slot) + static_cast<uint64_t>(delta);
            wr64(slot, value);
            ++fixed;
        }
        at += block_size;
        if (++blocks > 100000) {
            error = "too many relocation blocks";
            return false;
        }
    }
    return true;
}

bool collect_imports(const std::vector<uint8_t>& image, const Image& info,
                     std::vector<ImportRef>& out, std::string& error) {
    out.clear();
    error.clear();
    const DataDir dir = info.dirs[kImport];
    if (dir.size == 0) return true;
    if (dir.rva > image.size() || dir.size > image.size() - dir.rva) {
        error = "import directory outside the image";
        return false;
    }
    auto read_cstr = [&](uint32_t rva, std::string& text) -> bool {
        if (rva >= image.size()) return false;
        size_t i = rva;
        while (i < image.size() && image[i] != 0 && text.size() < 512) text.push_back(static_cast<char>(image[i++]));
        return i < image.size();
    };
    size_t descriptors = 0;
    for (uint32_t at = dir.rva;; at += 20) {
        if (at > image.size() || image.size() - at < 20) {
            error = "truncated import descriptor";
            return false;
        }
        const uint32_t original_first_thunk = rd32(image.data() + at);
        const uint32_t name_rva = rd32(image.data() + at + 12);
        const uint32_t first_thunk = rd32(image.data() + at + 16);
        if (original_first_thunk == 0 && name_rva == 0 && first_thunk == 0) break;
        if (++descriptors > kMaxImportModules) {
            error = "too many import descriptors";
            return false;
        }
        std::string module;
        if (!read_cstr(name_rva, module) || module.empty()) {
            error = "bad import module name";
            return false;
        }
        const uint32_t names_rva = original_first_thunk ? original_first_thunk : first_thunk;
        if (names_rva > image.size() || first_thunk > image.size()) {
            error = "import thunk table outside the image";
            return false;
        }
        for (uint32_t i = 0;; ++i) {
            if (i >= kMaxThunksPerModule) {
                error = "too many thunks for " + module;
                return false;
            }
            const uint64_t name_slot = static_cast<uint64_t>(names_rva) + i * 8u;
            const uint64_t iat_slot = static_cast<uint64_t>(first_thunk) + i * 8u;
            if (name_slot > image.size() - 8 || iat_slot > image.size() - 8) {
                error = "thunk table runs past the image";
                return false;
            }
            const uint64_t entry = rd64(image.data() + name_slot);
            if (entry == 0) break;
            ImportRef ref;
            ref.module = module;
            ref.iat_rva = static_cast<uint32_t>(iat_slot);
            if (entry & (1ull << 63)) {
                ref.by_ordinal = true;
                ref.ordinal = static_cast<uint16_t>(entry & 0xffff);
            } else {
                if (entry > 0xffffffffull) {
                    error = "bad hint/name RVA";
                    return false;
                }
                const uint32_t hint_rva = static_cast<uint32_t>(entry);
                if (hint_rva > image.size() - 2) {
                    error = "hint/name outside the image";
                    return false;
                }
                if (!read_cstr(hint_rva + 2, ref.name) || ref.name.empty()) {
                    error = "bad import name for " + module;
                    return false;
                }
            }
            out.push_back(std::move(ref));
        }
    }
    return true;
}

bool collect_delay_imports(const std::vector<uint8_t>& image, const Image& info,
                           std::vector<ImportRef>& out, std::string& error) {
    out.clear();
    error.clear();
    const DataDir dir = info.dirs[kDelayImport];
    if (dir.size == 0) return true;
    if (dir.rva > image.size() || dir.size > image.size() - dir.rva) {
        error = "delay import directory outside the image";
        return false;
    }
    auto read_cstr = [&](uint32_t rva, std::string& text) -> bool {
        if (rva >= image.size()) return false;
        size_t i = rva;
        while (i < image.size() && image[i] != 0 && text.size() < 512) text.push_back(static_cast<char>(image[i++]));
        return i < image.size();
    };
    size_t descriptors = 0;
    for (uint32_t at = dir.rva;; at += 32) {
        if (at > image.size() || image.size() - at < 32) {
            error = "truncated delay import descriptor";
            return false;
        }
        const uint32_t attributes = rd32(image.data() + at);
        const uint32_t name_field = rd32(image.data() + at + 4);
        const uint32_t iat = rd32(image.data() + at + 12);
        const uint32_t int_field = rd32(image.data() + at + 16);
        if (name_field == 0 && iat == 0 && int_field == 0) break;
        if (++descriptors > kMaxImportModules) {
            error = "too many delay import descriptors";
            return false;
        }
        const bool rva_based = (attributes & 1u) != 0;
        auto to_rva = [&](uint32_t value) -> uint32_t {
            if (rva_based) return value;
            if (value < info.image_base || value - info.image_base > 0xffffffffull) return 0xffffffffu;
            return static_cast<uint32_t>(value - info.image_base);
        };
        const uint32_t name_rva = to_rva(name_field);
        const uint32_t names_rva = to_rva(int_field);
        if (name_rva == 0xffffffffu || names_rva == 0xffffffffu || names_rva > image.size() ||
            iat > image.size()) {
            error = "delay import descriptor outside the image";
            return false;
        }
        std::string module;
        if (!read_cstr(name_rva, module) || module.empty()) {
            error = "bad delay import module name";
            return false;
        }
        for (uint32_t i = 0;; ++i) {
            if (i >= kMaxThunksPerModule) {
                error = "too many delay thunks for " + module;
                return false;
            }
            const uint64_t name_slot = static_cast<uint64_t>(names_rva) + i * 8u;
            const uint64_t iat_slot = static_cast<uint64_t>(iat) + i * 8u;
            if (name_slot > image.size() - 8 || iat_slot > image.size() - 8) {
                error = "delay thunk table runs past the image";
                return false;
            }
            const uint64_t entry = rd64(image.data() + name_slot);
            if (entry == 0) break;
            ImportRef ref;
            ref.module = module;
            ref.iat_rva = static_cast<uint32_t>(iat_slot);
            if (entry & (1ull << 63)) {
                ref.by_ordinal = true;
                ref.ordinal = static_cast<uint16_t>(entry & 0xffff);
            } else {
                const uint32_t hint_rva = to_rva(static_cast<uint32_t>(entry & 0xffffffffull));
                if (hint_rva == 0xffffffffu || hint_rva > image.size() - 2) {
                    error = "delay hint/name outside the image";
                    return false;
                }
                if (!read_cstr(hint_rva + 2, ref.name) || ref.name.empty()) {
                    error = "bad delay import name for " + module;
                    return false;
                }
            }
            out.push_back(std::move(ref));
        }
    }
    return true;
}

bool resolve_imports(std::vector<uint8_t>& image, const std::vector<ImportRef>& imports,
                     Resolver resolver, void* context, std::string& error) {
    error.clear();
    for (const auto& ref : imports) {
        if (ref.iat_rva > image.size() - 8) {
            error = "IAT slot outside the image";
            return false;
        }
        const uint64_t address =
            resolver(context, ref.module, ref.name, ref.by_ordinal, ref.ordinal);
        if (address == 0) {
            error = "cannot resolve " + ref.module + "!" +
                    (ref.by_ordinal ? "#" + std::to_string(ref.ordinal) : ref.name);
            return false;
        }
        wr64(image.data() + ref.iat_rva, address);
    }
    return true;
}

namespace {

// Reads the export directory of a laid-out image and hands every entry to
// `visit(name, function_rva, is_forwarder, forwarder)`. Every read is bounds
// checked; a broken table fails closed before any entry is visited.
bool walk_exports(const std::vector<uint8_t>& image, const Image& info,
                  const std::function<bool(const std::string&, uint32_t, bool, const std::string&)>& visit,
                  std::string& error) {
    error.clear();
    const DataDir dir = info.dirs[kExport];
    if (dir.rva == 0 || dir.size == 0) {
        error = "image has no export directory";
        return false;
    }
    if (dir.rva > image.size() || image.size() - dir.rva < 40) {
        error = "export directory outside the image";
        return false;
    }
    const uint8_t* base = image.data() + dir.rva;
    const uint32_t function_count = rd32(base + 20);
    const uint32_t name_count = rd32(base + 24);
    const uint32_t functions_rva = rd32(base + 28);
    const uint32_t names_rva = rd32(base + 32);
    const uint32_t ordinals_rva = rd32(base + 36);
    constexpr uint32_t kMaxExports = 262144;
    if (function_count > kMaxExports || name_count > function_count) {
        error = "export table counts out of range";
        return false;
    }
    const uint64_t functions_end = static_cast<uint64_t>(functions_rva) + 4ull * function_count;
    const uint64_t names_end = static_cast<uint64_t>(names_rva) + 4ull * name_count;
    const uint64_t ordinals_end = static_cast<uint64_t>(ordinals_rva) + 2ull * name_count;
    if (functions_rva == 0 || names_rva == 0 || ordinals_rva == 0 ||
        functions_end > image.size() || names_end > image.size() || ordinals_end > image.size()) {
        error = "export table outside the image";
        return false;
    }
    for (uint32_t i = 0; i < name_count; ++i) {
        const uint32_t name_rva = rd32(image.data() + names_rva + 4ull * i);
        if (name_rva >= image.size()) {
            error = "export name outside the image";
            return false;
        }
        const uint8_t* start = image.data() + name_rva;
        const void* nul = std::memchr(start, 0, image.size() - name_rva);
        if (!nul) {
            error = "export name is not terminated";
            return false;
        }
        const std::string name(reinterpret_cast<const char*>(start),
                               static_cast<size_t>(static_cast<const uint8_t*>(nul) - start));
        const uint16_t ordinal = rd16(image.data() + ordinals_rva + 2ull * i);
        if (ordinal >= function_count) {
            error = "export ordinal outside the function table";
            return false;
        }
        const uint32_t function_rva = rd32(image.data() + functions_rva + 4ull * ordinal);
        const bool forwarder = function_rva >= dir.rva &&
                               static_cast<uint64_t>(function_rva) < static_cast<uint64_t>(dir.rva) + dir.size;
        std::string forwarded_to;
        if (forwarder) {
            const uint8_t* fstart = image.data() + function_rva;
            const void* fnul = std::memchr(fstart, 0, image.size() - function_rva);
            if (!fnul) {
                error = "forwarder string is not terminated";
                return false;
            }
            forwarded_to.assign(reinterpret_cast<const char*>(fstart),
                                static_cast<size_t>(static_cast<const uint8_t*>(fnul) - fstart));
        }
        if (!visit(name, function_rva, forwarder, forwarded_to)) return true;
    }
    return true;
}

}  // namespace

bool export_names(const std::vector<uint8_t>& image, const Image& info,
                  std::vector<std::string>& names, std::string& error) {
    names.clear();
    return walk_exports(
        image, info,
        [&](const std::string& name, uint32_t, bool, const std::string&) {
            names.push_back(name);
            return true;
        },
        error);
}

bool find_export(const std::vector<uint8_t>& image, const Image& info, const std::string& name,
                 uint32_t& rva, std::string& forwarded_to, std::string& error) {
    rva = 0;
    forwarded_to.clear();
    bool found = false;
    const bool ok = walk_exports(
        image, info,
        [&](const std::string& entry, uint32_t function_rva, bool forwarder,
            const std::string& forward) {
            if (entry != name) return true;
            found = true;
            if (forwarder) {
                forwarded_to = forward;
            } else {
                rva = function_rva;
            }
            return false;
        },
        error);
    if (!ok) return false;
    if (!found) {
        error = "export not found: " + name;
        return false;
    }
    return true;
}

bool tls_callbacks(const std::vector<uint8_t>& image, const Image& info, uint64_t mapped_base,
                   std::vector<uint32_t>& callbacks, std::string& error) {
    callbacks.clear();
    error.clear();
    const DataDir dir = info.dirs[kTls];
    if (dir.size == 0) return true;
    if (dir.rva > image.size() || image.size() - dir.rva < 40) {
        error = "TLS directory outside the image";
        return false;
    }
    // IMAGE_TLS_DIRECTORY64: AddressOfCallbacks is the fourth QWORD (offset 24).
    const uint64_t callbacks_va = rd64(image.data() + dir.rva + 24);
    if (callbacks_va == 0) return true;
    if (callbacks_va < mapped_base) {
        error = "TLS callback table below the mapped image";
        return false;
    }
    const uint64_t delta = callbacks_va - mapped_base;
    if (delta >= image.size()) {
        error = "TLS callback table outside the image";
        return false;
    }
    for (size_t i = 0; i < 64; ++i) {
        const uint64_t at = delta + i * 8;
        if (at > image.size() - 8) {
            error = "TLS callback table is not terminated";
            return false;
        }
        const uint64_t cb = rd64(image.data() + at);
        if (cb == 0) return true;
        if (cb < mapped_base) {
            error = "TLS callback below the mapped image";
            return false;
        }
        const uint64_t off = cb - mapped_base;
        if (off >= image.size()) {
            error = "TLS callback outside the image";
            return false;
        }
        callbacks.push_back(static_cast<uint32_t>(off));
    }
    error = "too many TLS callbacks";
    return false;
}

bool tls_template_bytes(const std::vector<uint8_t>& image, const Image& info, uint64_t& bytes,
                        std::string& error) {
    bytes = 0;
    error.clear();
    const DataDir dir = info.dirs[kTls];
    if (dir.size == 0) return true;
    if (dir.rva > image.size() || image.size() - dir.rva < 40) {
        error = "TLS directory outside the image";
        return false;
    }
    // IMAGE_TLS_DIRECTORY64: StartAddressOfRawData, EndAddressOfRawData (QWORDs
    // 0 and 1), SizeOfZeroFill (DWORD at offset 32).
    const uint64_t start = rd64(image.data() + dir.rva);
    const uint64_t end = rd64(image.data() + dir.rva + 8);
    const uint32_t zero_fill = rd32(image.data() + dir.rva + 32);
    uint64_t raw = 0;
    if (end > start) raw = end - start;
    if (raw > kMaxImageBytes || zero_fill > kMaxImageBytes) {
        error = "TLS template is unreasonably large";
        return false;
    }
    bytes = raw + zero_fill;
    return true;
}

}  // namespace cae::inject::pe
