/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_MSG_H
#define _LINUX_MSG_H

/* Modified by Pedro Emanuel 2026 */

#include <linux/list.h>
#include <uapi/linux/msg.h>
#include <linux/importance.h>
#include <linux/ipc.h>

struct kern_msg {
	struct list_head             list;
	struct kern_ipc_perm perm;   
	struct kern_importance *importance;  
	struct list_head            inheritance; 
	u32				aux_size;
	u32      		keep_alive;  
	u8                  	_padding;
	u32                  ppriority;   
	u32                  sign;
	u32			flags;
	char*			name;
	void			*wake_up_reference;
    	u64			buffer_size;
	union {
		u32         big_data[192 / 4];
		struct {
			u32   small_data[IKM_SMALL_MSG_SIZE / 4];
			void *kdata;
			void __user *udata;
			u32	size;
		} __attribute__((packed, aligned(4)));
	};
};
/* one msg_msg structure for each message */
struct msg_msg {
	struct kern_msg		*msg;
	struct list_head m_list;
	long m_type;
	size_t m_ts;		/* message text size */
	struct msg_msgseg *next;
	void *security;
	/* the actual message follows immediately */
};


#endif /* _LINUX_MSG_H */
