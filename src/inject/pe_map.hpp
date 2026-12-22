#pragma once

// Pure x64 PE parsing and manual-mapping preparation. No Windows headers:
// every rule here runs in the unit tests with synthetic and real DLL bytes.

#include <cstdint>
#include <string>
#include <vector>

namespace cae::inject::pe {

struct Section {
    char name[9] = {};
    uint32_t virtual_size = 0;
    uint32_t virtual_address = 0;
    uint32_t raw_size = 0;
    uint32_t raw_offset = 0;
    uint32_t characteristics = 0;
};

struct DataDir {
    uint32_t rva = 0;
    uint32_t size = 0;
};

struct Image {
    uint16_t machine = 0;
    uint16_t num_sections = 0;
    uint32_t characteristics = 0;
    uint64_t image_base = 0;
    uint32_t size_of_image = 0;
    uint32_t size_of_headers = 0;
    uint32_t entry_rva = 0;
    DataDir dirs[16] = {};
    std::vector<Section> sections;
};

enum DirIndex {
    kExport = 0,
    kImport = 1,
    kResource = 2,
    kException = 3,
    kSecurity = 4,
    kReloc = 5,
    kDebug = 6,
    kTls = 9,
    kIat = 12,
    kDelayImport = 13,
};

struct ImportRef {
    std::string module;
    std::string name;      // empty when by_ordinal
    uint16_t ordinal = 0;
    bool by_ordinal = false;
    uint32_t iat_rva = 0;  // where the resolved address must be written
};

// Resolves one imported function to its address in the target; 0 = failed.
using Resolver = uint64_t (*)(void* context, const std::string& module,
                              const std::string& name, bool by_ordinal, uint16_t ordinal);

// Parses headers of a PE32+ image. Rejects anything that is not an x64 DLL/EXE
// or whose tables leave the file: every read is bounds checked.
bool parse(const uint8_t* data, size_t size, Image& out, std::string& error);

// Builds the in-memory image (SizeOfImage bytes): headers at 0, sections at
// their VirtualAddress zero-padded to VirtualSize. Fails on overlapping or
// out-of-range sections.
bool layout(const uint8_t* data, size_t size, const Image& image, std::vector<uint8_t>& out,
            std::string& error);

// Applies base relocations to the image laid out at `mapped_base`. Only
// DIR64 (type 10) and padding (type 0) entries are accepted; any other type
// fails closed. Returns the number of fixed entries.
bool relocate(std::vector<uint8_t>& image, const Image& info, uint64_t mapped_base,
              int& fixed, std::string& error);

// Reads the import directory from the laid-out image and lists every thunk.
// Writes nothing into the image.
bool collect_imports(const std::vector<uint8_t>& image, const Image& info,
                     std::vector<ImportRef>& out, std::string& error);

// Reads the delay-load import directory (data directory 13) and lists every
// thunk, with iat_rva pointing at the delay IAT slot. Handles both the modern
// RVA-based descriptors (attributes bit 0 set) and the legacy VA-based ones.
bool collect_delay_imports(const std::vector<uint8_t>& image, const Image& info,
                           std::vector<ImportRef>& out, std::string& error);

// Writes resolved addresses into the IAT slots. Any unresolved import fails
// with the module and function name.
bool resolve_imports(std::vector<uint8_t>& image, const std::vector<ImportRef>& imports,
                     Resolver resolver, void* context, std::string& error);

// TLS callbacks (AddressOfCallbacks -> null-terminated array of VAs) of an
// image already relocated to `mapped_base`. Returned values are RVAs.
bool tls_callbacks(const std::vector<uint8_t>& image, const Image& info, uint64_t mapped_base,
                   std::vector<uint32_t>& callbacks, std::string& error);

// Size in bytes of the static TLS template (StartAddressOfRawData..
// EndAddressOfRawData plus SizeOfZeroFill) declared by the image's TLS
// directory; 0 when the image has no TLS template (callback-only directories
// count as 0). A manual mapper runs the TLS callbacks but does not register
// the template with the loader's per-thread TLS slots, so this reports
// whether an image carries TLS data at all.
bool tls_template_bytes(const std::vector<uint8_t>& image, const Image& info, uint64_t& bytes,
                        std::string& error);

// Export table of a laid-out image: every named export, in table order
// (duplicates preserved, including C++ mangled names such as
// "?AU_Crt_new_delete@std@@"). Fails only on a malformed table.
bool export_names(const std::vector<uint8_t>& image, const Image& info,
                  std::vector<std::string>& names, std::string& error);

// Finds one export by its EXACT name string (case-sensitive, null terminator
// excluded) — the same bytes an import table carries, so a C++ import such as
// "?AU_Crt_new_delete@std@@" only matches itself. On success `rva` is the
// function RVA inside the image; for a forwarder ("NTDLL.RtlFoo") `rva` is 0
// and `forwarded_to` holds the forwarder string. Returns false when the name
// is not exported or the table is malformed.
bool find_export(const std::vector<uint8_t>& image, const Image& info, const std::string& name,
                 uint32_t& rva, std::string& forwarded_to, std::string& error);

// Little-endian readers exposed for tests.
uint16_t rd16(const uint8_t* p);
uint32_t rd32(const uint8_t* p);
uint64_t rd64(const uint8_t* p);
void wr64(uint8_t* p, uint64_t value);

}  // namespace cae::inject::pe
