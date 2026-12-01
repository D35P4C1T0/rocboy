#ifndef ROC_ABI_H
#define ROC_ABI_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t* bytes;
    size_t capacity_or_alloc_ptr;
    size_t length;
} RocStr;

typedef struct {
    void* elements;
    size_t length;
    size_t capacity_or_alloc_ptr;
} RocList;

void* roc_alloc(size_t size, size_t align);
void roc_dealloc(void* ptr, size_t align);
void* roc_realloc(void* ptr, size_t new_size, size_t align);

static inline int roc_str_is_small(RocStr s) {
    return (intptr_t)s.length < 0;
}

static inline size_t roc_str_len(const RocStr* s) {
    if (roc_str_is_small(*s)) {
        const uint8_t* p = (const uint8_t*)s;
        return (size_t)(p[sizeof(RocStr) - 1] ^ 0x80u);
    }
    return s->length;
}

static inline const char* roc_str_ptr(const RocStr* s) {
    if (roc_str_is_small(*s)) {
        return (const char*)s;
    }
    return (const char*)s->bytes;
}

static inline RocStr roc_str_from_cstr(const char* cstr) {
    size_t len = strlen(cstr);
    RocStr s;
    memset(&s, 0, sizeof(s));
    if (len < sizeof(RocStr)) {
        uint8_t* p = (uint8_t*)&s;
        memcpy(p, cstr, len);
        p[sizeof(RocStr) - 1] = (uint8_t)(len | 0x80u);
        return s;
    }
    size_t extra = sizeof(size_t);
    uint8_t* base = (uint8_t*)roc_alloc(extra + len, sizeof(size_t));
    uint8_t* data = base + extra;
    *((intptr_t*)(data - sizeof(intptr_t))) = 1;
    memcpy(data, cstr, len);
    s.bytes = data;
    s.capacity_or_alloc_ptr = len << 1;
    s.length = len;
    return s;
}

static inline void roc_str_decref(RocStr s) {
    if (roc_str_is_small(s)) return;
    uint8_t* alloc_ptr = NULL;
    if (s.capacity_or_alloc_ptr & 1u) {
        alloc_ptr = (uint8_t*)(s.capacity_or_alloc_ptr & ~(size_t)1u);
    } else {
        alloc_ptr = s.bytes;
    }
    if (!alloc_ptr) return;
    intptr_t* rc = (intptr_t*)(alloc_ptr - sizeof(intptr_t));
    if (*rc == 0) return;
    if (__atomic_sub_fetch(rc, 1, __ATOMIC_RELAXED) == 0) {
        roc_dealloc(alloc_ptr - sizeof(size_t), sizeof(size_t));
    }
}

static inline RocList roc_list_empty(void) {
    RocList l = { NULL, 0, 0 };
    return l;
}

static inline RocList roc_list_alloc_pod(size_t count, size_t elem_size, size_t elem_align) {
    if (count == 0) return roc_list_empty();
    size_t alloc_align = elem_align > sizeof(size_t) ? elem_align : sizeof(size_t);
    size_t header = alloc_align;
    uint8_t* base = (uint8_t*)roc_alloc(header + count * elem_size, alloc_align);
    uint8_t* data = base + header;
    *((intptr_t*)(data - sizeof(intptr_t))) = 1;
    RocList l;
    l.elements = data;
    l.length = count;
    l.capacity_or_alloc_ptr = count << 1;
    return l;
}

static inline void roc_list_decref_pod(RocList l, size_t elem_align) {
    uint8_t* alloc_ptr = NULL;
    if (l.capacity_or_alloc_ptr & 1u) {
        alloc_ptr = (uint8_t*)(l.capacity_or_alloc_ptr & ~(size_t)1u);
    } else {
        alloc_ptr = (uint8_t*)l.elements;
    }
    if (!alloc_ptr) return;
    size_t alloc_align = elem_align > sizeof(size_t) ? elem_align : sizeof(size_t);
    size_t header = alloc_align;
    intptr_t* rc = (intptr_t*)(alloc_ptr - sizeof(intptr_t));
    if (*rc == 0) return;
    if (__atomic_sub_fetch(rc, 1, __ATOMIC_RELAXED) == 0) {
        roc_dealloc(alloc_ptr - header, alloc_align);
    }
}

#endif
