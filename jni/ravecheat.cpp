// ravecheat.cpp - Standoff2 1.2.0 no-root internal + SHA-256
#include <jni.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <link.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <thread>
#include <atomic>
#include <chrono>
#include <algorithm>
#include "dobby.h"

#define LOG_TAG "RaveCheat"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

// ===================== SHA-256 =====================
class SHA256 {
public:
    static std::string hash(const std::string& data) {
        static const uint32_t K[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
            0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
            0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
            0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
            0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
            0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
        };
        uint32_t H[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                          0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
        auto rotr = [](uint32_t x, uint32_t n){ return (x >> n) | (x << (32 - n)); };
        std::string msg = data;
        uint64_t bitLen = (uint64_t)msg.size() * 8;
        msg.push_back((char)0x80);
        while (msg.size() % 64 != 56) msg.push_back((char)0x00);
        for (int i = 7; i >= 0; --i) msg.push_back((char)((bitLen >> (i * 8)) & 0xFF));
        for (size_t off = 0; off < msg.size(); off += 64) {
            uint32_t W[64];
            for (int i = 0; i < 16; ++i) {
                W[i] = ((uint8_t)msg[off + i*4] << 24) |
                       ((uint8_t)msg[off + i*4 + 1] << 16) |
                       ((uint8_t)msg[off + i*4 + 2] << 8) |
                       ((uint8_t)msg[off + i*4 + 3]);
            }
            for (int i = 16; i < 64; ++i) {
                uint32_t s0 = rotr(W[i-15],7) ^ rotr(W[i-15],18) ^ (W[i-15] >> 3);
                uint32_t s1 = rotr(W[i-2],17) ^ rotr(W[i-2],19) ^ (W[i-2] >> 10);
                W[i] = W[i-16] + s0 + W[i-7] + s1;
            }
            uint32_t a=H[0],b=H[1],c=H[2],d=H[3],e=H[4],f=H[5],g=H[6],h=H[7];
            for (int i = 0; i < 64; ++i) {
                uint32_t S1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
                uint32_t ch = (e & f) ^ (~e & g);
                uint32_t t1 = h + S1 + ch + K[i] + W[i];
                uint32_t S0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
                uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
                uint32_t t2 = S0 + maj;
                h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
            }
            H[0]+=a; H[1]+=b; H[2]+=c; H[3]+=d;
            H[4]+=e; H[5]+=f; H[6]+=g; H[7]+=h;
        }
        std::ostringstream out;
        for (int i = 0; i < 8; ++i) out << std::hex << std::setw(8) << std::setfill('0') << H[i];
        return out.str();
    }
    static std::string file(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return "";
        std::ostringstream ss; ss << f.rdbuf();
        return hash(ss.str());
    }
};

// ===================== КОНФИГ =====================
struct Config {
    bool aimbot = false, triggerbot = false, esp = true;
    float aimFov = 120.f, aimSmooth = 5.f;
    int triggerDelayMs = 40, boxColor = 0x00FF00;
    int menuX = 40, menuY = 120, menuW = 300, menuH = 380;
    int menuAccent = 0xFF00AA;
    bool menuOpen = true;
    std::string title = "RaveCheat 1.2.0";
    std::string signature;

    std::string serialize() const {
        std::ostringstream o;
        o << "aimbot=" << aimbot << "\ntriggerbot=" << triggerbot
          << "\nesp=" << esp << "\naimFov=" << aimFov
          << "\naimSmooth=" << aimSmooth << "\ntriggerDelayMs=" << triggerDelayMs
          << "\nboxColor=" << boxColor << "\nmenuX=" << menuX
          << "\nmenuY=" << menuY << "\nmenuW=" << menuW
          << "\nmenuH=" << menuH << "\nmenuAccent=" << menuAccent
          << "\nmenuOpen=" << menuOpen << "\ntitle=" << title << "\n";
        return o.str();
    }

    void save(const std::string& p) {
        std::string body = serialize();
        signature = SHA256::hash(body);
        std::ofstream f(p);
        f << body << "signature=" << signature << "\n";
    }

