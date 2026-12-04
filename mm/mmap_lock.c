// SPDX-License-Identifier: GPL-2.0
#define CREATE_TRACE_POINTS
#include <trace/events/mmap_lock.h>

#include <linux/mm.h>
#include <linux/cgroup.h>
#include <linux/memcontrol.h>
#include <linux/mmap_lock.h>
#include <linux/mutex.h>
#include <linux/percpu.h>
#include <linux/rcupdate.h>
#include <linux/smp.h>
#include <linux/trace_events.h>
#include <linux/local_lock.h>

#ifdef CONFIG_MM_VMA_LOCK_STATS
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>
#endif

#include "internal.h"

EXPORT_TRACEPOINT_SYMBOL(mmap_lock_start_locking);
EXPORT_TRACEPOINT_SYMBOL(mmap_lock_acquire_returned);
EXPORT_TRACEPOINT_SYMBOL(mmap_lock_released);

#ifdef CONFIG_TRACING
/*
 * Trace calls must be in a separate file, as otherwise there's a circular
 * dependency between linux/mmap_lock.h and trace/events/mmap_lock.h.
 */

void __mmap_lock_do_trace_start_locking(struct mm_struct *mm, bool write)
{
	trace_mmap_lock_start_locking(mm, write);
}
EXPORT_SYMBOL(__mmap_lock_do_trace_start_locking);

void __mmap_lock_do_trace_acquire_returned(struct mm_struct *mm, bool write,
					   bool success)
{
	trace_mmap_lock_acquire_returned(mm, write, success);
}
EXPORT_SYMBOL(__mmap_lock_do_trace_acquire_returned);

void __mmap_lock_do_trace_released(struct mm_struct *mm, bool write)
{
	trace_mmap_lock_released(mm, write);
}
EXPORT_SYMBOL(__mmap_lock_do_trace_released);
#endif /* CONFIG_TRACING */

/*
 * ===========================================================================
 * Per-VMA lock statistics (CONFIG_MM_VMA_LOCK_STATS)
 * ===========================================================================
 */
#ifdef CONFIG_MM_VMA_LOCK_STATS

static struct dentry *vma_lock_stats_root;
static struct vma_lock_stats global_vma_lock_stats;
static DEFINE_SPINLOCK(global_stats_lock);

void vma_lock_stats_init(struct vma_lock_stats *s)
{
	atomic_long_set(&s->read_acquires, 0);
	atomic_long_set(&s->write_acquires, 0);
	atomic_long_set(&s->exclude_waits, 0);
	atomic_long_set(&s->exclude_cycles, 0);
	atomic_long_set(&s->detach_waits, 0);
	atomic_long_set(&s->contention_events, 0);
}
EXPORT_SYMBOL_GPL(vma_lock_stats_init);

void vma_lock_stats_account_read(struct vma_lock_stats *s)
{
	atomic_long_inc(&s->read_acquires);
}
EXPORT_SYMBOL_GPL(vma_lock_stats_account_read);

void vma_lock_stats_account_write(struct vma_lock_stats *s)
{
	atomic_long_inc(&s->write_acquires);
}
EXPORT_SYMBOL_GPL(vma_lock_stats_account_write);

void vma_lock_stats_account_exclude_wait(struct vma_lock_stats *s)
{
	atomic_long_inc(&s->exclude_waits);
}
EXPORT_SYMBOL_GPL(vma_lock_stats_account_exclude_wait);

void vma_lock_stats_account_exclude_cycle(struct vma_lock_stats *s)
{
	atomic_long_inc(&s->exclude_cycles);
}
EXPORT_SYMBOL_GPL(vma_lock_stats_account_exclude_cycle);

void vma_lock_stats_account_detach_wait(struct vma_lock_stats *s)
{
	atomic_long_inc(&s->detach_waits);
}
EXPORT_SYMBOL_GPL(vma_lock_stats_account_detach_wait);

void vma_lock_stats_account_contention(struct vma_lock_stats *s)
{
	atomic_long_inc(&s->contention_events);
}
EXPORT_SYMBOL_GPL(vma_lock_stats_account_contention);

static int vma_lock_stats_show(struct seq_file *m, void *v)
{
	struct vma_lock_stats snap;

	spin_lock(&global_stats_lock);
	memcpy(&snap, &global_vma_lock_stats, sizeof(snap));
	spin_unlock(&global_stats_lock);

	seq_printf(m, "read_acquires:     %lu\n",
		   atomic_long_read(&snap.read_acquires));
	seq_printf(m, "write_acquires:    %lu\n",
		   atomic_long_read(&snap.write_acquires));
	seq_printf(m, "exclude_waits:     %lu\n",
		   atomic_long_read(&snap.exclude_waits));
	seq_printf(m, "exclude_cycles:    %lu\n",
		   atomic_long_read(&snap.exclude_cycles));
	seq_printf(m, "detach_waits:      %lu\n",
		   atomic_long_read(&snap.detach_waits));
	seq_printf(m, "contention_events: %lu\n",
		   atomic_long_read(&snap.contention_events));
	return 0;
}

