/* SPDX-License-Identifier: GPL-3.0-only */
/* ksync.c — time, spinlocks, wait queues and kernel worker threads (Phase 7f.4)
 *
 * Time: the TSC is calibrated once against PIT channel 2 (10 ms one-shot,
 * OUT2 read through port 0x61). Sleeping uses the scheduler tick.
 * Spinlocks save RFLAGS and disable interrupts before spinning, so they are
 * safe against interrupt handlers on this single CPU and ready for SMP.
 * Wait queues put tasks to sleep with the scheduler's SLEEPING state and an
 * optional deadline; waking marks them READY.
 */
#include "ksync.h"
#include "sched.h"
#include "cpu.h"

static uint64_t tsc_hz;
static uint64_t tsc_base;

static inline uint64_t rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static uint64_t read_flags(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; pop %0" : "=r"(flags));
    return flags;
}

void time_init(void) {
    const uint16_t count = 11932;  /* 10 ms at 1.193182 MHz */
    uint8_t gate = inb(0x61);
    outb(0x61, (uint8_t)((gate & ~0x02) | 0x01));  /* gate on, speaker off */
    outb(0x43, 0xB0);                              /* channel 2, lo/hi, mode 0 */
    outb(0x42, (uint8_t)(count & 0xFF));
    outb(0x42, (uint8_t)(count >> 8));
    uint64_t t0 = rdtsc();
    uint64_t guard = 0;
    while (!(inb(0x61) & 0x20) && ++guard < 200000000ULL) { }
    uint64_t t1 = rdtsc();
    outb(0x61, gate);
    tsc_hz = (t1 - t0) * 100;
    if (!tsc_hz) tsc_hz = 1000000000ULL;  /* never divide by zero */
    tsc_base = rdtsc();
}

uint64_t time_tsc_hz(void) { return tsc_hz; }

uint64_t time_ns(void) {
    uint64_t d = rdtsc() - tsc_base;
    return (d / tsc_hz) * 1000000000ULL + ((d % tsc_hz) * 1000000000ULL) / tsc_hz;
}

void time_delay_us(uint64_t us) {
    uint64_t end = rdtsc() + (tsc_hz / 1000000ULL) * us + 1;
    while (rdtsc() < end) __asm__ volatile ("pause");
}

/* Deadlines are kept in TSC nanoseconds: emulated timer ticks may arrive in
 * bursts, so the tick count alone does not measure elapsed time. The task
 * sleeps one tick at a time and checks the clock when it wakes. */
void time_sleep_ms(uint64_t ms) {
    uint64_t end = time_ns() + ms * 1000000ULL;
    while (time_ns() < end) sched_sleep_until(system_ticks + 1);
}

/* ===== Spinlocks ===== */

void spin_lock_irqsave(spinlock_t *lock) {
    uint64_t flags;
    __asm__ volatile ("pushfq; pop %0; cli" : "=r"(flags) : : "memory");
    while (__atomic_exchange_n(&lock->locked, 1, __ATOMIC_ACQUIRE))
        __asm__ volatile ("pause");
    lock->flags = flags;
}

void spin_unlock_irqrestore(spinlock_t *lock) {
    uint64_t flags = lock->flags;
    __atomic_store_n(&lock->locked, 0, __ATOMIC_RELEASE);
    if (flags & 0x200) __asm__ volatile ("sti" ::: "memory");
}

/* ===== Wait queues ===== */

void waitq_init(struct waitq *wq) {
    wq->lock.locked = 0;
    wq->lock.flags = 0;
    for (int i = 0; i < WAITQ_MAX; i++) wq->waiters[i] = 0;
}

int waitq_wait(struct waitq *wq, volatile uint32_t *flag, uint64_t timeout_ms) {
    uint64_t deadline = timeout_ms ? time_ns() + timeout_ms * 1000000ULL : ~0ULL;
    struct task *me = sched_current;
    int slot = -1;
    spin_lock_irqsave(&wq->lock);
    for (int i = 0; i < WAITQ_MAX; i++)
        if (!wq->waiters[i]) { wq->waiters[i] = me; slot = i; break; }
    spin_unlock_irqrestore(&wq->lock);

    int ok;
    for (;;) {
        __asm__ volatile ("cli" ::: "memory");
        if (*flag) { ok = 1; break; }
        if (timeout_ms && time_ns() >= deadline) { ok = 0; break; }
        /* Without a deadline, sleep until woken; otherwise (or when the queue is
         * full and cannot be woken) check again at the next tick. */
        sched_sleep_until(slot >= 0 && !timeout_ms ? ~0ULL : system_ticks + 1);
    }
    __asm__ volatile ("sti" ::: "memory");

    if (slot >= 0) {
        spin_lock_irqsave(&wq->lock);
        wq->waiters[slot] = 0;
        spin_unlock_irqrestore(&wq->lock);
    }
    return ok;
}

void waitq_wake_all(struct waitq *wq) {
    spin_lock_irqsave(&wq->lock);
    for (int i = 0; i < WAITQ_MAX; i++)
        if (wq->waiters[i]) sched_wake(wq->waiters[i]);
    spin_unlock_irqrestore(&wq->lock);
}

