#include "utl/MemMgr.h"
#include "MemHeap.h"
#include "MemTracker.h"
#include "os/Memory.h"
#include "obj/Data.h"
#include "os/CritSec.h"
#include "os/Debug.h"
#include "os/OSFuncs.h"
#include "os/System.h"
#include "os/Memory.h"
#include "utl/Option.h"
#include "utl/PoolAlloc.h"
#include "utl/TextStream.h"
#include "xdk/XAPILIB.h"
#include "xdk/xapilibi/processthreadsapi.h"
#include "xdk/xapilibi/winbase.h"
#include <cstdlib>

#define MAX_HEAPS 16
#define MAX_BUF_THREADS 32

static int gThreadIds[MAX_BUF_THREADS] = { -1 };
int MemHeapStack::sDefaultHeap = -1;
const char *gStlAllocName = "StlAlloc";

static MemHeapStack gNullMemStack = {};
static MemHeapStack gThreadBuf[MAX_BUF_THREADS] = {};
int gSingleHeap = 0;
static int gUnknown0 = 0;
static MemHeap gHeaps[MAX_HEAPS] = {};
static bool sTinyHeapInitialized = false;
static bool gInitted = false;
bool gbUseLowestMip = false;
bool gInsideMemFunc = false;
static int gCurThread = 0;
static int gNumThreads = 0;
static int gUnknown1 = 0;
static int gUnknown2 = 0;
static int gNumHeaps = 0;
static int gCheckConsistency = 0;
static int gNewOperatorAlign = 0;
bool gStlAllocNameLookup = false;
CriticalSection *gMemLock = nullptr;
CriticalSection *gMemStackLock = nullptr;
std::vector<String> gUseLowestMipExceptions;

bool gMemoryUsageTest = false;
String gMemLogType;

void *operator new(unsigned int size) {
    return MemAlloc(size, __FILE__, 0x5CF, "new", gNewOperatorAlign);
}

void *operator new[](unsigned int size) {
    return MemAlloc(size, __FILE__, 0x5E6, "new[]");
}

void operator delete(void *v) { MemFree(v, "unknown", 0, "unknown"); }
void operator delete[](void *v) { MemFree(v, "unknown", 0, "unknown"); }

void PhysDelta(const char *msg) {
    static int gPhysicalUsage = -1;
    if (gPhysicalUsage == -1) {
        gPhysicalUsage = PhysicalUsage();
    }
    MEMORYSTATUS status;
    GlobalMemoryStatus(&status);
    TheDebug << msg << " free:" << status.dwAvailPhys << " usage:" << PhysicalUsage()
             << " delta usage:" << PhysicalUsage() - gPhysicalUsage << "\n";
    gPhysicalUsage = PhysicalUsage();
}

bool MemUseLowestMip() { return gbUseLowestMip; }

int _GetFreePhysicalMemory() {
    int low = 0;
    int high = 0x40000000;
    int mid;
    do {
        mid = (high + low) / 2;
        void *ptr = XPhysicalAlloc(mid, -1, 0, 4);
        if (ptr) {
            low = mid;
            XPhysicalFree(ptr);
        } else {
            high = mid;
        }
    } while (low + 1 < high);
    return low;
}

int _GetFreeSystemMemory() {
    int low = 0;
    int high = 0x40000000;
    int mid;
    do {
        mid = (high + low) / 2;
        void *ptr = malloc(mid);
        if (ptr) {
            low = mid;
            free(ptr);
        } else {
            high = mid;
        }
    } while (low + 1 < high);
    return low;
}

int MemNumHeaps() { return gNumHeaps; }

void MemFree(void *iMem, const char *file, int line, const char *type) {
    if (iMem) {
        CritSecTracker tracker(gMemLock);
        int freeTotal = 0;
        int i;
        for (i = 0; i < gNumHeaps; i++) {
            freeTotal = gHeaps[i].Free((int *)iMem);
            if (freeTotal)
                break;
        }
        if (i == gNumHeaps) {
            if (iMem >= (void *)0xA0000000) {
                PhysicalFree(iMem);
            } else {
                free(iMem);
            }
        }
        if (gMemTracker) {
            MemTrackFree(iMem);
            if (gMemTracker->GetHeapOnly()) {
                gMemTracker->HeapStatsAt((char)i).Free(freeTotal, freeTotal);
            }
        }
    }
}

