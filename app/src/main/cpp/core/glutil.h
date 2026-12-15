// Thin OpenGL ES 3.0 helpers shared by the Android app and the desktop preview tool.
#pragma once
#include <GLES3/gl3.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "mathx.h"

#ifndef GL_EXT_texture_filter_anisotropic
#define GL_EXT_texture_filter_anisotropic 1
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

struct AssetReader {
    virtual ~AssetReader() {}
    virtual bool read(const std::string& path, std::vector<uint8_t>& out) = 0;
};

struct Program {
    GLuint id = 0;
    std::unordered_map<std::string, GLint> locs;
    GLint u(const char* name);
    void set1i(const char* n, int v) { glUniform1i(u(n), v); }
    void set1f(const char* n, float v) { glUniform1f(u(n), v); }
    void set2f(const char* n, float a, float b) { glUniform2f(u(n), a, b); }
    void set3f(const char* n, vec3 v) { glUniform3f(u(n), v.x, v.y, v.z); }
    void set4f(const char* n, vec4 v) { glUniform4f(u(n), v.x, v.y, v.z, v.w); }
    void setMat4(const char* n, const mat4& m) { glUniformMatrix4fv(u(n), 1, GL_FALSE, m.m); }
};

Program makeProgram(const char* vs, const char* fs, const char* name);

struct Texture {
    GLuint id = 0;
    int w = 0, h = 0;
    void release() {
        if (id) glDeleteTextures(1, &id);
        id = 0;
        w = h = 0;
    }
};

// Decodes PNG / JPEG from an asset and uploads it.  `srgb` uses an sRGB internal format.
Texture loadTexture(AssetReader& ar, const std::string& path, bool srgb, bool repeat, bool mips, int aniso);
Texture makeSolidTexture(uint8_t r, uint8_t g, uint8_t b, uint8_t a);

struct SubMesh {
    std::string material;
    GLuint vao = 0, vbo = 0, ibo = 0;
    GLsizei count = 0;
    vec3 bmin, bmax;
};

struct MeshAsset {
    std::string name;
    std::vector<SubMesh> subs;
    bool load(AssetReader& ar, const std::string& path);
    void release();
};

GLuint makeFbo(GLuint colorTex, GLuint depthTex);
bool checkFbo(const char* what);
void logGl(const char* fmt, ...);
