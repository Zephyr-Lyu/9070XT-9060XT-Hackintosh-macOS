// M84: CPU-only GLIR -> AIR text, libGLVMPlugin32023 + its matching LLVM.
// Included by n48_xlate.h so all reader callers (including reflection) share it.
#ifndef N48_GLIR_IMPL
#define N48_GLIR_IMPL
#include "n48_glir.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#define N48GLIR_PLUGIN "/System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/libGLVMPlugin32023.dylib"
#define N48GLIR_LLVM "/System/Library/PrivateFrameworks/GPUCompiler.framework/Versions/32023/Libraries/libLLVM.dylib"
#define N48GLIR_MAX_TEXT (64u * 1024u * 1024u)
typedef struct {
    void *llvm, *plugin;
    void (*Initialize)(void), (*Terminate)(void);
    void *(*GenerateIR)(void *, const void *, size_t);
    void *(*ContextCreate)(void);
    void (*ContextDispose)(void *);
    void (*SetOpaquePointers)(void *, int);
    int (*VerifyModule)(void *, int, char **);
    void *(*WriteBitcodeToMemoryBuffer)(void *);
    size_t (*GetBufferSize)(void *);
    void (*DisposeMemoryBuffer)(void *);
    int (*ParseBitcodeInContext2)(void *, void *, void **);
    char *(*PrintModuleToString)(void *);
    void (*DisposeModule)(void *), (*DisposeMessage)(char *);
    int ready;
    char error[256];
} n48glir_api;
#ifdef N48_SHARED   /* inside the bundle: one copy for every part, defined in Navi48Core.m */
N48_SHARED extern n48glir_api n48glir_lib;
#else
static n48glir_api n48glir_lib;
#endif
#ifdef N48_SHARED   /* inside the bundle: one copy for every part, defined in Navi48Core.m */
N48_SHARED extern pthread_once_t n48glir_once;
#else
static pthread_once_t n48glir_once = PTHREAD_ONCE_INIT;
#endif
#ifdef N48_SHARED   /* inside the bundle: one copy for every part, defined in Navi48Core.m */
N48_SHARED extern pthread_mutex_t n48glir_mu;
#else
static pthread_mutex_t n48glir_mu = PTHREAD_MUTEX_INITIALIZER;
#endif
static void n48glir_load(void) {
    n48glir_api *a = &n48glir_lib;
    a->llvm = dlopen(N48GLIR_LLVM, RTLD_NOW | RTLD_LOCAL);
    if (!a->llvm) { snprintf(a->error, sizeof a->error, "GLIR: cannot load %s: %.80s", N48GLIR_LLVM, dlerror()); return; }
    a->plugin = dlopen(N48GLIR_PLUGIN, RTLD_NOW | RTLD_LOCAL);
    if (!a->plugin) { snprintf(a->error, sizeof a->error, "GLIR: cannot load %s: %.80s", N48GLIR_PLUGIN, dlerror()); goto fail; }
#define N48GLIR_SYM(handle, field, symbol) do { \
    *(void **)&a->field = dlsym(handle, symbol); \
    if (!a->field) { snprintf(a->error, sizeof a->error, "GLIR: missing symbol %s", symbol); goto fail; } \
} while (0)
    N48GLIR_SYM(a->plugin, Initialize, "oglCodeGenServiceInitialize");
    N48GLIR_SYM(a->plugin, GenerateIR, "oglCodeGenServiceGenerateIR");
    N48GLIR_SYM(a->plugin, Terminate, "oglCodeGenServiceTerminate");
#define N48GLIR_LL(F) N48GLIR_SYM(a->llvm, F, "LLVM" #F)
    N48GLIR_LL(ContextCreate); N48GLIR_LL(ContextDispose); N48GLIR_LL(VerifyModule);
    N48GLIR_LL(WriteBitcodeToMemoryBuffer); N48GLIR_LL(GetBufferSize); N48GLIR_LL(DisposeMemoryBuffer);
    N48GLIR_LL(ParseBitcodeInContext2); N48GLIR_LL(PrintModuleToString); N48GLIR_LL(DisposeModule); N48GLIR_LL(DisposeMessage);
    N48GLIR_SYM(a->llvm, SetOpaquePointers, "_ZNK4llvm11LLVMContext17setOpaquePointersEb");