void MemForceNewOperatorAlign(int iAlign) { gNewOperatorAlign = iAlign; }

void *
MemTruncate(void *iMem, int iSizeBytes, const char *file, int line, const char *type) {
    CritSecTracker tracker(gMemLock);
    if (!iMem)
        return nullptr;
    else if (iSizeBytes == 0) {
        MemFree(iMem);
        return nullptr;
    } else {
        int sizey = iSizeBytes + 3;
        int allocSize = sizey >> 2;
        int i;
        int i60;
        void *truncated = nullptr;
        for (i = 0; i < gNumHeaps; i++) {
            truncated = gHeaps[i].Truncate((int *)iMem, allocSize, i60);
            if (truncated)
                break;
        }
        if (i == gNumHeaps) {
            truncated = realloc(iMem, iSizeBytes);
            i60 = allocSize;
        }
        MemTrackRealloc(iMem, iSizeBytes, i60 * sizeof(int), truncated);
        return truncated;
    }
}

const char *MemHeapName(int heap) {
    if (heap == -2)
        return "physical";
    else if (heap < 0)
        return "system";
    else
        return gHeaps[heap].Name();
}

int MemHeapSize(int heap) { return gHeaps[heap].SizeWords() * 4; }

int MemFindAddrHeap(void *addr) {
    for (int i = 0; i < gNumHeaps; i++) {
        if (addr >= gHeaps[i].Start() && addr < gHeaps[i].End()) {
            return i;
        }
    }
    return -2;
}

void MemPrint(int heap, TextStream &s, bool freeOnly) {
    CritSecTracker tracker(gMemLock);
    gHeaps[heap].Print(s, freeOnly);
}

void *MemOrPoolAlloc(int size, const char *file, int line, const char *name) {
    if (size == 0) {
        return nullptr;
    } else if (size > 0x80) {
        return MemAlloc(size, file, line, name);
    } else {
        return PoolAlloc(size, size, file, line, name);
    }
}

void MemOrPoolFree(int poolIdx, void *mem, const char *file, int line, const char *name) {
    if (mem) {
        if (poolIdx > 0x80) {
            MemFree(mem, file, line, name);
        } else {
            PoolFree(poolIdx, mem, file, line, name);
        }
    }
}

void MemOrPoolFreeSTL(int sz, void *mem, const char *file, int line, const char *type) {
    if (mem) {
        if (sz > 0x80) {
            MemFree(mem, file, line, type);
        } else {
            PoolFree(sz, mem, file, line, type);
        }
    }
}

static void AddHeap(
    int heap,
    int bytes,
    const char *name,
    bool handle,
    int region,
    MemHeap::Strategy strategy,
    int debug_level,
    bool allow_temp
) {
    void *raw_mem = malloc(bytes);
    if (!raw_mem) {
        int max = 0x40000000;
        raw_mem = malloc(max);
        MILO_ASSERT(raw_mem, 0x32C);
        if (bytes > max) {
            MILO_LOG(
                "not enough memory for heap \"%s\". Requested: %d. Available: %d\n",
                name,
                bytes,
                max
            );
        }
        bytes = max;
    }
    gHeaps[heap].Init(
        name,
        gNumHeaps,
        (int *)raw_mem,
        bytes >> 2,
        handle,
        strategy,
        debug_level,
        allow_temp
    );
}

static void AddHeap(int heap, int bytes, DataArray *data) {
    Symbol handle("handle");
    Symbol region("region");
    Symbol debug("debug");
    Symbol strategy("strategy");
    Symbol allow_temp("allow_temp");
    const char *name = data->Str(0);
    bool iHandle = false;
    data->FindData(handle, iHandle, false);
    int iRegion = 0;
    data->FindData(region, iRegion, false);
    bool iAllowTemp = true;
    data->FindData(allow_temp, iAllowTemp, false);
    int iDebug = 0;
    data->FindData(debug, iDebug, false);
    int iStrategy = 0;
    data->FindData(strategy, iStrategy, false);
    AddHeap(
        heap, bytes, name, iHandle, iRegion, (MemHeap::Strategy)iStrategy, iDebug, iAllowTemp
    );
}