static int vma_lock_stats_fops_open(struct inode *inode, struct file *file)
{
	return single_open(file, vma_lock_stats_show, NULL);
}

static const struct file_operations vma_lock_stats_fops = {
	.owner   = THIS_MODULE,
	.open    = vma_lock_stats_fops_open,
	.read    = seq_read,
	.llseek  = seq_lseek,
	.release = single_release,
};

int vma_lock_stats_debugfs_init(void)
{
	vma_lock_stats_init(&global_vma_lock_stats);
	vma_lock_stats_root = debugfs_create_dir("vma_lock_stats", NULL);
	if (!vma_lock_stats_root)
		return -ENOMEM;
	debugfs_create_file("aggregate", 0444, vma_lock_stats_root,
			    NULL, &vma_lock_stats_fops);
	return 0;
}
EXPORT_SYMBOL_GPL(vma_lock_stats_debugfs_init);

void vma_lock_stats_debugfs_exit(void)
{
	debugfs_remove_recursive(vma_lock_stats_root);
	vma_lock_stats_root = NULL;
}
EXPORT_SYMBOL_GPL(vma_lock_stats_debugfs_exit);

static int __init vma_lock_stats_late_init(void)
{
	return vma_lock_stats_debugfs_init();
}
late_initcall(vma_lock_stats_late_init);

#endif /* CONFIG_MM_VMA_LOCK_STATS */

/* Convenience macros so call sites stay readable */
#ifdef CONFIG_MM_VMA_LOCK_STATS
#define VMA_STATS_ACCOUNT_READ(vma)					\
	do {								\
		vma_lock_stats_account_read(&(vma)->lock_stats);	\
		vma_lock_stats_account_read(&(vma)->vm_mm->mm_lock_stats); \
	} while (0)
#define VMA_STATS_ACCOUNT_WRITE(vma)					\
	do {								\
		vma_lock_stats_account_write(&(vma)->lock_stats);	\
		vma_lock_stats_account_write(&(vma)->vm_mm->mm_lock_stats); \
	} while (0)
#define VMA_STATS_ACCOUNT_EXCLUDE_WAIT(vma)				\
	do {								\
		vma_lock_stats_account_exclude_wait(&(vma)->lock_stats); \
		vma_lock_stats_account_exclude_wait(&(vma)->vm_mm->mm_lock_stats); \
	} while (0)
#define VMA_STATS_ACCOUNT_EXCLUDE_CYCLE(vma)				\
	do {								\
		vma_lock_stats_account_exclude_cycle(&(vma)->lock_stats); \
		vma_lock_stats_account_exclude_cycle(&(vma)->vm_mm->mm_lock_stats); \
	} while (0)
#define VMA_STATS_ACCOUNT_DETACH_WAIT(vma)				\
	do {								\
		vma_lock_stats_account_detach_wait(&(vma)->lock_stats); \
		vma_lock_stats_account_detach_wait(&(vma)->vm_mm->mm_lock_stats); \
	} while (0)
#define VMA_STATS_ACCOUNT_CONTENTION(mm)				\
	vma_lock_stats_account_contention(&(mm)->mm_lock_stats)
#else
#define VMA_STATS_ACCOUNT_READ(vma)		do { } while (0)
#define VMA_STATS_ACCOUNT_WRITE(vma)		do { } while (0)
#define VMA_STATS_ACCOUNT_EXCLUDE_WAIT(vma)	do { } while (0)
#define VMA_STATS_ACCOUNT_EXCLUDE_CYCLE(vma)	do { } while (0)
#define VMA_STATS_ACCOUNT_DETACH_WAIT(vma)	do { } while (0)
#define VMA_STATS_ACCOUNT_CONTENTION(mm)	do { } while (0)
#endif /* CONFIG_MM_VMA_LOCK_STATS */

/* State shared across __vma_[start, end]_exclude_readers. */
struct vma_exclude_readers_state {
	/* Input parameters. */
	struct vm_area_struct *vma;
	int state; /* TASK_KILLABLE or TASK_UNINTERRUPTIBLE. */
	bool detaching;
	unsigned long timeout; /* jiffies; 0 = no timeout */

	/* Output parameters. */
	bool timed_out;
	bool detached;
	bool exclusive; /* Are we exclusively locked? */
};

/*
 * Now that all readers have been evicted, mark the VMA as being out of the
 * 'exclude readers' state.
 */