    bool load(const std::string& p) {
        std::ifstream f(p);
        if (!f) return false;
        std::string body, line, sig;
        while (std::getline(f, line)) {
            if (line.rfind("signature=", 0) == 0) { sig = line.substr(10); continue; }
            body += line + "\n";
        }
        std::string expect = SHA256::hash(body);
        if (sig != expect) {
            LOGI("RaveCheat: config SHA-256 mismatch, using defaults");
            return false;
        }
        std::istringstream is(body);
        while (std::getline(is, line)) {
            auto eq = line.find('='); if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "aimbot") aimbot = std::stoi(v);
            else if (k == "triggerbot") triggerbot = std::stoi(v);
            else if (k == "esp") esp = std::stoi(v);
            else if (k == "aimFov") aimFov = std::stof(v);
            else if (k == "aimSmooth") aimSmooth = std::stof(v);
            else if (k == "triggerDelayMs") triggerDelayMs = std::stoi(v);
            else if (k == "boxColor") boxColor = std::stoi(v);
            else if (k == "menuX") menuX = std::stoi(v);
            else if (k == "menuY") menuY = std::stoi(v);
            else if (k == "menuW") menuW = std::stoi(v);
            else if (k == "menuH") menuH = std::stoi(v);
            else if (k == "menuAccent") menuAccent = std::stoi(v);
            else if (k == "menuOpen") menuOpen = std::stoi(v);
            else if (k == "title") title = v;
        }
        signature = sig;
        return true;
    }
};

// ===================== МАТЕМАТИКА =====================
struct Vec3 { float x, y, z; };
struct Vec2 { float x, y; };
static inline float dist2d(const Vec2& a, const Vec2& b) {
    float dx = a.x - b.x, dy = a.y - b.y; return sqrtf(dx*dx + dy*dy);
}
static inline float dist3d(const Vec3& a, const Vec3& b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return sqrtf(dx*dx + dy*dy + dz*dz);
}

// ===================== СУЩНОСТЬ =====================
struct Entity {
    uintptr_t addr = 0;
    Vec3 pos{}, head{};
    int health = 0, team = 0;
    bool valid = false, visible = false, enemy = false;
    float dist = 0;
    Vec2 screen{}, screenHead{};
    float boxH = 0, boxW = 0;
};

// ===================== ДОСТУП К ПАМЯТИ =====================
static uintptr_t gLibBase = 0;
static size_t gLibSize = 0;
static int phdrCb(struct dl_phdr_info* info, size_t, void*) {
    if (!info->dlpi_name || !strstr(info->dlpi_name, "libil2cpp.so")) return 0;
    gLibBase = info->dlpi_addr;
    for (int i = 0; i < info->dlpi_phnum; ++i)
        if (info->dlpi_phdr[i].p_type == PT_LOAD)
            gLibSize = std::max(gLibSize,
                (size_t)(info->dlpi_phdr[i].p_vaddr + info->dlpi_phdr[i].p_memsz));
    return 1;
}
static void initLib() { dl_iterate_phdr(phdrCb, nullptr); }
template<typename T> static inline T rd(uintptr_t a) { return *(T*)a; }
template<typename T> static inline void wr(uintptr_t a, T v) { *(T*)a = v; }

// ===================== ОФФСЕТЫ =====================
static uintptr_t offEntityList   = 0x0;
static uintptr_t offLocalPlayer  = 0x0;
static uintptr_t offViewMatrix   = 0x0;
static uintptr_t offHealth       = 0x0;
static uintptr_t offTeam         = 0x0;
static uintptr_t offPos          = 0x0;
static uintptr_t offHead         = 0x0;
static uintptr_t offVisible      = 0x0;
static uintptr_t offCamAngles    = 0x0;
static uintptr_t offShootFlag    = 0x0;
static uintptr_t entitySize      = 0x0;
static int maxEntities           = 64;

// ===================== СКАН =====================
static std::vector<Entity> scan() {
    std::vector<Entity> out;
    if (!gLibBase) return out;
    uintptr_t local = rd<uintptr_t>(gLibBase + offLocalPlayer);
    Vec3 lp{}; int lt = 0;
    if (local) { lp = rd<Vec3>(local + offPos); lt = rd<int>(local + offTeam); }
    for (int i = 0; i < maxEntities; ++i) {
        uintptr_t a = gLibBase + offEntityList + i * entitySize;
        int hp = rd<int>(a + offHealth);
        if (hp <= 0 || hp > 100) continue;
        Entity e{};
        e.addr = a; e.health = hp;
        e.team = rd<int>(a + offTeam);
        e.pos = rd<Vec3>(a + offPos);
        e.head = rd<Vec3>(a + offHead);
        e.visible = rd<bool>(a + offVisible);
        e.enemy = (e.team != lt);
        e.dist = dist3d(e.pos, lp);
        e.valid = true;
        out.push_back(e);
    }
    return out;
}