void *_MemAllocTemp(int iSize, const char *file, int line, const char *type, int iAlign) {
    MemDoTempAllocations tmp;
    return MemAlloc(iSize, file, line, type, iAlign);
}

void *MemOrPoolAllocSTL(int sz, const char *file, int line, const char *type) {
    if (sz == 0)
        return nullptr;
    else if (sz > 0x80) {
        MemDoTempAllocations tmp;
        return MemAlloc(sz, file, line, type, 0);
    } else {
        return PoolAlloc(sz, sz, file, line, type);
    }
}

void MemInit() {
    gMemLock = new CriticalSection();
    gMemStackLock = new CriticalSection();
    CritSecTracker tracker(gMemLock);
    bool disableMgr = false;
    bool enableTracking = false;
    bool noTrackImmediate = true;
    DataArray *cfg = SystemConfig("mem");
    cfg->FindData("check_consistency", gCheckConsistency);
    cfg->FindData("enable_tracking", enableTracking);
    cfg->FindData("disable_mgr", disableMgr);
    cfg->FindData("single_heap", gSingleHeap);
    cfg->FindData("no_track_immediate", noTrackImmediate, false);
    cfg->FindData("log_type", gMemLogType, false);
    cfg->FindData("use_lowest_mip", gbUseLowestMip, false);
    if (gbUseLowestMip) {
        DataArray *mipArr = cfg->FindArray("lowest_mip_exceptions", false);
        if (mipArr) {
            for (int i = 1; i < mipArr->Size(); i++) {
                String str(mipArr->Str(i));
                str.ToLower();
                gUseLowestMipExceptions.push_back(str);
            }
        }
    }
    int trackHeap = -1;
    cfg->FindData("track_heap", trackHeap, false);
    bool enableDejaReport;
    cfg->FindData("enable_deja_report", enableDejaReport, false);
    int trackedAllocs = -1;
    cfg->FindData("tracked_allocs", trackedAllocs, false);
    bool heapOnly = false;
    cfg->FindData("heap_only", heapOnly, false);
    bool spew = false;
    cfg->FindData("spew", spew, false);
    if (enableTracking) {
        MILO_LOG("MemTrack: free Memory %d\n", _GetFreeSystemMemory());
        MILO_LOG("MemTrack: free physical Memory %d\n", _GetFreePhysicalMemory());
    }
    DataArray *poolArr = cfg->FindArray("pool");
    if (UsingCD()) {
        if (cfg->FindArray("discReleaseHeaps")) {
            poolArr = cfg->FindArray("discReleasePool");
        }
    }
    PoolAllocInit(poolArr);
    if (!disableMgr) {
        void *mem = malloc(0x10000);
        DataArray *heapArr = cfg->FindArray("heaps");
        if (UsingCD()) {
            if (cfg->FindArray("discReleaseHeaps")) {
                heapArr = cfg->FindArray("discReleaseHeaps");
            }
        }
        if (gSingleHeap != 0) {
            gNumHeaps = 1;
        } else {
            gNumHeaps = heapArr->Size();
            MILO_ASSERT(gNumHeaps < MAX_HEAPS, 0x295);
        }
        int o12 = 0;
        Symbol size("size");
        AddHeap(
            heapArr->Size() - 1, 0x2500000, "tiny", false, 0, MemHeap::kFirstFit, 0, false
        );
        sTinyHeapInitialized = true;
        for (int i = heapArr->Size() - 1; i > 0; i--) {
            DataArray *heap = heapArr->Array(i);
            MILO_ASSERT(heap, 0x2B2);
            int heapSize = 0;
            heap->FindData(size, heapSize);
            if (gSingleHeap != 0) {
                o12 += heapSize;
                if (i == 1) {
                    AddHeap(0, o12, heap);
                }
                continue;
            }
            AddHeap(i - 1, heapSize, heap);
        }
        free(mem);
        MemHeapStack::sDefaultHeap = 0;
    }
    disableMgr = false;
    if (enableTracking) {
        MemTrackInit(trackHeap, trackedAllocs, heapOnly);
        MemTrackEnable(!noTrackImmediate);
        MemTrackSpew(spew);
        cfg->FindData("track_stl", gStlAllocNameLookup);
        MemDelta("-- MemTrackInit -- ", 0);
        if (OptionBool("memory_usage_test", false)) {
            gMemoryUsageTest = true;
            MILO_LOG("--- Executing Game in Memory Usage Test Mode ---\n");
            MemTrackSetReportName(OptionStr("budget_log", "mem_usage_test_x360.0000.csv"));
        }
        if (OptionBool("memory_alloc_test", false)) {
            MILO_LOG("--- Executing Game in Memory Alloc Test Mode ---\n");
            MemTrackSetReportName(OptionStr("budget_log", "alloc_test"));
        }
    }
    gInitted = true;
}