static void __vma_end_exclude_readers(struct vma_exclude_readers_state *ves)
{
	struct vm_area_struct *vma = ves->vma;

	VM_WARN_ON_ONCE(ves->detached);

	ves->detached = refcount_sub_and_test(VM_REFCNT_EXCLUDE_READERS_FLAG,
					      &vma->vm_refcnt);
	__vma_lockdep_release_exclusive(vma);
}

static unsigned int get_target_refcnt(struct vma_exclude_readers_state *ves)
{
	const unsigned int tgt = ves->detaching ? 0 : 1;

	return tgt | VM_REFCNT_EXCLUDE_READERS_FLAG;
}

/*
 * Mark the VMA as being in a state of excluding readers, check to see if any
 * VMA read locks are indeed held, and if so wait for them to be released.
 *
 * Note that this function pairs with vma_refcount_put() which will wake up this
 * thread when it detects that the last reader has released its lock.
 *
 * The ves->state parameter ought to be set to TASK_UNINTERRUPTIBLE in cases
 * where we wish the thread to sleep uninterruptibly or TASK_KILLABLE if a fatal
 * signal is permitted to kill it.
 *
 * The ves->timeout parameter, if non-zero, bounds the total wait time in
 * jiffies. On expiry, -ETIMEDOUT is returned and the function undoes the
 * exclusion flag.
 *
 * The function sets the ves->exclusive parameter to true if readers were
 * excluded, or false if the VMA was detached or an error arose on wait.
 *
 * If the function indicates an exclusive lock was acquired via ves->exclusive
 * the caller is required to invoke __vma_end_exclude_readers() once the
 * exclusive state is no longer required.
 *
 * If ves->state is set to something other than TASK_UNINTERRUPTIBLE, the
 * function may also return -EINTR to indicate a fatal signal was received while
 * waiting. It may also return -ETIMEDOUT if ves->timeout was set. Otherwise,
 * the function returns 0.
 */
static int __vma_start_exclude_readers(struct vma_exclude_readers_state *ves)
{
	struct vm_area_struct *vma = ves->vma;
	unsigned int tgt_refcnt = get_target_refcnt(ves);
	unsigned long deadline = 0;
	int err = 0;

	mmap_assert_write_locked(vma->vm_mm);

	/* Stats: an exclude attempt was made. */
	VMA_STATS_ACCOUNT_EXCLUDE_WAIT(vma);

	/*
	 * Detect likely contention: another writer already waits on this mm.
	 * Counted once per entry to avoid inflating with every retry.
	 */
#ifdef CONFIG_MM_VMA_LOCK_STATS
	if (READ_ONCE(vma->vm_mm->vma_writer_wait.task))
		VMA_STATS_ACCOUNT_CONTENTION(vma->vm_mm);
#endif

	if (ves->timeout)
		deadline = jiffies + ves->timeout;

	/*
	 * If vma is detached then only vma_mark_attached() can raise the
	 * vm_refcnt. mmap_write_lock prevents racing with vma_mark_attached().
	 *
	 * See the comment describing the vm_area_struct->vm_refcnt field for
	 * details of possible refcnt values.
	 */
	if (!refcount_add_not_zero(VM_REFCNT_EXCLUDE_READERS_FLAG, &vma->vm_refcnt)) {
		ves->detached = true;
		return 0;
	}

	__vma_lockdep_acquire_exclusive(vma);

	for (;;) {
		if (refcount_read(&vma->vm_refcnt) == tgt_refcnt)
			break;

		if (deadline && time_after(jiffies, deadline)) {
			ves->timed_out = true;
			err = -ETIMEDOUT;
			__vma_end_exclude_readers(ves);
			return err;
		}

		err = rcuwait_wait_event(&vma->vm_mm->vma_writer_wait,
			   refcount_read(&vma->vm_refcnt) == tgt_refcnt,
			   ves->state);
		if (err) {
			__vma_end_exclude_readers(ves);
			return err;
		}
	}

	__vma_lockdep_stat_mark_acquired(vma);
	ves->exclusive = true;

	/* Stats: readers were successfully excluded. */
	VMA_STATS_ACCOUNT_EXCLUDE_CYCLE(vma);

	return 0;
}

int __vma_start_write(struct vm_area_struct *vma, int state)
{
	const unsigned int mm_lock_seq = __vma_raw_mm_seqnum(vma);
	struct vma_exclude_readers_state ves = {
		.vma = vma,
		.state = state,
	};
	int err;

	err = __vma_start_exclude_readers(&ves);
	if (err) {
		WARN_ON_ONCE(ves.detached);
		return err;
	}

	VMA_STATS_ACCOUNT_WRITE(vma);

	/*
	 * We should use WRITE_ONCE() here because we can have concurrent reads
	 * from the early lockless pessimistic check in vma_start_read().
	 * We don't really care about the correctness of that early check, but
	 * we should use WRITE_ONCE() for cleanliness and to keep KCSAN happy.
	 */
	WRITE_ONCE(vma->vm_lock_seq, mm_lock_seq);

	if (ves.exclusive) {
		__vma_end_exclude_readers(&ves);
		/* VMA should remain attached. */
		WARN_ON_ONCE(ves.detached);
	}

	return 0;
}
EXPORT_SYMBOL_GPL(__vma_start_write);

