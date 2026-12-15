// Minimal GL sanity test used while debugging the renderer: draws a quad with the mesh vertex shader.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>

#include "../../app/src/main/cpp/core/glutil.h"
#include "../../app/src/main/cpp/core/shaders.h"

int main() {
    PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay dpy = gpd ? gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint maj, min;
    eglInitialize(dpy, &maj, &min);
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint ca[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglChooseConfig(dpy, ca, &cfg, 1, &n);
    EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, xa);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);

    const int W = 640, H = 290;
    GLuint tex, fbo;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);

    Program p = makeProgram(kMeshVS, kDepthFS, "test");
    const float v[24] = {-900, -900, 0, 0, 0, 1, 900, -900, 0, 0, 0, 1, 900, 900, 0, 0, 0, 1, -900, 900, 0, 0, 0, 1};
    const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    GLuint vao, vbo, ibo;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);

    mat4 proj = perspective(18.0f, (float)W / H, 434.8f, 834.8f);
    mat4 view = lookAt(vec3(0, 0, 634.8f), vec3(0, 0, 0), vec3(0, 1, 0));
    mat4 vp = proj * view;
    printf("fbo status 0x%x complete=0x%x err=0x%x\n", (unsigned)glCheckFramebufferStatus(GL_FRAMEBUFFER), (unsigned)GL_FRAMEBUFFER_COMPLETE, (unsigned)glGetError());
    glUseProgram(p.id);
    printf("loc uViewProj=%d uModel=%d aPos=%d\n", p.u("uViewProj"), p.u("uModel"), glGetAttribLocation(p.id, "aPos"));
    p.setMat4("uViewProj", vp);
    { GLfloat um[16]; glGetUniformfv(p.id, p.u("uViewProj"), um); printf("gpu vp: %g %g %g %g / %g %g %g %g\n", um[0],um[1],um[2],um[3],um[12],um[13],um[14],um[15]); }
    p.setMat4("uModel", mat4());
    p.setMat4("uNormalMat", mat4());
    p.setMat4("uLightVP", mat4());
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    uint8_t px[16];
    glReadPixels(W / 2, H / 2, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, px);
    printf("center pixel: %d %d %d %d  (err 0x%x)\n", px[0], px[1], px[2], px[3], (unsigned)glGetError());
    for (int k = 0; k < 6; ++k) {
        int x = 20 + k * 110, y = k % 2 ? 20 : H - 20;
        glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        printf("table pixel (%d,%d): %d %d %d %d\n", x, y, px[0], px[1], px[2], px[3]);
    }
    // coverage test with the real main fragment shader
    std::string mfs(kMainFS);
    size_t pp = mfs.find("precision highp float;");
    pp = mfs.find('\n', pp);
    mfs.insert(pp + 1, kCommon);
    Program pm = makeProgram(kMeshVS, mfs.c_str(), "main");
    const float sizes[6] = {900.0f, 400.0f, 250.0f, 150.0f, 60.0f, 20.0f};
    for (int k = 0; k < 6; ++k) {
        float hs = sizes[k];
        const float vq[24] = {-hs, -hs, 0, 0, 0, 1, hs, -hs, 0, 0, 0, 1, hs, hs, 0, 0, 0, 1, -hs, hs, 0, 0, 0, 1};
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(vq), vq, GL_STATIC_DRAW);
        glUseProgram(pm.id);
        pm.setMat4("uViewProj", vp);
        pm.setMat4("uModel", mat4());
        pm.setMat4("uNormalMat", mat4());
        pm.setMat4("uLightVP", mat4());
        pm.set1i("uDebug", 3);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
        std::vector<uint8_t> img(W * H * 4);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, img.data());
        int covered = 0, x0 = W, x1 = -1, y0 = H, y1 = -1;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (img[(y * W + x) * 4] > 128) {
                    ++covered;
                    x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
                }
        float ex = hs * 2.86092f / 634.8f * 0.5f * W, ey = hs * 6.31375f / 634.8f * 0.5f * H;
        printf("main FS half size %5.0f: covered %6d px, bbox x %d..%d y %d..%d  (expected half extents %.1f x %.1f px) err 0x%x\n", hs, covered, x0, x1, y0, y1, ex, ey, (unsigned)glGetError());
    }
    return 0;
}