static bool HeapInitted() { return gInitted && gNumHeaps > 0; }

int MemAllocSize(void *iMem) {
    CritSecTracker tracker(gMemLock);
    if (!iMem)
        return 0;
    else {
        for (int i = 0; i < gNumHeaps; i++) {
            int size = gHeaps[i].AllocSize((int *)iMem);
            if (size != 0) {
                return size;
            }
        }
        MILO_FAIL("Can't determine size of allocation.");
        return 0;
    }
}

void *MemResizeElem(
    void *&data,
    int &size,
    void *elem,
    int oldElemSize,
    int newElemSize,
    const char *file,
    int line,
    const char *type
) {
    void *old = data;
    int suffixSize = 0;
    int prefixSize = (char *)elem - (char *)data;
    int newTotalSize = prefixSize;
    if (newElemSize > -1) {
        suffixSize = (size - newTotalSize) - oldElemSize;
        newTotalSize += suffixSize + newElemSize;
    }
    if (newTotalSize != size) {
        data = MemAlloc(newTotalSize, file, line, type);
        size = newTotalSize;
        if (prefixSize != 0) {
            memcpy(data, old, prefixSize);
        }
        if (suffixSize != 0) {
            memcpy(
                (char *)data + prefixSize + newElemSize,
                (char *)elem + oldElemSize,
                suffixSize
            );
        }
        MemFree(old, file, line, type);
    }
    return (char *)data + prefixSize;
}

void *MemRealloc(
    void *mem, int newSize, const char *file, int line, const char *type, int align
) {
    CritSecTracker tracker(gMemLock);
    if (gNumHeaps != 0) {
        int memSize = MemAllocSize(mem);
        void *dst = MemAlloc(newSize, file, line, type, align);
        memcpy(dst, mem, newSize < memSize ? newSize : memSize);
        MemFree(mem);
        return dst;
    } else {
        void *dst = realloc(mem, newSize);
        MemTrackRealloc(mem, newSize, ((newSize + 3) >> 2) * 4, dst);
        return dst;
    }
}

MemHeapStack &ThreadMemStack(bool alloc) {
    CritSecTracker t(gMemStackLock);
    if (gNumThreads == 0) {
        gThreadIds[0] = GetCurrentThreadId();
        gNumThreads = 1;
    } else {
        int cur;
        DWORD curThread = GetCurrentThreadId();
        if (gThreadIds[gCurThread] != curThread) {
            for (cur = 0; cur < gNumThreads; cur++) {
                DWORD curID = GetCurrentThreadId();
                if (gThreadIds[cur] == curID)
                    break;
            }
            if (!alloc) {
                return gNullMemStack;
            }
            if (cur == gNumThreads) {
                for (cur = 0; cur < gNumThreads; cur++) {
                    if (!ValidateThreadId(gThreadIds[cur])) {
                        MILO_ASSERT(gThreadBuf[cur].mSize == 0, 0x12E);
                        MILO_ASSERT(gThreadBuf[cur].mTempRefs == 0, 0x12F);
                        gThreadIds[cur] = GetCurrentThreadId();
                        break;
                    }
                }
                if (cur == gNumThreads) {
                    MILO_ASSERT(gNumThreads < MAX_BUF_THREADS, 0x138);
                    gThreadIds[cur] = GetCurrentThreadId();
                    gNumThreads++;
                }
            }
            gCurThread = cur;
        }
    }
    return gThreadBuf[gCurThread];
}

