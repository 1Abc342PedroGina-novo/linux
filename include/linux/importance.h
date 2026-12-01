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
