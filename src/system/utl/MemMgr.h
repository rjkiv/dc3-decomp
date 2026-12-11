#pragma once
#include "MemHeap.h"
#include "types_compat.h"

extern const char *gStlAllocName;
extern bool gStlAllocNameLookup;
extern class CriticalSection *gMemLock;
extern bool gInsideMemFunc;

void PhysDelta(const char *);
bool MemUseLowestMip();
bool MemUseLowestMipException(const char *);

/** Get the largest block of physical memory we can successfully allocate. */
int _GetFreePhysicalMemory();
/** Get the largest block of system memory we can successfully allocate. */
int _GetFreeSystemMemory();

const char *MemHeapName(int heapNum);
int MemFindAddrHeap(void *addr);
int GetCurrentHeapNum();
int MemNumHeaps();
int MemFindHeap(const char *);
void MemPushHeap(int heapNum);
void MemPopHeap();
void MemForceNewOperatorAlign(int iAlign);
void MemTrackAlloc(
    int req,
    int act,
    const char *type,
    void *mem,
    bool pooled,
    unsigned char strat,
    const char *file,
    int line
);
void MemTrackFree(void *);
void MemTrackRealloc(void *, int, int, void *);
int MemHeapSize(int heapNum);
void MemPrint(int heap, class TextStream &s, bool freeOnly);
void MemInit();
void MemDelta(const char *msg, int heapNum);
int MemAllocSize(void *iMem);
void *MemResizeElem(
    void *&data,
    int &size,
    void *elem,
    int oldElemSize,
    int newElemSize,
    const char *file,
    int line,
    const char *type
);
void MemFreeBlockStats(int, int &, int &, int &, int &, int &);
MemHeapStack &ThreadMemStack(bool);
void MemPrintOverview(int, char *const);

#define kNoHeap -3
#define kSystemHeap -1

void MemPushTemp();
void MemPopTemp();

struct MemDoTempAllocations {
    MemDoTempAllocations() { MemPushTemp(); }
    ~MemDoTempAllocations() { MemPopTemp(); }
};

struct MemHeapTracker {
    MemHeapTracker(int x) { MemPushHeap(x); }
    ~MemHeapTracker() { MemPopHeap(); }
};

void *MemTruncate(
    void *iMem,
    int iSizeBytes,
    const char *file = "unknown",
    int line = 0,
    const char *type = "unknown"
);
void *_MemAllocTemp(int iSize, const char *file, int line, const char *type, int iAlign);
void *MemRealloc(
    void *mem, int newSize, const char *file, int line, const char *type, int align
);
void *MemAlloc(int size, const char *file, int line, const char *type, int iAlign = 0);
void MemFree(
    void *iMem, const char *file = "unknown", int line = 0, const char *type = "unknown"
);
void *MemOrPoolAlloc(int size, const char *file, int line, const char *name);
void *MemOrPoolAllocSTL(int sz, const char *file, int line, const char *type);
void MemOrPoolFree(
    int,
    void *mem,
    const char *file = "unknown",
    int line = 0,
    const char *name = "unknown"
);
void MemOrPoolFreeSTL(int, void *mem, const char *file, int line, const char *type);

void *operator new(size_t size);
void *operator new[](size_t size);
void operator delete(void *mem);
void operator delete[](void *mem);

// for Hmx::Objects and their derivatives
#define OBJ_MEM_OVERLOAD(line_num)                                                       \
    static void *operator new(size_t iSize) {                                            \
        return MemAlloc(iSize, __FILE__, line_num, StaticClassName().Str(), 0);          \
    }                                                                                    \
    static void *operator new[](size_t iSize) {                                          \
        return MemAlloc(iSize, __FILE__, line_num, StaticClassName().Str(), 0);          \
    }                                                                                    \
    static void operator delete(void *iMem) {                                            \
        MemFree(iMem, __FILE__, line_num, StaticClassName().Str());                      \
    }                                                                                    \
    static void operator delete[](void *iMem) {                                          \
        MemFree(iMem, __FILE__, line_num, StaticClassName().Str());                      \
    }

// for everything else
#define MEM_OVERLOAD(class_name, line_num)                                               \
    static void *operator new(size_t iSize) {                                            \
        return MemAlloc(iSize, __FILE__, line_num, #class_name, 0);                      \
    }                                                                                    \
    static void *operator new[](size_t iSize) {                                          \
        return MemAlloc(iSize, __FILE__, line_num, #class_name, 0);                      \
    }                                                                                    \
    static void operator delete(void *iMem) {                                            \
        MemFree(iMem, __FILE__, line_num, #class_name);                                  \
    }                                                                                    \
    static void operator delete[](void *iMem) {                                          \
        MemFree(iMem, __FILE__, line_num, #class_name);                                  \
    }

#define MEM_TEMP_OVERLOAD(class_name, line_num)                                          \
    static void *operator new(size_t iSize) {                                            \
        return _MemAllocTemp(iSize, __FILE__, line_num, #class_name, 0);                 \
    }                                                                                    \
    static void *operator new[](size_t iSize) {                                          \
        return _MemAllocTemp(iSize, __FILE__, line_num, #class_name, 0);                 \
    }                                                                                    \
    static void operator delete(void *iMem) {                                            \
        MemFree(iMem, __FILE__, line_num, #class_name);                                  \
    }                                                                                    \
    static void operator delete[](void *iMem) {                                          \
        MemFree(iMem, __FILE__, line_num, #class_name);                                  \
    }
