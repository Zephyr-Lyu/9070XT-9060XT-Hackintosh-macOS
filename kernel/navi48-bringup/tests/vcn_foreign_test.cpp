// 0.1.9: displayReason() with the foreign-main flag (activity bit 2). Host test, no kernel.
#include "../src/amd/vcn_runtime_pure.h"
#include <cstdio>
using namespace n48vcnrt;
static int bad=0;
static void expect(const char*what,Code got,Code want){ if(got!=want){ std::printf("FAIL %s: got %s, want %s\n",what,name(got),name(want)); ++bad; } }
int main(){
 Snapshot s{};
 s.mainMilliHz=59996; expect("qualified 60",displayReason(s),Code::Ok);
 s.mainMilliHz=143981; expect("qualified 144 stays refused",displayReason(s),Code::HighRate);
 s.mainMilliHz=160000; expect("qualified 160 stays refused",displayReason(s),Code::HighRate);
 s.activity=4u; s.mainMilliHz=143981; expect("foreign 144",displayReason(s),Code::Ok);
 s.mainMilliHz=59950; expect("foreign 60",displayReason(s),Code::Ok);
 s.mainMilliHz=74972; expect("foreign 75",displayReason(s),Code::Ok);
 s.mainMilliHz=22000; expect("foreign below 23 Hz",displayReason(s),Code::HighRate);
 s.mainMilliHz=300000; expect("foreign above 250 Hz",displayReason(s),Code::HighRate);
 s.mainMilliHz=0; expect("foreign, rate unknown",displayReason(s),Code::HighRate);
 s.activity=4u|1u; s.mainMilliHz=143981; expect("foreign but a display round is active",displayReason(s),Code::Round);
 s.activity=4u|2u; expect("foreign but a 160 Hz state is held",displayReason(s),Code::Held);
 if(kForeignMaxPixHz!=533250000ull){ std::printf("FAIL bound\n"); ++bad; }
 std::printf("vcn foreign rule: %s\n",bad?"FAILED":"all passed (11 checks)"); return bad?1:0;
}
