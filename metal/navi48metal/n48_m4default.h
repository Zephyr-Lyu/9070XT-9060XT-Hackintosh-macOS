/* M95: pure process policy. Installing the candidate selects this default;
 * no switch files are created by the source build. */
#ifndef N48_M4DEFAULT_H
#define N48_M4DEFAULT_H
#define N48_M4_FAMILY_COMPLETE 0
/* M99: the reviewer reports the M95 120-frame window probe passed. Keep the
 * layer switch-only while the new paths and remaining family contracts are
 * unqualified; this candidate does not recommend default ON. */
#define N48_M4_DEFAULT_ON 0
#define N48M4D_KILL_PATH "/private/tmp/n48m-nometal4"
#define N48M4D_OFF_LIST_PATH "/Library/GPUBundles/Navi48Metal.metal4-off.txt"
#define N48M4D_DEFAULT_OFF_PATH "/Library/GPUBundles/Navi48Metal.metal4-default-off"
#define N48M4D_WAIT_MS 250u
static inline int n48m4d_enabled(int default_off,int switch_file,int kill_file,int off_listed,int windowserver,int metal3) {
    if(windowserver || !metal3 || kill_file || off_listed) return 0;
    return switch_file || (N48_M4_DEFAULT_ON && !default_off);
}
static inline int n48m4d_family(int enabled) { return enabled && N48_M4_FAMILY_COMPLETE; }
/* Metal 128 (17 Nov 2026, the user's decision "Evet, deneme aç"): a TRIAL of the family answer. With the layer enabled in this process
 * (never WindowServer, never without Metal 3, never with the kill file or on the off list: n48m4d_enabled) AND the trial file present,
 * supportsFamily(Metal4) answers YES although N48_M4_FAMILY_COMPLETE is 0. The file lives in /private/tmp, so a restart ends the trial;
 * removing it ends it for every process started afterwards. Known gaps answer with an error, not with a wrong result (M109 matrix):
 * nested instancing, per-primitive data, curves, motion, address-root intersection tables, GPU-authored ICB commands, tensors / ML,
 * tile shaders, placement sparse, dynamic libraries. */
#define N48M4D_FAMILY_TRIAL_PATH "/private/tmp/n48m-metal4-family"
static inline int n48m4d_family_trial(int enabled,int trial_file) { return enabled && trial_file; }
/* Metal 129 (17 Nov 2026, the user: "Metal 4'ü kalıcı yap"): KEPT switches. The two /private/tmp files end at a restart; these two
 * live beside the bundle, are honoured only when ROOT owns them (as N48M4D_DEFAULT_OFF_PATH) and are readable wherever the bundle is:
 *   N48M4D_KEEP_ON_PATH      = the layer switch, read directly (Metal 291; until 290 the bundle put /private/tmp/n48m-metal4
 *                              back at load, as whichever user loaded it first)
 * Metal 291: the two /private/tmp files count only when ROOT owns them (n48_rootflag.h), like the kept ones: another user of the
 * same Mac could otherwise turn this incomplete layer on in everybody's applications.
 *   N48M4D_KEEP_FAMILY_PATH  = the family answer, same meaning as N48M4D_FAMILY_TRIAL_PATH
 * Everything else is unchanged: never WindowServer, Metal 3 needed, the kill file and the off list still win. */
#define N48M4D_KEEP_ON_PATH     "/Library/GPUBundles/Navi48Metal.metal4-on"
#define N48M4D_KEEP_FAMILY_PATH "/Library/GPUBundles/Navi48Metal.metal4-family"
static inline int n48m4d_switch(int tmp_file,int kept_file_owned_by_root) { return tmp_file || kept_file_owned_by_root; }
#endif