// ===================== ПРОЕКЦИЯ =====================
static void project(std::vector<Entity>& list, int w, int h) {
    float vm[16]{};
    if (offViewMatrix) memcpy(vm, (void*)(gLibBase + offViewMatrix), 64);
    for (auto& e : list) {
        auto w2s = [&](const Vec3& p, Vec2& s) -> bool {
            float x = p.x*vm[0] + p.y*vm[4] + p.z*vm[8] + vm[12];
            float y = p.x*vm[1] + p.y*vm[5] + p.z*vm[9] + vm[13];
            float ww = p.x*vm[3] + p.y*vm[7] + p.z*vm[11] + vm[15];
            if (ww < 0.01f) return false;
            float inv = 1.f / ww;
            s.x = (w*0.5f)*(1 + x*inv);
            s.y = (h*0.5f)*(1 - y*inv);
            return true;
        };
        Vec2 sc{}, sh{};
        if (!w2s(e.pos, sc) || !w2s(e.head, sh)) { e.valid = false; continue; }
        e.screen = sc; e.screenHead = sh;
        e.boxH = fabsf(sc.y - sh.y) * 1.6f;
        e.boxW = e.boxH * 0.45f;
    }
}

// ===================== ОВЕРЛЕЙ =====================
class Overlay {
public:
    int width = 0, height = 0;
    Config* cfg = nullptr;
    std::atomic<bool> running{ true };
    void init() {
        GLint vp[4]; glGetIntegerv(GL_VIEWPORT, vp);
        width = vp[2]; height = vp[3];
    }
    void line(float x1, float y1, float x2, float y2, int color, float th = 2.f) {
        glColor4f(((color>>16)&255)/255.f, ((color>>8)&255)/255.f, (color&255)/255.f, 1.f);
        glLineWidth(th);
        float v[] = { x1, height-y1, x2, height-y2 };
        glEnableClientState(GL_VERTEX_ARRAY);
        glVertexPointer(2, GL_FLOAT, 0, v);
        glDrawArrays(GL_LINES, 0, 2);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
    void fillRect(float x, float y, float w, float h, int color, int alpha = 255) {
        glColor4f(((color>>16)&255)/255.f, ((color>>8)&255)/255.f, (color&255)/255.f, alpha/255.f);
        float v[] = { x, height-y, x+w, height-y, x, height-(y+h),
                      x+w, height-y, x+w, height-(y+h), x, height-(y+h) };
        glEnableClientState(GL_VERTEX_ARRAY);
        glVertexPointer(2, GL_FLOAT, 0, v);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
    void drawToggle(int x, int y, bool on) {
        fillRect(x, y, 20, 20, on ? 0x00FF88 : 0x555555, 255);
        fillRect(x+28, y+4, 100, 12, on ? 0x00FF88 : 0x777777, 200);
    }
    void drawSlider(int x, int y, float val, float mn, float mx) {
        fillRect(x, y, 180, 8, 0x444444, 255);
        float t = (val-mn)/(mx-mn);
        fillRect(x, y, 180*t, 8, 0xFF00AA, 255);
        fillRect(x+180*t-6, y-6, 12, 20, 0xFFFFFF, 255);
    }
    void drawMenu(const Config& c) {
        if (!c.menuOpen) return;
        int x = c.menuX, y = c.menuY, w = c.menuW, h = c.menuH;
        fillRect(x, y, w, h, 0x1A1A1A, 230);
        fillRect(x, y, w, 30, c.menuAccent, 255);
        int ry = y + 42;
        drawToggle(x+12, ry, c.aimbot); ry += 32;
        drawToggle(x+12, ry, c.triggerbot); ry += 32;
        drawToggle(x+12, ry, c.esp); ry += 32;
        drawSlider(x+12, ry, c.aimFov, 20, 300); ry += 38;
        drawSlider(x+12, ry, c.aimSmooth, 1, 20); ry += 38;
        drawSlider(x+12, ry, (float)c.triggerDelayMs, 0, 200);
    }
    void render(const std::vector<Entity>& list, const Config& c) {
        glViewport(0, 0, width, height);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        if (c.esp) {
            for (const auto& e : list) {
                if (!e.valid || !e.enemy) continue;
                float x = e.screen.x - e.boxW/2, y = e.screen.y;
                line(x, y, x+e.boxW, y, c.boxColor);
                line(x, y+e.boxH, x+e.boxW, y+e.boxH, c.boxColor);
                line(x, y, x, y+e.boxH, c.boxColor);
                line(x+e.boxW, y, x+e.boxW, y+e.boxH, c.boxColor);
                float hpH = e.boxH * e.health / 100.f;
                fillRect(x-5, y+(e.boxH-hpH), 3, hpH, 0x00FF00);
            }
        }
        drawMenu(c);
    }
};

// ===================== АИМБОТ =====================
static void aimbotStep(const std::vector<Entity>& list, const Config& c, int w, int h) {
    if (!c.aimbot || !offCamAngles) return;
    Vec2 center{ w*0.5f, h*0.5f };
    Entity best{}; float bd = c.aimFov;
    for (const auto& e : list) {
        if (!e.valid || !e.enemy) continue;
        float d = dist2d(e.screenHead, center);
        if (d < bd) { bd = d; best = e; }
    }
    if (!best.valid) return;
    uintptr_t local = rd<uintptr_t>(gLibBase + offLocalPlayer);
    if (!local) return;
    Vec3 cam = rd<Vec3>(local + offPos);
    Vec3 d = { best.head.x - cam.x, best.head.y - cam.y, best.head.z - cam.z };
    float yaw = atan2f(d.x, d.z) * 180.f / M_PI;
    float pitch = atan2f(d.y, sqrtf(d.x*d.x + d.z*d.z)) * 180.f / M_PI;
    uintptr_t p = gLibBase + offCamAngles;
    wr<float>(p, pitch);
    wr<float>(p + 4, yaw);
}

// ===================== ТРИГГЕРБОТ =====================
static void triggerbotStep(const std::vector<Entity>& list, const Config& c, int w, int h) {
    if (!c.triggerbot || !offShootFlag) return;
    Vec2 center{ w*0.5f, h*0.5f };
    for (const auto& e : list) {
        if (!e.valid || !e.enemy) continue;
        if (dist2d(e.screenHead, center) > 30.f) continue;
        std::this_thread::sleep_for(std::chrono::milliseconds(c.triggerDelayMs));
        wr<bool>(gLibBase + offShootFlag, true);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        wr<bool>(gLibBase + offShootFlag, false);
        return;
    }
}

// ===================== ХУК =====================
static EGLBoolean (*origSwap)(EGLDisplay, EGLSurface) = nullptr;
static Overlay* gOverlay = nullptr;
static Config* gCfg = nullptr;
static EGLBoolean hookSwap(EGLDisplay d, EGLSurface s) {
    if (gOverlay && gCfg) {
        auto list = scan();
        project(list, gOverlay->width, gOverlay->height);
        gOverlay->render(list, *gCfg);
        aimbotStep(list, *gCfg, gOverlay->width, gOverlay->height);
        triggerbotStep(list, *gCfg, gOverlay->width, gOverlay->height);
    }
    return origSwap(d, s);
}

// ===================== ЗАГРУЗКА =====================
__attribute__((constructor))
static void onLoad() {
    initLib();
    if (!gLibBase) return;
    gCfg = new Config();
    if (!gCfg->load("/data/local/tmp/ravecheat.cfg")) {
        gCfg->save("/data/local/tmp/ravecheat.cfg");
    }
    gOverlay = new Overlay();
    gOverlay->cfg = gCfg;
    gOverlay->init();
    void* sym = dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    if (sym) DobbyHook(sym, (void*)hookSwap, (void**)&origSwap);
    LOGI("RaveCheat loaded, libil2cpp=0x%lx cfgSha=%s",
         gLibBase, gCfg->signature.c_str());
}