void MemPushHeap(int iHeap) {
    if (HeapInitted()) {
        MemHeapStack &s = ThreadMemStack(true);
        MILO_ASSERT_FMT(
            iHeap > kNoHeap && iHeap < gNumHeaps,
            "iHeap = %d, gNumHeaps=%d",
            iHeap,
            gNumHeaps
        );
        MILO_ASSERT(s.mSize + 1 < DIM(s.mStack), 0x1EA);
        s.mStack[s.mSize] = iHeap;
        s.mSize++;
    }
}

void MemPopHeap() {
    if (HeapInitted()) {
        MemHeapStack &s = ThreadMemStack(true);
        MILO_ASSERT(s.mSize > 0, 0x1f6);
        s.mSize--;
    }
}

void MemFreeBlockStats(
    int heapNum,
    int &lfrags,
    int &rfrags,
    int &bytes,
    int &bytes_low_watermark,
    int &largest
) {
    CritSecTracker tracker(gMemLock);
    MILO_ASSERT(heapNum < MAX_HEAPS, 0x154);
    gHeaps[heapNum].FreeBlockStats(lfrags, rfrags, bytes, bytes_low_watermark, largest);
}

int GetCurrentHeapNum() {
    MemHeapStack &s = ThreadMemStack(false);
    if (s.mSize != 0) {
        return s.mStack[s.mSize - 1];
    } else {
        return MemHeapStack::sDefaultHeap;
    }
}

void MemPushTemp() {
    if (HeapInitted()) {
        MemHeapStack &s = ThreadMemStack(true);
        s.mTempRefs++;
    }
}

void MemPopTemp() {
    if (HeapInitted()) {
        MemHeapStack &s = ThreadMemStack(true);
        MILO_ASSERT(s.mTempRefs > 0, 0x209);
        s.mTempRefs--;
    }
}

bool MemUseLowestMipException(const char *cc1) {
    String str(cc1);
    str.ToLower();
    FOREACH (it, gUseLowestMipExceptions) {
        if (strstr(str.c_str(), it->c_str())) {
            return true;
        }
    }
    return false;
}

int MemFindHeap(const char *iName) {
    for (int i = 0; i < gNumHeaps; i++) {
        if (gHeaps[i].Name() && streq(gHeaps[i].Name(), iName)) {
            return i;
        }
    }
    if (streq("char", iName)) {
        return 0;
    } else if (streq("physical", iName)) {
        return -2;
    } else if (gSingleHeap) {
        return 0;
    } else {
        if (HeapInitted()) {
            MILO_FAIL("could not find heap \"%s\"", iName);
        }
        return -1;
    }
}

void MemDelta(const char *msg, int heapNum) {
    int lfrag = 0;
    int rfrag = 0;
    int numFree = 0;
    int i5 = 0;
    int largest = 0;
    MemFreeBlockStats(heapNum, lfrag, rfrag, numFree, i5, largest);

    static int sFreeHeaps[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };

    if (sFreeHeaps[heapNum] == -1) {
        sFreeHeaps[heapNum] = numFree;
    }
    int delta = sFreeHeaps[heapNum] - numFree;
    TheDebug << msg << " lfrag:" << lfrag << " rfrag:" << rfrag << " largest:" << largest
             << " free:" << numFree << " fragmentation:" << numFree - largest
             << " delta:" << delta << "\n";
    sFreeHeaps[heapNum] = numFree;
}

void MemPrintOverview(int heap, char *const buffer) {
    char *p = buffer;
    if (heap == -2 || heap == -3) {
        const char *str = "physical";
        MEMORYSTATUS status;
        GlobalMemoryStatus(&status);
        static SIZE_T sAvailPhys = -1;
        if (sAvailPhys >= status.dwAvailPhys) {
            sAvailPhys = status.dwAvailPhys;
        }
        strcpy(
            p,
            MakeString(
                " [%5s] KB free:%7u(%7u) usage:%5i\n",
                str,
                status.dwAvailPhys / 1024,
                sAvailPhys / 1024,
                PhysicalUsage() / 1024
            )
        );
        p += strlen(p);
    }
    for (int i = 0; i < gNumHeaps; i++) {
        if (heap == -3 || heap == i) {
            int lfrag, rfrag, numFree, i5, largest;
            MemFreeBlockStats(i, lfrag, rfrag, numFree, i5, largest);
            strcpy(
                p,
                MakeString(
                    " [%5s] KB free:%7d(%7d) big:%7d lfrag:%5d rfrag:%5d waste:%5d\n",
                    MemHeapName(i),
                    numFree >> 10,
                    i5 >> 10,
                    largest >> 10,
                    lfrag,
                    rfrag,
                    (numFree - largest) >> 10
                )
            );
            p += strlen(p);
        }
    }
}

