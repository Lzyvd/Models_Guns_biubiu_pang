// Headless desktop harness: drives the same renderer / scene core as the Android app
// (Mesa EGL, software rasteriser) and dumps frames as PNG for visual inspection.
//
//   gunpreview --assets DIR --out PREFIX --size 1280x580 --script "wait:0.5;shot;fire;wait:0.02;shot"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <zlib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../../app/src/main/cpp/core/gunscene.h"

struct DirReader : AssetReader {
    std::string root;
    bool read(const std::string& path, std::vector<uint8_t>& out) override {
        std::string p = root + "/" + path;
        FILE* f = fopen(p.c_str(), "rb");
        if (!f) return false;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        out.resize(n > 0 ? n : 0);
        size_t r = out.empty() ? 0 : fread(out.data(), 1, out.size(), f);
        fclose(f);
        return r == out.size();
    }
};

static bool writePng(const std::string& path, const uint8_t* rgba, int w, int h) {
    std::vector<uint8_t> raw((size_t)h * (w * 4 + 1));
    for (int y = 0; y < h; ++y) {
        raw[(size_t)y * (w * 4 + 1)] = 0;
        memcpy(&raw[(size_t)y * (w * 4 + 1) + 1], rgba + (size_t)(h - 1 - y) * w * 4, w * 4);
    }
    uLongf clen = compressBound(raw.size());
    std::vector<uint8_t> comp(clen);
    compress2(comp.data(), &clen, raw.data(), raw.size(), 6);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    auto be32 = [&](uint32_t v) { fputc(v >> 24, f); fputc(v >> 16, f); fputc(v >> 8, f); fputc(v, f); };
    auto chunk = [&](const char* type, const uint8_t* data, size_t len) {
        be32((uint32_t)len);
        fwrite(type, 1, 4, f);
        if (len) fwrite(data, 1, len, f);
        uint32_t c = crc32(0, (const Bytef*)type, 4);
        if (len) c = crc32(c, data, len);
        be32(c);
    };
    const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13] = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
                        (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 6, 0, 0, 0};
    chunk("IHDR", ihdr, 13);
    chunk("IDAT", comp.data(), clen);
    chunk("IEND", nullptr, 0);
    fclose(f);
    return true;
}

