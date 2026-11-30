// Private MTL BOOL properties have is-prefixed getters and a signed-char ABI on x86_64.
static BOOL n48gl94_bool(id object, NSString *name) {
    SEL sel=NSSelectorFromString(name);
    return [object respondsToSelector:sel] ? ((BOOL (*)(id,SEL))objc_msgSend)(object,sel) : NO;
}
