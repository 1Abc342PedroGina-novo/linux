/* SPDX License Identifier: GPL-2.0 */

#ifndef LINUX_IMPORTANCE_H
#define LINUX_IMPORTANCE_H

#include <linux/types.h>

/*
 * bit layout of ->bits:
 *   [0..N]   refcount
 *   [N+1]    IMPORTANCE_F_DEAD     (object is being torn down)
 *   [N+2]    IMPORTANCE_F_COALESCED
 */
#define IMPORTANCE_REFCNT_BITS   30
#define IMPORTANCE_REFCNT_MASK   ((1U << IMPORTANCE_REFCNT_BITS) - 1)

#define IMPORTANCE_F_DEAD        (1U << (IMPORTANCE_REFCNT_BITS + 1))
#define IMPORTANCE_F_COALESCED   (1U << (IMPORTANCE_REFCNT_BITS + 2))

#define IMPORTANCE_INHERITED		BIT(0)
#define IMPORTANCE_TRANSITION		BIT(1)
#define IMPORTANCE_COALESCED		BIT(2)
#define IMPORTANCE_SELF_REF		BIT(3)
#define IMPORTANCE_DROPPED		BIT(4)

struct kern_importance {
	atomic_t                           bits;      
	u32                                made;      
	struct list_head                   msgs;    
	u32                                externcnt; 
	u32                                externdrop; 
#ifdef CONFIG_IMPORTANCE_DEBUG
	u32                                refs_added;                   
	u32                                refs_added_inherit_from;    
	u32                                refs_added_transition;        
	u32                                refs_self_added;            
	u32                                refs_inherited;
	u32                                refs_coalesced;        
	u32                                refs_dropped;               
#endif
};

#endif
