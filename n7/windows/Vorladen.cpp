// N5. Disc files from the measured plan only. This helper never opens the game,
// chooses paths from a log, pins pages or maps writable views.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string_view>

struct Slice {unsigned bank; uint64_t start, length;};
#include "plan.inc"
namespace fs=std::filesystem;
constexpr uint64_t MiB=1024ull*1024;
constexpr uint64_t Reserve=900*MiB, Cap=128*MiB;
constexpr uint64_t Tier(uint64_t bytes) {
  // At most an eighth of the headroom over the previous stop threshold.
  // Cap the whole session, not individual files, and round down to a page.
  if(bytes<=Reserve) return 0;
  return std::min(Cap,(bytes-Reserve)/8) & ~uint64_t(0xFFFF);
}
struct Budget {
  uint64_t left;
  uint64_t Request(uint64_t free,uint64_t remaining) {
    left=std::min(left,Tier(free));
    return std::min({left,remaining,MiB});
  }
  void Spent(uint64_t bytes) {left-=bytes;}
};
uint64_t Free() {
  MEMORYSTATUSEX m{}; m.dwLength=sizeof(m);
  return GlobalMemoryStatusEx(&m)?m.ullAvailPhys:0;
}
struct File {
  HANDLE file{INVALID_HANDLE_VALUE}, mapping{};
  uint8_t* view{};
  File()=default;
  File(const File&)=delete;
  File& operator=(const File&)=delete;
  ~File(){
    if(view) UnmapViewOfFile(view);
    if(mapping) CloseHandle(mapping);
    if(file!=INVALID_HANDLE_VALUE) CloseHandle(file);
  }
  bool Open(const fs::path& path,uint64_t size) {
    auto attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return false;
    file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                     nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_RANDOM_ACCESS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(file,&info) ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       ((uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow)!=size) return false;
    mapping=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
    if(mapping) view=static_cast<uint8_t*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
    return true;
  }
  bool Hint(uint64_t off,uint64_t len) {
    if(!view) return false;
    WIN32_MEMORY_RANGE_ENTRY part{view+off,static_cast<SIZE_T>(len)};
    return PrefetchVirtualMemory(GetCurrentProcess(),1,&part,0)!=FALSE;
  }
  bool Read(uint64_t off,uint64_t len) {
    static uint8_t temp[64*1024];
    LARGE_INTEGER at{};at.QuadPart=static_cast<LONGLONG>(off);
    if(!SetFilePointerEx(file,at,nullptr,FILE_BEGIN))return false;
    while(len) {
      auto size=static_cast<DWORD>(std::min<uint64_t>(len,sizeof(temp)));
      DWORD actual=0;
      if(!ReadFile(file,temp,size,&actual,nullptr)||actual!=size)return false;
      len-=actual;
    }
    return true;
  }
};
constexpr bool Valid() {
  uint64_t sum=0;
  for(auto p:plan) {
    if(p.bank>=std::size(files)||!p.length||p.start>sizes[p.bank]||p.length>sizes[p.bank]-p.start||
        p.length>Cap-sum) return false;
    sum+=p.length;
  }
  // An animation index, two bank headers, then the contiguous animation data.
  return std::size(plan)==8 && std::size(sizes)==4 &&
     plan[0].bank==0 && plan[1].bank==1 && plan[2].bank==2 && !plan[2].start &&
     plan[4].bank==3 && !plan[4].start && sum==105701612;
}
static_assert(Valid());
constexpr unsigned Priority[]={0,2,4,1,3,5,6,7};
static int SelfTest() {
  if(Tier(0)!=0 || Tier(Reserve)!=0 || Tier(Reserve+8*MiB)!=MiB || Tier(UINT64_MAX)!=Cap) return 1;
  for(unsigned free=0;free<=4096;++free){
    uint64_t amount=uint64_t(free)*MiB;
    Budget b{Tier(amount)};
    uint64_t sum=0;
    unsigned seen=0;
    for(auto i:Priority){
      if(i>=std::size(plan)||(seen&(1u<<i)))return 2;
      seen|=1u<<i;
      uint64_t len=plan[i].length;
      while(auto n=b.Request(amount,len)) {
        if(n>MiB || n>b.left || n>len) return 3;
        sum+=n;len-=n;b.Spent(n);
      }
    }
    if(seen!=255||sum!=std::min<uint64_t>(105701612,Tier(amount)))return 4;
  }
  Budget b{Cap};
  if(b.Request(Reserve+4*MiB,3*MiB)!=MiB/2)return 5;
  b.Spent(MiB/2);
  if(b.Request(64*1024*MiB,10*MiB)!=0)return 6;
  std::printf("PASS 4097 memory levels, shrink only, no duplicate ranges, max 105701612 bytes\n");
  return 0;
}
int wmain(int argc,wchar_t**argv) {
  if(argc!=2) return 10;
  const std::wstring_view mode(argv[1]);
  if(mode==L"--selftest")return SelfTest();
  const bool probe=mode==L"--probe";
  if(!probe && mode!=L"--preload")return 11;
  // Launched with the local game content directory as its working directory.
  const fs::path game=fs::current_path();
  for(auto part:{game,game/L"data"}) {
    const auto flags=GetFileAttributesW(part.c_str());
    if(flags==INVALID_FILE_ATTRIBUTES || (flags&FILE_ATTRIBUTE_REPARSE_POINT) || !(flags&FILE_ATTRIBUTE_DIRECTORY))return 12;
  }
  if(!probe) SetThreadPriority(GetCurrentThread(),THREAD_MODE_BACKGROUND_BEGIN);
  const auto start=GetTickCount64();
  const uint64_t initial=Free();
  Budget b{Tier(initial)};
  if(!probe && !b.left) {std::puts("Skip: low available memory");return 0;}
  File slots[4];
  for(unsigned i=0;i<4;i++)if(!slots[i].Open(game/L"data"/files[i],sizes[i]))return 13;
  uint64_t hinted=0,copied=0;
  if(probe){
    for(auto& f:slots){
      if(f.Hint(0,4096))hinted+=4096;
      if(!f.Read(0,4096))return 14;
      copied+=4096;
    }
  } else {
    bool stop=false;
    for(auto i:Priority) {
      const auto s=plan[i];
      auto& f=slots[s.bank];
      for(uint64_t done=0;done<s.length;) {
        const auto count=b.Request(Free(),s.length-done);
        if(!count || GetTickCount64()-start>=30000){stop=true;break;}
        if(f.Hint(s.start+done,count))hinted+=count;
        else if(f.Read(s.start+done,count))copied+=count;
        else return 15;
        b.Spent(count);done+=count;
      }
      if(stop)break;
    }
  }
  std::printf("%s free_mib=%llu budget=%llu hinted=%llu fallback_read=%llu elapsed_ms=%llu\n",
              probe?"PASS probe":"N7",initial/MiB,Tier(initial),hinted,copied,GetTickCount64()-start);
  return 0;
}
