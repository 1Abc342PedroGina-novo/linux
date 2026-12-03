/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_IPC_H
#define _LINUX_IPC_H

/* Modified by Pedro Emanuel, 2026 */

#include <linux/spinlock_types.h>
#include <linux/uidgid.h>
#include <linux/rhashtable-types.h>
#include <uapi/linux/ipc.h>
#include <linux/refcount.h>

struct task_struct;
struct kobject;

struct ipc_perm_space {
	spinlock_t    is_lock;
	refcount_t is_bits;      
	u32 table_hashed;
	u32 table_free;  
	unsigned int    is_entropy:1;
	unsigned long   is_policy;    
	struct task_struct*        owner;      
	u32     is_label;      
	u32 is_low_mod;   
	u32 is_high_mod;  
	u32 is_table_size_soft_limit;
	u32 is_table_size_hard_limit; 
};

enum IPC_TYPE {
	IPC_PERM,
	IPC_KOBJECT, //SysFS
	IPC_MSG,
	IPC_MQUEUE,
	IPC_UTIL,
	IPC_SEM,
	IPC_TASK_STRUCT,
	IPC_SHM,
	IPC_SERVICE,
	IPC_ANSWER,
	IPC_REPLY
};

enum ipc_chan_state {
	IPC_CHAN_NONE = 0,	/* recém-criado, sem memória associada   */
	IPC_CHAN_ALLOCATED,	/* memória alocada, kobject ainda não    */
	IPC_CHAN_REGISTERED,	/* kobject criado, driver ainda não      */
	IPC_CHAN_LIVE,		/* ativo, aceita mensagens               */
	IPC_CHAN_DRAINING,	/* não aceita novas, esvaziando a fila   */
	IPC_CHAN_DYING,		/* destroy iniciado, não aceita novas    */
	IPC_CHAN_DEAD,		/* destruído, aguardando último ref      */
	IPC_CHAN_RESETTING,	/* hotplug: kobject será recriado        */
	IPC_CHAN_QUIESCED,	/* suspenso (ex.: runtime PM), sem msgs  */
	IPC_CHAN_FAULTED,	/* erro fatal no driver, sem msgs        */
	IPC_CHAN_MAX,
};

struct ipc_kobject { //SysFS, ProcFS
	struct kobject                *kobj;      
	spinlock_t                    lock;      
	struct kobj_attribute	      *kobject_ops;
	struct proc_ops 	      *procfs_ops;
	struct sysfs_ops	      *sysfs_ops;
	struct file_operations	      *debugfs_ops;
	union {
		struct {
			enum ipc_chan_state 	state;
			u8                 filtered  : 1;
			u8                 unused1   : 7;
			u8                 unused2;
		};
		u32                        io_bits;
	};

	unsigned long
		kobject_stable               : 1,
		kobject_permanent            : 1,
		kobject_movable_send         : 1;

	union {
		const void                 *iol_pointer;
		unsigned long               ioo_value;
		ktime_t                     time;
	};
};


struct kern_ipc_pset {
	struct ipc_kobject      sysfs_kobject;
	wait_queue_head_t       wq;
	struct klist            ips_klist;
};

/* used by in-kernel data structures */
struct kern_ipc_perm {
	struct ipc_perm_space		*space;
	struct ipc_kobject		*sysfs_kobject;
	wait_queue_head_t wq;
	spinlock_t	lock;
	bool		deleted;
	int		id;
	key_t		key;
	kuid_t		uid;
	kgid_t		gid;
	kuid_t		cuid;
	kgid_t		cgid;
	umode_t		mode;
	unsigned long	seq;
	void		*security;
	unsigned long                   ip_timetrack;   
	u32                        made_bt;    
	u32                        made_pid;   
	u32		ipc_waitq
		    , ip_fullwaiters:1           
		    , ip_sprequests:1            
		    , ip_spimportant:1          
		    , ip_impdonation:1          
		    , ip_tempowner:1              
		    , ip_guarded:1                
		    , ip_strict_guard:1         
		    , ip_sync_link_state:3      
		    , ip_sync_bootstrap_checkin:1
		    , ip_tg_block_tracking:1     
		    , ip_has_watchport:1         
		    , ip_kernel_iotier_override:2
		    , ip_kernel_qos_override:3    
	
		    , ip_srp_lost_link:1        
		    , ip_srp_msg_sent:1           
		    , ip_bootstrap:1            
		    , __ip_unused:6;            
		    
	struct rhash_head khtnode;

	struct rcu_head rcu;
	refcount_t refcount;
	u32                      ip_impcount;   
	u32           ip_msg_count;
	u32              ip_srights;
	u32              ip_sorights;

} ____cacheline_aligned_in_smp __randomize_layout;



#endif /* _LINUX_IPC_H */
