#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""create_disk.py - Create a minimal FAT32 disk image for LumaOS Phase 6.

Creates a 64MB raw disk image with a FAT32 filesystem containing test files
and an ELF64 user program. No external tools required - builds the FAT32
structures directly.

Usage: python3 tools/create_disk.py build/disk.img [prog.elf]
"""

import struct
import sys
import os

# Disk parameters
DISK_SIZE_MB = 64
BYTES_PER_SECTOR = 512
SECTORS_PER_CLUSTER = 1
RESERVED_SECTORS = 32
NUM_FATS = 2
FAT_ENTRY_SIZE = 4  # 4 bytes per entry in FAT32
CLUSTER_SIZE = BYTES_PER_SECTOR * SECTORS_PER_CLUSTER  # 512 bytes

def create_disk(path, prog_path=None, extra_paths=()):
    total_sectors = (DISK_SIZE_MB * 1024 * 1024) // BYTES_PER_SECTOR

    # Calculate FAT size (sectors per FAT)
    fat_size = 1
    while True:
        data_sectors = total_sectors - RESERVED_SECTORS - NUM_FATS * fat_size
        if data_sectors <= 0:
            print("Error: disk too small")
            sys.exit(1)
        clusters = data_sectors // SECTORS_PER_CLUSTER
        needed_fat_sectors = (clusters * FAT_ENTRY_SIZE + BYTES_PER_SECTOR - 1) // BYTES_PER_SECTOR
        if needed_fat_sectors <= fat_size:
            break
        fat_size = needed_fat_sectors

    data_sectors = total_sectors - RESERVED_SECTORS - NUM_FATS * fat_size
    total_clusters = data_sectors // SECTORS_PER_CLUSTER
    data_start = RESERVED_SECTORS + NUM_FATS * fat_size

    print(f"Disk: {DISK_SIZE_MB}MB, {total_sectors} sectors")
    print(f"FAT: {fat_size} sectors x {NUM_FATS} copies = {fat_size * NUM_FATS} sectors")
    print(f"Data: {data_sectors} sectors, {total_clusters} clusters")
    print(f"Data start: sector {data_start}")
    print(f"Clusters: {total_clusters} (FAT32 requires >= 65525)")

    if total_clusters < 65525:
        print("Error: not enough clusters for FAT32")
        sys.exit(1)

    # Create disk image
    disk = bytearray(total_sectors * BYTES_PER_SECTOR)

    # ===== Boot sector / BPB (sector 0) =====
    disk[0:3] = b'\xEB\x58\x90'
    disk[3:11] = b'MSDOS5.0'

    struct.pack_into('<H', disk, 11, BYTES_PER_SECTOR)
    disk[13] = SECTORS_PER_CLUSTER
    struct.pack_into('<H', disk, 14, RESERVED_SECTORS)
    disk[16] = NUM_FATS
    struct.pack_into('<H', disk, 17, 0)
    struct.pack_into('<H', disk, 19, 0)
    struct.pack_into('<I', disk, 32, total_sectors)
    struct.pack_into('<I', disk, 36, fat_size)
    struct.pack_into('<H', disk, 40, 0)
    struct.pack_into('<H', disk, 42, 0)
    struct.pack_into('<I', disk, 44, 2)         # root cluster
    struct.pack_into('<H', disk, 48, 1)         # FS info sector
    struct.pack_into('<H', disk, 50, 6)         # backup boot sector
    disk[64] = 0x80
    disk[66] = 0x29
    struct.pack_into('<I', disk, 67, 0x12345678)
    disk[71:82] = b'LUMAOS DISK'
    disk[82:90] = b'FAT32   '
    disk[510] = 0x55
    disk[511] = 0xAA

    # ===== FS Info sector (sector 1) =====
    fsinfo_off = 1 * BYTES_PER_SECTOR
    struct.pack_into('<I', disk, fsinfo_off + 0, 0x41615252)
    struct.pack_into('<I', disk, fsinfo_off + 484, 0x41615252)
    struct.pack_into('<I', disk, fsinfo_off + 488, 0xFFFFFFFF)
    struct.pack_into('<I', disk, fsinfo_off + 492, 0xFFFFFFFF)
    struct.pack_into('<I', disk, fsinfo_off + 508, 0xAA550000)

    # ===== Prepare FAT table =====
    fat_start = RESERVED_SECTORS
    fat = bytearray(fat_size * BYTES_PER_SECTOR)

    # FAT32 entries: 4 bytes each, little-endian
    struct.pack_into('<I', fat, 0 * 4, 0x0FFFFFF8)  # entry 0: media type
    struct.pack_into('<I', fat, 1 * 4, 0x0FFFFFFF)  # entry 1: EOC
    struct.pack_into('<I', fat, 2 * 4, 0x0FFFFFFF)  # entry 2: root dir (EOC, 1 cluster)
    struct.pack_into('<I', fat, 3 * 4, 0x0FFFFFFF)  # entry 3: hello.txt (EOC, 1 cluster)
    struct.pack_into('<I', fat, 4 * 4, 0x0FFFFFFF)  # entry 4: test.txt (EOC, 1 cluster)

    next_free_cluster = 5  # next available cluster for new files

    # ===== Root directory (cluster 2) =====
    root_dir_sector = data_start
    root_offset = root_dir_sector * BYTES_PER_SECTOR
    dir_entry_idx = 0  # current directory entry index

    def write_dir_entry(idx, name83, attr, first_cluster, file_size):
        """Write a 32-byte FAT32 directory entry at the given index."""
        off = root_offset + idx * 32
        entry = bytearray(32)
        entry[0:11] = name83
        entry[11] = attr
        struct.pack_into('<H', entry, 14, 0x8000)  # creation time
        struct.pack_into('<H', entry, 16, 0x4A21)  # creation date
        struct.pack_into('<H', entry, 18, 0x4A21)  # last access date
        struct.pack_into('<H', entry, 20, (first_cluster >> 16) & 0xFFFF)  # first cluster high
        struct.pack_into('<H', entry, 22, 0x8000)  # write time
        struct.pack_into('<H', entry, 24, 0x4A21)  # write date
        struct.pack_into('<H', entry, 26, first_cluster & 0xFFFF)  # first cluster low
        struct.pack_into('<I', entry, 28, file_size)
        disk[off:off + 32] = entry

    def cluster_to_offset(cluster):
        """Convert cluster number to byte offset in the disk image."""
        return (data_start + (cluster - 2) * SECTORS_PER_CLUSTER) * BYTES_PER_SECTOR

    # --- hello.txt (cluster 3, 1 cluster) ---
    hello_data = b"Hello from LumaOS!\n"
    write_dir_entry(dir_entry_idx, b'HELLO   TXT', 0x20, 3, len(hello_data))
    dir_entry_idx += 1

    cl3_off = cluster_to_offset(3)
    disk[cl3_off:cl3_off + len(hello_data)] = hello_data

    # --- test.txt (cluster 4, 1 cluster) ---
    test_data = b"This is a test file.\nLine 2\n"
    write_dir_entry(dir_entry_idx, b'TEST    TXT', 0x20, 4, len(test_data))
    dir_entry_idx += 1

    cl4_off = cluster_to_offset(4)
    disk[cl4_off:cl4_off + len(test_data)] = test_data

    # --- prog.elf (ELF64 user program, multi-cluster) ---
    prog_size = 0
    if prog_path and os.path.exists(prog_path):
        with open(prog_path, 'rb') as f:
            prog_data = f.read()
        prog_size = len(prog_data)

        # Calculate clusters needed
        num_clusters = (prog_size + CLUSTER_SIZE - 1) // CLUSTER_SIZE
        first_prog_cluster = next_free_cluster

        print(f"\nELF program: {prog_path} ({prog_size} bytes, {num_clusters} clusters)")

        # Set up FAT chain: first_prog_cluster → ... → EOC
        for i in range(num_clusters):
            cluster = first_prog_cluster + i
            if i == num_clusters - 1:
                struct.pack_into('<I', fat, cluster * 4, 0x0FFFFFFF)  # EOC
            else:
                struct.pack_into('<I', fat, cluster * 4, cluster + 1)  # next cluster

        # Write directory entry: PROG.ELF
        write_dir_entry(dir_entry_idx, b'PROG    ELF', 0x20, first_prog_cluster, prog_size)
        dir_entry_idx += 1

        # Write program data across clusters
        for i in range(num_clusters):
            cluster = first_prog_cluster + i
            cl_off = cluster_to_offset(cluster)
            chunk_start = i * CLUSTER_SIZE
            chunk_end = min(chunk_start + CLUSTER_SIZE, prog_size)
            chunk = prog_data[chunk_start:chunk_end]
            disk[cl_off:cl_off + len(chunk)] = chunk

        next_free_cluster += num_clusters
        print(f"  PROG.ELF -> clusters {first_prog_cluster}-{first_prog_cluster + num_clusters - 1}")
    else:
        print("\nNo ELF program provided (skipping PROG.ELF)")

    # Additional bounded 8.3 user programs; retain the original PROG.ELF layout.
    for extra_path in extra_paths:
        stem, ext = os.path.basename(extra_path).upper().rsplit('.', 1)
        if not (1 <= len(stem) <= 8 and 1 <= len(ext) <= 3) or dir_entry_idx >= 15:
            raise ValueError('Extra program must fit an available 8.3 root entry')
        with open(extra_path, 'rb') as f:
            data = f.read()
        count = (len(data) + CLUSTER_SIZE - 1) // CLUSTER_SIZE
        if not count or next_free_cluster + count > total_clusters + 2:
            raise ValueError('Extra program exceeds disk capacity')
        first = next_free_cluster
        for i in range(count):
            cluster = first + i
            struct.pack_into('<I', fat, cluster * 4, 0x0FFFFFFF if i == count-1 else cluster+1)
            off = cluster_to_offset(cluster)
            chunk = data[i*CLUSTER_SIZE:(i+1)*CLUSTER_SIZE]
            disk[off:off+len(chunk)] = chunk
        write_dir_entry(dir_entry_idx, (stem.ljust(8)+ext.ljust(3)).encode('ascii'),
                        0x20, first, len(data))
        dir_entry_idx += 1
        next_free_cluster += count
        print(f'  {stem}.{ext} -> clusters {first}-{next_free_cluster-1}')

    # End-of-directory marker
    disk[root_offset + dir_entry_idx * 32] = 0x00

    # ===== Write FAT tables (2 copies) =====
    for i in range(NUM_FATS):
        offset = (fat_start + i * fat_size) * BYTES_PER_SECTOR
        disk[offset:offset + len(fat)] = fat

    # Write disk image
    os.makedirs(os.path.dirname(path) if os.path.dirname(path) else '.', exist_ok=True)
    with open(path, 'wb') as f:
        f.write(disk)

    print(f"\nCreated: {path} ({DISK_SIZE_MB}MB)")
    print(f"Files: hello.txt ({len(hello_data)}B), test.txt ({len(test_data)}B), prog.elf ({prog_size}B)")
    print(f"Root dir: sector {root_dir_sector} (cluster 2)")


if __name__ == '__main__':
    if len(sys.argv) < 2:
        print(f"Usage: {sys.argv[0]} <output_path> [prog.elf]")
        sys.exit(1)
    prog = sys.argv[2] if len(sys.argv) >= 3 else None
    create_disk(sys.argv[1], prog, sys.argv[3:])
