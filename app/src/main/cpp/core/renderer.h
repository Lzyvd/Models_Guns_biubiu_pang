// Forward PBR renderer: shadow map (PCSS) -> depth prepass -> SAO -> HDR main pass (MSAA)
// -> sprites -> bloom -> ACES composite -> FXAA.
#pragma once
#include <string>
#include <vector>

#include "glutil.h"

struct Material {
    vec3 baseColor = vec3(0.5f, 0.5f, 0.5f);
    float roughness = 0.5f;
    float metallic = 0.0f;
    float reflectance = 0.5f;
    vec3 emissive = vec3(0.0f, 0.0f, 0.0f);
    int detail = 0;                      // 0 plain, 1 machined metal, 2 table, 3 grip
    Texture* albedo = nullptr;
    Texture* normal = nullptr;
    vec3 texOrigin = vec3(0, 0, 0);      // object-space planar mapping
    vec3 texU = vec3(1, 0, 0);
    vec3 texV = vec3(0, 0, 1);
    vec4 texXform = vec4(1, 1, 0, 0);
    float normalScale = 1.0f;
    float grain = 0.0f;
    float wear = 0.0f;
    vec3 wearColor = vec3(0.6f, 0.6f, 0.6f);
    bool decal = false;
    Texture* decalTex = nullptr;
    vec4 decalRect[4];
    vec4 decalTile[4];
    float decalSide[4] = {0, 0, 0, 0};
    float clearcoat = 0.0f;
    bool castShadow = true;
};

struct DrawItem {
    const SubMesh* mesh = nullptr;
    const Material* mat = nullptr;
    mat4 model;
    std::string label;
};

struct Sprite {
    enum Kind { Smoke = 0, Flash = 1, Beam = 2 };
    Kind kind = Smoke;
    vec3 center;
    vec3 axisU, axisV;
    vec4 color;
    float soft = 0.0f;
    Texture* tex = nullptr;
};

struct Camera {
    vec3 eye = vec3(0, 0, 600);
    vec3 target = vec3(0, 0, 0);
    vec3 up = vec3(0, 1, 0);
    float fovY = 18.0f;
    float zNear = 100.0f;
    float zFar = 2000.0f;
};

struct FrameDesc {
    Camera cam;
    std::vector<DrawItem> items;
    std::vector<Sprite> sprites;
    vec3 keyDir = vec3(-0.42f, 0.35f, 0.84f);
    vec3 keyColor = vec3(2.4f, 2.28f, 2.1f);
    vec3 fillDir = vec3(0.55f, -0.25f, 0.80f);
    vec3 fillColor = vec3(0.18f, 0.21f, 0.26f);
    vec4 flashPos = vec4(0, 0, 0, 60.0f);
    vec3 flashColor = vec3(0, 0, 0);
    float white = 0.0f;
    float fade = 1.0f;
    int bgMode = 0;
    float time = 0.0f;
    float regionHalfW = 0.0f;            // shadow receiver region (table) half extents; 0 = fit to items
    float regionHalfH = 0.0f;
};

struct RenderSettings {
    float renderScale = 1.0f;
    int msaa = 4;
    int shadowRes = 2048;
    bool ssao = true;
    int ssaoSamples = 12;
    float ssaoIntensity = 1.0f;
    float ssaoRadius = 14.0f;
    bool bloom = true;
    float bloomStrength = 0.07f;
    float bloomThreshold = 1.3f;
    bool fxaa = true;
    bool shadows = true;
    float exposure = 1.0f;
    float reflection = 1.0f;
    int envRes = 64;
    float vignette = 0.3f;
    float grain = 0.010f;
    float shadowSoft = 0.12f;
    int aniso = 8;
    int debugView = 0;
    int modelLod = 1;                    // 0 low, 1 medium, 2 high
    float whiteFlash = 0.0f;             // 0 = off, otherwise peak amount of the full-screen white flash
};

struct RenderTargets {
    int w = 0, h = 0, samples = -1;
    GLuint depthTex = 0, depthFbo = 0;
    GLuint saoTex[2] = {0, 0}, saoFbo[2] = {0, 0};
    GLuint msaaFbo = 0, msaaColor = 0, msaaDepth = 0;
    GLuint hdrTex = 0, hdrFbo = 0, hdrDepth = 0;
    GLuint bloomTex[5] = {0, 0, 0, 0, 0}, bloomFbo[5] = {0, 0, 0, 0, 0};
    GLuint ldrTex = 0, ldrFbo = 0;
    void free();
    bool allocate(int w, int h, int samples);
};

class Renderer {
public:
    bool init(AssetReader* assets, const RenderSettings& s);
    void shutdown();
    void setSettings(const RenderSettings& s);
    const RenderSettings& settings() const { return rs_; }
    void resize(int w, int h);
    int width() const { return dispW_; }
    int height() const { return dispH_; }
    // Renders to the given framebuffer (0 = default) using the main target set.
    void render(const FrameDesc& f, GLuint targetFbo = 0);
    // Renders into a texture and reads back RGBA8 (top row first).  Used for the gun preview images.
    bool renderToPixels(const FrameDesc& f, int w, int h, std::vector<uint8_t>& rgba, bool flipY = true);

    Texture white, black, flashTex, smokeTex;
    RenderTargets main_;

private:
    void renderInternal(const FrameDesc& f, RenderTargets& t, GLuint targetFbo, int outW, int outH);
    void buildEnv();
    void allocateShadow();

    AssetReader* assets_ = nullptr;
    RenderSettings rs_;
    int dispW_ = 0, dispH_ = 0;
    Program pDepth_, pMain_, pSao_, pSaoBlur_, pSprite_, pBloomPre_, pBloomDown_, pBloomUp_, pComposite_, pFxaa_, pEnv_;
    GLuint fsVao_ = 0, fsVbo_ = 0, quadVao_ = 0, quadVbo_ = 0;
    GLuint envCube_ = 0, irrCube_ = 0;
    int envLevels_ = 1, envRes_ = 0;
    GLuint shadowTex_ = 0, shadowFbo_ = 0;
    int shadowRes_ = 0;
    GLuint smpCmp_ = 0, smpRaw_ = 0;
    bool floatRT_ = false;
    RenderTargets preview_;
    GLuint pixFbo_ = 0, pixTex_ = 0, pixDepth_ = 0;
    int pixW_ = 0, pixH_ = 0;
};
