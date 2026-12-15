// JNI bridge between the Kotlin UI and the portable GunSim core.
// Every entry point must be called on the GL thread (GLSurfaceView.queueEvent).
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <jni.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "gunscene.h"

namespace {

struct AAssetReader : AssetReader {
    AAssetManager* mgr = nullptr;
    bool read(const std::string& path, std::vector<uint8_t>& out) override {
        AAsset* a = AAssetManager_open(mgr, path.c_str(), AASSET_MODE_BUFFER);
        if (!a) {
            logGl("asset missing: %s", path.c_str());
            return false;
        }
        off_t len = AAsset_getLength(a);
        out.resize((size_t)(len > 0 ? len : 0));
        int got = out.empty() ? 0 : AAsset_read(a, out.data(), out.size());
        AAsset_close(a);
        return got == (int)out.size();
    }
};

AAssetReader g_assets;
std::unique_ptr<GunSim> g_sim;
JavaVM* g_vm = nullptr;
jobject g_listener = nullptr;
jmethodID g_mSound = nullptr, g_mFire = nullptr, g_mHud = nullptr;
double g_lastTime = 0.0;
bool g_dirty = true;

struct JniScope {
    JNIEnv* env = nullptr;
    bool attached = false;
    JniScope() {
        if (!g_vm) return;
        if (g_vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED) {
            if (g_vm->AttachCurrentThread(&env, nullptr) == JNI_OK) attached = true;
            else env = nullptr;
        }
    }
    ~JniScope() {
        if (attached) g_vm->DetachCurrentThread();
    }
    void clearPending() {
        if (env && env->ExceptionCheck()) env->ExceptionClear();
    }
};

RenderSettings settingsFrom(JNIEnv* env, jfloatArray arr) {
    RenderSettings r;
    if (!arr) return r;
    jsize n = env->GetArrayLength(arr);
    jfloat* v = (jfloat*)env->GetFloatArrayElements(arr, nullptr);
    auto f = [&](int i, float def) { return i < n ? (float)v[i] : def; };
    r.renderScale = f(0, r.renderScale);
    r.msaa = (int)f(1, (float)r.msaa);
    r.shadowRes = (int)f(2, (float)r.shadowRes);
    r.ssao = f(3, 1.0f) > 0.5f;
    r.ssaoSamples = (int)f(4, (float)r.ssaoSamples);
    r.ssaoIntensity = f(5, r.ssaoIntensity);
    r.ssaoRadius = f(6, r.ssaoRadius);
    r.bloom = f(7, 1.0f) > 0.5f;
    r.bloomStrength = f(8, r.bloomStrength);
    r.bloomThreshold = f(9, r.bloomThreshold);
    r.fxaa = f(10, 1.0f) > 0.5f;
    r.shadows = f(11, 1.0f) > 0.5f;
    r.exposure = f(12, r.exposure);
    r.reflection = f(13, r.reflection);
    r.envRes = (int)f(14, (float)r.envRes);
    r.vignette = f(15, r.vignette);
    r.grain = f(16, r.grain);
    r.shadowSoft = f(17, r.shadowSoft);
    r.aniso = (int)f(18, (float)r.aniso);
    r.modelLod = (int)f(19, (float)r.modelLod);
    r.whiteFlash = f(20, 0.0f);
    r.debugView = (int)f(21, 0.0f);
    env->ReleaseFloatArrayElements(arr, v, JNI_ABORT);
    return r;
}

GunConfig gunFrom(JNIEnv* env, jintArray arr) {
    GunConfig g;
    if (!arr) return g;
    jsize n = env->GetArrayLength(arr);
    jint* v = (jint*)env->GetIntArrayElements(arr, nullptr);
    if (n > 0) g.model = v[0];
    if (n > 1) g.finish = v[1];
    if (n > 2) g.grip = v[2];
    if (n > 3) g.accessory = v[3];
    if (n > 4) g.laserOn = v[4] != 0;
    if (n > 5) g.muzzleLeft = v[5] != 0;
    env->ReleaseIntArrayElements(arr, v, JNI_ABORT);
    return g;
}

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_vm = vm;
    return JNI_VERSION_1_6;
}

