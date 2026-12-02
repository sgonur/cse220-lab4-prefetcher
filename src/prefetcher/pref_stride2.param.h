/***************************************************************************************
 * File         : prefetcher/pref_stride2.param.h
 * Description  : CSE220 Lab4 Part B. Externs for pref_stride2.param.def
 ***************************************************************************************/

#ifndef __PREF_STRIDE2_PARAM_H__
#define __PREF_STRIDE2_PARAM_H__

#include "globals/global_types.h"

#define DEF_PARAM(name, variable, type, func, def, const) extern const type variable;
#include "pref_stride2.param.def"
#undef DEF_PARAM

#endif
