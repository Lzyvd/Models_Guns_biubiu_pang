// Gun scene: assembly of the procedural M1911 parts, materials, interaction state machine
// (fire / recoil / auto + manual reload / manual racking) and effects.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "renderer.h"

struct GunConfig {
    int model = 0;        // 0 M1911, 1 M1911A1, 2 gold M1911
    int finish = 0;       // 0 parkerized, 1 blued, 2 chrome, 3 gold, 4 stainless, 5 desert
    int grip = 0;         // 0 walnut, 1 brown plastic, 2 black polymer, 3 ivory
    int accessory = 0;    // 0 none, 1 green laser
    bool laserOn = true;
    bool muzzleLeft = false;
};

enum SoundId {
    SndFire = 1,
    SndDry = 2,
    SndSlideBack = 3,
    SndSlideFwd = 4,
    SndMagOut = 5,
    SndMagIn = 6,
    SndCasing = 7,
    SndTrigger = 8,
    SndCasingRoll = 9
};

enum Hint {
    HintNone = 0,
    HintEmpty = 1,       // magazine empty, slide locked
    HintReload = 2,      // magazine removed / new magazine waiting
    HintRack = 3,        // needs racking
    HintReady = 4
};

struct Hud {
    int rounds = 0;
    bool chambered = false;
    bool slideLocked = false;
    bool magIn = false;
    bool needRack = false;
    bool laser = false;
    int hint = HintNone;
};

struct GunMeta {
    float slideTravel = 56.0f;
    vec3 hammerPivot;
    float hammerCockDeg = 50.0f;
    float triggerTravel = 3.2f;
    vec3 muzzle, ejectPort, magAxis, magRef, magSeat, laserPos;
    float magOutDist = 128.0f;
    float springX0 = 76.0f, springX1 = 183.5f;
    float gripHalf = 16.55f;
    vec3 bboxMin, bboxMax;
    bool load(AssetReader& ar, const std::string& path);
};

struct DecalDef {
    std::string name;
    int variant = 0;
    vec4 rect;      // x0, z0, x1, z1 in gun mm
    vec4 tile;      // atlas u0, v0, uw, vh
    float side = 0.0f;
};

struct GunSimCallbacks {
    std::function<void(int soundId, float intensity)> onSound;
    std::function<void()> onFire;
    std::function<void(const Hud&)> onHud;
};

class GunSim {
public:
    bool init(AssetReader* assets, const RenderSettings& rs, const GunSimCallbacks& cb);
    void shutdown();
    void resize(int w, int h);
    // Advances the simulation.  Returns true while something is animating.
    bool update(float dt);
    void render(GLuint fbo = 0);
    void fire();
    void touch(int action, float x, float y);   // 0 down, 1 move, 2 up, 3 cancel
    void setSettings(const RenderSettings& rs);
    const RenderSettings& settings() const { return rs_; }
    void setGun(const GunConfig& cfg);
    GunConfig gun() const { return cfg_; }
    Hud hud() const;
    bool renderPreview(const GunConfig& cfg, int w, int h, std::vector<uint8_t>& rgba);
    void reset();
    float viewWidth() const { return viewW_; }
    float viewHeight() const { return viewH_; }
    vec2 projectGun(vec3 p) const { return worldToScreen(transformPoint(gunRoot(), p)); }
    const MeshAsset& mesh(const std::string& n) const {
        static MeshAsset empty;
        auto it = parts_.find(n);
        return it == parts_.end() ? empty : it->second;
    }
    // Prints every draw item with its projected bounding box (used by the preview tool).
    void debugDumpItems() {
        FrameDesc f;
        buildFrame(f, false, cfg_);
        for (size_t i = 0; i < f.items.size(); ++i) {
            const DrawItem& it = f.items[i];
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (int c = 0; c < 8; ++c) {
                vec3 p((c & 1) ? it.mesh->bmax.x : it.mesh->bmin.x, (c & 2) ? it.mesh->bmax.y : it.mesh->bmin.y,
                       (c & 4) ? it.mesh->bmax.z : it.mesh->bmin.z);
                vec2 s = worldToScreen(transformPoint(it.model, p));
                x0 = std::min(x0, s.x); x1 = std::max(x1, s.x); y0 = std::min(y0, s.y); y1 = std::max(y1, s.y);
            }
            int id = (int)i;
            printf("ITEM %d %d %d %d %-24s bbox %6.1f %6.1f %6.1f %6.1f\n", id, (id * 53 + 17) & 255, (id * 97 + 41) & 255,
                   (id * 151 + 7) & 255, it.label.c_str(), x0, y0, x1, y1);
        }
    }
    vec3 trayWorld() const { return trayHome_; }
    bool trayActive() const { return st_ == St::Tray || st_ == St::MagDrag || st_ == St::MagReturn || st_ == St::MagInsert; }
    // debug / testing hooks
    void debugSet(float slide, float hammer, float trig) { slide_ = slide; hammer_ = hammer; trig_ = trig; }
    void debugToggleLaser(bool on) { cfg_.laserOn = on; }

private:
    enum class St { Ready, Fire, MagPress, MagDragOld, MagDrop, AutoReload, Tray, MagDrag, MagInsert, MagReturn, RackBack, RackFwd, SlideDrag };

