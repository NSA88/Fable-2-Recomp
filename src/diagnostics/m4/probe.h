#pragma once
#include <cstdint>
#if defined(_WIN32) && defined(FABLE2_M4_TRACE)
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>

// Optional measurement stream. No per-event file operations.
// Each module has its own output. A reservation is visible only after commit.
namespace rm1 {
using U = uint32_t;
using Q = uint64_t;
inline Q now() {
  using namespace std::chrono;
  return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}
struct alignas(64) Record { Q us; U tid, tag, args[12]; };
static_assert(sizeof(Record)==64);

template<int Stream> struct Log {
  static constexpr U capacity = 1u << (Stream==1 ? 22 : Stream==2 ? 19 : 21);
  Record* view = nullptr;
  std::atomic<U> next{0};
  Log() {
    wchar_t file[1050]{};
    DWORD n=GetEnvironmentVariableW(L"REX_FRAME_TRACE_PATH",file,1024);
    if (n<4 || n>=1024 || !((file[0]>=L'A' && file[0]<=L'Z') || (file[0]>=L'a' && file[0]<=L'z')) ||
        file[1]!=L':' || file[2]!=L'\\' ||
        wcscat_s(file,1050,Stream==1?L".draw":Stream==2?L".stack":L".guest")) return;
    HANDLE h=CreateFileW(file,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,
                         CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)return;
    HANDLE m=CreateFileMappingW(h,nullptr,PAGE_READWRITE,0,(capacity+1)*64,nullptr);
    CloseHandle(h);
    if(!m)return;
    view=static_cast<Record*>(MapViewOfFile(m,FILE_MAP_WRITE,0,0,0));
    CloseHandle(m);
    if(view) view[0]={now(),Stream,0x524d3101,{capacity}};
  }
  void put(const Record& r) {
    if(!view)return;
    U i=next.fetch_add(1,std::memory_order_relaxed);
    if(i>=capacity){
      if(i==capacity)view[0].args[1]=1;
      return;
    }
    Record* p=view+1+i;
    p->us=r.us;
    p->tid=r.tid;
    std::memcpy(p->args,r.args,sizeof(r.args));
    std::atomic_ref<U>(p->tag).store(r.tag,std::memory_order_release);
  }
};
template<int Stream> inline void log(const Record& r) {
  static Log<Stream> sink;
  sink.put(r);
}
inline void event(U tag,U a=0,U b=0,U c=0,U d=0,U e=0,U f=0) {
  log<0>({now(),GetCurrentThreadId(),tag,{a,b,c,d,e,f}});
}
}  // namespace rm1
#else
namespace rm1 {
inline uint64_t now() { return 0; }
inline void event(uint32_t, uint32_t = 0, uint32_t = 0, uint32_t = 0,
                  uint32_t = 0, uint32_t = 0, uint32_t = 0) {}
}  // namespace rm1
#endif