/* ===== Kernel threads and work queue ===== */

int kthread_create(void (*fn)(void *), void *arg) {
    return kthread_spawn(fn, arg);
}

static spinlock_t work_lock = SPINLOCK_INIT;
static struct work_item *work_head, *work_tail;
static struct waitq work_wq;
static volatile uint32_t work_pending;
static int work_started;

static void worker_main(void *arg) {
    (void)arg;
    for (;;) {
        waitq_wait(&work_wq, &work_pending, 0);
        for (;;) {
            spin_lock_irqsave(&work_lock);
            struct work_item *item = work_head;
            if (item) {
                work_head = item->next;
                if (!work_head) work_tail = 0;
            } else {
                work_pending = 0;
            }
            spin_unlock_irqrestore(&work_lock);
            if (!item) break;
            item->fn(item->arg);
        }
    }
}

int workqueue_init(void) {
    if (work_started) return 0;
    waitq_init(&work_wq);
    if (kthread_create(worker_main, 0) != 0) return -1;
    work_started = 1;
    return 0;
}

int queue_work(struct work_item *item) {
    if (!work_started || !item || !item->fn) return -1;
    item->next = 0;
    spin_lock_irqsave(&work_lock);
    if (work_tail) work_tail->next = item; else work_head = item;
    work_tail = item;
    work_pending = 1;
    spin_unlock_irqrestore(&work_lock);
    waitq_wake_all(&work_wq);
    return 0;
}

/* ===== Self-test ===== */

static char *utoa(uint64_t n, char *buf) {
    char tmp[24]; int i = 0;
    if (!n) tmp[i++] = '0';
    while (n) { tmp[i++] = (char)('0' + n % 10); n /= 10; }
    int j = 0; while (i) buf[j++] = tmp[--i]; buf[j] = 0;
    return buf;
}

static struct waitq done_wq;
static volatile uint32_t done_flag;
static volatile uint32_t order[3];
static volatile uint32_t order_n;
static struct task *volatile worker_task;

static void work_fn(void *arg) {
    uint32_t id = (uint32_t)(uint64_t)arg;
    worker_task = sched_current;
    if (order_n < 3) order[order_n++] = id;
    if (id == 3) { done_flag = 1; waitq_wake_all(&done_wq); }
}

static int fail(const char *why) {
    serial_puts("[!] SYNC7f4 self-test FAILED: ");
    serial_puts(why);
    serial_puts("\n");
    return -1;
}

int ksync_selftest(void) {
    char buf[24];
    if (!(read_flags() & 0x200)) return fail("interrupts must be enabled");

    /* Spinlock: interrupts off while held, restored after. */
    spinlock_t lock = SPINLOCK_INIT;
    spin_lock_irqsave(&lock);
    int off_inside = !(read_flags() & 0x200) && lock.locked;
    spin_unlock_irqrestore(&lock);
    if (!off_inside || !(read_flags() & 0x200) || lock.locked) return fail("spinlock interrupt state");

    /* Monotonic time and busy wait. */
    uint64_t a = time_ns();
    time_delay_us(2000);
    uint64_t b = time_ns();
    if (b <= a || b - a < 1900000ULL) return fail("busy wait shorter than requested");

    /* Sleep through the scheduler. */
    uint64_t t0 = time_ns();
    time_sleep_ms(100);
    uint64_t slept = (time_ns() - t0) / 1000000ULL;
    if (slept < 90 || slept > 3000) {
        serial_puts("  tsc MHz="); serial_puts(utoa(tsc_hz / 1000000ULL, buf));
        serial_puts(" slept ms="); serial_puts(utoa(slept, buf)); serial_puts("\n");
        return fail("100 ms sleep out of range");
    }

    /* Wait queue timeout. */
    struct waitq never;
    volatile uint32_t never_flag = 0;
    waitq_init(&never);
    uint64_t w0 = time_ns();
    if (waitq_wait(&never, &never_flag, 60) != 0) return fail("wait without wake reported success");
    if ((time_ns() - w0) / 1000000ULL < 50) return fail("wait queue timeout too short");

    /* Work items run in order on the worker thread and wake the waiter. */
    if (workqueue_init() != 0) return fail("worker thread");
    static struct work_item items[3];
    waitq_init(&done_wq);
    done_flag = 0; order_n = 0; worker_task = 0;
    for (int i = 0; i < 3; i++) {
        items[i].fn = work_fn;
        items[i].arg = (void *)(uint64_t)(i + 1);
        if (queue_work(&items[i]) != 0) return fail("queue_work");
    }
    if (!waitq_wait(&done_wq, &done_flag, 2000)) return fail("work items did not complete");
    if (order_n != 3 || order[0] != 1 || order[1] != 2 || order[2] != 3) return fail("work order");
    if (!worker_task || worker_task == sched_current) return fail("work did not run on the worker thread");

    serial_puts("[SYNC7f4] time + spinlock + wait queue + worker thread test passed: tsc ");
    serial_puts(utoa(tsc_hz / 1000000ULL, buf));
    serial_puts(" MHz, sleep 100 ms took ");
    serial_puts(utoa(slept, buf));
    serial_puts(" ms, 3 work items in order\n");
    return 0;
}
