#include "glutil.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "../third_party/stb_image.h"

void logGl(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#if defined(__ANDROID__)
    __android_log_vprint(ANDROID_LOG_INFO, "GunSim", fmt, ap);
#else
    std::vfprintf(stderr, fmt, ap);
    std::fputc('\n', stderr);
#endif
    va_end(ap);
}

GLint Program::u(const char* name) {
    auto it = locs.find(name);
    if (it != locs.end()) return it->second;
    GLint l = glGetUniformLocation(id, name);
    locs.emplace(name, l);
    return l;
}

static GLuint compileShader(GLenum type, const char* src, const char* name) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[4096];
        glGetShaderInfoLog(s, sizeof(buf), nullptr, buf);
        logGl("shader compile failed (%s): %s", name, buf);
        {
            int line = 1;
            const char* p = src;
            while (*p && line <= 30) {
                const char* e = strchr(p, '\n');
                int len = e ? (int)(e - p) : (int)strlen(p);
                logGl("  %4d: %.*s", line, len, p);
                if (!e) break;
                p = e + 1;
                ++line;
            }
        }
        // print the offending lines
        int line = 1;
        const char* p = src;
        while (*p) {
            const char* e = strchr(p, '\n');
            int len = e ? (int)(e - p) : (int)strlen(p);
            if (strstr(buf, ("0:" + std::to_string(line)).c_str())) {
                logGl("  %4d: %.*s", line, len, p);
            }
            if (!e) break;
            p = e + 1;
            ++line;
        }
    }
    return s;
}

Program makeProgram(const char* vs, const char* fs, const char* name) {
    Program p;
    GLuint v = compileShader(GL_VERTEX_SHADER, vs, name);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, fs, name);
    p.id = glCreateProgram();
    glAttachShader(p.id, v);
    glAttachShader(p.id, f);
    glBindAttribLocation(p.id, 0, "aPos");
    glBindAttribLocation(p.id, 1, "aNormal");
    glBindAttribLocation(p.id, 2, "aUv");
    glLinkProgram(p.id);
    GLint ok = 0;
    glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetProgramInfoLog(p.id, sizeof(buf), nullptr, buf);
        logGl("program link failed (%s): %s", name, buf);
    }
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

Texture loadTexture(AssetReader& ar, const std::string& path, bool srgb, bool repeat, bool mips, int aniso) {
    Texture t;
    std::vector<uint8_t> data;
    if (!ar.read(path, data)) {
        logGl("texture missing: %s", path.c_str());
        return t;
    }
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &n, 4);
    if (!px) {
        logGl("texture decode failed: %s", path.c_str());
        return t;
    }
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    GLenum ifmt = srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, ifmt, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    if (mips) {
        glGenerateMipmap(GL_TEXTURE_2D);
        if (aniso > 1) {
            GLfloat maxA = 1.0f;
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxA);
            glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min((float)aniso, maxA));
        }
    }
    stbi_image_free(px);
    t.w = w;
    t.h = h;
    return t;
}

Texture makeSolidTexture(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    Texture t;
    uint8_t px[4] = {r, g, b, a};
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    t.w = t.h = 1;
    return t;
}

bool MeshAsset::load(AssetReader& ar, const std::string& path) {
    std::vector<uint8_t> d;
    if (!ar.read(path, d) || d.size() < 12 || memcmp(d.data(), "GMSH", 4) != 0) {
        logGl("mesh missing or bad: %s", path.c_str());
        return false;
    }
    const uint8_t* p = d.data() + 4;
    uint32_t version = 0, nparts = 0;
    memcpy(&version, p, 4); p += 4;
    memcpy(&nparts, p, 4); p += 4;
    const uint8_t* end = d.data() + d.size();
    for (uint32_t i = 0; i < nparts; ++i) {
        if (p + 40 > end) return false;
        SubMesh sm;
        char mat[33] = {0};
        memcpy(mat, p, 32); p += 32;
        sm.material = mat;
        uint32_t nv = 0, ni = 0;
        memcpy(&nv, p, 4); p += 4;
        memcpy(&ni, p, 4); p += 4;
        size_t need = (size_t)nv * 24 + (size_t)ni * 4;
        if (p + need > end) return false;
        const float* pos = (const float*)p;
        const float* nrm = (const float*)(p + (size_t)nv * 12);
        const uint32_t* idx = (const uint32_t*)(p + (size_t)nv * 24);
        p += need;
        std::vector<uint8_t> vb((size_t)nv * 24);
        for (uint32_t v = 0; v < nv; ++v) {
            memcpy(&vb[v * 24], &pos[v * 3], 12);
            memcpy(&vb[v * 24 + 12], &nrm[v * 3], 12);
        }
        glGenVertexArrays(1, &sm.vao);
        glBindVertexArray(sm.vao);
        glGenBuffers(1, &sm.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, sm.vbo);
        glBufferData(GL_ARRAY_BUFFER, vb.size(), vb.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
        glGenBuffers(1, &sm.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sm.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (size_t)ni * 4, idx, GL_STATIC_DRAW);
        glBindVertexArray(0);
        sm.count = (GLsizei)ni;
        if (nv > 0) {
            sm.bmin = sm.bmax = vec3(pos[0], pos[1], pos[2]);
            for (uint32_t v = 1; v < nv; ++v) {
                sm.bmin.x = std::min(sm.bmin.x, pos[v * 3]); sm.bmin.y = std::min(sm.bmin.y, pos[v * 3 + 1]); sm.bmin.z = std::min(sm.bmin.z, pos[v * 3 + 2]);
                sm.bmax.x = std::max(sm.bmax.x, pos[v * 3]); sm.bmax.y = std::max(sm.bmax.y, pos[v * 3 + 1]); sm.bmax.z = std::max(sm.bmax.z, pos[v * 3 + 2]);
            }
        }
        subs.push_back(sm);
    }
    return true;
}

void MeshAsset::release() {
    for (auto& s : subs) {
        if (s.vao) glDeleteVertexArrays(1, &s.vao);
        if (s.vbo) glDeleteBuffers(1, &s.vbo);
        if (s.ibo) glDeleteBuffers(1, &s.ibo);
    }
    subs.clear();
}

GLuint makeFbo(GLuint colorTex, GLuint depthTex) {
    GLuint f = 0;
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    if (colorTex) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex, 0);
    if (depthTex) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTex, 0);
    if (!colorTex) { glDrawBuffers(0, nullptr); glReadBuffer(GL_NONE); }
    return f;
}

bool checkFbo(const char* what) {
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
        logGl("framebuffer incomplete (%s): 0x%x", what, st);
        return false;
    }
    return true;
}
