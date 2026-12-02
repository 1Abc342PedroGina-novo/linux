#include <linux/ipc.h>
#include "../mm/slub.h"

kmem_cache*  ipc_sysfs_cache;

int __init init_ipc_cache(void)
{
	ipc_sysfs_cache = KMEM_CACHE(ipc_kobject, SLAB_HWCACHE_ALIGN);
	if (!ipc_sysfs_cache)
		return -ENOMEM;

	return 0;
}


struct ipc_kobject *alloc_ipc_kobject(void)
{
	struct ipc_kobject *kobject;

	kobject = kmem_cache_zalloc(ipc_sysfs_cache, GFP_KERNEL);
	if (!kobject)
		return NULL;

	spin_lock_init(&kobject->lock);
	return kobject;
}

void free_ipc_kobject(struct ipc_kobject *kobject)
{
	if (kobject)
		kmem_cache_free(ipc_sysfs_cache, kobject);
}

#define ikalloc   alloc_ipc_kobject()
#define ikfree    free_ipc_kobject()