int main(int argc, char** argv) {
    std::string assets = "app/src/main/assets", out = "/tmp/gunpreview", script;
    int W = 1280, H = 580, lod = 1, msaa = 4, model = 0, finish = 0, grip = 0, acc = 0;
    bool laser = true, left = false, previewMode = false, dumpAll = false;
    bool noSsao = false, noShadow = false, noBloom = false;
    int debugView = 0;
    float scale = 1.0f, exposure = 1.0f, white = 0.0f;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--assets") assets = next();
        else if (a == "--out") out = next();
        else if (a == "--script") script = next();
        else if (a == "--size") sscanf(next(), "%dx%d", &W, &H);
        else if (a == "--lod") lod = atoi(next());
        else if (a == "--msaa") msaa = atoi(next());
        else if (a == "--model") model = atoi(next());
        else if (a == "--finish") finish = atoi(next());
        else if (a == "--grip") grip = atoi(next());
        else if (a == "--acc") acc = atoi(next());
        else if (a == "--laser") laser = atoi(next()) != 0;
        else if (a == "--left") left = true;
        else if (a == "--preview") previewMode = true;
        else if (a == "--dump-all") dumpAll = true;
        else if (a == "--scale") scale = (float)atof(next());
        else if (a == "--no-ssao") noSsao = true;
        else if (a == "--debug") debugView = atoi(next());
        else if (a == "--no-shadow") noShadow = true;
        else if (a == "--no-bloom") noBloom = true;
        else if (a == "--exposure") exposure = (float)atof(next());
        else if (a == "--white") white = (float)atof(next());
    }

    PFNEGLGETPLATFORMDISPLAYEXTPROC getPlatformDisplay =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay dpy = EGL_NO_DISPLAY;
    if (getPlatformDisplay) dpy = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (dpy == EGL_NO_DISPLAY) dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint maj, min;
    if (!eglInitialize(dpy, &maj, &min)) { fprintf(stderr, "eglInitialize failed\n"); return 1; }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfgattr[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8,
                        EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglChooseConfig(dpy, cfgattr, &cfg, 1, &n);
    EGLint ctxattr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxattr);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);

    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);

    DirReader reader;
    reader.root = assets;
    RenderSettings rs;
    rs.modelLod = lod;
    rs.msaa = msaa;
    rs.renderScale = scale;
    rs.exposure = exposure;
    rs.whiteFlash = white;
    rs.ssao = !noSsao;
    rs.shadows = !noShadow;
    rs.bloom = !noBloom;
    rs.debugView = debugView;
    GunSimCallbacks cb;
    cb.onSound = [](int id, float k) { printf("  [sound %d x%.2f]\n", id, k); };
    cb.onFire = []() { printf("  [FIRE]\n"); };
    cb.onHud = [](const Hud& h) {
        printf("  [hud rounds=%d chambered=%d locked=%d magIn=%d needRack=%d hint=%d]\n", h.rounds, h.chambered, h.slideLocked,
               h.magIn, h.needRack, h.hint);
    };
    GunSim sim;
    if (!sim.init(&reader, rs, cb)) { fprintf(stderr, "sim init failed\n"); return 1; }
    sim.resize(W, H);
    GunConfig gc;
    gc.model = model;
    gc.finish = finish;
    gc.grip = grip;
    gc.accessory = acc;
    gc.laserOn = laser;
    gc.muzzleLeft = left;
    sim.setGun(gc);

    std::vector<uint8_t> px((size_t)W * H * 4);
    int shotIndex = 0;
    if (getenv("GS_DEBUG")) {
        printf("view %.1f x %.1f\n", sim.viewWidth(), sim.viewHeight());
        for (const char* n : {"slide", "barrel", "spring", "frame", "trigger_long", "hammer_spur", "grip_safety", "msh_flat",
                              "slide_stop", "thumb_safety", "mag_release", "grip", "mag_loaded", "cartridge", "casing", "laser"}) {
            const MeshAsset& m = sim.mesh(n);
            for (const auto& s : m.subs)
                printf("  %-14s %-12s count=%7d bbox=(%.1f,%.1f,%.1f)..(%.1f,%.1f,%.1f)\n", n, s.material.c_str(), s.count, s.bmin.x,
                       s.bmin.y, s.bmin.z, s.bmax.x, s.bmax.y, s.bmax.z);
        }
        vec3 pts[6] = {vec3(0, 0, 0), vec3(186, 0, 26), vec3(0, 0, -109), vec3(85, 0, -40), vec3(-900, -900, 0), vec3(900, 900, 0)};
        for (auto& p : pts) {
            vec2 s = sim.projectGun(p);
            printf("  gun(%.0f,%.0f,%.0f) -> screen (%.1f, %.1f)\n", p.x, p.y, p.z, s.x, s.y);
        }
        for (int i = 0; i < 6; ++i) printf("  glerr %d\n", (int)glGetError());
        // key touch targets as normalised screen coordinates (0..1)
        vec3 tw = sim.trayWorld();
        vec2 well = sim.projectGun(vec3(11.018f, 0.0f, -109.0f));
        vec2 magc = sim.projectGun(vec3(28.0f, 0.0f, -56.7f));
        vec2 sl = sim.projectGun(vec3(93.0f, 0.0f, 15.0f));
        vec2 tr = sim.projectGun(vec3(74.0f, 0.0f, -23.5f));
        printf("  KEY tray %.4f %.4f | well %.4f %.4f | magcentre %.4f %.4f | slide %.4f %.4f | trigger %.4f %.4f\n",
               tw.x / W, tw.y / H, well.x / W, well.y / H, magc.x / W, magc.y / H, sl.x / W, sl.y / H, tr.x / W, tr.y / H);
        sim.debugDumpItems();
    }
    auto shot = [&]() {
        GLenum e = glGetError();
        if (e != GL_NO_ERROR) printf("  [GL ERROR 0x%x]\n", (unsigned)e);
        char name[512];
        snprintf(name, sizeof(name), "%s_%02d.png", out.c_str(), shotIndex++);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        writePng(name, px.data(), W, H);
        printf("wrote %s\n", name);
    };
    auto advance = [&](float T) {
        const float dt = 1.0f / 120.0f;
        int steps = (int)(T / dt + 0.5f);
        for (int i = 0; i < steps; ++i) {
            bool busy = sim.update(dt);
            if (dumpAll && (i % 6 == 0)) {
                sim.render(fbo);
                shot();
            }
            (void)busy;
        }
    };

    if (previewMode) {
        std::vector<uint8_t> rgba;
        int pw = W, ph = H;
        if (sim.renderPreview(gc, pw, ph, rgba)) {
            char name[512];
            snprintf(name, sizeof(name), "%s_preview.png", out.c_str());
            writePng(name, rgba.data(), pw, ph);
            printf("wrote %s\n", name);
        }
        return 0;
    }

    // script
    size_t pos = 0;
    while (pos <= script.size()) {
        size_t e = script.find(';', pos);
        if (e == std::string::npos) e = script.size();
        std::string cmd = script.substr(pos, e - pos);
        pos = e + 1;
        if (cmd.empty()) continue;
        printf("> %s\n", cmd.c_str());
        if (cmd.rfind("wait:", 0) == 0) {
            advance((float)atof(cmd.c_str() + 5));
        } else if (cmd == "shot") {
            sim.render(fbo);
            shot();
        } else if (cmd == "fire") {
            sim.fire();
        } else if (cmd.rfind("tap:", 0) == 0) {
            float x, y;
            sscanf(cmd.c_str() + 4, "%f,%f", &x, &y);
            sim.touch(0, x * W, y * H);
            sim.touch(2, x * W, y * H);
        } else if (cmd.rfind("drag:", 0) == 0) {
            float x0, y0, x1, y1, T = 0.4f;
            sscanf(cmd.c_str() + 5, "%f,%f,%f,%f,%f", &x0, &y0, &x1, &y1, &T);
            sim.touch(0, x0 * W, y0 * H);
            int steps = (int)(T * 120.0f);
            for (int i = 1; i <= steps; ++i) {
                float u = (float)i / steps;
                sim.touch(1, (x0 + (x1 - x0) * u) * W, (y0 + (y1 - y0) * u) * H);
                sim.update(1.0f / 120.0f);
                if (dumpAll && (i % 12 == 0)) { sim.render(fbo); shot(); }
            }
            sim.touch(2, x1 * W, y1 * H);
        } else if (cmd.rfind("debug:", 0) == 0) {
            float s, h, t;
            sscanf(cmd.c_str() + 6, "%f,%f,%f", &s, &h, &t);
            sim.debugSet(s, h, t);
        } else if (cmd == "laser") {
            sim.debugToggleLaser(true);
        } else if (cmd == "dump") {
            sim.debugDumpItems();
        } else if (cmd.rfind("probe:", 0) == 0) {
            // probe:x,y,z  -> prints where a gun-space point currently is on screen (pixels)
            float px, py, pz;
            if (sscanf(cmd.c_str() + 6, "%f,%f,%f", &px, &py, &pz) == 3) {
                vec2 s = sim.projectGun(vec3(px, py, pz));
                printf("  probe (%.1f, %.1f, %.1f) -> %.2f %.2f\n", px, py, pz, s.x, s.y);
            }
        } else if (cmd == "previews") {
            // renders every model / finish / grip / accessory combination and prints image statistics
            int bad = 0;
            for (int m = 0; m < 3; ++m)
                for (int f = 0; f < 6; ++f)
                    for (int g = 0; g < 4; ++g)
                        for (int a = 0; a < 2; ++a) {
                            GunConfig c;
                            c.model = m; c.finish = f; c.grip = g; c.accessory = a; c.laserOn = true;
                            std::vector<uint8_t> px;
                            bool ok = sim.renderPreview(c, 400, 225, px) && px.size() == 400u * 225u * 4u;
                            double sum = 0, mx = 0, bright = 0;
                            if (ok)
                                for (size_t i = 0; i < px.size(); i += 4) {
                                    double l = (px[i] * 0.2126 + px[i + 1] * 0.7152 + px[i + 2] * 0.0722) / 255.0;
                                    sum += l; mx = std::max(mx, l);
                                    if (l > 0.12) bright += 1;
                                }
                            size_t n = px.size() / 4;
                            if (!ok || sum / n < 0.05 || bright / n < 0.05) ++bad;
                            printf("  preview m%d f%d g%d a%d ok=%d mean=%.3f max=%.3f cover=%.3f\n", m, f, g, a, (int)ok,
                                   ok ? sum / n : 0.0, mx, ok ? bright / n : 0.0);
                        }
            printf("  previews done, %d suspicious\n", bad);
        } else if (cmd.rfind("settings:", 0) == 0) {
            // settings:scale,msaa,lod,ssao,shadows,bloom,exposure
            float v[7] = {1, 4, 1, 1, 1, 1, 1};
            sscanf(cmd.c_str() + 9, "%f,%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]);
            RenderSettings rs = sim.settings();
            rs.renderScale = v[0];
            rs.msaa = (int)v[1];
            rs.modelLod = (int)v[2];
            rs.ssao = v[3] > 0.5f;
            rs.shadows = v[4] > 0.5f;
            rs.bloom = v[5] > 0.5f;
            rs.exposure = v[6];
            sim.setSettings(rs);
            printf("  settings applied\n");
        } else if (cmd == "info") {
            Hud h = sim.hud();
            printf("  rounds=%d chambered=%d locked=%d magIn=%d needRack=%d hint=%d view=%.1fx%.1f tray=(%.1f,%.1f)\n", h.rounds,
                   h.chambered, h.slideLocked, h.magIn, h.needRack, h.hint, sim.viewWidth(), sim.viewHeight(),
                   sim.trayWorld().x, sim.trayWorld().y);
        }
    }
    return 0;
}
