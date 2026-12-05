#include <cstdio>
#include <initializer_list>
#include "amd/native_agdc_pure.h"
#include "amd/n48_kc_profile_pure.h"
using namespace n48agdc; int f=0;
#define C(x) do{ if(!(x)){printf("FAIL %s\n",#x);f++;} }while(0)
int main(){
  const uint64_t sl=0x1a00000ull+0xffffff8000000000ull;
  for (int maj : {25, 27}) { const auto &p=n48kc::pick(maj);
    auto o=slide_decide(p.gMeta+sl, p.pipeMeta+sl, p.gMeta, p.pipeMeta); C(o.status==kPublished && o.slide==sl);
    auto bad=slide_decide(p.gMeta+sl, p.pipeMeta+sl+0x1000, p.gMeta, p.pipeMeta); C(bad.status==kSlide); }
  // macOS 26 default arguments unchanged
  auto d=slide_decide(0x13d458e8ull+sl, 0x14be66d8ull+sl); C(d.status==kPublished && d.slide==sl);
  // the 27 layout read with the 26 statics must not publish
  auto x=slide_decide(0x002508e8ull+sl, 0x005af6d8ull+sl); C(x.status==kSlide);
  C(!n48kc::is_macos27(25) && n48kc::is_macos27(27));
  printf(f?"%d failed\n":"all ok\n", f); return f; }
