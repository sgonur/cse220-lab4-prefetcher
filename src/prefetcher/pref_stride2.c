/***************************************************************************************
 * File         : prefetcher/pref_stride2.c
 * Description  : CSE220 Lab4 Part B. "Second-chance" PC stride prefetcher for the L1D.
 *
 * This is Scarab's PC-based stride prefetcher (pref_stridepc.c) with ONE change.
 *
 * Original stridepc: once a load PC is trained on a stride, a single access whose
 * stride does not fit throws the training away, and the PC has to see the same stride
 * PREF_STRIDEPC_TRAINNUM times again before it prefetches again.
 *
 * stride2: a trained PC keeps its stride through up to PREF_STRIDE2_MISMATCH_LIMIT
 * misfitting accesses in a row (default 1, i.e. one "second chance"). Any access that
 * fits the stride resets the count. Only after more misfits in a row does it retrain.
 * With PREF_STRIDE2_MISMATCH_LIMIT = 0 it behaves exactly like stridepc.
 *
 * Everything else (table, training, prefetch distance/degree) is unchanged and uses
 * stridepc's existing parameters (--pref_stridepc_*), so they can be tuned as usual.
 * Only the L1D (dl0) hooks are provided: this prefetcher is meant for the DCACHE level.
 ***************************************************************************************/

#include "prefetcher/pref_stride2.h"

#include "globals/assert.h"
#include "globals/global_defs.h"
#include "globals/global_types.h"
#include "globals/global_vars.h"
#include "globals/utils.h"

#include "core.param.h"
#include "general.param.h"
#include "memory/memory.param.h"
#include "prefetcher/pref.param.h"
#include "prefetcher/pref_stride2.param.h"
#include "prefetcher/pref_stridepc.param.h"

#include "prefetcher/pref_common.h"

#include "statistics.h"

static Pref_Stride2 stride2;

void pref_stride2_init(HWP* hwp) {
  if (!pref_hwp_enabled(hwp))
    return;
  ASSERTM(0, pref_hwp_instance_enabled(hwp, PREF_TRAIN_LEVEL_DCACHE) &&
                 !pref_hwp_instance_enabled(hwp, PREF_TRAIN_LEVEL_UMLC) &&
                 !pref_hwp_instance_enabled(hwp, PREF_TRAIN_LEVEL_UL1),
          "stride2 is an L1D prefetcher: configure it in --pref_dcache_prefetchers only\n");
  hwp->hwp_info->enabled = TRUE;
  stride2.hwp_info = hwp->hwp_info;
  stride2.type = pref_hwp_instance_dest(hwp, PREF_TRAIN_LEVEL_DCACHE);
  stride2.stride_table = (Stride2_Table_Entry*)calloc(PREF_STRIDEPC_TABLE_N, sizeof(Stride2_Table_Entry));
}

/* Dcache (L1D) training: the dl0 hooks carry no proc_id. */
void pref_stride2_dl0_hit(Addr lineAddr, Addr loadPC) {
  pref_stride2_train(0, lineAddr, loadPC, TRUE);
}

void pref_stride2_dl0_miss(Addr lineAddr, Addr loadPC) {
  pref_stride2_train(0, lineAddr, loadPC, FALSE);
}

/* Same as pref_stridepc_train(), except for the lines marked "CHANGE". */
void pref_stride2_train(uns8 proc_id, Addr lineAddr, Addr loadPC, Flag is_hit) {
  int ii;
  int idx = -1;

  Addr lineIndex = lineAddr >> LOG2(DCACHE_LINE_SIZE);
  Stride2_Table_Entry* entry = NULL;

  int stride;

  if (loadPC == 0) {
    return;  // no point hashing on a null address
  }
  for (ii = 0; ii < PREF_STRIDEPC_TABLE_N; ii++) {
    if (stride2.stride_table[ii].load_addr == loadPC && stride2.stride_table[ii].valid) {
      idx = ii;
      break;
    }
  }
  if (idx == -1) {
    if (is_hit) {  // only allocate a new entry on a miss
      return;
    }
    for (ii = 0; ii < PREF_STRIDEPC_TABLE_N; ii++) {
      if (!stride2.stride_table[ii].valid) {
        idx = ii;
        break;
      }
      if (idx == -1 || (stride2.stride_table[idx].last_access < stride2.stride_table[ii].last_access)) {
        idx = ii;
      }
    }
    stride2.stride_table[idx].trained = FALSE;
    stride2.stride_table[idx].valid = TRUE;
    stride2.stride_table[idx].stride = 0;
    stride2.stride_table[idx].train_num = 0;
    stride2.stride_table[idx].pref_sent = 0;
    stride2.stride_table[idx].mismatches = 0;  // CHANGE: new field
    stride2.stride_table[idx].last_addr = lineIndex;
    stride2.stride_table[idx].load_addr = loadPC;
    stride2.stride_table[idx].last_access = cycle_count;
    return;
  }

  entry = &stride2.stride_table[idx];
  entry->last_access = cycle_count;
  stride = lineIndex - entry->last_addr;

  if (!entry->trained) {
    if (stride == 0)
      return;
    if (entry->stride != stride) {
      entry->stride = stride;
      entry->train_num = 1;
    } else {
      entry->train_num++;
    }
    if (entry->train_num == PREF_STRIDEPC_TRAINNUM) {
      entry->trained = TRUE;
      entry->mismatches = 0;  // CHANGE
      entry->start_index = lineIndex;
      entry->pref_last_index = entry->start_index + (PREF_STRIDEPC_STARTDIS * entry->stride);
      entry->pref_sent = 0;
    }
  } else {
    Addr pref_index;
    Addr curr_idx = lineIndex;

    if (entry->pref_sent)
      entry->pref_sent--;

    if ((stride % entry->stride == 0) &&
        (((stride > 0) && (curr_idx >= entry->start_index) && (curr_idx <= entry->pref_last_index)) ||
         ((stride < 0) && (curr_idx <= entry->start_index) && (curr_idx >= entry->pref_last_index)))) {
      // the access fits the learned stride: keep sending prefetches
      entry->mismatches = 0;  // CHANGE: a fitting access resets the misfit count
      for (ii = 0; (ii < PREF_STRIDEPC_DEGREE && entry->pref_sent < PREF_STRIDEPC_DISTANCE); ii++, entry->pref_sent++) {
        pref_index = entry->pref_last_index + entry->stride;

        ASSERT(proc_id, proc_id == (pref_index >> (58 - LOG2(DCACHE_LINE_SIZE))));

        if (!pref_addto_dest_req_queue(proc_id, stride2.type, pref_index, stride2.hwp_info->id))
          break;  // queue is full

        STAT_EVENT(proc_id, STRIDE2_ISSUE);
        entry->pref_last_index = pref_index;
      }
    } else if (entry->mismatches < PREF_STRIDE2_MISMATCH_LIMIT) {
      // CHANGE: the access does not fit, but forgive it and keep the learned stride
      entry->mismatches++;
      STAT_EVENT(proc_id, STRIDE2_FORGIVEN);
    } else {
      // stride has changed: retrain (this is all the original stridepc ever does here)
      entry->trained = FALSE;
      entry->train_num = 1;
      entry->mismatches = 0;  // CHANGE
      STAT_EVENT(proc_id, STRIDE2_RETRAIN);
    }
  }
  entry->last_addr = lineIndex;
}
