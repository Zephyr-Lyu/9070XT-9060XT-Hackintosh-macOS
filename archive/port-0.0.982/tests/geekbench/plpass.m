// Offline copy of Metal 210's prelink (entry text edit, link the dependencies, internalize, run passes) with a pass string from argv[2];
// prints the allocas left in the entry function (type + count) and writes the final IR to argv[3].
#import <Foundation/Foundation.h>
#include <dlfcn.h>
typedef void *P;
static struct { P (*ctx)(void); P (*buf)(const char *, size_t, const char *); int (*pbc)(P, P, P *); int (*pir)(P, P, P *, char **);
  char *(*print)(P); int (*link)(P, P); P (*f0)(P); P (*fn)(P); int (*isdecl)(P); const char *(*name)(P, size_t *); void (*setlink)(P, int);
  P (*pbo)(void); P (*run)(P, const char *, P, P); char *(*emsg)(P); } L;
static NSString *edit_entry(NSString *t) {
  NSMutableArray *out = [NSMutableArray array];
  for (NSString *l0 in [t componentsSeparatedByString:@"\n"]) { NSString *l = l0;
    if ([l hasPrefix:@"!air.visible_function_references"]) continue;
    if ([l hasPrefix:@"!"] && [l containsString:@"!\"air.visible_function_reference\""]) continue;
    if ([l hasPrefix:@"declare"] && [l containsString:@".MTL_VISIBLE_FN_REF("]) l = [l stringByReplacingOccurrencesOfString:@" section \"air.externally_defined\"" withString:@""];
    l = [l stringByReplacingOccurrencesOfString:@".MTL_VISIBLE_FN_REF" withString:@""]; [out addObject:l]; }
  return [out componentsJoinedByString:@"\n"];
}
int main(int argc, char **argv) { @autoreleasepool {
  if (argc < 4) { fprintf(stderr, "usage: plpass <dumpdir> <passes> <out.ll>\n"); return 2; }
  void *h = dlopen("/System/Library/PrivateFrameworks/GPUCompiler.framework/Versions/Current/Libraries/libLLVM.dylib", RTLD_NOW | RTLD_LOCAL); if (!h) { printf("no libLLVM\n"); return 1; }
#define S(f, n) *(void **)&L.f = dlsym(h, n); if (!L.f) { printf("missing %s\n", n); return 1; }
  S(ctx,"LLVMContextCreate") S(buf,"LLVMCreateMemoryBufferWithMemoryRangeCopy") S(pbc,"LLVMParseBitcodeInContext2") S(pir,"LLVMParseIRInContext") S(print,"LLVMPrintModuleToString")
  S(link,"LLVMLinkModules2") S(f0,"LLVMGetFirstFunction") S(fn,"LLVMGetNextFunction") S(isdecl,"LLVMIsDeclaration") S(name,"LLVMGetValueName2") S(setlink,"LLVMSetLinkage")
  S(pbo,"LLVMCreatePassBuilderOptions") S(run,"LLVMRunPasses") S(emsg,"LLVMGetErrorMessage")
  NSString *D = @(argv[1]); NSString *entry = [NSString stringWithContentsOfFile:[D stringByAppendingPathComponent:@"entry.name"] encoding:4 error:nil];
  P c = L.ctx(); NSData *eb = [NSData dataWithContentsOfFile:[D stringByAppendingPathComponent:@"entry.bc"]]; P em = NULL;
  if (L.pbc(c, L.buf(eb.bytes, eb.length, "e"), &em)) { printf("entry parse failed\n"); return 1; }
  char *t = L.print(em); NSString *et = edit_entry(@(t)); P m = NULL; char *e = NULL; const char *u = et.UTF8String;
  if (L.pir(c, L.buf(u, strlen(u), "e2"), &m, &e)) { printf("entry text parse: %s\n", e); return 1; }
  for (int k = 0; ; k++) { NSString *p = [D stringByAppendingPathComponent:[NSString stringWithFormat:@"dep%02d.bc", k]]; NSData *b = [NSData dataWithContentsOfFile:p]; if (!b) break;
    P dm = NULL; if (L.pbc(c, L.buf(b.bytes, b.length, "d"), &dm)) { printf("dep %d parse failed\n", k); return 1; } if (L.link(m, dm)) { printf("link %d failed\n", k); return 1; } }
  for (P f = L.f0(m); f; f = L.fn(f)) { size_t ln = 0; const char *nm = L.name(f, &ln); if (!L.isdecl(f) && !(ln == strlen(entry.UTF8String) && !memcmp(nm, entry.UTF8String, ln))) L.setlink(f, 8); }
  P err = L.run(m, argv[2], NULL, L.pbo()); if (err) { printf("passes: %s\n", L.emsg(err)); return 1; }
  NSString *out = @(L.print(m)); [out writeToFile:@(argv[3]) atomically:NO encoding:4 error:nil];
  NSUInteger n = 0; for (NSString *l in [out componentsSeparatedByString:@"\n"]) if ([l containsString:@" = alloca "]) { n++; if (n <= 8) printf("  %s\n", [l stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet].UTF8String); }
  printf("allocas: %lu, IR lines: %lu\n", (unsigned long)n, (unsigned long)[out componentsSeparatedByString:@"\n"].count);
}}
