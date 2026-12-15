/* Original, read-only PCI resource decoder; no proprietary decompiled code.
 * Encoding reference: UEFI PCI bus support and EDK2 PciEnumeratorSupport.c
 * https://uefi.org/specs/UEFI/2.10/14_Protocols_PCI_Bus_Support.html
 * https://github.com/tianocore/edk2/blob/master/MdeModulePkg/Bus/Pci/PciBusDxe/PciEnumeratorSupport.c
 * Only the documented encoding is used; EDK2's BAR write/sizing procedure is
 * deliberately not implemented here. Device memory sizes remain unknown.
 */
#include "nvidia.h"
#include "cpu.h" /* serial_puts only; no port-I/O primitives are invoked. */

static struct nvidia_device_info inventory[PCI_MAX_DEVICES];
static int inventory_count;

static void clear_bar(struct nvidia_bar *bar) {
    bar->base = 0;
    bar->size = 0;
    bar->raw_low = 0;
    bar->raw_high = 0;
    bar->slot = 0;
    bar->slots = 0;
    bar->kind = NVIDIA_BAR_UNKNOWN;
    bar->prefetchable = 0;
    bar->assigned = 0;
    bar->size_known = 0;
    bar->reserved = 0;
}

static void clear_info(struct nvidia_device_info *info) {
    info->vendor = 0;
    info->device_id = 0;
    info->bus = 0;
    info->device = 0;
    info->func = 0;
    info->subclass = 0;
    info->prog_if = 0;
    info->irq_line = 0;
    info->irq_pin = 0;
    info->bar_count = 0;
    info->assigned_bar_count = 0;
    info->known_device = 0;
    info->reserved = 0;
    for (unsigned int i = 0; i < 6; ++i) clear_bar(&info->bars[i]);
}

static int valid_snapshot(const struct pci_device *snapshot) {
    return snapshot && snapshot->device < 32 && snapshot->func < 8 &&
           (snapshot->header_type & 0x7Fu) == PCI_HEADER_NORMAL &&
           snapshot->num_bars == 6;
}

int nvidia_decode_bar(const struct pci_device *snapshot, unsigned int slot,
                      struct nvidia_bar *out) {
    if (!out) return NVIDIA_INVALID;
    clear_bar(out);
    if (!valid_snapshot(snapshot) || slot >= 6) return NVIDIA_INVALID;

    /* Walk complete preceding BARs, not just the immediately previous dword:
     * an upper dword's low bits are address data, never a new BAR type.
     */
    unsigned int first = 0;
    while (first < slot) {
        uint32_t raw = snapshot->bars[first];
        if (raw == UINT32_MAX) return NVIDIA_INVALID;
        if (raw & 1u) {
            if (raw & 2u) return NVIDIA_UNSUPPORTED_BAR;
            ++first;
        } else if ((raw & 6u) == 4u) {
            if (first + 1u >= 6) return NVIDIA_INVALID;
            if (slot == first + 1u) return NVIDIA_BAR_CONTINUATION;
            first += 2;
        } else {
            if ((raw & 6u) != 0) return NVIDIA_UNSUPPORTED_BAR;
            ++first;
        }
    }

    uint32_t low = snapshot->bars[slot];
    if (low == UINT32_MAX) return NVIDIA_INVALID;
    out->raw_low = low;
    out->slot = (uint8_t)slot;
    out->slots = 1;
    if (low == 0) return NVIDIA_OK;
    if (low & 1u) {
        if (low & 2u) { clear_bar(out); return NVIDIA_UNSUPPORTED_BAR; }
        out->kind = NVIDIA_BAR_IO;
        out->base = (uint64_t)(low & UINT32_C(0xFFFFFFFC));
    } else {
        uint32_t type = low & 6u;
        if (type != 0 && type != 4u) {
            clear_bar(out);
            return NVIDIA_UNSUPPORTED_BAR;
        }
        if (type == 4u && slot + 1u >= 6) {
            clear_bar(out);
            return NVIDIA_INVALID;
        }
        out->kind = type == 4u ? NVIDIA_BAR_MEMORY64 : NVIDIA_BAR_MEMORY32;
        out->prefetchable = (uint8_t)((low >> 3) & 1u);
        out->base = (uint64_t)(low & UINT32_C(0xFFFFFFF0));
        if (type == 4u) {
            out->slots = 2;
            out->raw_high = snapshot->bars[slot + 1u];
            out->base |= (uint64_t)out->raw_high << 32;
        }
    }
    out->assigned = (uint8_t)(out->base != 0);
    return NVIDIA_OK;
}