void *MemAlloc(int iSizeBytes, const char *file, int line, const char *type, int iAlign) {
    MILO_ASSERT(iSizeBytes >= 0, 0x384);
    CritSecTracker tracker(gMemLock);
    MemHeapStack &stack = ThreadMemStack(false);
    int stratHeap;
    int iStackSize;
    int heapNum =
        stack.mSize ? stack.mStack[stack.mSize - 1] : MemHeapStack::sDefaultHeap;
    MemHeap *heap = heapNum > -1 ? &gHeaps[heapNum] : nullptr;
    bool bAllowTemp =
        stack.mTempRefs != 0 || (heap && heap->mStrategy == MemHeap::kLastFit);
    if (sTinyHeapInitialized && gSingleHeap == 0 && iSizeBytes <= 0x6000) {
        int sizeWords = MemHeap::GetSizeWords(iSizeBytes);
        int alignWords = MemHeap::GetAlignWords(iAlign);
        int strat;
        void *mem = gHeaps[gNumHeaps - 1].TryAlloc(sizeWords, alignWords, strat);
        if (mem) {
            if (gMemTracker)
                MemTrackAlloc(iSizeBytes, iSizeBytes, type, mem, false, 0, file, line);
            return mem;
        }
    }
    if (bAllowTemp && heap && !heap->mAllowTemp) {
        MemHeapStack &s = ThreadMemStack(true);
        iStackSize = s.mSize;
        while (s.mSize > 0) {
            s.mSize--;
            int i = s.mSize ? s.mStack[s.mSize - 1] : MemHeapStack::sDefaultHeap;
            heap = i > -1 ? &gHeaps[i] : nullptr;
            bool bTemp = heap->mAllowTemp;
            if (!bTemp)
                continue;
            break;
        }
        MILO_ASSERT(heap->mAllowTemp, 0x3c1);
        s.mTempRefs++;
        void *mem = MemAlloc(iSizeBytes, file, line, type, iAlign);
        s.mSize = iStackSize;
        s.mTempRefs--;
        return mem;
    }
    if (!heap) {
        MemHeapStack &s = stack;
        int i = s.mSize ? s.mStack[s.mSize - 1] : MemHeapStack::sDefaultHeap;
        void *mem;
        if (i == -2) {
            mem = PhysicalAlloc(iSizeBytes);
        } else {
            if (iAlign != 0 && iAlign > 8) {
                MILO_FAIL("Can't align to %d bytes on PC", iAlign);
            }
            mem = malloc(iSizeBytes);
        }
        if (gMemTracker)
            MemTrackAlloc(iSizeBytes, iSizeBytes, type, mem, false, 0, file, line);
        return mem;
    }
    int sizeWords = MemHeap::GetSizeWords(iSizeBytes);
    int alignWords = MemHeap::GetAlignWords(iAlign);
    int newStrat = bAllowTemp ? MemHeap::Strategy::kLastFit : heap->mStrategy;
    int oldStrat = heap->mStrategy;
    heap->mStrategy = (MemHeap::Strategy)newStrat;
    int *allocated_mem = heap->Alloc(sizeWords, alignWords, stratHeap);
    if (gMemTracker) {
        MemTrackAlloc(
            iSizeBytes,
            stratHeap * 4,
            type,
            allocated_mem,
            false,
            heap->mStrategy,
            file,
            line
        );
    }
    heap->mStrategy = (MemHeap::Strategy)oldStrat;
    MILO_ASSERT(allocated_mem, 0x427);
    MILO_ASSERT(allocated_mem != (void*)0x01000000, 0x428);
    return allocated_mem;
}