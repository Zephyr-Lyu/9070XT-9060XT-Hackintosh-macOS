// M107: the renderer's MTLPixelFormatGetInfoForDevice query otherwise returns
// an all-zero BC layout (Mac2 is not promoted to Mac1 by that framework helper).
if (family == 2001 && atomic_load_explicit(&n48gl_live, memory_order_relaxed) &&
    n48gl107_mac1(family, 1, n48_bc_available())) return YES;
// Metal 128: the Metal 4 family TRIAL (n48_m4default.h). It lives in this include, ahead of the M95 line below it in
// -supportsFamily:, because that line is a recorded source hunk of the older tests and must stay as it is.
if ((long)family == 5002 && n48_m4_status() == N48M4_ENABLED) {
    static dispatch_once_t n48m4t_once; static int n48m4t_file;   // latched once per process
    dispatch_once(&n48m4t_once, ^{ struct stat fs_; n48m4t_file = n48m4d_switch(access(N48M4D_FAMILY_TRIAL_PATH, F_OK) == 0, lstat(N48M4D_KEEP_FAMILY_PATH, &fs_) == 0 && fs_.st_uid == 0); });   // Metal 129: or the kept file
    if (n48m4d_family_trial(1, n48m4t_file)) { N48_ONCE("supportsFamily(Metal4) -> YES for this application (Metal 128 / 129: the family switch file is present (" N48M4D_FAMILY_TRIAL_PATH " or " N48M4D_KEEP_FAMILY_PATH "); the layer is incomplete, see n48_m4default.h)"); return YES; }
}
