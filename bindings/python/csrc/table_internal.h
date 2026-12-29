#ifndef TABLE_C_INTERNAL_H
#define TABLE_C_INTERNAL_H

#include "table.h"

#include <limits.h>

#define TABLE_MAGIC UINT32_C(0x54424c31)
#define TABLE_TREE_MAGIC UINT32_C(0x54524531)

void *table_alloc(size_t size);
void *table_calloc(size_t count, size_t size);
void *table_realloc(void *pointer, size_t size);
void table_dealloc(void *pointer);
bool table_size_add(size_t left, size_t right, size_t *result);
bool table_size_mul(size_t left, size_t right, size_t *result);

bool table_normalize_limits(const TableLimits *source, TableLimits *normalized,
                            const char **invalid_limit);

#ifdef TABLE_ENABLE_TEST_HOOKS
void table_test_alloc_fail_after(size_t allocation_index);
void table_test_alloc_disable(void);
size_t table_test_alloc_count(void);
#endif

#endif