    struct Casing {
        vec3 pos, vel;
        quat rot;
        vec3 spinAxis;
        float spinSpeed = 0.0f;
        int bounces = 0;
        bool resting = false;
        bool live = false;
        float restT = 0.0f;
    };
    struct Smoke {
        vec3 pos, vel;
        float age = 0.0f, life = 1.0f, size0 = 5.0f, size1 = 40.0f, alpha = 0.25f, rot = 0.0f;
    };
    struct SlideAnim {
        bool active = false;
        float from = 0, to = 0, t = 0, dur = 0.1f;
        int ease = 0;       // 0 linear, 1 ease-out, 2 ease-in
        bool chamber = false;   // chamber a round when reaching battery
        bool lockAtEnd = false;
    };

    void loadModels();
    void loadTextures();
    Texture loadTex(const std::string& name, bool srgb, bool repeat);
    void updateMaterials(const GunConfig& cfg);
    void computeCamera();
    mat4 gunRoot() const;
    mat4 partMatrix(const std::string& name) const;
    mat4 freeMagMatrix() const;
    mat4 inGunMagMatrix(float d) const;
    void buildFrame(FrameDesc& f, bool preview, const GunConfig& cfg);
    void addItem(FrameDesc& f, const std::string& part, const mat4& m);
    void emitSound(int id, float k = 1.0f);
    void pushHud();
    bool pick(float x, float y, vec3& worldOnPlane, int& hit);
    void startFire();
    void beginReload(bool automatic);
    void lockSlide();
    void ejectCasing(bool live);
    void updateCasings(float dt);
    void updateSmoke(float dt);
    void spawnSmoke(vec3 p, vec3 dir, int n);
    float screenToMagAxis(float x, float y, float& along) const;
    float magWellDistance() const;
    vec3 screenToPlane(float x, float y, float z) const;
    vec2 worldToScreen(vec3 p) const;
    void trayHome();

    AssetReader* assets_ = nullptr;
    Renderer renderer_;
    RenderSettings rs_;
    GunConfig cfg_;
    GunSimCallbacks cb_;
    GunMeta meta_;
    std::map<std::string, MeshAsset> parts_;
    std::map<std::string, Texture> tex_;
    std::vector<DecalDef> decals_;
    Material mSteel_, mBarrel_, mBore_, mSpring_, mGrip_, mScrew_, mBrass_, mCopper_, mPrimer_, mMag_, mLaserBody_, mLaserLens_, mRubber_, mTable_;
    MeshAsset tableMesh_;
    bool tableReady_ = false;

    int dispW_ = 0, dispH_ = 0;
    float viewW_ = 400.0f, viewH_ = 180.0f;
    Camera cam_;
    mat4 viewProj_, invViewProj_;

    // logical state
    int rounds_ = 7;
    bool chambered_ = true;
    bool magIn_ = true;
    bool slideLocked_ = false;
    bool needRack_ = false;
    bool breechOpen_ = false;
    // animated channels
    float slide_ = 0.0f, hammer_ = 1.0f, trig_ = 0.0f;
    float oldMagD_ = 0.0f, oldMagV_ = 0.0f;
    bool oldMagVisible_ = true;
    bool newMagVisible_ = false;
    bool newMagLoaded_ = true;
    vec3 newMagPos_, newMagFrom_, newMagTo_;
    float newMagYaw_ = 0.0f, newMagYawFrom_ = 0.0f, newMagLift_ = 0.0f;
    float trayPop_ = 0.0f;
    SlideAnim slideAnim_;
    St st_ = St::Ready;
    float stT_ = 0.0f;
    bool auto_ = false;
    bool magDropping_ = false;
    bool slideSoundBack_ = false;
    bool fireEjected_ = false, fireFlashDone_ = false, fireFwdDone_ = false, fireLockDone_ = false;
    float flashT_ = 1.0f;
    float flashSeed_ = 0.0f;
    float beamBoost_ = 0.0f;
    float trigAnim_ = 0.0f;
    // recoil spring state
    float kick_ = 0, kickV_ = 0, rise_ = 0, riseV_ = 0, roll_ = 0, rollV_ = 0, lift_ = 0, liftV_ = 0;
    float rollSign_ = 1.0f;
    // effects
    std::vector<Casing> casings_;
    std::vector<Smoke> smoke_;
    float time_ = 0.0f;
    float rngState_ = 1.0f;
    // touch
    int touchMode_ = 0;     // 0 none, 1 mag press, 2 mag drag old, 3 slide drag, 4 new mag drag
    float downX_ = 0, downY_ = 0;
    bool moved_ = false;
    vec3 grabOffset_;
    float slideDragStart_ = 0.0f;
    vec3 trayHome_;
    Hud lastHud_;
    bool previewMode_ = false;
    GunConfig previewCfg_;
    float ambientPulse_ = 0.0f;

    float rnd();
};