int nvidia_probe_device(const struct pci_device *snapshot,
                        struct nvidia_device_info *out) {
    if (!out) return NVIDIA_INVALID;
    clear_info(out);
    if (!snapshot) return NVIDIA_INVALID;
    if (snapshot->vendor != NVIDIA_PCI_VENDOR || snapshot->base_class != 3)
        return NVIDIA_NOT_TARGET;
    if (!valid_snapshot(snapshot) || snapshot->device_id == 0 ||
        snapshot->device_id == PCI_VENDOR_INVALID) return NVIDIA_INVALID;

    out->vendor = snapshot->vendor;
    out->device_id = snapshot->device_id;
    out->bus = snapshot->bus;
    out->device = snapshot->device;
    out->func = snapshot->func;
    out->subclass = snapshot->subclass;
    out->prog_if = snapshot->prog_if;
    out->irq_line = snapshot->irq_line;
    out->irq_pin = snapshot->irq_pin;
    out->known_device = (uint8_t)(snapshot->device_id == 0x2504u);

    for (unsigned int slot = 0; slot < 6;) {
        struct nvidia_bar *bar = &out->bars[out->bar_count];
        int result = nvidia_decode_bar(snapshot, slot, bar);
        if (result != NVIDIA_OK) { clear_info(out); return result; }
        ++out->bar_count;
        out->assigned_bar_count += bar->assigned;
        slot += bar->slots;
    }
    return NVIDIA_OK;
}

static void print_hex(uint64_t value, unsigned int digits) {
    char text[17];
    const char *alphabet = "0123456789ABCDEF";
    if (digits > 16) digits = 16;
    for (unsigned int i = 0; i < digits; ++i) {
        text[digits - i - 1u] = alphabet[value & 15u];
        value >>= 4;
    }
    text[digits] = 0;
    serial_puts(text);
}

void nvidia_init(void) {
    inventory_count = 0;
    int candidates = 0;
    int rejected = 0;
    int count = pci_device_count();
    if (count < 0 || count > PCI_MAX_DEVICES) {
        serial_puts("[NVIDIA] invalid PCI inventory; discovery skipped\n");
        return;
    }
    for (int i = 0; i < count; ++i) {
        const struct pci_device *snapshot = pci_device_at(i);
        if (snapshot && snapshot->vendor == NVIDIA_PCI_VENDOR && snapshot->base_class == 3)
            ++candidates;
        int result = nvidia_probe_device(snapshot, &inventory[inventory_count]);
        if (result == NVIDIA_NOT_TARGET) continue;
        if (result != NVIDIA_OK) {
            ++rejected;
            serial_puts("[NVIDIA] invalid/unsupported PCI snapshot; no device access\n");
            continue;
        }
        const struct nvidia_device_info *info = &inventory[inventory_count++];
        serial_puts("[NVIDIA] PCI ");
        print_hex(info->bus, 2); serial_puts(":");
        print_hex(info->device, 2); serial_puts(".");
        print_hex(info->func, 1); serial_puts(" 10DE:");
        print_hex(info->device_id, 4);
        serial_puts(" identified; resources recorded, GPU not initialized\n");
    }
    if (inventory_count == 0) {
        if (candidates)
            serial_puts("[NVIDIA] controller identified but resource snapshot rejected; hardware support inactive\n");
        else if (rejected)
            serial_puts("[NVIDIA] PCI snapshot incomplete; NVIDIA presence unknown\n");
        else
            serial_puts("[NVIDIA] no NVIDIA display controller; hardware support inactive\n");
    }
}

int nvidia_inventory_count(void) { return inventory_count; }

const struct nvidia_device_info *nvidia_inventory_at(int index) {
    if (index < 0 || index >= inventory_count) return 0;
    return &inventory[index];
}
