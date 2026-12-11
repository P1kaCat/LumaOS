/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * isr.S — Stubs ISR/IRQ + context switch (Phase 0C++)
 * Clang .intel_syntax (no NASM)
 */

.intel_syntax noprefix

.macro ISR_NOERR n
.global isr\n
isr\n:
    push 0
    push \n
    jmp isr_common
.endm

.macro ISR_ERR n
.global isr\n
isr\n:
    push \n
    jmp isr_common
.endm

.macro IRQ_ENTRY n, irq
.global irq\n
irq\n:
    push 0
    push \irq
    jmp irq_common
.endm

/* Exceptions 0-31 */
ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_NOERR 21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_NOERR 29
ISR_ERR   30
ISR_NOERR 31

/* IRQ 0-15 (vectors 32-47) */
IRQ_ENTRY 0,  32
IRQ_ENTRY 1,  33
IRQ_ENTRY 2,  34
IRQ_ENTRY 3,  35
IRQ_ENTRY 4,  36
IRQ_ENTRY 5,  37
IRQ_ENTRY 6,  38
IRQ_ENTRY 7,  39
IRQ_ENTRY 8,  40
IRQ_ENTRY 9,  41
IRQ_ENTRY 10, 42
IRQ_ENTRY 11, 43
IRQ_ENTRY 12, 44
IRQ_ENTRY 13, 45
IRQ_ENTRY 14, 46
IRQ_ENTRY 15, 47

/* PCI IRQ 16-19 (vectors 48-51) — Phase 7a.4
 * QEMU i440FX: PIIX3 PIRQA-PIRQD → I/O APIC GSI 16-19
 */
IRQ_ENTRY 16, 48
IRQ_ENTRY 17, 49
IRQ_ENTRY 18, 50
IRQ_ENTRY 19, 51

/* Phase 7f.3: MSI / MSI-X vectors 64-95 */
IRQ_ENTRY 64, 64
IRQ_ENTRY 65, 65
IRQ_ENTRY 66, 66
IRQ_ENTRY 67, 67
IRQ_ENTRY 68, 68
IRQ_ENTRY 69, 69
IRQ_ENTRY 70, 70
IRQ_ENTRY 71, 71
IRQ_ENTRY 72, 72
IRQ_ENTRY 73, 73
IRQ_ENTRY 74, 74
IRQ_ENTRY 75, 75
IRQ_ENTRY 76, 76
IRQ_ENTRY 77, 77
IRQ_ENTRY 78, 78
IRQ_ENTRY 79, 79
IRQ_ENTRY 80, 80
IRQ_ENTRY 81, 81
IRQ_ENTRY 82, 82
IRQ_ENTRY 83, 83
IRQ_ENTRY 84, 84
IRQ_ENTRY 85, 85
IRQ_ENTRY 86, 86
IRQ_ENTRY 87, 87
IRQ_ENTRY 88, 88
IRQ_ENTRY 89, 89
IRQ_ENTRY 90, 90
IRQ_ENTRY 91, 91
IRQ_ENTRY 92, 92
IRQ_ENTRY 93, 93
IRQ_ENTRY 94, 94
IRQ_ENTRY 95, 95

.section .rodata
.global msi_stub_table
.align 8
msi_stub_table:
    .quad irq64
    .quad irq65
    .quad irq66
    .quad irq67
    .quad irq68
    .quad irq69
    .quad irq70
    .quad irq71
    .quad irq72
    .quad irq73
    .quad irq74
    .quad irq75
    .quad irq76
    .quad irq77
    .quad irq78
    .quad irq79
    .quad irq80
    .quad irq81
    .quad irq82
    .quad irq83
    .quad irq84
    .quad irq85
    .quad irq86
    .quad irq87
    .quad irq88
    .quad irq89
    .quad irq90
    .quad irq91
    .quad irq92
    .quad irq93
    .quad irq94
    .quad irq95
.text

/* Syscall gate (int 0x80) */
.global isr128
isr128:
    push 0
    push 128
    jmp isr_common

/* Common ISR handler */
isr_common:
    push rax
    push rbx
    push rcx
    push rdx
    push rbp
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    mov rdi, rsp
    call isr_handler

    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdi
    pop rsi
    pop rbp
    pop rdx
    pop rcx
    pop rbx
    pop rax

    add rsp, 16
    iretq

/* Common IRQ handler — with scheduler context switch */
irq_common:
    push rax
    push rbx
    push rcx
    push rdx
    push rbp
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    mov rdi, rsp
    call irq_handler

    /* Check if scheduler requests a context switch */
    mov al, byte ptr [sched_switch_pending]
    test al, al
    jz .no_switch
    mov byte ptr [sched_switch_pending], 0

    /* Save current RSP → current task->rsp */
    mov rax, [sched_current]
    mov [rax], rsp

    /* Load next task RSP */
    mov rax, [sched_next]
    mov rsp, [rax]

    /* Update TSS RSP0 + CR3 if next task is user (Ring 3) */
    mov edx, [rax + 16]        /* is_user field */
    test edx, edx
    jz .no_tss_update

    /* Set TSS RSP0 to task's kernel_rsp (per-process kernel stack) */
    mov rdx, [rax + 24]        /* kernel_rsp field */
    mov [tss + 4], rdx         /* tss.rsp0 = kernel_rsp */

    /* Switch CR3 if task has its own page tables */
    mov rdx, [rax + 32]        /* cr3 field */
    test rdx, rdx
    jz .no_tss_update
    mov cr3, rdx

.no_tss_update:
    /* current = next */
    mov [sched_current], rax

.no_switch:
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdi
    pop rsi
    pop rbp
    pop rdx
    pop rcx
    pop rbx
    pop rax

    add rsp, 16
    iretq

.section .text.isr
