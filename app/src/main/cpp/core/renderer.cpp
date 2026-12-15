#include "renderer.h"

#include <cstring>
#include <cstdlib>

#include "shaders.h"

static std::string insertAfterPrecision(const char* src, const char* extra) {
    std::string s(src);
    size_t p = s.find("precision highp float;");
    if (p == std::string::npos) return s;
    p = s.find('\n', p);
    s.insert(p + 1, extra);
    return s;
}

static bool hasExt(const char* name) {
    const char* e = (const char*)glGetString(GL_EXTENSIONS);
    return e && strstr(e, name) != nullptr;
}

static void bindTex2D(int unit, GLuint tex) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
}

// ---------------------------------------------------------------------------
void RenderTargets::free() {
    if (depthTex) glDeleteTextures(1, &depthTex);
    if (depthFbo) glDeleteFramebuffers(1, &depthFbo);
    for (int i = 0; i < 2; ++i) {
        if (saoTex[i]) glDeleteTextures(1, &saoTex[i]);
        if (saoFbo[i]) glDeleteFramebuffers(1, &saoFbo[i]);
    }
    if (msaaFbo) glDeleteFramebuffers(1, &msaaFbo);
    if (msaaColor) glDeleteRenderbuffers(1, &msaaColor);
    if (msaaDepth) glDeleteRenderbuffers(1, &msaaDepth);
    if (hdrTex) glDeleteTextures(1, &hdrTex);
    if (hdrFbo) glDeleteFramebuffers(1, &hdrFbo);
    if (hdrDepth) glDeleteRenderbuffers(1, &hdrDepth);
    for (int i = 0; i < 5; ++i) {
        if (bloomTex[i]) glDeleteTextures(1, &bloomTex[i]);
        if (bloomFbo[i]) glDeleteFramebuffers(1, &bloomFbo[i]);
    }
    if (ldrTex) glDeleteTextures(1, &ldrTex);
    if (ldrFbo) glDeleteFramebuffers(1, &ldrFbo);
    memset(this, 0, sizeof(*this));
    samples = -1;
}

static GLuint makeTex(GLenum ifmt, GLenum fmt, GLenum type, int w, int h, GLint filter, GLint wrap) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, ifmt, w, h, 0, fmt, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    return t;
}

bool RenderTargets::allocate(int w_, int h_, int samples_) {
    if (w == w_ && h == h_ && samples == samples_) return true;
    free();
    w = w_;
    h = h_;
    samples = samples_;
    glGetError();
    depthTex = makeTex(GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, w, h, GL_NEAREST, GL_CLAMP_TO_EDGE);
    depthFbo = makeFbo(0, depthTex);
    if (!checkFbo("depth")) return false;
    int aw = std::max(1, w / 2), ah = std::max(1, h / 2);
    for (int i = 0; i < 2; ++i) {
        // RGBA16F rather than RG16F: on GPUs that only expose EXT_color_buffer_half_float the
        // two-channel float format is not colour-renderable
        saoTex[i] = makeTex(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, aw, ah, GL_LINEAR, GL_CLAMP_TO_EDGE);
        saoFbo[i] = makeFbo(saoTex[i], 0);
        if (!checkFbo("sao")) return false;
    }
    hdrTex = makeTex(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, w, h, GL_LINEAR, GL_CLAMP_TO_EDGE);
    hdrFbo = makeFbo(hdrTex, 0);
    if (!checkFbo("hdr")) return false;
    if (samples > 0) {
        glGenFramebuffers(1, &msaaFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, msaaFbo);
        glGenRenderbuffers(1, &msaaColor);
        glBindRenderbuffer(GL_RENDERBUFFER, msaaColor);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA16F, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaaColor);
        glGenRenderbuffers(1, &msaaDepth);
        glBindRenderbuffer(GL_RENDERBUFFER, msaaDepth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msaaDepth);
        if (!checkFbo("msaa")) {
            glDeleteFramebuffers(1, &msaaFbo); msaaFbo = 0;
            glDeleteRenderbuffers(1, &msaaColor); msaaColor = 0;
            glDeleteRenderbuffers(1, &msaaDepth); msaaDepth = 0;
            samples = 0;
        }
    }
    if (samples == 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, hdrFbo);
        glGenRenderbuffers(1, &hdrDepth);
        glBindRenderbuffer(GL_RENDERBUFFER, hdrDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, hdrDepth);
        if (!checkFbo("hdr depth")) return false;
    }
    int bw = w, bh = h;
    for (int i = 0; i < 5; ++i) {
        bw = std::max(1, bw / 2);
        bh = std::max(1, bh / 2);
        bloomTex[i] = makeTex(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, bw, bh, GL_LINEAR, GL_CLAMP_TO_EDGE);
        bloomFbo[i] = makeFbo(bloomTex[i], 0);
        if (!checkFbo("bloom")) return false;
    }
    ldrTex = makeTex(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, w, h, GL_LINEAR, GL_CLAMP_TO_EDGE);
    ldrFbo = makeFbo(ldrTex, 0);
    if (!checkFbo("ldr")) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