/**
 * vma_exclude_readers_for_detach_timeout - Try to detach a VMA with a deadline
 * @vma: the VMA to detach
 * @timeout: maximum time to wait in jiffies (0 means no timeout)
 *
 * Like __vma_exclude_readers_for_detach(), but bounded by @timeout.
 * Returns 0 if the VMA was detached, -ETIMEDOUT if the deadline was hit
 * while readers were still active. In the timeout case, the caller must
 * fall back to a stronger serialization (e.g. synchronize_rcu()) before
 * unmapping.
 *
 * Must be called with mmap_write_lock held.
 */
int vma_exclude_readers_for_detach_timeout(struct vm_area_struct *vma,
					   unsigned long timeout)
{
	struct vma_exclude_readers_state ves = {
		.vma = vma,
		.state = TASK_UNINTERRUPTIBLE,
		.detaching = true,
		.timeout = timeout,
	};
	int err;

	mmap_assert_write_locked(vma->vm_mm);

	VMA_STATS_ACCOUNT_DETACH_WAIT(vma);

	err = __vma_start_exclude_readers(&ves);
	if (err == -ETIMEDOUT) {
		WARN_ON_ONCE(ves.detached);
		return -ETIMEDOUT;
	}
	if (!err && ves.exclusive)
		__vma_end_exclude_readers(&ves);
	WARN_ON_ONCE(!ves.detached);
	return 0;
}
EXPORT_SYMBOL_GPL(vma_exclude_readers_for_detach_timeout);

void __vma_exclude_readers_for_detach(struct vm_area_struct *vma)
{
	struct vma_exclude_readers_state ves = {
		.vma = vma,
		.state = TASK_UNINTERRUPTIBLE,
		.detaching = true,
	};
	int err;

	/*
	 * Wait until the VMA is detached with no readers. Since we hold the VMA
	 * write lock, the only read locks that might be present are those from
	 * threads trying to acquire the read lock and incrementing the
	 * reference count before realising the write lock is held and
	 * decrementing it.
	 */
	err = __vma_start_exclude_readers(&ves);
	if (!err && ves.exclusive) {
		/*
		 * Once this is complete, no readers can increment the
		 * reference count, and the VMA is marked detached.
		 */
		__vma_end_exclude_readers(&ves);
	}
	/* If an error arose but we were detached anyway, we don't care. */
	WARN_ON_ONCE(!ves.detached);
}

/* Do the VMA, mm seqcounts indicate the VMA is write locked? */
static bool vma_seqcount_is_write_locked(unsigned int vma_seq, unsigned int mm_seq)
{
	/* VMA and mm sequence numbers must match for a write lock. */
	if (vma_seq != mm_seq)
		return false;

	/*
	 * The VMA seqcount is always odd if locked. For an attached VMA an even
	 * value can only be the zero stored by __mm_reset_vma_seqcounts(),
	 * never a write lock.
	 */
	return vma_seq & 1;
}

/*
 * Try to read-lock a vma. The function is allowed to occasionally yield false
 * locked result to avoid performance overhead, in which case we fall back to
 * using mmap_lock. The function should never yield false unlocked result.
 * False locked result is possible if vma gets reused and attached to a
 * different mm before we lock it.
 * Returns the vma on success, NULL on failure to lock and EAGAIN if vma got
 * detached.
 *
 * IMPORTANT: RCU lock must be held upon entering the function, but upon error
 *            IT IS RELEASED. The caller must handle this correctly.
 */
static struct vm_area_struct *vma_start_read(struct mm_struct *mm,
					     struct vm_area_struct *vma)
{
	unsigned int vma_seq;
	unsigned int mm_seq;
	struct mm_struct *other_mm;
	int oldcnt;

	RCU_LOCKDEP_WARN(!rcu_read_lock_held(), "no rcu lock held");
	/*
	 * Check before locking. A race might cause false locked result.
	 * We can use READ_ONCE() for the mm_lock_seq here, and don't need
	 * ACQUIRE semantics, because this is just a lockless check whose result
	 * we don't rely on for anything - the mm_lock_seq read against which we
	 * need ordering is below.
	 */
	vma_seq = READ_ONCE(vma->vm_lock_seq);
	mm_seq = READ_ONCE(mm->mm_lock_seq.sequence);
	if (vma_seqcount_is_write_locked(vma_seq, mm_seq)) {
		vma = NULL;
		goto err;
	}