#undef N48GLIR_LL
#undef N48GLIR_SYM
    // Do not mix a plugin's LLVMContext/Module with another LLVM version.
    if (dlsym(a->plugin, "LLVMContextCreate") != (void *)a->ContextCreate) {
        snprintf(a->error, sizeof a->error, "GLIR: plugin uses an unexpected LLVM library"); goto fail;
    }
    a->ready = 1;
    return; // process-lifetime handles, no initialization before a GLIR request
fail:
    if (a->plugin) { dlclose(a->plugin); a->plugin = NULL; }
    dlclose(a->llvm); a->llvm = NULL;
}
// Output is malloc-owned, including the final NUL; *length excludes it.
static int n48glir_to_text(const void *bytes, size_t n, char **text, size_t *length, char *err, size_t errn) {
    *text = NULL; *length = 0;
    if (err && errn) err[0] = 0;
    const char *why = n48glir_validate(bytes, n);
    if (why) { if (err && errn) snprintf(err, errn, "%s", why); return -1; }
    pthread_once(&n48glir_once, n48glir_load);
    n48glir_api *a = &n48glir_lib;
    if (!a->ready) { if (err && errn) snprintf(err, errn, "%s", a->error); return -1; }
    pthread_mutex_lock(&n48glir_mu);
    void *typed = NULL, *opaque = NULL, *module = NULL, *parsed = NULL, *buffer = NULL;
    char *printed = NULL, *diagnostic = NULL;
    int rc = -1;
    a->Initialize();
    why = "GLIR: LLVMContextCreate failed";
    typed = a->ContextCreate();
    if (!typed) goto done;
    // The GL decoder calls LLVMGetElementType; opaque mode here crashes it.
    a->SetOpaquePointers(typed, 0);
    why = "GLIR: GenerateIR returned no module";
    module = a->GenerateIR(typed, bytes, n);
    if (!module) goto done;
    why = "GLIR: generated module failed LLVM verification";
    if (a->VerifyModule(module, 2 /* LLVMReturnStatusAction */, &diagnostic)) goto done;
    why = "GLIR: bitcode serialization failed or exceeds 4 MiB";
    buffer = a->WriteBitcodeToMemoryBuffer(module);
    if (!buffer || !a->GetBufferSize(buffer) || a->GetBufferSize(buffer) > N48GLIR_MAX_BYTES) goto done;
    opaque = a->ContextCreate();
    if (!opaque) { why = "GLIR: LLVMContextCreate failed"; goto done; }
    a->SetOpaquePointers(opaque, 1);
    why = "GLIR: cannot reread generated bitcode with opaque pointers";
    if (a->ParseBitcodeInContext2(opaque, buffer, &parsed) || !parsed) goto done;
    why = "GLIR: cannot print generated AIR";
    printed = a->PrintModuleToString(parsed);
    if (!printed) goto done;
    why = "GLIR: expected air64 vertex or fragment module";
    if (!strstr(printed, "target triple = \"air64-") ||
        (!strstr(printed, "!air.vertex =") && !strstr(printed, "!air.fragment ="))) goto done;
    size_t size = strnlen(printed, N48GLIR_MAX_TEXT + 1u);
    why = "GLIR: generated AIR text exceeds 64 MiB";
    if (size > N48GLIR_MAX_TEXT) goto done;
    why = "GLIR: allocation failed";
    *text = (char *)malloc(size + 1);
    if (!*text) goto done;
    memcpy(*text, printed, size + 1); *length = size; rc = 0;
done:
    if (rc && err && errn) snprintf(err, errn, "%s%s%.120s", why, diagnostic ? ": " : "", diagnostic ? diagnostic : "");
    if (diagnostic) a->DisposeMessage(diagnostic);
    if (printed) a->DisposeMessage(printed);
    if (parsed) a->DisposeModule(parsed);
    if (buffer) a->DisposeMemoryBuffer(buffer);
    if (module) a->DisposeModule(module);
    if (opaque) a->ContextDispose(opaque);
    if (typed) a->ContextDispose(typed);
    a->Terminate();
    pthread_mutex_unlock(&n48glir_mu);
    return rc;
}
#endif
