/* Original implementation from the public ELF container contract.
 * ELF: https://gabi.xinuos.com/v42/elf/02-eheader.html
 *      https://gabi.xinuos.com/v42/elf/03-sheader.html
 * NVIDIA section semantics are specified separately in docs/nvidia/.
 * Proprietary pseudocode and firmware bytes are not included here.
 */
#include "nvidia_firmware.h"

struct elf_context {
    const uint8_t *file;
    size_t size;
    uint64_t table;
    uint64_t names;
    uint64_t names_size;
    uint16_t count;
    uint16_t machine;
};
static uint16_t le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8);
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint64_t le64(const uint8_t *p) {
    return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32;
}
static int range_ok(uint64_t off, uint64_t bytes, size_t size) {
    return off <= size && bytes <= (uint64_t)size - off;
}
static void clear_span(struct nvfw_span *v) {
    v->data = 0; v->size = 0; v->file_offset = 0;
}
static void clear_metadata(struct nvfw_metadata *v) {
    clear_span(&v->version); clear_span(&v->image);
    clear_span(&v->build_id_note);
    v->machine = 0; v->section_count = 0;
    v->version_checked = 0; v->authentication_performed = 0;
    v->reserved = 0;
}
static int initialize(const uint8_t *f, size_t size, struct elf_context *c) {
    if (!f || size < 16) return NVFW_INVALID;
    if (f[0] != 0x7f || f[1] != 'E' || f[2] != 'L' || f[3] != 'F')
        return NVFW_INVALID;
    if (f[4] != 2 || f[5] != 1) return NVFW_UNSUPPORTED;
    if (size < 64 || f[6] != 1 || le32(f + 20) != 1 || le16(f + 52) != 64)
        return NVFW_INVALID;
    uint64_t table = le64(f + 40);
    uint16_t count = le16(f + 60), names_index = le16(f + 62);
    if (!count || names_index == 0xffff) return NVFW_UNSUPPORTED;
    if (count > NVFW_MAX_SECTIONS) return NVFW_LIMIT;
    if (le16(f + 58) != 64) return NVFW_UNSUPPORTED;
    if (table < 64 || !range_ok(table, (uint64_t)count * 64, size) ||
        !names_index || names_index >= count) return NVFW_INVALID;
    if (le32(f + (size_t)table) != 0 || le32(f + (size_t)table + 4) != 0)
        return NVFW_INVALID;
    const uint8_t *names = f + (size_t)table + (size_t)names_index * 64;
    if (le32(names + 4) != 3 || (le64(names + 8) & 0x800u))
        return NVFW_UNSUPPORTED;
    uint64_t off = le64(names + 24), length = le64(names + 32);
    if (!length || !range_ok(off, length, size)) return NVFW_INVALID;
    if (length > NVFW_MAX_NAME_TABLE) return NVFW_LIMIT;
    if (f[(size_t)off] != 0 || f[(size_t)(off + length - 1)] != 0)
        return NVFW_INVALID;
    /* Validate all headers once. NOBITS has no file payload; NULL fields
     * other than its name/type need not describe a file-backed section. */
    for (uint16_t i = 0; i < count; ++i) {
        const uint8_t *s = f + (size_t)table + (size_t)i * 64;
        uint32_t name = le32(s), type = le32(s + 4);
        if (name >= length) return NVFW_INVALID;
        uint64_t j = name;
        while (j < length && f[(size_t)(off + j)] != 0) ++j;
        if (j == length) return NVFW_INVALID;
        if (type != 0 && type != 8 &&
            !range_ok(le64(s + 24), le64(s + 32), size))
            return NVFW_INVALID;
    }
    c->file = f; c->size = size; c->table = table;
    c->names = off; c->names_size = length;
    c->count = count; c->machine = le16(f + 18);
    return NVFW_OK;
}
static int lookup(const struct elf_context *c, const char *name, size_t n,
                   struct nvfw_span *out, uint16_t *section_index) {
    int found = 0;
    for (uint16_t i = 0; i < c->count; ++i) {
        const uint8_t *s = c->file + (size_t)c->table + (size_t)i * 64;
        uint64_t start = le32(s);
        if ((uint64_t)n >= c->names_size - start) continue;
        const uint8_t *candidate = c->file + (size_t)(c->names + start);
        size_t j = 0;
        while (j < n && candidate[j] == (uint8_t)name[j]) ++j;
        if (j != n || candidate[n] != 0) continue;
        if (found) { clear_span(out); return NVFW_DUPLICATE; }
        uint32_t type = le32(s + 4);
        if (type == 0 || type == 8) return NVFW_INVALID;
        if (le64(s + 8) & 0x800u) return NVFW_UNSUPPORTED;
        out->file_offset = le64(s + 24);
        out->size = (size_t)le64(s + 32);
        out->data = c->file + (size_t)out->file_offset;
        if (section_index) *section_index = i;
        found = 1;
    }
    return found ? NVFW_OK : NVFW_NOT_FOUND;
}
int nvfw_find_section(const uint8_t *file, size_t size,
                      const char *name, size_t n, struct nvfw_span *out) {
    if (!out) return NVFW_INVALID;
    clear_span(out);
    if (!name || !n || n > NVFW_MAX_NAME_TABLE) return NVFW_INVALID;
    for (size_t i = 0; i < n; ++i) if (!name[i]) return NVFW_INVALID;
    struct elf_context c;
    int r = initialize(file, size, &c);
    if (r != NVFW_OK) return r;
    r = lookup(&c, name, n, out, 0);
    if (r != NVFW_OK) clear_span(out);
    return r;
}
static int overlap(const struct nvfw_span *a, const struct nvfw_span *b) {
    if (!a->size || !b->size) return 0;
    return a->file_offset < b->file_offset + b->size &&
           b->file_offset < a->file_offset + a->size;
}
int nvfw_inspect(const uint8_t *file, size_t size,
                  const char *expected, size_t expected_size,
                  struct nvfw_metadata *out) {
    if (!out) return NVFW_INVALID;
    clear_metadata(out);
    if ((!expected && expected_size) || (expected && !expected_size))
        return NVFW_INVALID;
    if (expected_size > NVFW_MAX_VERSION) return NVFW_LIMIT;
    struct elf_context c;
    int r = initialize(file, size, &c);
    if (r != NVFW_OK) return r;
    struct nvfw_metadata result;
    uint16_t version_index = UINT16_MAX, image_index = UINT16_MAX;
    uint16_t note_index = UINT16_MAX;
    clear_metadata(&result);
    r = lookup(&c, ".fwversion", 10, &result.version, &version_index);
    if (r != NVFW_OK) return r;
    if (result.version.size < 2) return NVFW_INVALID;
    if (result.version.size > NVFW_MAX_VERSION + 1u) return NVFW_LIMIT;
    if (result.version.data[result.version.size - 1] != 0) return NVFW_INVALID;
    for (size_t i = 0; i + 1 < result.version.size; ++i)
        if (!result.version.data[i]) return NVFW_INVALID;
    r = lookup(&c, ".fwimage", 8, &result.image, &image_index);
    if (r != NVFW_OK) return r;
    if (!result.image.size || overlap(&result.version, &result.image))
        return NVFW_INVALID;
    r = lookup(&c, ".note.gnu.build-id", 18, &result.build_id_note, &note_index);
    if (r != NVFW_OK && r != NVFW_NOT_FOUND) return r;
    if (overlap(&result.version, &result.build_id_note) ||
        overlap(&result.image, &result.build_id_note)) return NVFW_INVALID;
    /* Inspector policy: requested payloads must not alias the ELF control
     * metadata. This is not signature verification or a general ELF loader. */
    struct nvfw_span controls[3] = {
        { file, 64, 0 },
        { file + (size_t)c.table, (size_t)c.count * 64, c.table },
        { file + (size_t)c.names, (size_t)c.names_size, c.names }
    };
    for (unsigned int i = 0; i < 3; ++i)
        if (overlap(&result.version, &controls[i]) ||
            overlap(&result.image, &controls[i]) ||
            overlap(&result.build_id_note, &controls[i])) return NVFW_INVALID;
    /* An unrelated section must not alias a requested payload, even when
     * its bounds and contents individually fit inside the file. */
    for (uint16_t i = 0; i < c.count; ++i) {
        const uint8_t *s = file + (size_t)c.table + (size_t)i * 64;
        uint32_t type = le32(s + 4);
        if (type == 0 || type == 8) continue;
        struct nvfw_span other = { 0, (size_t)le64(s + 32), le64(s + 24) };
        if ((i != version_index && overlap(&result.version, &other)) ||
            (i != image_index && overlap(&result.image, &other)) ||
            (i != note_index && overlap(&result.build_id_note, &other)))
            return NVFW_INVALID;
    }
    --result.version.size;
    if (expected) {
        if (expected_size != result.version.size) return NVFW_VERSION_MISMATCH;
        for (size_t i = 0; i < expected_size; ++i)
            if ((uint8_t)expected[i] != result.version.data[i])
                return NVFW_VERSION_MISMATCH;
        result.version_checked = 1;
    }
    result.machine = c.machine;
    result.section_count = c.count;
    *out = result;
    return NVFW_OK;
}