	/*
	 * If VM_REFCNT_EXCLUDE_READERS_FLAG is set,
	 * __refcount_inc_not_zero_limited_acquire() will fail because
	 * VM_REFCNT_LIMIT is less than VM_REFCNT_EXCLUDE_READERS_FLAG.
	 *
	 * Acquire fence is required here to avoid reordering against later
	 * vm_lock_seq check and checks inside lock_vma_under_rcu().
	 */
	if (unlikely(!__refcount_inc_not_zero_limited_acquire(&vma->vm_refcnt, &oldcnt,
							      VM_REFCNT_LIMIT))) {
		/* return EAGAIN if vma got detached from under us */
		vma = oldcnt ? NULL : ERR_PTR(-EAGAIN);
		goto err;
	}

	__vma_lockdep_acquire_read(vma);

	if (unlikely(vma->vm_mm != mm))
		goto err_unstable;

	/*
	 * False unlocked result is impossible because a write lock sets
	 * vma->vm_lock_seq under vma->vm_refcnt protection and mm->mm_lock_seq
	 * modification invalidates all existing locks.
	 *
	 * ACQUIRE semantics are required for both reads.
	 *
	 * __mm_reset_vma_seqcounts() might reset vma->vm_lock_seq to zero
	 * after an overflow. A reader observing that zero must also observe
	 * the VMA modifications made under the write lock which just ended, so
	 * the ACQUIRE pairs with the smp_wmb() in do_raw_write_seqcount_end()
	 * that precedes the reset stores.
	 *
	 * The ACQUIRE semantics for the mm_lock_seq read is required so that,
	 * if we are racing with vma_end_write_all(), we only start reading from
	 * the VMA after it has been unlocked. This pairs with the RELEASE
	 * semantics in vma_end_write_all().
	 */
	vma_seq = smp_load_acquire(&vma->vm_lock_seq);
	mm_seq = raw_read_seqcount(&mm->mm_lock_seq);
	if (unlikely(vma_seqcount_is_write_locked(vma_seq, mm_seq))) {
		vma_refcount_put(vma);
		vma = NULL;
		goto err;
	}

	VMA_STATS_ACCOUNT_READ(vma);

	return vma;
err:
	rcu_read_unlock();

	return vma;
err_unstable:
	/*
	 * If vma got attached to another mm from under us, that mm is not
	 * stable and can be reused in the narrow window after vma->vm_refcnt
	 * is dropped and before rcuwait_wake_up(mm) is called. Grab it before
	 * releasing vma->vm_refcnt.
	 */
	other_mm = vma->vm_mm; /* use a copy as vma can be reused after we drop vm_refcnt */

	mmgrab(other_mm);
	vma_refcount_put(vma);
	mmdrop_async(other_mm);
	rcu_read_unlock();

	return NULL;
}

/*
 * Lookup and lock a VMA under RCU protection. Returned VMA is guaranteed to be
 * stable and not isolated. If the VMA is not found or is being modified the
 * function returns NULL.
 */
struct vm_area_struct *lock_vma_under_rcu(struct mm_struct *mm,
					  unsigned long address)
{
	MA_STATE(mas, &mm->mm_mt, address, address);
	struct vm_area_struct *vma;

	if (!IS_ENABLED(CONFIG_MMU))
		return NULL;
retry:
	rcu_read_lock();
	vma = mas_walk(&mas);
	if (!vma) {
		rcu_read_unlock();
		goto inval;
	}

	vma = vma_start_read(mm, vma);
	if (IS_ERR_OR_NULL(vma)) {
		/* Check if the VMA got isolated after we found it */
		if (PTR_ERR(vma) == -EAGAIN) {
			count_vm_vma_lock_event(VMA_LOCK_MISS);
			/* The area was replaced with another one */
			mas_set(&mas, address);
			goto retry;
		}

		/* Failed to lock the VMA */
		goto inval;
	}
	/*
	 * At this point, we have a stable reference to a VMA: The VMA is
	 * locked and we know it hasn't already been isolated.
	 * From here on, we can access the VMA without worrying about which
	 * fields are accessible for RCU readers.
	 */
	rcu_read_unlock();

	/* Check if the vma we locked is the right one. */
	if (unlikely(address < vma->vm_start || address >= vma->vm_end)) {
		vma_end_read(vma);
		goto inval;
	}

	return vma;

inval:
	count_vm_vma_lock_event(VMA_LOCK_ABORT);
	return NULL;
}

