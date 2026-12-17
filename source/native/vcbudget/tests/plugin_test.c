/* Runs the real plugin code against a stand-in of the engine's code pages, under Wine. */
#define DllMain PluginMain
#include "../vcbudget.c"
#undef DllMain
#define CHECK(c) do{if(!(c)){printf("FAIL line %d: %s\n",__LINE__,#c);return 1;}}while(0)
typedef uint64_t (__attribute__((stdcall)) *Avail)(int);
static uint64_t call(uintptr_t site,float mul,int arg){uint32_t lo,hi;uintptr_t t=callTarget(site);
 __asm__ volatile("movss %3,%%xmm2; pushl %4; calll *%2":"=a"(lo),"=d"(hi):"r"(t),"m"(mul),"r"(arg):"ecx","xmm0","xmm1","xmm2","memory");
 return ((uint64_t)hi<<32)|lo;}
int main(void){setvbuf(stdout,NULL,_IONBF,0);
 uint64_t un=0,gap=0;int lin=addressRoom(&un,&gap);
 printf("view=%s free=%llu gap=%llu\n",lin?"linux":"windows",(unsigned long long)(un>>20),(unsigned long long)(gap>>20));CHECK(lin);CHECK(gap<=un&&un>500ull<<20);
 void*b=VirtualAlloc(NULL,300u<<20,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);CHECK(b);uint64_t u2,g2;addressRoom(&u2,&g2);
 printf("after 300 MiB: free=%llu\n",(unsigned long long)(u2>>20));CHECK(un-u2>=(290ull<<20)&&un-u2<=(310ull<<20));
 /* 64 MiB mapped by a direct Linux call, behind Wine's back, which is what a graphics driver does */
 MEMORY_BASIC_INFORMATION mi;uintptr_t q=0x90000000u,at=0;while(q<0xF0000000u&&VirtualQuery((void*)q,&mi,sizeof mi)){if(mi.State==MEM_FREE&&mi.RegionSize>(128u<<20)){at=((uintptr_t)mi.BaseAddress+0x1FFFFFF)&~0xFFFFFFu;break;}q=(uintptr_t)mi.BaseAddress+mi.RegionSize;}
 CHECK(at);addressRoom(&u2,&g2);printf("MAP %lu\n",(unsigned long)at);{char c[8];CHECK(fgets(c,8,stdin));} /* run.py copies our maps and adds 64 MiB of driver memory here */
 {uint64_t a,g4;g_proc="proc";CHECK(addressRoom(&a,&g4));VirtualQuery((void*)at,&mi,sizeof mi);
  printf("driver mapping: Windows says %s, plugin counts %lld MiB less\n",mi.State==MEM_FREE?"free":"used",(long long)(u2-a)>>20);
  CHECK(mi.State==MEM_FREE&&u2-a>=(63ull<<20)&&u2-a<=(65ull<<20));g_proc="Z:\\proc";}
 VirtualFree(b,0,MEM_RELEASE);addressRoom(&u2,&g2);CHECK(u2+(8ull<<20)>=un);
 void*rs=VirtualAlloc(NULL,200u<<20,MEM_RESERVE,PAGE_NOACCESS);CHECK(rs);uint64_t u3,g3;addressRoom(&u3,&g3);CHECK(u2-u3>=(195ull<<20)&&u2-u3<=(205ull<<20));
 for(int i=0;i<200;i++)addressRoom(&u2,&g2);CHECK(u2==u3); /* measuring costs no memory */
 const size_t N=0x10000;uint8_t*m=VirtualAlloc(NULL,N,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);CHECK(m);
 uintptr_t base=(uintptr_t)m-0x20000;static const uint32_t none[1]={0};vc_img_test_attach(base,none,0);
 uint8_t*r=(uint8_t*)VC_VA(kAvail);CHECK(r==m+0x7E40);memcpy(r,kAvailHead,12);
 /* head: sub esp,60 / cmp [esp+64],0 / push x4 ; then pops, return 0xFFFFFFF0 */
 static const uint8_t tail[]={0x5F,0x5E,0x5D,0x5B,0x83,0xC4,0x60,0xB8,0xF0,0xFF,0xFF,0xFF,0x31,0xD2,0xC2,0x04,0x00};memcpy(r+12,tail,sizeof tail);
 char why[160];for(int i=0;i<13;i++){uintptr_t s=VC_VA(kSites[i]);int32_t rel=(int32_t)((uintptr_t)r-(s+5));*(uint8_t*)s=0xE8;memcpy((void*)(s+1),&rel,4);}
 uint8_t save[5];uintptr_t s5=VC_VA(kSites[5]);memcpy(save,(void*)s5,5);int32_t other=0x100;memcpy((void*)(s5+1),&other,4);
 CHECK(patchSites(why,sizeof why)==-2);CHECK(callTarget(VC_VA(kSites[0]))==(uintptr_t)r);printf("other plugin: %s\n",why);
 memcpy((void*)s5,save,5);CHECK(patchSites(why,sizeof why)==1);CHECK(patchSites(why,sizeof why)==1);
 for(int i=0;i<13;i++){uintptr_t s=VC_VA(kSites[i]);setExtra(0);CHECK(call(s,1.0f,0)==0xFFFFFFF0ull);
  setExtra(256);CHECK(call(s,1.0f,0)==0xFFFFFFF0ull+(256ull<<20));CHECK(call(s,0.5f,0)==0xFFFFFFF0ull+(128ull<<20));
  setExtra(512);CHECK(call(s,1.0f,0)==0xFFFFFFF0ull+(512ull<<20));CHECK(call(s,1.0f,1)==0xFFFFFFF0ull);}
 /* VCBudget 3: the reserve and the DXVK settings */
 {uint64_t a0,g0,a1,g1;addressRoom(&a0,&g0);CHECK(takeReserve(256));CHECK(takeReserve(256));addressRoom(&a1,&g1);
  printf("reserve: free %llu -> %llu MiB\n",(unsigned long long)(a0>>20),(unsigned long long)(a1>>20));
  CHECK(a0-a1>=(250ull<<20)&&a0-a1<=(262ull<<20));MEMORY_BASIC_INFORMATION ri;CHECK(VirtualQuery(g_reserve,&ri,sizeof ri)&&ri.State==MEM_RESERVE);
  dropReserve();CHECK(!g_reserve);addressRoom(&a1,&g1);CHECK(a1+(8ull<<20)>=a0);
  wcscpy(g_iniPath,L"Z:\\nonexistent\\VCBudget.ini");char note[220];SetEnvironmentVariableA("DXVK_CONFIG",NULL);
  CHECK(dxvkSettings(note,sizeof note));printf("%s\n",note);char e[600];GetEnvironmentVariableA("DXVK_CONFIG",e,sizeof e);
  CHECK(strstr(e,"dxvk.numCompilerThreads = ")&&strstr(e,"dxvk.enableGraphicsPipelineLibrary = True"));
  SetEnvironmentVariableA("DXVK_CONFIG","dxgi.syncInterval = 0;dxvk.numCompilerThreads = 8");CHECK(dxvkSettings(note,sizeof note));
  GetEnvironmentVariableA("DXVK_CONFIG",e,sizeof e);printf("player's own kept: %s\n",e);
  CHECK(strstr(e,"dxvk.numCompilerThreads = 8")&&!strstr(e,"dxvk.numCompilerThreads = 2")&&!strstr(e,"dxvk.numCompilerThreads = 3")&&!strstr(e,"dxvk.numCompilerThreads = 4")&&strstr(e,"Threads = 8; dxvk.enableGraphicsPipelineLibrary = True"));
  SetEnvironmentVariableA("DXVK_CONFIG",NULL);}
 puts("plugin OK");return 0;}
