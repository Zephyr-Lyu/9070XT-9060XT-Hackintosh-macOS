#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <stdio.h>
int main(void) {
    CGLRendererInfoObj info; GLint n = 0;
    CGLError e = CGLQueryRendererInfo(0xffffffff, &info, &n);
    printf("CGLQueryRendererInfo: err %d, %d renderer(s)\n", (int)e, (int)n);
    for (GLint i = 0; i < n; i++) {
        GLint id = 0, acc = 0, vram = 0, tex = 0, online = 0, mask = 0;
        CGLDescribeRenderer(info, i, kCGLRPRendererID, &id); CGLDescribeRenderer(info, i, kCGLRPAccelerated, &acc);
        CGLDescribeRenderer(info, i, kCGLRPVideoMemoryMegabytes, &vram); CGLDescribeRenderer(info, i, kCGLRPTextureMemoryMegabytes, &tex);
        CGLDescribeRenderer(info, i, kCGLRPOnline, &online); CGLDescribeRenderer(info, i, kCGLRPDisplayMask, &mask);
        printf("  renderer %d: id 0x%08x accelerated %d online %d displayMask 0x%x videoMemory %d MB textureMemory %d MB\n", (int)i, (unsigned)id, (int)acc, (int)online, (unsigned)mask, (int)vram, (int)tex);
    }
    CGLPixelFormatAttribute attrs[] = { kCGLPFAAccelerated, kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core, (CGLPixelFormatAttribute)0 };
    CGLPixelFormatObj pf = NULL; GLint npf = 0; e = CGLChoosePixelFormat(attrs, &pf, &npf);
    printf("accelerated 3.2 core pixel format: err %d (%s), %d format(s)\n", (int)e, CGLErrorString(e), (int)npf);
    if (pf) { CGLContextObj c = NULL; e = CGLCreateContext(pf, NULL, &c); printf("context: err %d\n", (int)e);
        if (c) { CGLSetCurrentContext(c); printf("  GL_VENDOR %s\n  GL_RENDERER %s\n  GL_VERSION %s\n", glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION)); GLint rid = 0; CGLGetParameter(c, kCGLCPCurrentRendererID, &rid); printf("  current renderer id 0x%08x\n", (unsigned)rid); } }
    return 0;
}
