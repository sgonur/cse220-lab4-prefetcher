/***************************************************************************************
 * File         : prefetcher/pref_stride2.h
 * Description  : CSE220 Lab4 Part B. Second-chance PC stride prefetcher (see pref_stride2.c)
 ***************************************************************************************/

#ifndef __PREF_STRIDE2_H__
#define __PREF_STRIDE2_H__

#include "pref_common.h"

/* Same fields as stridepc's StridePC_Table_Entry, plus `mismatches`. */
typedef struct Stride2_Table_Entry_Struct {
  Flag trained;
  Flag valid;

  Addr last_addr;
  Addr load_addr;
  Addr start_index;
  Addr pref_last_index;
  int stride;

  Counter train_num;
  Counter pref_sent;
  Counter last_access;  // for lru
  uns mismatches;       // CHANGE: misfitting accesses in a row while trained
} Stride2_Table_Entry;

typedef struct Pref_Stride2_Struct {
  HWP_Info* hwp_info;
  Stride2_Table_Entry* stride_table;
  HWP_Type type;
} Pref_Stride2;

void pref_stride2_init(HWP* hwp);
void pref_stride2_dl0_miss(Addr lineAddr, Addr loadPC);
void pref_stride2_dl0_hit(Addr lineAddr, Addr loadPC);
void pref_stride2_train(uns8 proc_id, Addr lineAddr, Addr loadPC, Flag is_hit);

#endif /* __PREF_STRIDE2_H__ */
