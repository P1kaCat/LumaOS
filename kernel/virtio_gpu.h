/* SPDX-License-Identifier: GPL-3.0-only */
/* virtio_gpu.h — virtio-gpu 2D driver over modern virtio-pci (Phase 10, Virtual GPU) */
#ifndef LUMAOS_VIRTIO_GPU_H
#define LUMAOS_VIRTIO_GPU_H

#include <stdint.h>

/* Find a virtio-gpu PCI device (1AF4:1050), initialize it (MSI-X on the
 * control queue), create a 2D resource of the first scanout's size (at most
 * 1024x768), draw a test pattern into its guest backing, transfer, attach it
 * to scanout 0 and flush. Prints the [VGPU10] marker. Returns 0 on success,
 * 1 when no device is present, -1 on failure. Interrupts must be enabled. */
int virtio_gpu_init(void);

/* Test pattern: four vertical bars (red, green, blue, white) over the
 * resource width; exposed so tests can check a screen dump. */
uint32_t virtio_gpu_pattern(uint32_t x, uint32_t width);

#endif
