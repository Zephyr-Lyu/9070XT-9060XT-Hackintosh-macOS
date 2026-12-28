// 0.1.218: a wake gives the display clocks their rest floors before any display is lit, sends each request once, and starts
// no high-rate round when the policy did not come back (28 Dec 2026: black 4K after a wake, 30 useless rounds).
#include "../src/amd/smu_dal_pure.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
static int fails, checks;
static void ck(bool ok, const std::string &w) { checks++; if (!ok) { fails++; std::cout << "FAIL " << w << "\n"; } }
static std::string slurp(const char *f) { for (const char *d : { "", "../" }) { std::ifstream i(std::string(d) + f); if (i) { std::stringstream s; s << i.rdbuf(); return s.str(); } } return ""; }
static int count(const std::string &t, const std::string &w) { int n = 0; for (size_t p = 0; (p = t.find(w, p)) != std::string::npos; p += w.size()) n++; return n; }
static std::string part(const std::string &t, const std::string &from, const std::string &to) { const size_t a = t.find(from), b = a == std::string::npos ? a : t.find(to, a + from.size()); return b == std::string::npos ? "" : t.substr(a, b - a); }
int main() {
    const std::string r = slurp("src/s3_resume.inc"), t = slurp("src/dcn/navi48_dp160_trial.inc"), w = slurp("src/dcn/navi48_dp_want_runtime.inc"), d = slurp("src/amd/smu_dal.cpp"), c = slurp("src/amd/smu_dp_shared_clock.inc");
    // the order of a wake: the floors, both displays, and only then the applications, the rest of the policy and the rate
    const std::string wake = part(r, "bool secondOK = !gS3Second4K", "n48_s3_mark(false);");
    ck(!wake.empty(), "the wake's last part is where it was");
    const size_t floors = wake.find("n48dcn::s3RestFloorsFirst("), light = wake.find("n48dcn::coldLightRun(6u"), second = wake.find("n48dcn::s3SecondRelight("), scan = wake.find("n48dcn::scanS3Hold(false);"),
                 door = wake.find("n1c_s3_hold(false, 0u)"), prep = wake.find("n48dcn::s3RoundPrep("), policy = wake.find(": n48dcn::s3PolicyReacquire("), want = wake.find("n48dcn::dpWantS3Hold(false)");
    ck(floors < light && light < second && second < scan && scan < door && door < prep && prep < policy && policy < want && want != std::string::npos, "floors, displays, door, round words, policy, rate");
    ck(r.find("navi48_dmub_boot(1u, NAVI48_DMUB_BOOT_MAGIC, &d3r)") < r.find("n48dcn::s3RestFloorsFirst("), "after the DAL firmware runs");
    ck(count(r, "n48dcn::s3RestFloorsFirst(") == 1 && count(wake, "n1c_s3_hold(false") == 1, "one place each");
    ck(wake.find("const bool floorsFirst = !gS3Second4K && !n48dcn::dp4kActive();") != std::string::npos, "only the layout whose floors came after the light");
    // an unanswered request is never sent again
    ck(wake.find("floorsRc == 2u ? 2u : n48dcn::s3PolicyReacquire(pnote, sizeof pnote, dp4kPreRestDone || floorsRc == 0u)") != std::string::npos, "failed floors: no policy call, which would send them again; held floors: the policy skips them");
    const std::string first = part(t, "uint32_t s3RestFloorsFirstImpl(", "\n}\n"), pol = part(t, "uint32_t s3PolicyReacquireImpl(", "void s3RoundCaptureImpl(");
    ck(count(first, "dal_dp_s3_rest_floors(") == 1 && first.find("for(") == std::string::npos && first.find("while(") == std::string::npos, "the step sends the floors once");
    const size_t gate = first.find("!token||amdgpu::smu_early_dal_blocked()"), note = first.find("smu_s3_finish_display_notice("), reset = first.find("smu_s3_dp_policy_reset()"), send = first.find("dal_dp_s3_rest_floors(");
    ck(gate < note && note < reset && reset < send && send != std::string::npos, "no DP owner or no mailbox: nothing is touched; the notice meets the old owner; the old owner is let go before the floors");
    ck(first.find("return frc==0u?0u:frc<=2u?1u:2u;") != std::string::npos, "only a refusal before the first message leaves the floors to the policy step");
    ck(count(pol, "if(!restFloorsDone){") == 2, "the policy sends its own floors only when nobody did");
    const std::string fl = part(c, "uint32_t dal_dp_s3_rest_floors(", "\n}\n");
    ck(fl.find("return 1u;}") < fl.find("dal_send_checked(") && fl.find("return 2u;}") < fl.find("dal_send_checked(") && count(fl, "return 1u;") == 1 && count(fl, "return 2u;") == 1, "1 and 2 are returned before a message");
    ck(count(fl, "param_hardmin(kClkDispclk,600)") == 1 && count(fl, "param_hardmin(kClkDppclk,600)") == 1 && fl.find("r1==kIOReturnSuccess?dal_send_checked(") != std::string::npos, "one message per clock, the second only after the first was answered");
    // the longer wait is the wake's alone, and only a wait
    using namespace n48dal;
    ck(kRespWaitUs == 2000000u && kS3RestRespWaitUs == 10000000u, "2 s as in Linux, 10 s for the floors of a wake");
    ck(count(d, "kS3RestRespWaitUs :") == 1 && d.find("(s3Rest ? kS3RestRespWaitUs : kRespWaitUs)") != std::string::npos, "used for the floors only");
    const std::string wait = part(d, "uint32_t resp = 0;\n    for (;;) {", "o->us = us32(");
    ck(!wait.empty() && wait.find("WREG32") == std::string::npos && wait.find("IOSleep(1)") != std::string::npos, "the wait reads and sleeps");
    // no round without the policy, a return always
    const std::string tick = part(w, "auto act=gDpWant.decide(w,link,::now_ns());", "dpHdrSuspend(back?");
    ck(tick.find("act!=n48dpwant::Act::Return60&&__atomic_load_n(&gDpWantNoPolicy,") != std::string::npos, "a round needs the policy, the return to 60 Hz does not");
    ck(w.find("ratePending=(gDpWant.pending(w,dpWantLink())&&!__atomic_load_n(&gDpWantNoPolicy,__ATOMIC_ACQUIRE))") != std::string::npos, "and the tick does not run on for it");
    ck(count(wake, "n48dcn::dpWantS3Policy(held);") == 1 && wake.find("n48dcn::dpWantS3Policy(held);") < want && wake.find("held = !floorsFirst || prc != 2u;") != std::string::npos, "every wake says anew whether the policy is held, before the rate runs");
    std::cout << "s3_floors_test: " << checks << " checks, " << fails << " failed\n"; return fails != 0;
}
