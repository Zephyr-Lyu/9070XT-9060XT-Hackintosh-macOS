#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
static void dump(const char *cn) {
    Class c = objc_getClass(cn); if (!c) { printf("-- %s: no such class\n", cn); return; }
    printf("-- %s : %s\n", cn, class_getName(class_getSuperclass(c)));
    unsigned n = 0; Method *m = class_copyMethodList(c, &n);
    for (unsigned i = 0; i < n; i++) { const char *s = sel_getName(method_getName(m[i])); if (strstr(s, "init") == s || strstr(s, "set") == s) printf("   %s  [%s]\n", s, method_getTypeEncoding(m[i])); }
    free(m);
    unsigned ni = 0; Ivar *iv = class_copyIvarList(c, &ni); printf("   ivars:"); for (unsigned i = 0; i < ni; i++) printf(" %s(%s)", ivar_getName(iv[i]), ivar_getTypeEncoding(iv[i]) ?: "?"); printf("\n"); free(iv);
}
int main(void) { for (const char **c = (const char *[]){ "MTLBindingInternal", "MTLBufferBindingInternal", "MTLTextureBindingInternal", "MTLStructTypeInternal", "MTLStructMemberInternal", "MTLArrayTypeInternal", "MTLPointerTypeInternal", "MTLTextureReferenceTypeInternal", "MTLTypeInternal", "MTLArgument", "MTLStructMember", "MTLStructType", NULL }; *c; c++) dump(*c); return 0; }
