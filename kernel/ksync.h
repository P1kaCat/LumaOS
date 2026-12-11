/* SPDX-License-Identifier: GPL-3.0-only */
/* ksync.h — time, spinlocks, wait queues and kernel worker threads (Phase 7f.4) */
#ifndef LUMAOS_KSYNC_H
#define LUMAOS_KSYNC_H

#include <stdint.h>

/* ===== Time ===== */

/* Calibrate the TSC against PIT channel 2 (call once, interrupts off). */
void time_init(void);
uint64_t time_tsc_hz(void);
/* Nanoseconds since time_init; monotonic. */
uint64_t time_ns(void);
/* Busy wait (usable with interrupts off). */
void time_delay_us(uint64_t us);
/* Sleep the current task for at least ms milliseconds (interrupts must be on). */
void time_sleep_ms(uint64_t ms);

/* ===== Spinlocks ===== */

typedef struct {
    volatile uint32_t locked;
    uint64_t flags;  /* RFLAGS saved by spin_lock_irqsave */
} spinlock_t;

#define SPINLOCK_INIT { 0, 0 }

/* Disable interrupts on this CPU, then take the lock. */
void spin_lock_irqsave(spinlock_t *lock);
/* Release the lock, then restore the saved interrupt state. */
void spin_unlock_irqrestore(spinlock_t *lock);

/* ===== Wait queues ===== */

#define WAITQ_MAX 8

struct task;
struct waitq {
    spinlock_t lock;
    struct task *waiters[WAITQ_MAX];
};

void waitq_init(struct waitq *wq);
/* Sleep until *flag becomes nonzero or timeout_ms elapses (0 = no timeout).
 * Returns 1 when the flag is set, 0 on timeout. Interrupts must be on. */
int waitq_wait(struct waitq *wq, volatile uint32_t *flag, uint64_t timeout_ms);
/* Wake every waiter (callable from interrupt context). */
void waitq_wake_all(struct waitq *wq);

/* ===== Kernel worker threads and work queue ===== */

struct work_item {
    void (*fn)(void *arg);
    void *arg;
    struct work_item *next;
};

/* Start the kernel worker thread that runs queued work items in order. */
int workqueue_init(void);
/* Queue an item (callable from interrupt context). Returns 0 on success. */
int queue_work(struct work_item *item);

/* Create a kernel thread running fn(arg). Returns 0 on success. */
int kthread_create(void (*fn)(void *), void *arg);

/* Boot self-test; prints the [SYNC7f4] marker. Interrupts must be on. */
int ksync_selftest(void);

#endif