/**
 * vma_start_read_unlocked() - Find the VMA covering 'address' and read-lock it.
 * @mm: the mm_struct of the address space to search
 * @address: address that the vma should contain
 *
 * The fast path does not take mmap_lock. Waits for writers to finish if the
 * VMA is being modified by taking mmap_lock.
 * Use when mmap_lock is not held, otherwise use vma_start_read_locked().
 * Nothing prevents VMAs being unmapped/mapped before or after the VMA is
 * looked up, if a stronger guarantee is required, take an mmap_lock.
 *
 * Return: If a VMA exists which spans @address, return that VMA, read-locked.
 * If no VMA is mapped there or, very unlikely, a reference count overflow
 * occurred, return NULL.
 */
struct vm_area_struct *vma_start_read_unlocked(struct mm_struct *mm,
					       unsigned long address)
{
	struct vm_area_struct *vma;

	/* Fast path: return stable VMA covering 'address': */
	vma = lock_vma_under_rcu(mm, address);
	if (vma)
		return vma;

	/* Slow path: preclude VMA writers by temporarily getting mmap read lock. */
	mmap_read_lock(mm);
	vma = vma_lookup(mm, address);
	if (vma && !vma_start_read_locked(vma))
		vma = NULL;
	mmap_read_unlock(mm);

	return vma;
}

static struct vm_area_struct *lock_next_vma_under_mmap_lock(struct mm_struct *mm,
							    struct vma_iterator *vmi,
							    unsigned long from_addr)
{
	struct vm_area_struct *vma;
	int ret;

	ret = mmap_read_lock_killable(mm);
	if (ret)
		return ERR_PTR(ret);

	/* Lookup the vma at the last position again under mmap_read_lock */
	vma_iter_set(vmi, from_addr);
	vma = vma_next(vmi);
	if (vma) {
		/* Very unlikely vma->vm_refcnt overflow case */
		if (unlikely(!vma_start_read_locked(vma)))
			vma = ERR_PTR(-EAGAIN);
	}

	mmap_read_unlock(mm);

	return vma;
}

static struct vm_area_struct *lock_prev_vma_under_mmap_lock(struct mm_struct *mm,
							    struct vma_iterator *vmi,
							    unsigned long from_addr)
{
	struct vm_area_struct *vma;
	int ret;

	ret = mmap_read_lock_killable(mm);
	if (ret)
		return ERR_PTR(ret);

	vma_iter_set(vmi, from_addr);
	vma = vma_prev(vmi);
	if (vma) {
		if (unlikely(!vma_start_read_locked(vma)))
			vma = ERR_PTR(-EAGAIN);
	}

	mmap_read_unlock(mm);

	return vma;
}

/* Is there no VMA in [start, last]? */
static bool vma_range_is_empty(struct mm_struct *mm, unsigned long start,
		unsigned long last)
{
	VMA_ITERATOR(vmi, mm, start);

	return !vma_iter_load(&vmi) && vma_iter_end(&vmi) - 1 >= last;
}

/* Might the VMA tree have been modified since last mm speculation? */
static bool vma_rcu_iter_maybe_changed(const struct vma_rcu_iter *rvmi)
{
	return (rvmi->mm_wr_seq & 1) || /* Odd implies write-lock. */
	       mmap_lock_speculate_retry(rvmi->mm, rvmi->mm_wr_seq);
}

/* Could the VMA iterator have skipped a VMA due to the tree changing? */
static bool vma_rcu_iter_may_have_skipped(const struct vma_rcu_iter *rvmi,
		unsigned long from, unsigned long to)
{
	return vma_rcu_iter_maybe_changed(rvmi) &&
	       !vma_range_is_empty(rvmi->mm, from, to);
}

/*
 * Directional RCU-locking VMA iterator helper.
 *
 * For VMA_ITER_FORWARD, returns the first VMA at or after @from_addr.
 * For VMA_ITER_BACKWARD, returns the last VMA ending at or before @from_addr.
 *
 * Returns NULL if no such VMA exists, ERR_PTR on -EAGAIN that exhausted the
 * retry path (signal delivered during fallback), or a read-locked VMA.
 */
static struct vm_area_struct *
vma_lock_directional(struct vma_rcu_iter *rvmi, unsigned long from_addr,
		     enum vma_iter_direction dir)
{
	struct mm_struct *mm = rvmi->mm;
	struct vma_iterator *vmi = rvmi->vmi;
	struct vm_area_struct *vma;
	bool backward = (dir == VMA_ITER_BACKWARD);

	RCU_LOCKDEP_WARN(!rcu_read_lock_held(), "no rcu read lock held");
retry:
	/* Only trust the iterator's position if the tree cannot have changed. */
	if (vma_rcu_iter_maybe_changed(rvmi)) {
		vma_iter_set(vmi, from_addr);
		mmap_lock_speculate_try_begin(mm, &rvmi->mm_wr_seq);
	}

	vma = backward ? vma_prev(vmi) : vma_next(vmi);
	if (!vma) {
		/* No reason to fallback if nothing left in range. */
		bool may_skip = backward ?
			vma_rcu_iter_may_have_skipped(rvmi, 0, from_addr) :
			vma_rcu_iter_may_have_skipped(rvmi, from_addr, ULONG_MAX);
		if (!may_skip)
			return NULL;

		rcu_read_unlock();
		goto fallback;
	}

