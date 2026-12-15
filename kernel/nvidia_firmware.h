/* Bounded, read-only inspection of an ELF firmware container.
 * This does not authenticate, relocate, load or execute firmware. Returned
 * views borrow the immutable input; the caller owns its complete lifetime.
 * Input bytes, name/version arguments and output storage must be disjoint.
 * No allocation, kernel service, operating-system ABI or device access.
 */
#ifndef LUMAOS_NVIDIA_FIRMWARE_H
#define LUMAOS_NVIDIA_FIRMWARE_H
#include <stddef.h>
#include <stdint.h>

#define NVFW_MAX_SECTIONS 4096u
#define NVFW_MAX_NAME_TABLE 65536u
#define NVFW_MAX_VERSION 128u

enum nvfw_result {
    NVFW_OK = 0,
    NVFW_INVALID = -1,
    NVFW_UNSUPPORTED = -2,
    NVFW_NOT_FOUND = -3,
    NVFW_VERSION_MISMATCH = -4,
    NVFW_DUPLICATE = -5,
    NVFW_LIMIT = -6
};
struct nvfw_span {
    const uint8_t *data;
    size_t size;
    uint64_t file_offset;
};
struct nvfw_metadata {
    struct nvfw_span version;       /* Excludes the final NUL. */
    struct nvfw_span image;         /* Opaque bytes, not a nested ELF promise. */
    struct nvfw_span build_id_note; /* Opaque note section; optional. */
    uint16_t machine;               /* Reported, not assumed compatible. */
    uint16_t section_count;
    uint8_t version_checked;
    uint8_t authentication_performed; /* Always false. */
    uint16_t reserved;
};
/* Supported subset: ELF64, little endian, ordinary section indexing.
 * Extended indexing, compressed selected sections and resource-budget
 * excesses are explicit unsupported/limit outcomes. All outputs clear on
 * failure. No target family is inferred from a filename or machine number.
 */
int nvfw_find_section(const uint8_t *file, size_t size,
                      const char *name, size_t name_size,
                      struct nvfw_span *out);
/* expected_version may be NULL only when expected_size is zero. Comparison
 * is optional and uses caller-supplied ABI metadata, never a display driver's
 * commercial version. Signature presence is not authentication: callers may
 * inspect a signature section with find_section, but cannot infer trust.
 */
int nvfw_inspect(const uint8_t *file, size_t size,
                  const char *expected_version, size_t expected_size,
                  struct nvfw_metadata *out);
#endif