JNIEXPORT jboolean JNICALL Java_com_gunsim_app_Native_nativeInit(JNIEnv* env, jclass, jobject assetManager,
                                                                 jobject listener, jfloatArray settings,
                                                                 jintArray gun) {
    if (g_sim) {
        g_sim->shutdown();
        g_sim.reset();
    }
    if (g_listener) {
        env->DeleteGlobalRef(g_listener);
        g_listener = nullptr;
    }
    g_assets.mgr = AAssetManager_fromJava(env, assetManager);
    g_listener = env->NewGlobalRef(listener);
    jclass cls = env->GetObjectClass(listener);
    g_mSound = env->GetMethodID(cls, "onSound", "(IF)V");
    g_mFire = env->GetMethodID(cls, "onFire", "()V");
    g_mHud = env->GetMethodID(cls, "onHud", "(IZZZZZI)V");
    env->DeleteLocalRef(cls);

    GunSimCallbacks cb;
    cb.onSound = [](int id, float k) {
        if (!g_listener) return;
        JniScope s;
        if (!s.env) return;
        s.env->CallVoidMethod(g_listener, g_mSound, (jint)id, (jfloat)k);
        s.clearPending();
    };
    cb.onFire = []() {
        if (!g_listener) return;
        JniScope s;
        if (!s.env) return;
        s.env->CallVoidMethod(g_listener, g_mFire);
        s.clearPending();
    };
    cb.onHud = [](const Hud& h) {
        if (!g_listener) return;
        JniScope s;
        if (!s.env) return;
        s.env->CallVoidMethod(g_listener, g_mHud, (jint)h.rounds, (jboolean)h.chambered, (jboolean)h.slideLocked,
                              (jboolean)h.magIn, (jboolean)h.needRack, (jboolean)h.laser, (jint)h.hint);
        s.clearPending();
    };

    RenderSettings rs = settingsFrom(env, settings);
    g_sim = std::make_unique<GunSim>();
    bool ok = g_sim->init(&g_assets, rs, cb);
    if (ok) {
        g_sim->setGun(gunFrom(env, gun));
        g_dirty = true;
        g_lastTime = 0.0;
    } else {
        g_sim.reset();
    }
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeShutdown(JNIEnv* env, jclass) {
    if (g_sim) {
        g_sim->shutdown();
        g_sim.reset();
    }
    if (g_listener) {
        env->DeleteGlobalRef(g_listener);
        g_listener = nullptr;
    }
}

JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeResize(JNIEnv*, jclass, jint w, jint h) {
    if (!g_sim || w <= 0 || h <= 0) return;
    g_sim->resize(w, h);
    g_dirty = true;
}

// Advances the simulation and draws when something changed (keeps the phone cool when idle).
JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeFrame(JNIEnv*, jclass, jlong nowNanos) {
    if (!g_sim) return;
    double t = (double)nowNanos * 1e-9;
    float dt = g_lastTime > 0.0 ? (float)(t - g_lastTime) : 1.0f / 60.0f;
    g_lastTime = t;
    bool busy = g_sim->update(dt);
    if (busy || g_dirty) {
        g_sim->render(0);
        g_dirty = false;
    }
}

JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeFire(JNIEnv*, jclass) {
    if (g_sim) g_sim->fire();
}

JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    if (g_sim) g_sim->touch(action, x, y);
}

JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeSetRenderSettings(JNIEnv* env, jclass, jfloatArray settings) {
    if (!g_sim) return;
    g_sim->setSettings(settingsFrom(env, settings));
    g_dirty = true;
}

JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeSetGun(JNIEnv* env, jclass, jintArray gun) {
    if (!g_sim) return;
    g_sim->setGun(gunFrom(env, gun));
    g_dirty = true;
}

JNIEXPORT void JNICALL Java_com_gunsim_app_Native_nativeReset(JNIEnv*, jclass) {
    if (!g_sim) return;
    g_sim->reset();
    g_dirty = true;
}

JNIEXPORT jintArray JNICALL Java_com_gunsim_app_Native_nativeHud(JNIEnv* env, jclass) {
    jintArray out = env->NewIntArray(7);
    if (!g_sim) return out;
    Hud h = g_sim->hud();
    jint v[7] = {h.rounds, h.chambered, h.slideLocked, h.magIn, h.needRack, h.laser, h.hint};
    env->SetIntArrayRegion(out, 0, 7, v);
    return out;
}

// Renders `count` gun previews (6 ints per gun config) into one RGBA buffer, top row first.
JNIEXPORT jbyteArray JNICALL Java_com_gunsim_app_Native_nativeRenderPreviews(JNIEnv* env, jclass, jintArray cfgs,
                                                                             jint count, jint w, jint h) {
    if (!g_sim || count <= 0 || w <= 0 || h <= 0) return nullptr;
    jint* v = (jint*)env->GetIntArrayElements(cfgs, nullptr);
    size_t frame = (size_t)w * h * 4;
    std::vector<uint8_t> all(frame * (size_t)count);
    bool ok = true;
    for (int i = 0; i < count; ++i) {
        GunConfig g;
        const jint* c = v + i * 6;
        g.model = c[0];
        g.finish = c[1];
        g.grip = c[2];
        g.accessory = c[3];
        g.laserOn = c[4] != 0;
        g.muzzleLeft = c[5] != 0;
        std::vector<uint8_t> px;
        if (!g_sim->renderPreview(g, w, h, px) || px.size() != frame) {
            ok = false;
            break;
        }
        memcpy(all.data() + frame * (size_t)i, px.data(), frame);
    }
    env->ReleaseIntArrayElements(cfgs, v, JNI_ABORT);
    if (!ok) return nullptr;
    jbyteArray out = env->NewByteArray((jsize)all.size());
    env->SetByteArrayRegion(out, 0, (jsize)all.size(), (const jbyte*)all.data());
    return out;
}

JNIEXPORT jstring JNICALL Java_com_gunsim_app_Native_nativeGlInfo(JNIEnv* env, jclass) {
    const char* vendor = (const char*)glGetString(GL_VENDOR);
    const char* renderer = (const char*)glGetString(GL_RENDERER);
    const char* version = (const char*)glGetString(GL_VERSION);
    std::string s = std::string(vendor ? vendor : "?") + " | " + (renderer ? renderer : "?") + " | " + (version ? version : "?");
    return env->NewStringUTF(s.c_str());
}

}  // extern "C"