	vma = vma_start_read(mm, vma);
	if (IS_ERR_OR_NULL(vma)) {
		/*
		 * Retry immediately if the vma gets detached from under us.
		 * Infinite loop should not happen because the vma we find will
		 * have to be constantly knocked out from under us.
		 */
		if (PTR_ERR(vma) == -EAGAIN) {
			/* reset to search from the last address */
			rcu_read_lock();
			vma_iter_set(vmi, from_addr);
			goto retry;
		}

		goto fallback;
	}

	/*
	 * Verify the vma is in the expected direction relative to the last
	 * search position.
	 */
	if (backward) {
		if (unlikely(vma->vm_end > from_addr))
			goto fallback_unlock;
		if (vma->vm_end < from_addr &&
		    vma_rcu_iter_may_have_skipped(rvmi, vma->vm_end, from_addr))
			goto fallback_unlock;
	} else {
		if (unlikely(from_addr >= vma->vm_end))
			goto fallback_unlock;
		/*
		 * vma can be ahead of the last search position but we need to
		 * verify it was not shrunk after we found it and another vma
		 * has not been installed ahead of it. Otherwise we might
		 * observe a gap that should not be there.
		 */
		if (from_addr < vma->vm_start &&
		    vma_rcu_iter_may_have_skipped(rvmi, from_addr,
						  vma->vm_start - 1))
			goto fallback_unlock;
	}

	return vma;

fallback_unlock:
	rcu_read_unlock();
	vma_end_read(vma);
fallback:
	if (backward)
		vma = lock_prev_vma_under_mmap_lock(mm, vmi, from_addr);
	else
		vma = lock_next_vma_under_mmap_lock(mm, vmi, from_addr);
	rcu_read_lock();
	/* Reinitialize the iterator after re-entering rcu read section */
	if (IS_ERR_OR_NULL(vma))
		vma_iter_set(vmi, from_addr);
	else
		vma_iter_set(vmi, backward ? vma->vm_start : vma->vm_end);

	return vma;
}

struct vm_area_struct *lock_next_vma(struct vma_rcu_iter *rvmi,
				     unsigned long from_addr)
{
	rvmi->dir = VMA_ITER_FORWARD;
	return vma_lock_directional(rvmi, from_addr, VMA_ITER_FORWARD);
}
EXPORT_SYMBOL_GPL(lock_next_vma);

/**
 * lock_prev_vma - RCU-lock the VMA preceding @from_addr
 * @rvmi: iterator state
 * @from_addr: upper bound (exclusive) for the returned VMA's end
 *
 * Like lock_next_vma(), but walks backwards. Useful for reverse scans
 * such as mremap unwind or MADV_DONTNEED over a shrinking range.
 *
 * Must be called with rcu_read_lock() held.
 *
 * Return: read-locked VMA ending at or before @from_addr, NULL if none,
 * or an ERR_PTR on fatal signal during the mmap_lock fallback.
 */
struct vm_area_struct *lock_prev_vma(struct vma_rcu_iter *rvmi,
				     unsigned long from_addr)
{
	rvmi->dir = VMA_ITER_BACKWARD;
	return vma_lock_directional(rvmi, from_addr, VMA_ITER_BACKWARD);
}
EXPORT_SYMBOL_GPL(lock_prev_vma);

/*
 * Called with mmap write lock held after mm->mm_lock_seq just overflowed (and
 * therefore zero), with all VMA write locks now released.
 *
 * The stores below follow the smp_wmb() in do_raw_write_seqcount_end(), so
 * a reader that observes a reset value also observes this cycle's VMA
 * modifications (ordered by the ACQUIRE on vma->vm_lock_seq in
 * vma_start_read()).
 */
void __mm_reset_vma_seqcounts(struct mm_struct *mm)
{
	struct vm_area_struct *vma;
	VMA_ITERATOR(vmi, mm, 0);

	mmap_assert_write_locked(mm);
	VM_WARN_ON_ONCE(mm->mm_lock_seq.sequence);

#ifdef CONFIG_MM_VMA_LOCK_STATS
	/*
	 * Record that we hit the reset path. High counts indicate frequent
	 * mm_lock_seq overflow (long-lived mm with many write-locks),
	 * suggesting the sequence counter should be widened.
	 */
	VMA_STATS_ACCOUNT_CONTENTION(mm);
#endif

	/*
	 * Failing to reset means stale vma->vm_lock_seq values could result in
	 * those VMAs becoming spuriously write locked when mm->mm_lock_seq
	 * happens to match their values.
	 *
	 * This is problematic, as it causes the VMA write lock to not exclude
	 * readers, which can result in concurrent readers while a VMA write
	 * lock is held.
	 *
	 * Avoid this by resetting to an even value (indicates no write lock
	 * held).
	 *
	 * Readers will either observe zero (not write locked) or the previous
	 * value, so this is safe.
	 */
	for_each_vma(vmi, vma)
		WRITE_ONCE(vma->vm_lock_seq, 0);
}
EXPORT_SYMBOL(__mm_reset_vma_seqcounts);

