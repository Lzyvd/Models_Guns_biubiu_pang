#include "gunscene.h"
#include "glutil.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdlib>

// ---------------------------------------------------------------------------
static float easeOut(float t) { t = clampf(t, 0.0f, 1.0f); return 1.0f - (1.0f - t) * (1.0f - t); }
static float easeIn(float t) { t = clampf(t, 0.0f, 1.0f); return t * t; }
static float easeInOut(float t) { t = clampf(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

static const float kSlideLock = 0.945f;
static const float kMagLen = 110.0f;
static const float kMagHalfThick = 7.8f;

bool GunMeta::load(AssetReader& ar, const std::string& path) {
    std::vector<uint8_t> d;
    if (!ar.read(path, d)) return false;
    std::string s((const char*)d.data(), d.size());
    size_t pos = 0;
    while (pos < s.size()) {
        size_t e = s.find('\n', pos);
        if (e == std::string::npos) e = s.size();
        std::string line = s.substr(pos, e - pos);
        pos = e + 1;
        char key[64] = {0};
        float v[4] = {0, 0, 0, 0};
        if (sscanf(line.c_str(), "%63s %f %f %f %f", key, &v[0], &v[1], &v[2], &v[3]) < 2) continue;
        std::string k(key);
        if (k == "slide_travel") slideTravel = v[0];
        else if (k == "hammer_pivot") hammerPivot = vec3(v[0], v[1], v[2]);
        else if (k == "hammer_cock_deg") hammerCockDeg = v[0];
        else if (k == "trigger_travel") triggerTravel = v[0];
        else if (k == "muzzle") muzzle = vec3(v[0], v[1], v[2]);
        else if (k == "eject_port") ejectPort = vec3(v[0], v[1], v[2]);
        else if (k == "mag_axis") magAxis = vec3(v[0], v[1], v[2]);
        else if (k == "mag_ref") magRef = vec3(v[0], v[1], v[2]);
        else if (k == "mag_seat") magSeat = vec3(v[0], v[1], v[2]);
        else if (k == "mag_out_dist") magOutDist = v[0];
        else if (k == "laser") laserPos = vec3(v[0], v[1], v[2]);
        else if (k == "spring_x0") springX0 = v[0];
        else if (k == "spring_x1") springX1 = v[0];
        else if (k == "grip_half_width") gripHalf = v[0];
        else if (k == "bbox_min") bboxMin = vec3(v[0], v[1], v[2]);
        else if (k == "bbox_max") bboxMax = vec3(v[0], v[1], v[2]);
    }
    return true;
}

static void loadDecals(AssetReader& ar, const std::string& path, std::vector<DecalDef>& out) {
    std::vector<uint8_t> d;
    if (!ar.read(path, d)) return;
    std::string s((const char*)d.data(), d.size());
    size_t pos = 0;
    while (pos < s.size()) {
        size_t e = s.find('\n', pos);
        if (e == std::string::npos) e = s.size();
        std::string line = s.substr(pos, e - pos);
        pos = e + 1;
        char name[64] = {0};
        int variant = 0;
        float v[9];
        if (sscanf(line.c_str(), "%63s %d %f %f %f %f %f %f %f %f %f", name, &variant, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5],
                   &v[6], &v[7], &v[8]) != 11)
            continue;
        DecalDef dd;
        dd.name = name;
        dd.variant = variant;
        dd.rect = vec4(v[0], v[1], v[2], v[3]);
        dd.tile = vec4(v[4], v[5], v[6], v[7]);
        dd.side = v[8];
        out.push_back(dd);
    }
}

float GunSim::rnd() {
    rngState_ = fmodf(rngState_ * 1664525.0f + 1013904223.0f, 4294967296.0f);
    if (rngState_ < 0) rngState_ += 4294967296.0f;
    return rngState_ / 4294967296.0f;
}

// ---------------------------------------------------------------------------
static const char* kPartNames[] = {"slide", "barrel", "spring", "frame", "trigger_long", "trigger_short", "hammer_spur",
                                   "hammer_a1", "grip_safety", "msh_flat", "msh_arched", "slide_stop", "thumb_safety",
                                   "mag_release", "grip", "mag_loaded", "mag_empty", "cartridge", "casing", "laser"};

void GunSim::loadModels() {
    static const char* dirs[3] = {"low", "mid", "high"};
    int lod = clampf((float)rs_.modelLod, 0.0f, 2.0f);
    for (const char* n : kPartNames) {
        auto it = parts_.find(n);
        if (it != parts_.end()) it->second.release();
        MeshAsset m;
        m.name = n;
        m.load(*assets_, std::string("models/") + dirs[lod] + "/" + n + ".gmsh");
        parts_[n] = m;
    }
}

void GunSim::loadTextures() {
    // grip textures are loaded on demand (only the fitted grips are kept in memory)
    for (auto& t : tex_) t.second.release();
    tex_["wood_a"] = loadTex("wood_albedo.jpg", true, true);
    tex_["wood_n"] = loadTex("wood_nrm.jpg", false, true);
    tex_["decals"] = loadTex("decals.png", false, false);
    tex_["flash"] = loadTex("flash.png", false, false);
    tex_["smoke"] = loadTex("smoke.png", false, false);
    renderer_.flashTex = tex_["flash"];
    renderer_.smokeTex = tex_["smoke"];
}

Texture GunSim::loadTex(const std::string& name, bool srgb, bool repeat) {
    std::string base = std::string("textures/") + name;
    // the low quality preset uses half-resolution copies where they exist
    Texture t;
    bool hasLo = name.rfind("wood", 0) == 0 || name.rfind("grip0", 0) == 0;
    if (rs_.modelLod == 0 && hasLo) t = loadTexture(*assets_, base.substr(0, base.size() - 4) + "_lo" + base.substr(base.size() - 4), srgb, repeat, true, rs_.aniso);
    if (t.id == 0) t = loadTexture(*assets_, base, srgb, repeat, true, rs_.aniso);
    return t;
}

struct Finish {
    vec3 color;
    float metallic, roughness, wear, grain;
    vec3 wearColor;
};
static const Finish kFinishes[6] = {
    {vec3(0.118f, 0.124f, 0.118f), 0.80f, 0.60f, 0.60f, 0.010f, vec3(0.50f, 0.50f, 0.49f)},   // parkerized
    {vec3(0.062f, 0.072f, 0.100f), 1.00f, 0.27f, 0.50f, 0.003f, vec3(0.46f, 0.46f, 0.47f)},   // blued
    {vec3(0.86f, 0.86f, 0.88f), 1.00f, 0.07f, 0.00f, 0.000f, vec3(0.8f, 0.8f, 0.8f)},        // chrome
    {vec3(0.94f, 0.66f, 0.24f), 1.00f, 0.18f, 0.00f, 0.002f, vec3(0.9f, 0.8f, 0.6f)},        // gold
    {vec3(0.60f, 0.60f, 0.58f), 1.00f, 0.34f, 0.00f, 0.006f, vec3(0.8f, 0.8f, 0.8f)},        // stainless
    {vec3(0.42f, 0.335f, 0.225f), 0.05f, 0.62f, 0.40f, 0.010f, vec3(0.55f, 0.55f, 0.55f)},    // desert ceramic
};
struct GripDef {
    vec3 avg;
    float rough;
    const char* a;
    const char* n;
};
static const GripDef kGrips[4] = {
    {vec3(0.24f, 0.12f, 0.055f), 0.62f, "grip_a0", "grip_n0"},
    {vec3(0.20f, 0.10f, 0.055f), 0.55f, "grip_a1", "grip_n1"},
    {vec3(0.030f, 0.030f, 0.032f), 0.70f, "grip_a2", "grip_n2"},
    {vec3(0.80f, 0.74f, 0.60f), 0.35f, "grip_a3", "grip_n3"},
};

void GunSim::updateMaterials(const GunConfig& cfg) {
    int fi = cfg.finish;
    if (cfg.model == 2) fi = 3;
    fi = (int)clampf((float)fi, 0.0f, 5.0f);
    const Finish& F = kFinishes[fi];
    mSteel_ = Material();
    mSteel_.baseColor = F.color;
    mSteel_.metallic = F.metallic;
    mSteel_.roughness = F.roughness;
    mSteel_.wear = F.wear;
    mSteel_.wearColor = F.wearColor;
    mSteel_.grain = F.grain;
    mSteel_.detail = 1;
    mSteel_.decal = tex_["decals"].id != 0;
    mSteel_.decalTex = &tex_["decals"];
    for (int i = 0; i < 4; ++i) mSteel_.decalSide[i] = 0.0f;
    if (mSteel_.decal) {
        static const char* order[4] = {"slide_right", "slide_left", "frame_left", "proof"};
        for (int i = 0; i < 4; ++i) {
            int variant = (i == 3 || cfg.model != 1) ? 0 : 1;
            for (const auto& dd : decals_) {
                if (dd.name == order[i] && dd.variant == variant) {
                    mSteel_.decalRect[i] = dd.rect;
                    mSteel_.decalTile[i] = dd.tile;
                    mSteel_.decalSide[i] = dd.side;
                    break;
                }
            }
        }
    }

    mBarrel_ = Material();
    mBarrel_.baseColor = vec3(0.66f, 0.66f, 0.64f);
    mBarrel_.metallic = 1.0f;
    mBarrel_.roughness = 0.26f;
    mBarrel_.grain = 0.004f;
    mBarrel_.detail = 1;
    mBore_ = Material();
    mBore_.baseColor = vec3(0.015f, 0.015f, 0.016f);
    mBore_.roughness = 0.85f;
    mSpring_ = Material();
    mSpring_.baseColor = vec3(0.20f, 0.20f, 0.21f);
    mSpring_.metallic = 1.0f;
    mSpring_.roughness = 0.40f;

    int gi = (int)clampf((float)cfg.grip, 0.0f, 3.0f);
    const GripDef& G = kGrips[gi];
    if (tex_[G.a].id == 0 || tex_[G.n].id == 0) {
        char nm[32];
        snprintf(nm, sizeof(nm), "grip%d_albedo.jpg", gi);
        tex_[G.a] = loadTex(nm, true, false);
        snprintf(nm, sizeof(nm), "grip%d_nrm.png", gi);
        tex_[G.n] = loadTex(nm, false, false);
    }
    mGrip_ = Material();
    mGrip_.baseColor = G.avg;
    mGrip_.roughness = G.rough;
    mGrip_.detail = 3;
    mGrip_.albedo = tex_[G.a].id ? &tex_[G.a] : nullptr;
    mGrip_.normal = tex_[G.n].id ? &tex_[G.n] : nullptr;
    if (!mGrip_.albedo || !mGrip_.normal) { mGrip_.albedo = mGrip_.normal = nullptr; mGrip_.detail = 0; }
    // grip panel bounding rectangle in gun (x, z)
    mGrip_.texOrigin = vec3(-6.0f, 0.0f, -18.0f);
    mGrip_.texU = vec3(1.0f, 0.0f, 0.0f);
    mGrip_.texV = vec3(0.0f, 0.0f, -1.0f);
    mGrip_.texXform = vec4(1.0f / 70.0f, 1.0f / 88.0f, 0.0f, 0.0f);
    mGrip_.normalScale = 1.0f;

    mScrew_ = Material();
    mScrew_.baseColor = vec3(0.42f, 0.42f, 0.42f);
    mScrew_.metallic = 1.0f;
    mScrew_.roughness = 0.30f;
    mScrew_.detail = 1;
    mBrass_ = Material();
    mBrass_.baseColor = vec3(0.93f, 0.72f, 0.33f);
    mBrass_.metallic = 1.0f;
    mBrass_.roughness = 0.24f;
    mCopper_ = Material();
    mCopper_.baseColor = vec3(0.88f, 0.48f, 0.30f);
    mCopper_.metallic = 1.0f;
    mCopper_.roughness = 0.30f;
    mPrimer_ = Material();
    mPrimer_.baseColor = vec3(0.74f, 0.60f, 0.44f);
    mPrimer_.metallic = 1.0f;
    mPrimer_.roughness = 0.32f;
    mMag_ = Material();
    mMag_.baseColor = F.color * 0.9f;
    mMag_.metallic = F.metallic > 0.5f ? 1.0f : 0.2f;
    mMag_.roughness = clampf(F.roughness + 0.06f, 0.1f, 1.0f);
    mMag_.detail = 1;
    mMag_.grain = F.grain;
    mLaserBody_ = Material();
    mLaserBody_.baseColor = vec3(0.028f, 0.028f, 0.032f);
    mLaserBody_.metallic = 0.7f;
    mLaserBody_.roughness = 0.40f;
    mLaserBody_.detail = 1;
    mLaserBody_.wear = 0.25f;
    mLaserBody_.wearColor = vec3(0.5f, 0.5f, 0.5f);
    mLaserLens_ = Material();
    mLaserLens_.baseColor = vec3(0.02f, 0.05f, 0.03f);
    mLaserLens_.roughness = 0.08f;
    mLaserLens_.emissive = (cfg.accessory == 1 && cfg.laserOn) ? vec3(0.25f, 2.6f, 0.5f) : vec3(0.0f, 0.0f, 0.0f);
    mRubber_ = Material();
    mRubber_.baseColor = vec3(0.02f, 0.02f, 0.02f);
    mRubber_.roughness = 0.9f;
    mTable_ = Material();
    mTable_.baseColor = vec3(0.36f, 0.22f, 0.11f);
    mTable_.roughness = 0.5f;
    mTable_.detail = 2;
    mTable_.clearcoat = 0.35f;
    mTable_.albedo = tex_["wood_a"].id ? &tex_["wood_a"] : nullptr;
    mTable_.normal = tex_["wood_n"].id ? &tex_["wood_n"] : nullptr;
    if (!mTable_.albedo || !mTable_.normal) { mTable_.albedo = mTable_.normal = nullptr; mTable_.detail = 0; }
    mTable_.texOrigin = vec3(0, 0, 0);
    mTable_.texU = vec3(1, 0, 0);
    mTable_.texV = vec3(0, 1, 0);
    mTable_.texXform = vec4(1.0f / 512.0f, 1.0f / 256.0f, 0.5f, 0.392f);
    mTable_.castShadow = false;
}

static SubMesh makeQuad(float half, float z) {
    SubMesh sm;
    const float v[24] = {-half, -half, z, 0, 0, 1, half, -half, z, 0, 0, 1, half, half, z, 0, 0, 1, -half, half, z, 0, 0, 1};
    const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    glGenVertexArrays(1, &sm.vao);
    glBindVertexArray(sm.vao);
    glGenBuffers(1, &sm.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, sm.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
    glGenBuffers(1, &sm.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sm.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glBindVertexArray(0);
    sm.count = 6;
    sm.material = "table";
    sm.bmin = vec3(-half, -half, z);
    sm.bmax = vec3(half, half, z);
    return sm;
}

bool GunSim::init(AssetReader* assets, const RenderSettings& rs, const GunSimCallbacks& cb) {
    assets_ = assets;
    rs_ = rs;
    cb_ = cb;
    if (!renderer_.init(assets, rs)) return false;
    meta_.load(*assets, "models/gun.meta");
    loadModels();
    loadTextures();
    loadDecals(*assets, "textures/decals.txt", decals_);
    tableMesh_.subs.push_back(makeQuad(270.0f, 0.0f));
    tableReady_ = true;
    updateMaterials(cfg_);
    computeCamera();
    reset();
    return true;
}

void GunSim::shutdown() {
    for (auto& p : parts_) p.second.release();
    tableMesh_.release();
    renderer_.shutdown();
}

void GunSim::setSettings(const RenderSettings& rs) {
    bool lodChanged = rs.modelLod != rs_.modelLod;
    rs_ = rs;
    if (lodChanged) {
        loadModels();
        loadTextures();
    }
    renderer_.setSettings(rs_);
    updateMaterials(cfg_);
}

void GunSim::setGun(const GunConfig& cfg) {
    cfg_ = cfg;
    updateMaterials(cfg_);
    trayHome();
    pushHud();
}

void GunSim::resize(int w, int h) {
    dispW_ = w;
    dispH_ = h;
    renderer_.resize(w, h);
    computeCamera();
    trayHome();
}

void GunSim::computeCamera() {
    float aspect = dispH_ > 0 ? (float)dispW_ / (float)dispH_ : 2.0f;
    float gunLen = meta_.bboxMax.x - meta_.bboxMin.x;
    float gunH = meta_.bboxMax.z - meta_.bboxMin.z;
    // the gun sits in the upper part of the screen; the strip below the grip is the reload work area
    viewH_ = std::max(gunH + 88.0f, gunLen * 2.12f / aspect);
    viewW_ = viewH_ * aspect;
    float fov = 18.0f;
    float dist = (viewH_ * 0.5f) / std::tan(fov * 3.14159265f / 360.0f);
    cam_.eye = vec3(0.0f, 0.0f, dist);
    cam_.target = vec3(0.0f, 0.0f, 0.0f);
    cam_.up = vec3(0.0f, 1.0f, 0.0f);
    cam_.fovY = fov;
    cam_.zNear = dist - 200.0f;
    cam_.zFar = dist + 200.0f;
    mat4 proj = perspective(fov, aspect, cam_.zNear, cam_.zFar);
    mat4 view = lookAt(cam_.eye, cam_.target, cam_.up);
    viewProj_ = proj * view;
    invViewProj_ = inverse(viewProj_);
}

void GunSim::trayHome() {
    float dirX = cfg_.muzzleLeft ? -1.0f : 1.0f;
    trayHome_ = vec3(dirX * viewW_ * 0.14f, -viewH_ * 0.5f + 25.0f, kMagHalfThick);
}

mat4 GunSim::gunRoot() const {
    float dirX = cfg_.muzzleLeft ? -1.0f : 1.0f;
    mat4 base;
    for (int i = 0; i < 16; ++i) base.m[i] = 0.0f;
    base.at(3, 3) = 1.0f;
    if (cfg_.muzzleLeft) { base.at(0, 0) = -1.0f; base.at(1, 2) = 1.0f; base.at(2, 1) = 1.0f; }
    else { base.at(0, 0) = 1.0f; base.at(1, 2) = 1.0f; base.at(2, 1) = -1.0f; }
    float cx = (meta_.bboxMin.x + meta_.bboxMax.x) * 0.5f;
    float cz = (meta_.bboxMin.z + meta_.bboxMax.z) * 0.5f;
    // gun in the upper part of the screen: its top edge sits 14 mm below the top edge of the view
    vec3 t(-dirX * cx, viewH_ * 0.5f - 14.0f - meta_.bboxMax.z, meta_.gripHalf);
    if (previewMode_) t = vec3(-dirX * cx, -cz, 0.0f);
    mat4 root = translate(t) * base;
    if (previewMode_) return root;
    vec3 pivot = transformPoint(root, vec3(8.0f, 0.0f, -62.0f));
    mat4 rec = translate(pivot) * rotateZ(dirX * rise_) * rotateX(roll_ * rollSign_) * translate(vec3(-pivot.x, -pivot.y, -pivot.z));
    rec = rec * translate(vec3(-dirX * kick_, 0.0f, lift_));
    return rec * root;
}

mat4 GunSim::partMatrix(const std::string& name) const {
    if (name == "slide") return translate(vec3(-slide_ * meta_.slideTravel, 0, 0));
    if (name == "spring") {
        float k = 1.0f - slide_ * meta_.slideTravel / (meta_.springX1 - meta_.springX0);
        mat4 m;
        m.at(0, 0) = k;
        m.at(0, 3) = meta_.springX0 * (1.0f - k);
        return m;
    }
    if (name == "hammer_spur" || name == "hammer_a1") {
        vec3 p = meta_.hammerPivot;
        return translate(p) * rotateY(-meta_.hammerCockDeg * hammer_) * translate(vec3(-p.x, -p.y, -p.z));
    }
    if (name == "trigger_long" || name == "trigger_short") return translate(vec3(-trig_ * meta_.triggerTravel, 0, 0));
    return mat4();
}

mat4 GunSim::inGunMagMatrix(float d) const {
    return gunRoot() * translate(meta_.magAxis * d);
}

mat4 GunSim::freeMagMatrix() const {
    mat4 base;
    for (int i = 0; i < 16; ++i) base.m[i] = 0.0f;
    base.at(3, 3) = 1.0f;
    if (cfg_.muzzleLeft) { base.at(0, 0) = -1.0f; base.at(1, 2) = 1.0f; base.at(2, 1) = 1.0f; }
    else { base.at(0, 0) = 1.0f; base.at(1, 2) = 1.0f; base.at(2, 1) = -1.0f; }
    vec3 c = meta_.magSeat - meta_.magAxis * (kMagLen * 0.5f);
    return translate(newMagPos_) * rotateZ(newMagYaw_) * translate(vec3(0, 0, newMagLift_)) * base * translate(vec3(-c.x, -c.y, -c.z));
}

void GunSim::addItem(FrameDesc& f, const std::string& part, const mat4& m) {
    auto it = parts_.find(part);
    if (it == parts_.end()) return;
    static const char* only = getenv("GS_ONLY");
    if (only && part != only) return;
    for (const auto& sm : it->second.subs) {
        const Material* mat = nullptr;
        const std::string& n = sm.material;
        if (n == "steel") mat = &mSteel_;
        else if (n == "barrel") mat = &mBarrel_;
        else if (n == "bore") mat = &mBore_;
        else if (n == "spring") mat = &mSpring_;
        else if (n == "grip") mat = &mGrip_;
        else if (n == "grip_screw") mat = &mScrew_;
        else if (n == "brass") mat = &mBrass_;
        else if (n == "copper") mat = &mCopper_;
        else if (n == "primer") mat = &mPrimer_;
        else if (n == "mag") mat = &mMag_;
        else if (n == "laser_body") mat = &mLaserBody_;
        else if (n == "laser_lens") mat = &mLaserLens_;
        else if (n == "rubber") mat = &mRubber_;
        if (!mat) continue;
        DrawItem d;
        d.mesh = &sm;
        d.mat = mat;
        d.model = m;
        d.label = part + ":" + n;
        f.items.push_back(d);
    }
}

void GunSim::buildFrame(FrameDesc& f, bool preview, const GunConfig& cfg) {
    f = FrameDesc();
    mat4 root = gunRoot();
    f.cam = cam_;
    f.time = time_;
    if (preview) {
        vec3 dir = normalize(vec3(0.26f, 0.34f, 0.90f));
        f.cam.eye = dir * 500.0f;
        f.cam.target = vec3(0.0f, -2.0f, 0.0f);
        f.cam.up = vec3(0.0f, 1.0f, 0.0f);
        f.cam.fovY = 20.0f;
        f.cam.zNear = 150.0f;
        f.cam.zFar = 900.0f;
        f.bgMode = 1;
        f.keyColor = vec3(2.5f, 2.38f, 2.2f);
        f.fillColor = vec3(0.3f, 0.34f, 0.42f);
    } else {
        f.regionHalfW = viewW_ * 0.5f + 12.0f;
        f.regionHalfH = viewH_ * 0.5f + 12.0f;
    }
    float sl = preview ? 0.0f : slide_;
    float hm = preview ? 1.0f : hammer_;
    (void)sl;
    (void)hm;
    addItem(f, "slide", root * partMatrix("slide"));
    addItem(f, "barrel", root);
    addItem(f, "spring", root * partMatrix("spring"));
    addItem(f, "frame", root);
    bool a1 = cfg.model == 1;
    addItem(f, a1 ? "trigger_short" : "trigger_long", root * partMatrix("trigger_long"));
    addItem(f, a1 ? "hammer_a1" : "hammer_spur", root * partMatrix("hammer_spur"));
    addItem(f, "grip_safety", root);
    addItem(f, a1 ? "msh_arched" : "msh_flat", root);
    addItem(f, "slide_stop", root);
    addItem(f, "thumb_safety", root);
    addItem(f, "mag_release", root);
    addItem(f, "grip", root);
    if (cfg.accessory == 1) addItem(f, "laser", root);
    if (preview) {
        addItem(f, "mag_loaded", root);
    } else {
        if (magIn_) addItem(f, (rounds_ > 0) ? "mag_loaded" : "mag_empty", inGunMagMatrix(0.0f));
        if (oldMagVisible_ && oldMagD_ > 0.01f) addItem(f, "mag_empty", inGunMagMatrix(oldMagD_));
        if (newMagVisible_) addItem(f, newMagLoaded_ ? "mag_loaded" : "mag_empty", freeMagMatrix());
    }
    for (const auto& c : casings_) {
        addItem(f, c.live ? "cartridge" : "casing", translate(c.pos) * c.rot.toMat() * translate(vec3(-11.4f, 0, 0)));
    }
    if (!preview && tableReady_ && !getenv("GS_NOTABLE") && (!getenv("GS_ONLY") || strcmp(getenv("GS_ONLY"), "table") == 0)) {
        DrawItem d;
        d.mesh = &tableMesh_.subs[0];
        d.mat = &mTable_;
        d.model = mat4();
        d.label = "table";
        f.items.push_back(d);
    }
    if (getenv("GS_TABLE_FIRST") && !f.items.empty() && f.items.back().label == "table") {
        DrawItem t = f.items.back();
        f.items.pop_back();
        f.items.insert(f.items.begin(), t);
    }
    float dirX = cfg.muzzleLeft ? -1.0f : 1.0f;
    // laser beam
    if (cfg.accessory == 1 && cfg.laserOn) {
        vec3 a = transformPoint(root, meta_.laserPos);
        float len = preview ? 150.0f : 420.0f;
        Sprite s;
        s.kind = Sprite::Beam;
        s.center = a + vec3(dirX * len * 0.5f, 0, 0);
        s.axisU = vec3(dirX * len * 0.5f, 0, 0);
        s.axisV = vec3(0, preview ? 2.0f : 2.6f, 0);
        float k = 0.75f + beamBoost_ * 0.9f;
        s.color = vec4(0.12f * k, 1.0f * k, 0.28f * k, 1.0f);
        f.sprites.push_back(s);
        Sprite g;
        g.kind = Sprite::Flash;
        g.center = a + vec3(dirX * 0.6f, 0, 0.5f);
        g.axisU = vec3(0, 7.0f, 0);
        g.axisV = vec3(0, 0, 7.0f);
        g.color = vec4(0.15f * k, 1.0f * k, 0.3f * k, 1.0f);
        g.tex = &renderer_.white;
        f.sprites.push_back(g);
    }
    if (preview) return;
    // muzzle flash
    if (flashT_ < 0.07f) {
        float u = flashT_ / 0.07f;
        float k = (1.0f - u) * (1.0f - u);
        vec3 m = transformPoint(root, meta_.muzzle + vec3(2.0f, 0, 0));
        float L = (95.0f + flashSeed_ * 45.0f) * (0.7f + 0.3f * k);
        float W = (50.0f + flashSeed_ * 16.0f) * (0.6f + 0.4f * k);
        Sprite s;
        s.kind = Sprite::Flash;
        s.center = m + vec3(dirX * L * 0.42f, 0, 1.0f);
        s.axisU = vec3(dirX * L * 0.5f, 0, 0);
        s.axisV = vec3(0, W * 0.5f, 0);
        s.color = vec4(9.0f * k, 6.0f * k, 2.8f * k, 1.0f);
        s.tex = renderer_.flashTex.id ? &renderer_.flashTex : nullptr;
        f.sprites.push_back(s);
        Sprite g;
        g.kind = Sprite::Flash;
        g.center = m + vec3(dirX * 6.0f, 0, 2.0f);
        g.axisU = vec3(0, 34.0f, 0);
        g.axisV = vec3(0, 0, 34.0f);
        g.color = vec4(7.0f * k, 4.6f * k, 2.0f * k, 1.0f);
        g.tex = &renderer_.white;
        f.sprites.push_back(g);
        f.flashPos = vec4(m.x + dirX * 30.0f, m.y, m.z + 25.0f, 70.0f);
        f.flashColor = vec3(34.0f * k, 22.0f * k, 9.0f * k);
    }
    for (const auto& p : smoke_) {
        float u = p.age / p.life;
        float sz = mixf(p.size0, p.size1, easeOut(u));
        float a = p.alpha * (1.0f - u) * (1.0f - u) * smoothstep(0.0f, 0.08f, u);
        Sprite s;
        s.kind = Sprite::Smoke;
        float c = std::cos(p.rot), sn = std::sin(p.rot);
        s.center = p.pos;
        s.axisU = vec3(c * sz, sn * sz, 0);
        s.axisV = vec3(-sn * sz, c * sz, 0);
        s.color = vec4(0.75f, 0.75f, 0.76f, a);
        s.soft = 12.0f;
        s.tex = renderer_.smokeTex.id ? &renderer_.smokeTex : &renderer_.white;
        f.sprites.push_back(s);
    }
    float pulse = flashT_ < 0.045f ? 1.0f : std::max(0.0f, 1.0f - (flashT_ - 0.045f) / 0.24f);
    f.white = rs_.whiteFlash * pulse;
}

void GunSim::render(GLuint fbo) {
    FrameDesc f;
    buildFrame(f, false, cfg_);
    renderer_.render(f, fbo);
}

// ---------------------------------------------------------------------------
void GunSim::emitSound(int id, float k) {
    if (cb_.onSound) cb_.onSound(id, k);
}

Hud GunSim::hud() const {
    Hud h;
    h.rounds = magIn_ ? rounds_ : 0;
    h.chambered = chambered_;
    h.slideLocked = slideLocked_;
    h.magIn = magIn_;
    h.needRack = needRack_;
    h.laser = cfg_.accessory == 1 && cfg_.laserOn;
    bool reloading = !magIn_ || st_ == St::MagDrop || st_ == St::AutoReload || st_ == St::Tray || st_ == St::MagDrag ||
                     st_ == St::MagInsert || st_ == St::MagReturn || st_ == St::MagPress || st_ == St::MagDragOld;
    if (reloading) h.hint = HintReload;
    else if (slideLocked_ || needRack_) h.hint = (rounds_ == 0) ? HintEmpty : HintRack;
    else h.hint = HintReady;
    return h;
}

void GunSim::pushHud() {
    Hud h = hud();
    if (h.rounds != lastHud_.rounds || h.chambered != lastHud_.chambered || h.slideLocked != lastHud_.slideLocked ||
        h.magIn != lastHud_.magIn || h.needRack != lastHud_.needRack || h.laser != lastHud_.laser || h.hint != lastHud_.hint) {
        lastHud_ = h;
        if (cb_.onHud) cb_.onHud(h);
    }
}

void GunSim::reset() {
    rounds_ = 7;
    chambered_ = true;
    magIn_ = true;
    slideLocked_ = false;
    needRack_ = false;
    breechOpen_ = false;
    slide_ = 0;
    hammer_ = 1;
    trig_ = 0;
    oldMagD_ = 0;
    oldMagVisible_ = true;
    newMagVisible_ = false;
    magDropping_ = false;
    slideAnim_ = SlideAnim();
    st_ = St::Ready;
    stT_ = 0;
    casings_.clear();
    smoke_.clear();
    flashT_ = 1.0f;
    kick_ = kickV_ = rise_ = riseV_ = roll_ = rollV_ = lift_ = liftV_ = 0;
    touchMode_ = 0;
    pushHud();
}

void GunSim::lockSlide() {
    chambered_ = false;
    needRack_ = true;
    hammer_ = 1.0f;
    if (slide_ < kSlideLock - 0.02f && !slideAnim_.active) {
        slideAnim_.active = true;
        slideAnim_.from = slide_;
        slideAnim_.to = kSlideLock;
        slideAnim_.t = 0;
        slideAnim_.dur = 0.2f;
        slideAnim_.ease = 1;
        slideAnim_.chamber = false;
        slideAnim_.lockAtEnd = true;
    }
    slideLocked_ = true;
}

void GunSim::ejectCasing(bool live) {
    Casing c;
    c.live = live;
    mat4 root = gunRoot();
    c.pos = transformPoint(root, vec3(52.0f, -13.5f, 20.0f));
    float dirX = cfg_.muzzleLeft ? -1.0f : 1.0f;
    c.vel = vec3(-dirX * (210.0f + rnd() * 110.0f), 30.0f + rnd() * 80.0f, 1050.0f + rnd() * 380.0f);
    c.rot = quat::axisAngle(vec3(rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f), rnd() * 360.0f);
    c.spinAxis = normalize(vec3(rnd() - 0.5f, rnd() - 0.5f, rnd() * 0.6f + 0.2f));
    c.spinSpeed = 900.0f + rnd() * 1500.0f;
    casings_.push_back(c);
    if (casings_.size() > 48) casings_.erase(casings_.begin());
}

void GunSim::spawnSmoke(vec3 p, vec3 dir, int n) {
    for (int i = 0; i < n; ++i) {
        Smoke s;
        s.pos = p + vec3(dir.x * (2.0f + rnd() * 10.0f), (rnd() - 0.5f) * 4.0f, 1.0f + rnd() * 3.0f);
        float sp = 120.0f + rnd() * 320.0f;
        s.vel = vec3(dir.x * sp, (rnd() - 0.5f) * 60.0f + 20.0f, 60.0f + rnd() * 90.0f);
        s.age = 0;
        s.life = 0.8f + rnd() * 0.8f;
        s.size0 = 5.0f + rnd() * 4.0f;
        s.size1 = 26.0f + rnd() * 34.0f;
        s.alpha = 0.10f + rnd() * 0.10f;
        s.rot = rnd() * 6.28f;
        smoke_.push_back(s);
    }
}

void GunSim::startFire() {
    chambered_ = false;
    if (magIn_ && rounds_ > 0) rounds_--;
    st_ = St::Fire;
    stT_ = 0;
    fireEjected_ = fireFlashDone_ = fireFwdDone_ = fireLockDone_ = false;
    flashT_ = 0;
    flashSeed_ = rnd();
    slideAnim_ = SlideAnim();
    rollSign_ = rnd() > 0.5f ? 1.0f : -1.0f;
    kickV_ += 250.0f;
    riseV_ += 260.0f;
    rollV_ += 90.0f;
    liftV_ += 110.0f;
    emitSound(SndFire, 1.0f);
    if (cb_.onFire) cb_.onFire();
    pushHud();
}

void GunSim::fire() {
    if (st_ != St::Ready) return;
    if (!magIn_) return;
    if (slideAnim_.active) return;
    if (slide_ > 0.02f || slideLocked_ || needRack_ || !chambered_ || hammer_ < 0.9f) {
        // dry / blocked trigger
        trigAnim_ = 1.0f;
        emitSound(SndDry, 1.0f);
        hammer_ = 0.0f;
        needRack_ = true;
        pushHud();
        return;
    }
    startFire();
}

void GunSim::beginReload(bool automatic) {
    auto_ = automatic;
    magIn_ = false;
    rounds_ = 0;
    lockSlide();
    emitSound(SndMagOut, 1.0f);
    if (automatic) {
        st_ = St::AutoReload;
        stT_ = 0;
        oldMagV_ = 60.0f;
        magDropping_ = true;
    }
    pushHud();
}

// ---------------------------------------------------------------------------
static std::vector<vec2> hull2d(std::vector<vec2> p) {
    std::sort(p.begin(), p.end(), [](const vec2& a, const vec2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    std::vector<vec2> h;
    auto cross2 = [](const vec2& o, const vec2& a, const vec2& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    for (size_t i = 0; i < p.size(); ++i) {
        while (h.size() >= 2 && cross2(h[h.size() - 2], h.back(), p[i]) <= 0) h.pop_back();
        h.push_back(p[i]);
    }
    size_t lower = h.size() + 1;
    for (size_t i = p.size() - 1; i-- > 0;) {
        while (h.size() >= lower && cross2(h[h.size() - 2], h.back(), p[i]) <= 0) h.pop_back();
        h.push_back(p[i]);
    }
    h.pop_back();
    return h;
}

static bool pointInHull(const std::vector<vec2>& h, vec2 p) {
    bool pos = false, neg = false;
    for (size_t i = 0; i < h.size(); ++i) {
        const vec2& a = h[i];
        const vec2& b = h[(i + 1) % h.size()];
        float c = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        if (c > 0) pos = true;
        else if (c < 0) neg = true;
        if (pos && neg) return false;
    }
    return true;
}

vec2 GunSim::worldToScreen(vec3 p) const {
    vec4 c = viewProj_ * vec4(p, 1.0f);
    return vec2((c.x / c.w * 0.5f + 0.5f) * dispW_, (1.0f - (c.y / c.w * 0.5f + 0.5f)) * dispH_);
}

vec3 GunSim::screenToPlane(float x, float y, float z) const {
    float nx = x / dispW_ * 2.0f - 1.0f, ny = 1.0f - y / dispH_ * 2.0f;
    vec4 a = invViewProj_ * vec4(nx, ny, -1.0f, 1.0f);
    vec4 b = invViewProj_ * vec4(nx, ny, 1.0f, 1.0f);
    vec3 p0(a.x / a.w, a.y / a.w, a.z / a.w), p1(b.x / b.w, b.y / b.w, b.z / b.w);
    vec3 d = p1 - p0;
    float t = (z - p0.z) / d.z;
    return p0 + d * t;
}

static bool obbHit(const mat4& m, const mat4& vp, vec3 c, vec3 ax, vec3 ay, vec3 az, float hx, float hy, float hz,
                   float sx, float sy, int w, int h) {
    std::vector<vec2> pts;
    for (int i = 0; i < 8; ++i) {
        vec3 p = c + ax * ((i & 1) ? hx : -hx) + ay * ((i & 2) ? hy : -hy) + az * ((i & 4) ? hz : -hz);
        vec4 q = vp * (m * vec4(p, 1.0f));
        pts.push_back(vec2((q.x / q.w * 0.5f + 0.5f) * w, (1.0f - (q.y / q.w * 0.5f + 0.5f)) * h));
    }
    return pointInHull(hull2d(pts), vec2(sx, sy));
}

bool GunSim::pick(float x, float y, vec3& worldOnPlane, int& hit) {
    worldOnPlane = screenToPlane(x, y, kMagHalfThick);
    hit = 0;
    mat4 root = gunRoot();
    vec3 ax(1, 0, 0), ay(0, 1, 0), az(0, 0, 1);
    if (newMagVisible_) {
        vec3 c = meta_.magSeat - meta_.magAxis * (kMagLen * 0.5f);
        if (obbHit(freeMagMatrix(), viewProj_, c, ax, ay, az, 21.0f, 9.0f, kMagLen * 0.5f + 6.0f, x, y, dispW_, dispH_)) {
            hit = 4;
            return true;
        }
    }
    if (st_ != St::Ready) return false;
    if (obbHit(root, viewProj_, vec3(74.0f, 0.0f, -23.5f), ax, ay, az, 7.5f, 6.0f, 12.0f, x, y, dispW_, dispH_)) {
        hit = 3;
        return true;
    }
    if (magIn_) {
        vec3 c = meta_.magSeat - meta_.magAxis * (kMagLen * 0.5f - 4.0f);
        vec3 along = meta_.magAxis;
        vec3 perp = normalize(vec3(-along.z, 0.0f, along.x));
        if (obbHit(root, viewProj_, c, perp, ay, along, 20.0f, 10.0f, kMagLen * 0.5f + 8.0f, x, y, dispW_, dispH_)) {
            hit = 1;
            return true;
        }
    }
    if (obbHit(root, viewProj_, vec3(93.0f, 0.0f, 15.0f), ax, ay, az, 94.0f, 12.0f, 16.0f, x, y, dispW_, dispH_)) {
        hit = 2;
        return true;
    }
    return false;
}

// Distance (on the table plane) between the feed end of the loose magazine and the magazine well
// axis inside the lower part of the grip.  Drives the alignment while dragging and the snap-in test.
float GunSim::magWellDistance() const {
    mat4 root = gunRoot();
    vec3 top = transformPoint(freeMagMatrix(), meta_.magSeat - meta_.magAxis * (kMagLen - 4.0f));
    vec3 well = transformPoint(root, meta_.magSeat);
    vec3 axis = normalize(transformDir(root, meta_.magAxis));
    float s = clampf(dot(top - well, axis), -50.0f, 50.0f);
    vec3 d = top - (well + axis * s);
    return length(vec3(d.x, d.y, 0.0f));
}

void GunSim::touch(int action, float x, float y) {
    if (dispW_ <= 0) return;
    float mmPerPx = viewW_ / dispW_;
    float dirX = cfg_.muzzleLeft ? -1.0f : 1.0f;
    if (action == 0) {
        vec3 wp;
        int hit = 0;
        if (!pick(x, y, wp, hit)) { touchMode_ = 0; return; }
        downX_ = x;
        downY_ = y;
        moved_ = false;
        if (hit == 4) {
            touchMode_ = 4;
            grabOffset_ = newMagPos_ - wp;
            grabOffset_.z = 0;
            st_ = St::MagDrag;
        } else if (hit == 1) {
            touchMode_ = 1;
            st_ = St::MagPress;
        } else if (hit == 2) {
            touchMode_ = 3;
            st_ = St::SlideDrag;
            slideAnim_.active = false;
            slideSoundBack_ = false;
        } else if (hit == 3) {
            touchMode_ = 0;
            fire();
        }
    } else if (action == 1) {
        float dx = x - downX_, dy = y - downY_;
        if (!moved_ && std::sqrt(dx * dx + dy * dy) > 9.0f) moved_ = true;
        if (touchMode_ == 1 && moved_) {
            // dragging the seated magazine outwards
            vec3 a = screenToPlane(downX_, downY_, meta_.gripHalf), b = screenToPlane(x, y, meta_.gripHalf);
            vec3 axisW = normalize(transformDir(gunRoot(), meta_.magAxis));
            float along = dot(b - a, axisW);
            if (along > 5.0f) {
                touchMode_ = 2;
                st_ = St::MagDragOld;
                beginReload(false);
                oldMagV_ = 0;
                oldMagD_ = along;
            }
        } else if (touchMode_ == 2) {
            vec3 a = screenToPlane(downX_, downY_, meta_.gripHalf), b = screenToPlane(x, y, meta_.gripHalf);
            vec3 axisW = normalize(transformDir(gunRoot(), meta_.magAxis));
            float along = dot(b - a, axisW);
            oldMagD_ = clampf(along, 0.0f, meta_.magOutDist * 1.25f);
        } else if (touchMode_ == 3) {
            slide_ = clampf(slide_ + (-dx * mmPerPx * dirX) / meta_.slideTravel, 0.0f, 1.0f);
            if (slide_ > 0.12f) hammer_ = 1.0f;
            if (slide_ > 0.5f && !slideSoundBack_) { slideSoundBack_ = true; emitSound(SndSlideBack, 1.0f); }
            if (slide_ > 0.93f && !breechOpen_) {
                breechOpen_ = true;
                if (chambered_) { ejectCasing(true); chambered_ = false; }
            }
        } else if (touchMode_ == 4) {
            vec3 wp = screenToPlane(x, y, kMagHalfThick);
            newMagPos_ = wp + grabOffset_;
            newMagPos_.x = clampf(newMagPos_.x, -viewW_ * 0.5f + 30.0f, viewW_ * 0.5f - 30.0f);
            newMagPos_.y = clampf(newMagPos_.y, -viewH_ * 0.5f + 18.0f, viewH_ * 0.5f - 18.0f);
            newMagPos_.z = kMagHalfThick;
            newMagLift_ = 5.0f;
        }
    } else {
        if (touchMode_ == 1) {
            // tap on the magazine: automatic reload
            beginReload(true);
        } else if (touchMode_ == 2) {
            if (oldMagD_ > 42.0f) {
                oldMagV_ = 120.0f;
                magDropping_ = true;
                st_ = St::MagDrop;
                stT_ = 0;
                auto_ = false;
            } else {
                oldMagD_ = 0;
                magIn_ = true;
                st_ = St::Ready;
            }
            pushHud();
        } else if (touchMode_ == 3) {
            if (!moved_) {
                // tap on the slide: pull it back and release it
                slideAnim_.active = true;
                slideAnim_.from = slide_;
                slideAnim_.to = 1.0f;
                slideAnim_.t = 0;
                slideAnim_.dur = 0.14f;
                slideAnim_.ease = 1;
                slideAnim_.chamber = false;
                slideAnim_.lockAtEnd = false;
                st_ = St::RackBack;
                emitSound(SndSlideBack, 1.0f);
                touchMode_ = 0;
                return;
            }
            slideAnim_.active = true;
            slideAnim_.from = slide_;
            slideAnim_.t = 0;
            slideAnim_.ease = 2;
            slideAnim_.lockAtEnd = false;
            if (slide_ > 0.5f && breechOpen_) {
                bool can = magIn_ && rounds_ > 0;
                slideAnim_.to = can ? 0.0f : kSlideLock;
                slideAnim_.dur = can ? 0.07f : 0.09f;
                slideAnim_.chamber = can;
                slideAnim_.lockAtEnd = !can;
            } else {
                slideAnim_.to = 0.0f;
                slideAnim_.dur = 0.05f + 0.05f * slide_;
                slideAnim_.chamber = false;
            }
            st_ = St::RackFwd;
        } else if (touchMode_ == 4) {
            if (!moved_) {
                // tap on the new magazine: fly it into the well
                st_ = St::MagInsert;
                stT_ = 0;
                auto_ = true;
                newMagFrom_ = newMagPos_;
                newMagYawFrom_ = newMagYaw_;
            } else {
                float d = magWellDistance();
                if (d < 36.0f) {
                    st_ = St::MagInsert;
                    stT_ = 0;
                    auto_ = false;
                    newMagFrom_ = newMagPos_;
                    newMagYawFrom_ = newMagYaw_;
                } else {
                    st_ = St::MagReturn;
                    stT_ = 0;
                    newMagFrom_ = newMagPos_;
                    newMagYawFrom_ = newMagYaw_;
                }
            }
        }
        touchMode_ = 0;
    }
}

// ---------------------------------------------------------------------------
void GunSim::updateCasings(float dt) {
    for (auto& c : casings_) {
        if (c.resting) continue;
        c.vel.z -= 9810.0f * dt;
        c.pos += c.vel * dt;
        float ang = c.spinSpeed * dt;
        c.rot = (quat::axisAngle(c.spinAxis, ang) * c.rot).normalized();
        float r = 6.05f;
        if (c.pos.z < r) {
            c.pos.z = r;
            float vz = -c.vel.z;
            if (vz > 90.0f) {
                float k = clampf(vz / 1500.0f, 0.15f, 1.0f);
                emitSound(SndCasing, k);
                c.bounces++;
                c.vel.z = vz * (0.30f + rnd() * 0.12f);
                c.vel.x = c.vel.x * 0.55f + (rnd() - 0.5f) * 120.0f;
                c.vel.y = c.vel.y * 0.55f + (rnd() - 0.5f) * 120.0f;
                c.spinSpeed = c.spinSpeed * 0.6f + rnd() * 400.0f;
                c.spinAxis = normalize(vec3(rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f));
            } else {
                c.vel.z = 0;
                c.vel.x *= std::max(0.0f, 1.0f - 6.0f * dt);
                c.vel.y *= std::max(0.0f, 1.0f - 6.0f * dt);
                c.spinSpeed *= std::max(0.0f, 1.0f - 8.0f * dt);
                if (length(vec3(c.vel.x, c.vel.y, 0)) < 8.0f && c.spinSpeed < 40.0f) {
                    c.resting = true;
                    c.vel = vec3(0, 0, 0);
                    // settle flat on the table
                    vec3 ax = transformDir(c.rot.toMat(), vec3(1, 0, 0));
                    ax.z = 0;
                    ax = normalize(ax);
                    float yaw = std::atan2(ax.y, ax.x) * 180.0f / 3.14159265f;
                    c.rot = quat::axisAngle(vec3(0, 0, 1), yaw);
                    emitSound(SndCasingRoll, 0.5f);
                }
            }
        }
    }
}

void GunSim::updateSmoke(float dt) {
    for (auto& p : smoke_) {
        p.age += dt;
        p.vel = p.vel * std::max(0.0f, 1.0f - 2.6f * dt);
        p.vel.z = std::max(p.vel.z, 22.0f);
        p.pos += p.vel * dt;
    }
    smoke_.erase(std::remove_if(smoke_.begin(), smoke_.end(), [](const Smoke& s) { return s.age >= s.life; }), smoke_.end());
}

bool GunSim::update(float dt) {
    dt = std::min(dt, 0.05f);
    time_ += dt;
    stT_ += dt;
    bool busy = false;
    float dirX = cfg_.muzzleLeft ? -1.0f : 1.0f;
    auto settle = [&](float& x, float& v, float k, float c) {
        int n = 4;
        float h = dt / n;
        for (int i = 0; i < n; ++i) {
            v += (-k * x - c * v) * h;
            x += v * h;
        }
    };
    settle(kick_, kickV_, 900.0f, 26.0f);
    settle(rise_, riseV_, 760.0f, 22.0f);
    settle(roll_, rollV_, 820.0f, 24.0f);
    settle(lift_, liftV_, 1100.0f, 34.0f);
    bool recoil = std::fabs(kickV_) + std::fabs(riseV_) + std::fabs(rollV_) + std::fabs(liftV_) > 0.6f;

    // slide animation
    if (slideAnim_.active) {
        slideAnim_.t += dt;
        float u = clampf(slideAnim_.t / slideAnim_.dur, 0.0f, 1.0f);
        float e = slideAnim_.ease == 1 ? easeOut(u) : (slideAnim_.ease == 2 ? easeIn(u) : u);
        slide_ = mixf(slideAnim_.from, slideAnim_.to, e);
        if (slide_ > 0.12f) hammer_ = 1.0f;
        busy = true;
        if (u >= 1.0f) {
            slideAnim_.active = false;
            slide_ = slideAnim_.to;
            if (slideAnim_.to < 0.01f) {
                if (slideAnim_.chamber && magIn_ && rounds_ > 0 && !chambered_) {
                    rounds_--;
                    chambered_ = true;
                }
                slideLocked_ = false;
                needRack_ = false;
                breechOpen_ = false;
                emitSound(SndSlideFwd, 1.0f);
                kickV_ -= 45.0f;
                pushHud();
            } else if (slideAnim_.lockAtEnd) {
                slideLocked_ = true;
                needRack_ = true;
                pushHud();
            }
        }
    }

    // old magazine falling
    if (magDropping_) {
        oldMagV_ += 9810.0f * dt;
        oldMagD_ += oldMagV_ * dt;
        if (oldMagD_ > meta_.magOutDist + 190.0f) {
            oldMagVisible_ = false;
            magDropping_ = false;
            oldMagD_ = 0;
        }
        busy = true;
    }

    switch (st_) {
        case St::Fire: {
            float t = stT_;
            trig_ = t < 0.07f ? 1.0f : std::max(0.0f, 1.0f - (t - 0.07f) / 0.12f);
            if (t < 0.006f) hammer_ = 1.0f - t / 0.006f;
            else if (t < 0.03f) hammer_ = (t - 0.006f) / 0.024f;
            else hammer_ = 1.0f;
            if (t < 0.042f) slide_ = easeOut(clampf((t - 0.004f) / 0.038f, 0.0f, 1.0f));
            else {
                bool lock = (rounds_ <= 0) || !magIn_;
                if (lock) slide_ = mixf(1.0f, kSlideLock, easeInOut(clampf((t - 0.042f) / 0.05f, 0.0f, 1.0f)));
                else slide_ = 1.0f - easeIn(clampf((t - 0.05f) / 0.055f, 0.0f, 1.0f));
            }
            if (!fireEjected_ && t >= 0.013f) {
                fireEjected_ = true;
                ejectCasing(false);
                spawnSmoke(transformPoint(gunRoot(), meta_.muzzle), vec3(dirX, 0, 0), 7);
                spawnSmoke(transformPoint(gunRoot(), vec3(50.0f, -12.0f, 20.0f)), vec3(-dirX, 0.3f, 0), 2);
                beamBoost_ = 1.0f;
            }
            if (!fireFwdDone_ && t >= 0.105f) {
                fireFwdDone_ = true;
                bool lock = (rounds_ <= 0) || !magIn_;
                if (lock) {
                    slideLocked_ = true;
                    needRack_ = true;
                } else {
                    chambered_ = true;
                    emitSound(SndSlideFwd, 0.8f);
                    kickV_ -= 40.0f;
                }
                pushHud();
            }
            if (t >= 0.24f) {
                st_ = St::Ready;
                trig_ = 0;
            }
            busy = true;
            break;
        }
        case St::MagPress:
            busy = true;
            break;
        case St::MagDragOld:
            busy = true;
            break;
        case St::MagDrop: {
            if (stT_ >= 0.28f && !newMagVisible_) {
                newMagVisible_ = true;
                newMagLoaded_ = true;
                newMagPos_ = trayHome_ + vec3(0, -34.0f, 0);
                newMagYaw_ = -72.0f * dirX;
                newMagLift_ = 0;
                trayPop_ = 0;
                st_ = St::Tray;
                stT_ = 0;
                emitSound(SndMagOut, 0.5f);
                pushHud();
            }
            busy = true;
            break;
        }
        case St::AutoReload: {
            if (stT_ >= 0.34f && !newMagVisible_) {
                newMagVisible_ = true;
                newMagLoaded_ = true;
                newMagPos_ = trayHome_ + vec3(0, -34.0f, 0);
                newMagYaw_ = -72.0f * dirX;
                newMagLift_ = 0;
                trayPop_ = 0;
            }
            if (stT_ >= 0.92f) {
                st_ = St::MagInsert;
                stT_ = 0;
                auto_ = true;
                newMagFrom_ = newMagPos_;
                newMagYawFrom_ = newMagYaw_;
            }
            busy = true;
            break;
        }
        case St::Tray: {
            trayPop_ = std::min(1.0f, trayPop_ + dt / 0.26f);
            float e = easeOut(trayPop_);
            float over = std::sin(trayPop_ * 3.14159265f) * 5.0f * (1.0f - trayPop_);
            newMagPos_ = trayHome_ + vec3(0, -34.0f * (1.0f - e) + over, 0);
            newMagYaw_ = -72.0f * dirX;
            newMagLift_ = 0;
            if (trayPop_ < 1.0f) busy = true;
            break;
        }
        case St::MagDrag: {
            float k = smoothstep(150.0f, 40.0f, magWellDistance());
            newMagYaw_ = -72.0f * dirX * (1.0f - k);
            newMagLift_ = 5.0f + 4.0f * k;
            busy = true;
            break;
        }
        case St::MagReturn: {
            float u = clampf(stT_ / 0.26f, 0.0f, 1.0f);
            float e = easeInOut(u);
            newMagPos_ = mix(newMagFrom_, trayHome_, e);
            newMagPos_.z = kMagHalfThick;
            newMagYaw_ = mixf(newMagYawFrom_, -72.0f * dirX, e);
            newMagLift_ = 5.0f * (1.0f - e) + std::sin(u * 3.14159265f) * 6.0f;
            if (u >= 1.0f) { st_ = St::Tray; stT_ = 1.0f; trayPop_ = 1.0f; }
            busy = true;
            break;
        }
        case St::MagInsert: {
            float t1 = auto_ ? 0.40f : 0.20f;       // approach
            float t2 = 0.13f;                        // seat
            float pre = 30.0f;
            vec3 c = meta_.magSeat - meta_.magAxis * (kMagLen * 0.5f);
            float u = clampf(stT_ / t1, 0.0f, 1.0f);
            if (stT_ < t1) {
                float e = easeInOut(u);
                vec3 target = transformPoint(gunRoot(), c + meta_.magAxis * pre);
                newMagPos_ = mix(newMagFrom_, target, e);
                newMagPos_.z += std::sin(u * 3.14159265f) * 10.0f;
                newMagYaw_ = mixf(newMagYawFrom_, 0.0f, e);
                newMagLift_ = mixf(newMagLift_, 0.0f, e);
            } else {
                float v = clampf((stT_ - t1) / t2, 0.0f, 1.0f);
                float d = pre * (1.0f - easeIn(v));
                newMagPos_ = transformPoint(gunRoot(), c + meta_.magAxis * d);
                newMagYaw_ = 0;
                newMagLift_ = 0;
                if (v >= 1.0f) {
                    newMagVisible_ = false;
                    magIn_ = true;
                    rounds_ = 7;
                    chambered_ = false;
                    needRack_ = true;
                    slideLocked_ = true;
                    oldMagVisible_ = true;
                    oldMagD_ = 0;
                    st_ = St::Ready;
                    emitSound(SndMagIn, 1.0f);
                    kickV_ += 30.0f;
                    pushHud();
                }
            }
            busy = true;
            break;
        }
        case St::RackBack: {
            if (!slideAnim_.active && slide_ >= 0.99f) {
                breechOpen_ = true;
                if (chambered_) { ejectCasing(true); chambered_ = false; }
                bool can = magIn_ && rounds_ > 0;
                slideAnim_.active = true;
                slideAnim_.from = slide_;
                slideAnim_.to = can ? 0.0f : kSlideLock;
                slideAnim_.t = 0;
                slideAnim_.dur = can ? 0.065f : 0.09f;
                slideAnim_.ease = 2;
                slideAnim_.chamber = can;
                slideAnim_.lockAtEnd = !can;
                st_ = St::RackFwd;
            }
            busy = true;
            break;
        }
        case St::RackFwd: {
            if (!slideAnim_.active) st_ = St::Ready;
            busy = true;
            break;
        }
        case St::SlideDrag:
            busy = true;
            break;
        case St::Ready:
        default:
            break;
    }

    if (trigAnim_ > 0.0f) {
        trigAnim_ = std::max(0.0f, trigAnim_ - dt / 0.18f);
        trig_ = std::sin(trigAnim_ * 3.14159265f);
        busy = true;
    }
    if (flashT_ < 1.0f) {
        flashT_ += dt;
        busy = true;
    }
    if (beamBoost_ > 0.0f) beamBoost_ = std::max(0.0f, beamBoost_ - dt / 1.2f);
    updateCasings(dt);
    updateSmoke(dt);
    for (const auto& c : casings_)
        if (!c.resting) { busy = true; break; }
    if (!smoke_.empty()) busy = true;
    if (recoil) busy = true;
    pushHud();
    return busy;
}

// ---------------------------------------------------------------------------
bool GunSim::renderPreview(const GunConfig& cfg, int w, int h, std::vector<uint8_t>& rgba) {
    GunConfig saved = cfg_;
    bool savedMode = previewMode_;
    previewMode_ = true;
    previewCfg_ = cfg;
    updateMaterials(cfg);
    FrameDesc f;
    buildFrame(f, true, cfg);
    if (getenv("GS_DEBUG")) {
        mat4 vp = perspective(f.cam.fovY, (float)w / (float)h, f.cam.zNear, f.cam.zFar) *
                  lookAt(f.cam.eye, f.cam.target, f.cam.up);
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const auto& it : f.items) {
            for (int c = 0; c < 8; ++c) {
                vec3 p((c & 1) ? it.mesh->bmax.x : it.mesh->bmin.x, (c & 2) ? it.mesh->bmax.y : it.mesh->bmin.y,
                       (c & 4) ? it.mesh->bmax.z : it.mesh->bmin.z);
                vec4 q = vp * (it.model * vec4(p, 1.0f));
                float sx = (q.x / q.w * 0.5f + 0.5f) * w, sy = (1.0f - (q.y / q.w * 0.5f + 0.5f)) * h;
                x0 = std::min(x0, sx); x1 = std::max(x1, sx); y0 = std::min(y0, sy); y1 = std::max(y1, sy);
            }
        }
        printf("  preview %dx%d gun bbox %.1f %.1f .. %.1f %.1f\n", w, h, x0, y0, x1, y1);
    }
    bool ok = renderer_.renderToPixels(f, w, h, rgba, true);
    previewMode_ = savedMode;
    updateMaterials(saved);
    return ok;
}