// ---------------------------------------------------------------------------
bool Renderer::init(AssetReader* assets, const RenderSettings& s) {
    assets_ = assets;
    rs_ = s;
    floatRT_ = hasExt("GL_EXT_color_buffer_float") || hasExt("GL_EXT_color_buffer_half_float");
    if (!floatRT_) {
        logGl("float render targets unsupported");
        return false;
    }
    std::string mainFs = insertAfterPrecision(kMainFS, kCommon);
    std::string saoFs = insertAfterPrecision(kSaoFS, kCommon);
    std::string saoBlurFs = insertAfterPrecision(kSaoBlurFS, kCommon);
    std::string spriteFs = insertAfterPrecision(kSpriteFS, kCommon);
    std::string compFs = insertAfterPrecision(kCompositeFS, kCommon);
    std::string envCommon = std::string(kCommon) + kEnvFn;
    std::string envFs = insertAfterPrecision(kEnvFS, envCommon.c_str());
    pDepth_ = makeProgram(kMeshVS, kDepthFS, "depth");
    pMain_ = makeProgram(kMeshVS, mainFs.c_str(), "main");
    pSao_ = makeProgram(kFullVS, saoFs.c_str(), "sao");
    pSaoBlur_ = makeProgram(kFullVS, saoBlurFs.c_str(), "saoblur");
    pSprite_ = makeProgram(kSpriteVS, spriteFs.c_str(), "sprite");
    pBloomPre_ = makeProgram(kFullVS, kBloomPrefilterFS, "bloompre");
    pBloomDown_ = makeProgram(kFullVS, kBloomDownFS, "bloomdown");
    pBloomUp_ = makeProgram(kFullVS, kBloomUpFS, "bloomup");
    pComposite_ = makeProgram(kFullVS, compFs.c_str(), "composite");
    pFxaa_ = makeProgram(kFullVS, kFxaaFS, "fxaa");
    pEnv_ = makeProgram(kFullVS, envFs.c_str(), "env");

    const float fs[15] = {-1, -1, 0, 0, 0, 3, -1, 0, 2, 0, -1, 3, 0, 0, 2};
    glGenVertexArrays(1, &fsVao_);
    glBindVertexArray(fsVao_);
    glGenBuffers(1, &fsVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, fsVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(fs), fs, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, (void*)0);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 20, (void*)12);

    const float qd[16] = {-1, -1, 0, 0, 0, 1, -1, 0, 1, 0, -1, 1, 0, 1, 1, 1};
    glGenVertexArrays(1, &quadVao_);
    glBindVertexArray(quadVao_);
    glGenBuffers(1, &quadVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(qd), qd, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, (void*)0);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 20, (void*)12);
    glBindVertexArray(0);

    white = makeSolidTexture(255, 255, 255, 255);
    black = makeSolidTexture(128, 128, 255, 255);

    glGenSamplers(1, &smpCmp_);
    glSamplerParameteri(smpCmp_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(smpCmp_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(smpCmp_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(smpCmp_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(smpCmp_, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(smpCmp_, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenSamplers(1, &smpRaw_);
    glSamplerParameteri(smpRaw_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(smpRaw_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(smpRaw_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(smpRaw_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(smpRaw_, GL_TEXTURE_COMPARE_MODE, GL_NONE);

    buildEnv();
    allocateShadow();
    return true;
}

void Renderer::shutdown() {
    main_.free();
    preview_.free();
    if (pixFbo_) glDeleteFramebuffers(1, &pixFbo_);
    if (pixTex_) glDeleteTextures(1, &pixTex_);
    if (pixDepth_) glDeleteRenderbuffers(1, &pixDepth_);
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    if (shadowFbo_) glDeleteFramebuffers(1, &shadowFbo_);
    if (envCube_) glDeleteTextures(1, &envCube_);
    if (irrCube_) glDeleteTextures(1, &irrCube_);
}

void Renderer::setSettings(const RenderSettings& s) {
    bool envChanged = s.envRes != rs_.envRes;
    RenderSettings old = rs_;
    rs_ = s;
    if (envChanged) buildEnv();
    if (s.shadowRes != old.shadowRes) allocateShadow();
    if (dispW_ > 0) {
        int w = std::max(16, (int)(dispW_ * rs_.renderScale + 0.5f));
        int h = std::max(16, (int)(dispH_ * rs_.renderScale + 0.5f));
        if (w != main_.w || h != main_.h || rs_.msaa != main_.samples) main_.allocate(w, h, rs_.msaa);
    }
}

void Renderer::allocateShadow() {
    if (shadowTex_) { glDeleteTextures(1, &shadowTex_); shadowTex_ = 0; }
    if (shadowFbo_) { glDeleteFramebuffers(1, &shadowFbo_); shadowFbo_ = 0; }
    shadowRes_ = rs_.shadowRes;
    shadowTex_ = makeTex(GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, shadowRes_, shadowRes_, GL_LINEAR, GL_CLAMP_TO_EDGE);
    shadowFbo_ = makeFbo(0, shadowTex_);
    checkFbo("shadow");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::buildEnv() {
    if (envCube_) glDeleteTextures(1, &envCube_);
    if (irrCube_) glDeleteTextures(1, &irrCube_);
    envRes_ = rs_.envRes;
    envLevels_ = 1;
    for (int s = envRes_; s > 1; s >>= 1) ++envLevels_;
    glGenTextures(1, &envCube_);
    glBindTexture(GL_TEXTURE_CUBE_MAP, envCube_);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, envLevels_, GL_RGBA16F, envRes_, envRes_);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, envLevels_ - 1);

    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glUseProgram(pEnv_.id);
    glBindVertexArray(fsVao_);
    pEnv_.set1i("uSource", 0);
    for (int mip = 0; mip < envLevels_; ++mip) {
        int size = envRes_ >> mip;
        glViewport(0, 0, size, size);
        pEnv_.set1f("uRoughness", (float)mip / (float)(envLevels_ - 1));
        pEnv_.set1i("uIrradiance", 0);
        for (int face = 0; face < 6; ++face) {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, envCube_, mip);
            pEnv_.set1i("uFace", face);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }
    glGenTextures(1, &irrCube_);
    glBindTexture(GL_TEXTURE_CUBE_MAP, irrCube_);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_RGBA16F, 16, 16);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, envCube_);
    pEnv_.set1i("uIrradiance", 1);
    pEnv_.set1f("uSourceLod", 1.0f);
    glViewport(0, 0, 16, 16);
    for (int face = 0; face < 6; ++face) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, irrCube_, 0);
        pEnv_.set1i("uFace", face);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

void Renderer::resize(int w, int h) {
    dispW_ = w;
    dispH_ = h;
    int iw = std::max(16, (int)(w * rs_.renderScale + 0.5f));
    int ih = std::max(16, (int)(h * rs_.renderScale + 0.5f));
    main_.allocate(iw, ih, rs_.msaa);
}

// ---------------------------------------------------------------------------
static void drawMesh(const SubMesh& sm) {
    glBindVertexArray(sm.vao);
    glDrawElements(GL_TRIANGLES, sm.count, GL_UNSIGNED_INT, nullptr);
}

void Renderer::render(const FrameDesc& f, GLuint targetFbo) {
    if (main_.w == 0) return;
    renderInternal(f, main_, targetFbo, dispW_, dispH_);
}

bool Renderer::renderToPixels(const FrameDesc& f, int w, int h, std::vector<uint8_t>& rgba, bool flipY) {
    if (pixW_ != w || pixH_ != h) {
        if (pixFbo_) glDeleteFramebuffers(1, &pixFbo_);
        if (pixTex_) glDeleteTextures(1, &pixTex_);
        if (pixDepth_) glDeleteRenderbuffers(1, &pixDepth_);
        pixTex_ = makeTex(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, w, h, GL_LINEAR, GL_CLAMP_TO_EDGE);
        pixFbo_ = makeFbo(pixTex_, 0);
        glGenRenderbuffers(1, &pixDepth_);
        glBindRenderbuffer(GL_RENDERBUFFER, pixDepth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, pixDepth_);
        checkFbo("pixels");
        pixW_ = w;
        pixH_ = h;
    }
    if (!preview_.allocate(w, h, rs_.msaa)) return false;
    renderInternal(f, preview_, pixFbo_, w, h);
    rgba.resize((size_t)w * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, pixFbo_);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (flipY) {
        std::vector<uint8_t> row((size_t)w * 4);
        for (int y = 0; y < h / 2; ++y) {
            uint8_t* a = rgba.data() + (size_t)y * w * 4;
            uint8_t* b = rgba.data() + (size_t)(h - 1 - y) * w * 4;
            memcpy(row.data(), a, row.size());
            memcpy(a, b, row.size());
            memcpy(b, row.data(), row.size());
        }
    }
    return true;
}

void Renderer::renderInternal(const FrameDesc& f, RenderTargets& t, GLuint targetFbo, int outW, int outH) {
    float aspect = (float)t.w / (float)t.h;
    mat4 view = lookAt(f.cam.eye, f.cam.target, f.cam.up);
    mat4 proj = perspective(f.cam.fovY, aspect, f.cam.zNear, f.cam.zFar);
    mat4 viewProj = proj * view;
    mat4 invProj = inverse(proj);
    vec3 keyDir = normalize(f.keyDir);
    if (getenv("GS_DEBUG")) {
        GLfloat um[16];
        glGetUniformfv(pMain_.id, pMain_.u("uViewProj"), um);
        logGl("gpu uViewProj:");
        for (int r = 0; r < 4; ++r) logGl("  %8.3f %8.3f %8.3f %8.3f", um[r], um[4 + r], um[8 + r], um[12 + r]);
        logGl("viewProj:");
        for (int r = 0; r < 4; ++r) logGl("  %8.3f %8.3f %8.3f %8.3f", viewProj.at(r, 0), viewProj.at(r, 1), viewProj.at(r, 2), viewProj.at(r, 3));
        logGl("eye=(%.1f,%.1f,%.1f) target=(%.1f,%.1f,%.1f) up=(%.1f,%.1f,%.1f) fov=%.1f near=%.1f far=%.1f aspect=%.3f",
              f.cam.eye.x, f.cam.eye.y, f.cam.eye.z, f.cam.target.x, f.cam.target.y, f.cam.target.z, f.cam.up.x, f.cam.up.y,
              f.cam.up.z, f.cam.fovY, f.cam.zNear, f.cam.zFar, aspect);
    }

    // ---- shadow frustum -------------------------------------------------
    vec3 cmin(1e9f, 1e9f, 1e9f), cmax(-1e9f, -1e9f, -1e9f);
    if (f.regionHalfW > 0.0f) {
        for (int i = 0; i < 8; ++i) {
            vec3 p(f.cam.target.x + ((i & 1) ? 1.0f : -1.0f) * f.regionHalfW,
                   f.cam.target.y + ((i & 2) ? 1.0f : -1.0f) * f.regionHalfH,
                   (i & 4) ? 70.0f : 0.0f);
            cmin.x = std::min(cmin.x, p.x); cmin.y = std::min(cmin.y, p.y); cmin.z = std::min(cmin.z, p.z);
            cmax.x = std::max(cmax.x, p.x); cmax.y = std::max(cmax.y, p.y); cmax.z = std::max(cmax.z, p.z);
        }
    } else {
        for (const auto& it : f.items) {
            for (int i = 0; i < 8; ++i) {
                vec3 c((i & 1) ? it.mesh->bmax.x : it.mesh->bmin.x, (i & 2) ? it.mesh->bmax.y : it.mesh->bmin.y,
                       (i & 4) ? it.mesh->bmax.z : it.mesh->bmin.z);
                vec3 p = transformPoint(it.model, c);
                cmin.x = std::min(cmin.x, p.x); cmin.y = std::min(cmin.y, p.y); cmin.z = std::min(cmin.z, p.z);
                cmax.x = std::max(cmax.x, p.x); cmax.y = std::max(cmax.y, p.y); cmax.z = std::max(cmax.z, p.z);
            }
        }
    }
    vec3 center = (cmin + cmax) * 0.5f;
    vec3 lightEye = center + keyDir * 600.0f;
    mat4 lightView = lookAt(lightEye, center, vec3(0, 0, 1));
    float lx0 = 1e9f, lx1 = -1e9f, ly0 = 1e9f, ly1 = -1e9f, lz0 = 1e9f, lz1 = -1e9f;
    for (int i = 0; i < 8; ++i) {
        vec3 p((i & 1) ? cmax.x : cmin.x, (i & 2) ? cmax.y : cmin.y, (i & 4) ? cmax.z : cmin.z);
        vec4 q = lightView * vec4(p, 1.0f);
        lx0 = std::min(lx0, q.x); lx1 = std::max(lx1, q.x);
        ly0 = std::min(ly0, q.y); ly1 = std::max(ly1, q.y);
        lz0 = std::min(lz0, q.z); lz1 = std::max(lz1, q.z);
    }
    float pad = 6.0f;
    float frustumW = std::max(lx1 - lx0, ly1 - ly0) + 2.0f * pad;
    float nearZ = -lz1 - 20.0f, farZ = -lz0 + 20.0f;
    mat4 lightProj = ortho(lx0 - pad, lx0 - pad + frustumW, ly0 - pad, ly0 - pad + frustumW, nearZ, farZ);
    mat4 lightVP = lightProj * lightView;
    float depthRange = farZ - nearZ;
    float texelWorld = frustumW / (float)shadowRes_;

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    // ---- shadow pass ----------------------------------------------------
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, shadowRes_, shadowRes_);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.2f, 2.5f);
    glUseProgram(pDepth_.id);
    pDepth_.setMat4("uViewProj", lightVP);
    for (const auto& it : f.items) {
        if (!it.mat->castShadow) continue;
        pDepth_.setMat4("uModel", it.model);
        drawMesh(*it.mesh);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);

    // ---- depth prepass --------------------------------------------------
    glBindFramebuffer(GL_FRAMEBUFFER, t.depthFbo);
    glViewport(0, 0, t.w, t.h);
    glClear(GL_DEPTH_BUFFER_BIT);
    pDepth_.setMat4("uViewProj", viewProj);
    for (const auto& it : f.items) {
        pDepth_.setMat4("uModel", it.model);
        drawMesh(*it.mesh);
    }

    // ---- ambient occlusion ----------------------------------------------
    int aw = std::max(1, t.w / 2), ah = std::max(1, t.h / 2);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(fsVao_);
    if (rs_.ssao) {
        glBindFramebuffer(GL_FRAMEBUFFER, t.saoFbo[0]);
        glViewport(0, 0, aw, ah);
        glUseProgram(pSao_.id);
        bindTex2D(0, t.depthTex);
        pSao_.set1i("uDepthTex", 0);
        pSao_.setMat4("uInvProj", invProj);
        pSao_.set2f("uPx", 1.0f / aw, 1.0f / ah);
        pSao_.set1f("uRadius", rs_.ssaoRadius);
        pSao_.set1f("uProjScale", 0.5f * ah * proj.at(1, 1));
        pSao_.set1f("uIntensity", rs_.ssaoIntensity);
        pSao_.set1i("uSamples", rs_.ssaoSamples);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glUseProgram(pSaoBlur_.id);
        pSaoBlur_.set1i("uTex", 0);
        glBindFramebuffer(GL_FRAMEBUFFER, t.saoFbo[1]);
        bindTex2D(0, t.saoTex[0]);
        pSaoBlur_.set2f("uDir", 1.0f / aw, 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindFramebuffer(GL_FRAMEBUFFER, t.saoFbo[0]);
        bindTex2D(0, t.saoTex[1]);
        pSaoBlur_.set2f("uDir", 0.0f, 1.0f / ah);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, t.saoFbo[0]);
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glClearColor(0, 0, 0, 0);
    }

    // ---- main pass ------------------------------------------------------
    glBindFramebuffer(GL_FRAMEBUFFER, t.samples > 0 ? t.msaaFbo : t.hdrFbo);
    glViewport(0, 0, t.w, t.h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    if (rs_.debugView & 16) glDisable(GL_DEPTH_TEST);
    if (rs_.debugView & 32) glDisable(GL_CULL_FACE);
    glUseProgram(pMain_.id);
    pMain_.setMat4("uViewProj", viewProj);
    pMain_.setMat4("uLightVP", lightVP);
    pMain_.set3f("uCamPos", f.cam.eye);
    pMain_.set3f("uKeyDir", keyDir);
    pMain_.set3f("uKeyColor", f.keyColor);
    pMain_.set3f("uFillDir", normalize(f.fillDir));
    pMain_.set3f("uFillColor", f.fillColor);
    pMain_.set4f("uFlashPos", f.flashPos);
    pMain_.set3f("uFlashColor", f.flashColor);
    pMain_.set1f("uShadowOn", rs_.shadows ? 1.0f : 0.0f);
    pMain_.set4f("uShadowParams", vec4(1.0f / shadowRes_, 0.00035f, rs_.shadowSoft * depthRange / frustumW, texelWorld * 1.6f));
    pMain_.set1f("uEnvMaxLod", (float)(envLevels_ - 1));
    pMain_.set1f("uReflection", rs_.reflection);
    pMain_.set2f("uInvRes", 1.0f / t.w, 1.0f / t.h);
    pMain_.set1f("uAoOn", rs_.ssao ? 1.0f : 0.0f);
    pMain_.set1i("uAlbedoTex", 0);
    pMain_.set1i("uNormalTex", 1);
    pMain_.set1i("uDecalTex", 2);
    pMain_.set1i("uShadowMap", 3);
    pMain_.set1i("uShadowRaw", 4);
    pMain_.set1i("uEnvMap", 5);
    pMain_.set1i("uIrrMap", 6);
    pMain_.set1i("uAoTex", 7);
    pMain_.set1i("uDebug", rs_.debugView);
    bindTex2D(3, shadowTex_);
    glBindSampler(3, smpCmp_);
    bindTex2D(4, shadowTex_);
    glBindSampler(4, smpRaw_);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_CUBE_MAP, envCube_);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_CUBE_MAP, irrCube_);
    bindTex2D(7, t.saoTex[0]);
    pMain_.set1f("uDecalOn", 0.0f);

    for (const auto& it : f.items) {
        const Material& m = *it.mat;
        int id = (int)(&it - f.items.data());
        if (getenv("GS_DEBUG") && id == 0) {
            GLfloat um[16];
            glGetUniformfv(pMain_.id, pMain_.u("uModel"), um);
            logGl("first item '%s' gpu uModel:", it.label.c_str());
            for (int r = 0; r < 4; ++r) logGl("  %8.3f %8.3f %8.3f %8.3f", um[r], um[4 + r], um[8 + r], um[12 + r]);
            logGl("first item cpu model:");
            for (int r = 0; r < 4; ++r) logGl("  %8.3f %8.3f %8.3f %8.3f", it.model.at(r, 0), it.model.at(r, 1), it.model.at(r, 2), it.model.at(r, 3));
        }
        pMain_.set4f("uIdColor", vec4((float)((id * 53 + 17) & 255) / 255.0f, (float)((id * 97 + 41) & 255) / 255.0f,
                                      (float)((id * 151 + 7) & 255) / 255.0f, 1.0f));
        pMain_.setMat4("uModel", it.model);
        pMain_.setMat4("uNormalMat", normalMatrix(it.model));
        pMain_.set3f("uBaseColor", m.baseColor);
        pMain_.set1f("uRoughness", m.roughness);
        pMain_.set1f("uMetallic", m.metallic);
        pMain_.set1f("uReflectance", m.reflectance);
        pMain_.set3f("uEmissive", m.emissive);
        pMain_.set1i("uDetail", m.detail);
        pMain_.set1f("uGrain", m.grain);
        pMain_.set1f("uWear", m.wear);
        pMain_.set3f("uWearColor", m.wearColor);
        pMain_.set1f("uClearcoat", m.clearcoat);
        bool tex = m.albedo && m.normal;
        pMain_.set1f("uTexOn", tex ? 1.0f : 0.0f);
        if (tex) {
            bindTex2D(0, m.albedo->id);
            bindTex2D(1, m.normal->id);
            pMain_.set3f("uTexOrigin", m.texOrigin);
            pMain_.set3f("uTexU", m.texU);
            pMain_.set3f("uTexV", m.texV);
            pMain_.set4f("uTexXform", m.texXform);
            pMain_.set1f("uNormalScale", m.normalScale);
        }
        pMain_.set1f("uDecalOn", m.decal ? 1.0f : 0.0f);
        if (m.decal) {
            bindTex2D(2, m.decalTex ? m.decalTex->id : white.id);
            glUniform4fv(pMain_.u("uDecalRect"), 4, &m.decalRect[0].x);
            glUniform4fv(pMain_.u("uDecalTile"), 4, &m.decalTile[0].x);
            glUniform1fv(pMain_.u("uDecalSide"), 4, m.decalSide);
        }
        drawMesh(*it.mesh);
    }
    glBindSampler(3, 0);
    glBindSampler(4, 0);
    if (getenv("GS_DEBUG")) {
        GLfloat um[16];
        glGetUniformfv(pMain_.id, pMain_.u("uViewProj"), um);
        logGl("after main pass, gpu uViewProj:");
        for (int r = 0; r < 4; ++r) logGl("  %8.3f %8.3f %8.3f %8.3f", um[r], um[4 + r], um[8 + r], um[12 + r]);
        glGetUniformfv(pMain_.id, pMain_.u("uModel"), um);
        logGl("gpu uModel:");
        for (int r = 0; r < 4; ++r) logGl("  %8.3f %8.3f %8.3f %8.3f", um[r], um[4 + r], um[8 + r], um[12 + r]);
        logGl("gl error after main: 0x%x", (unsigned)glGetError());
        GLint vp[4];
        glGetIntegerv(GL_VIEWPORT, vp);
        logGl("viewport %d %d %d %d", vp[0], vp[1], vp[2], vp[3]);
    }

    // ---- sprites --------------------------------------------------------
    if (!f.sprites.empty()) {
        glUseProgram(pSprite_.id);
        pSprite_.setMat4("uViewProj", viewProj);
        pSprite_.set1i("uTex", 0);
        pSprite_.set1i("uDepthTex", 1);
        pSprite_.set2f("uInvRes", 1.0f / t.w, 1.0f / t.h);
        pSprite_.set1f("uNear", f.cam.zNear);
        pSprite_.set1f("uFar", f.cam.zFar);
        bindTex2D(1, t.depthTex);
        glBindVertexArray(quadVao_);
        glEnable(GL_BLEND);
        glDepthMask(GL_FALSE);
        for (const auto& s : f.sprites) {
            if (s.kind == Sprite::Smoke) {
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                pSprite_.set1i("uMode", 0);
                bindTex2D(0, s.tex ? s.tex->id : white.id);
            } else {
                glBlendFunc(GL_ONE, GL_ONE);
                pSprite_.set1i("uMode", s.kind == Sprite::Flash ? 1 : 2);
                bindTex2D(0, s.tex ? s.tex->id : white.id);
            }
            pSprite_.set3f("uCenter", s.center);
            pSprite_.set3f("uAxisU", s.axisU);
            pSprite_.set3f("uAxisV", s.axisV);
            pSprite_.set4f("uColor", s.color);
            pSprite_.set1f("uSoft", s.soft);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // ---- resolve --------------------------------------------------------
    if (t.samples > 0) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, t.msaaFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t.hdrFbo);
        glBlitFramebuffer(0, 0, t.w, t.h, 0, 0, t.w, t.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    // ---- bloom ----------------------------------------------------------
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(fsVao_);
    if (rs_.bloom) {
        glUseProgram(pBloomPre_.id);
        glBindFramebuffer(GL_FRAMEBUFFER, t.bloomFbo[0]);
        glViewport(0, 0, std::max(1, t.w / 2), std::max(1, t.h / 2));
        bindTex2D(0, t.hdrTex);
        pBloomPre_.set1i("uTex", 0);
        pBloomPre_.set2f("uPx", 0.5f / t.w, 0.5f / t.h);
        pBloomPre_.set1f("uThreshold", rs_.bloomThreshold);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glUseProgram(pBloomDown_.id);
        pBloomDown_.set1i("uTex", 0);
        int bw = std::max(1, t.w / 2), bh = std::max(1, t.h / 2);
        for (int i = 1; i < 5; ++i) {
            int nw = std::max(1, bw / 2), nh = std::max(1, bh / 2);
            glBindFramebuffer(GL_FRAMEBUFFER, t.bloomFbo[i]);
            glViewport(0, 0, nw, nh);
            bindTex2D(0, t.bloomTex[i - 1]);
            pBloomDown_.set2f("uPx", 1.0f / bw, 1.0f / bh);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            bw = nw;
            bh = nh;
        }
        glUseProgram(pBloomUp_.id);
        pBloomUp_.set1i("uTex", 0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        for (int i = 4; i >= 1; --i) {
            int sw = std::max(1, t.w >> (i + 1)), sh = std::max(1, t.h >> (i + 1));
            int dw = std::max(1, t.w >> i), dh = std::max(1, t.h >> i);
            glBindFramebuffer(GL_FRAMEBUFFER, t.bloomFbo[i - 1]);
            glViewport(0, 0, dw, dh);
            bindTex2D(0, t.bloomTex[i]);
            pBloomUp_.set2f("uPx", 1.0f / sw, 1.0f / sh);
            pBloomUp_.set1f("uWeight", 1.0f);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_BLEND);
    }

    // ---- composite ------------------------------------------------------
    glBindFramebuffer(GL_FRAMEBUFFER, t.ldrFbo);
    glViewport(0, 0, t.w, t.h);
    glUseProgram(pComposite_.id);
    bindTex2D(0, t.hdrTex);
    bindTex2D(1, t.bloomTex[0]);
    pComposite_.set1i("uHdr", 0);
    pComposite_.set1i("uBloomTex", 1);
    pComposite_.set1f("uBloomStrength", rs_.bloom ? rs_.bloomStrength : 0.0f);
    pComposite_.set1f("uExposure", rs_.exposure);
    pComposite_.set1f("uWhite", f.white);
    pComposite_.set1f("uVignette", rs_.vignette);
    pComposite_.set1f("uGrainAmt", rs_.grain);
    pComposite_.set1f("uTime", f.time);
    pComposite_.set1i("uBgMode", f.bgMode);
    pComposite_.set1f("uAspect", aspect);
    pComposite_.set1f("uFade", f.fade);
    pComposite_.set1i("uRaw", rs_.debugView != 0 ? 1 : 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // ---- FXAA + upscale to the output ------------------------------------
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glViewport(0, 0, outW, outH);
    glUseProgram(pFxaa_.id);
    bindTex2D(0, t.ldrTex);
    pFxaa_.set1i("uTex", 0);
    pFxaa_.set2f("uPx", 1.0f / t.w, 1.0f / t.h);
    pFxaa_.set1i("uEnable", rs_.fxaa ? 1 : 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