static void mmdrop_async_fn(struct work_struct *work)
{
	struct mm_struct *mm;

	mm = container_of(work, struct mm_struct, async_put_work);
	__mmdrop(mm);
}

void mmdrop_async(struct mm_struct *mm)
{
	if (unlikely(atomic_dec_and_test(&mm->mm_count))) {
		INIT_WORK(&mm->async_put_work, mmdrop_async_fn);
		schedule_work(&mm->async_put_work);
	}
}

#ifdef CONFIG_LOCK_MM_AND_FIND_VMA
#include <linux/extable.h>

static inline bool get_mmap_lock_carefully(struct mm_struct *mm, struct pt_regs *regs)
{
	if (likely(mmap_read_trylock(mm)))
		return true;

	if (regs && !user_mode(regs)) {
		unsigned long ip = exception_ip(regs);
		if (!search_exception_tables(ip))
			return false;
	}

	return !mmap_read_lock_killable(mm);
}

static inline bool mmap_upgrade_trylock(struct mm_struct *mm)
{
	/*
	 * We don't have this operation yet.
	 *
	 * It should be easy enough to do: it's basically a
	 *    atomic_long_try_cmpxchg_acquire()
	 * from RWSEM_READER_BIAS -> RWSEM_WRITER_LOCKED, but
	 * it also needs the proper lockdep magic etc.
	 *
	 * The contract, when implemented:
	 *   - Caller must hold exactly one read bias and no other readers.
	 *   - On success, the caller holds the write lock (lockdep updated).
	 *   - On failure, state is unchanged and the caller still holds the
	 *     read lock.
	 * Per-arch implementations live in mmap_upgrade_trylock_arch().
	 */
	return false;
}

static inline bool upgrade_mmap_lock_carefully(struct mm_struct *mm, struct pt_regs *regs)
{
	mmap_read_unlock(mm);
	if (regs && !user_mode(regs)) {
		unsigned long ip = exception_ip(regs);
		if (!search_exception_tables(ip))
			return false;
	}
	return !mmap_write_lock_killable(mm);
}

/*
 * Helper for page fault handling.
 *
 * This is kind of equivalent to "mmap_read_lock()" followed
 * by "find_extend_vma()", except it's a lot more careful about
 * the locking (and will drop the lock on failure).
 *
 * For example, if we have a kernel bug that causes a page
 * fault, we don't want to just use mmap_read_lock() to get
 * the mm lock, because that would deadlock if the bug were
 * to happen while we're holding the mm lock for writing.
 *
 * So this checks the exception tables on kernel faults in
 * order to only do this all for instructions that are actually
 * expected to fault.
 *
 * We can also actually take the mm lock for writing if we
 * need to extend the vma, which helps the VM layer a lot.
 */
struct vm_area_struct *lock_mm_and_find_vma(struct mm_struct *mm,
			unsigned long addr, struct pt_regs *regs)
{
	struct vm_area_struct *vma;

	if (!get_mmap_lock_carefully(mm, regs))
		return NULL;

	vma = find_vma(mm, addr);
	if (likely(vma && (vma->vm_start <= addr)))
		return vma;

	/*
	 * Well, dang. We might still be successful, but only
	 * if we can extend a vma to do so.
	 */
	if (!vma || !(vma->vm_flags & VM_GROWSDOWN)) {
		mmap_read_unlock(mm);
		return NULL;
	}

	/*
	 * We can try to upgrade the mmap lock atomically,
	 * in which case we can continue to use the vma
	 * we already looked up.
	 *
	 * Otherwise we'll have to drop the mmap lock and
	 * re-take it, and also look up the vma again,
	 * re-checking it.
	 */
	if (!mmap_upgrade_trylock(mm)) {
		if (!upgrade_mmap_lock_carefully(mm, regs))
			return NULL;

		vma = find_vma(mm, addr);
		if (!vma)
			goto fail;
		if (vma->vm_start <= addr)
			goto success;
		if (!(vma->vm_flags & VM_GROWSDOWN))
			goto fail;
	}

	if (expand_stack_locked(vma, addr))
		goto fail;

success:
	mmap_write_downgrade(mm);
	return vma;

fail:
	mmap_write_unlock(mm);
	return NULL;
}
#endif /* CONFIG_LOCK_MM_AND_FIND_VMA */
