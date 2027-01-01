#include <jni.h>
#include <android/log.h>
#include <android/native_window.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <atomic>
#include <mutex>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <cfloat>
#include <cmath>
#include <vector>

#include "offsets.hpp"
#include "imgui.h"
#include "imgui_impl_android.h"
#include "imgui_impl_opengl3.h"

#define LOG_TAG "RaveCheat"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

// ===================== КОНФИГ =====================
struct Config {
    bool  esp_enabled  = true;
    bool  esp_box      = true;
    bool  esp_health   = true;
    bool  esp_armor    = true;
    bool  esp_name     = true;
    bool  esp_snapline = false;
    bool  esp_team     = true;
    bool  esp_fov      = true;
    float box_color[4] = {1.0f, 0.2f, 0.25f, 1.0f};
    float team_color[4]= {0.2f, 0.6f, 1.0f, 1.0f};
    float box_thick    = 1.6f;

    bool  aimbot       = false;
    bool  aim_head     = true;
    float aim_fov      = 120.f;
    float aim_smooth   = 5.f;
    bool  aim_auto_fire= false;

    bool  triggerbot   = false;
    int   trigger_delay= 40;
    int   trigger_hitbox=0;
    float trigger_fov  = 30.f;

    int   hp_off       = 0x10;
    int   armor_off    = 0x14;
    int   team_off     = 0x12;
} cfg;

static uintptr_t g_unity_base = 0;
static std::atomic<bool> g_running{false};

template <typename T>
static bool rmem(uintptr_t addr, T& out) {
    if (addr < 0x10000000ULL || addr > 0x800000000000ULL) return false;
    memcpy(&out, (void*)addr, sizeof(T));
    return true;
}

struct Vec3 { float x, y, z; };

static uintptr_t find_libunity() {
    uintptr_t found = 0;
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        if (info->dlpi_name && strstr(info->dlpi_name, "libunity.so")) {
            *(uintptr_t*)data = info->dlpi_addr;
            return 1;
        }
        return 0;
    }, &found);
    return found;
}

// ===================== IL2CPP C API =====================
using DomainGet_t          = void* (*)();
using DomainAssemblyOpen_t = void* (*)(void*, const char*);
using AssemblyGetImage_t   = void* (*)(void*);
using ClassFromName_t      = void* (*)(void*, const char*, const char*);
using ClassGetType_t       = void* (*)(void*);
using TypeGetObject_t      = void* (*)(void*);
using ArrayLength_t        = uint32_t (*)(void*);
using ClassGetField_t      = void* (*)(void*, const char*);
using FieldGetOffset_t     = int32_t (*)(void*);
using GetPlayerPos_t       = Vec3 (*)(void*, const void*);
using FindObjectsOfType_t  = void* (*)(void*, const void*);
using GetMainCamera_t      = uintptr_t (*)(const void*);
using WorldToScreen_t      = Vec3 (*)(uintptr_t, Vec3, const void*);
using SetEulerAngles_t     = void (*)(void*, Vec3);

static void* find_il2cpp_class(const char* image_name, const char* ns, const char* cls_name) {
    auto domain_get = (DomainGet_t)(g_unity_base + 0x68E104C);
    auto asm_open   = (DomainAssemblyOpen_t)(g_unity_base + 0x68E1050);
    auto asm_image  = (AssemblyGetImage_t)(g_unity_base + 0x68E0EF0);
    auto class_from = (ClassFromName_t)(g_unity_base + 0x68E0F14);
    void* domain = domain_get();
    if (!domain) return nullptr;
    void* assembly = asm_open(domain, image_name);
    if (!assembly) return nullptr;
    void* image = asm_image(assembly);
    if (!image) return nullptr;
    return class_from(image, ns, cls_name);
}

// ===================== ESP =====================
struct PlayerSnap {
    ImVec2 screen; float depth;
    uint16_t hp, armor, team;
    uintptr_t obj;
    bool has_hp;
};
static std::vector<PlayerSnap> g_esp_players;
static uintptr_t g_local_cxw = 0;

// ===================== ПОИСК bvo В klb =====================
// klb: vjfx (+0x10, yul[]), ywla (+0x38, yul[]), etwl (+0x40, Dictionary<Type,yul>)
static uintptr_t find_bvo_for(uintptr_t cxw) {
    uintptr_t klb = 0;
    // wjm->oivr (klb) по 0x20; fallback 0x50
    if (!rmem(cxw + 0x20, klb) || !klb) rmem(cxw + 0x50, klb);
    if (!klb) return 0;
    // проверяем vjfx и ywla (yul[])
    for (int arrOff : {0x10, 0x38}) {
        uintptr_t arr = 0;
        if (!rmem(klb + arrOff, arr) || !arr) continue;
        uint32_t len = 0;
        if (!rmem(arr + 0x18, len) || len == 0 || len > 512) continue;
        for (uint32_t i = 0; i < len; i++) {
            uintptr_t comp = 0;
            if (!rmem(arr + 0x20 + i * 8, comp) || !comp) continue;
            uint8_t st = 0, pr = 0;
            rmem(comp + 0x10, st);
            rmem(comp + 0x12, pr);
            if (st <= 4 && pr <= 4) {
                return comp; // кандидат в bvo
            }
        }
    }
    // fallback: etwl (Dictionary<Type,yul>) +0x40 — перебор значений
    uintptr_t dict = 0;
    if (rmem(klb + 0x40, dict) && dict) {
        uintptr_t entries = 0; int count = 0;
        if (rmem(dict + 0x10, entries) && rmem(dict + 0x18, count) && entries && count > 0 && count < 256) {
            for (int i = 0; i < count; i++) {
                uintptr_t val = 0;
                // Entry: hashCode(4), next(4), key(8), value(8) — value на +0x10 от entry
                if (!rmem(entries + i * 0x20 + 0x10, val) || !val) continue;
                uint8_t st = 0, pr = 0;
                rmem(val + 0x10, st);
                rmem(val + 0x12, pr);
                if (st <= 4 && pr <= 4) return val;
            }
        }
    }
    return 0;
}

static void trigger_shoot(uintptr_t bvo) {
    if (!bvo) return;
    uint8_t two = 2;
    memcpy((void*)(bvo + 0x10), &two, 1);
    usleep(cfg.trigger_delay * 1000);
    uint8_t zero = 0;
    memcpy((void*)(bvo + 0x10), &zero, 1);
}

// ===================== ESP UPDATE =====================
static void update_esp() {
    static int64_t last_ms = 0;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    int64_t now_ms = ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
    if (now_ms - last_ms < 150) return;
    last_ms = now_ms;

    static void* player_class = nullptr;
    static void* cached_type_obj = nullptr;
    if (!player_class) {
        player_class = find_il2cpp_class("Axlebolt.Standoff.Gameplay.Player.dll",
                                         "Axlebolt.Standoff.Gameplay.Player", "cxw");
        if (player_class) {
            void* ydk_class = find_il2cpp_class("Axlebolt.Standoff.Gameplay.Player.dll",
                                                "Axlebolt.Standoff.Gameplay.Player", "ydk");
            auto class_get_field = (ClassGetField_t)(g_unity_base + 0x68E0FA8);
            auto field_get_off   = (FieldGetOffset_t)(g_unity_base + 0x68E1120);
            if (ydk_class) {
                void* f_hp = class_get_field(ydk_class, "lwse");
                void* f_ar = class_get_field(ydk_class, "xrpa");
                void* f_tm = class_get_field(ydk_class, "rudp");
                if (f_hp) cfg.hp_off    = field_get_off(f_hp);
                if (f_ar) cfg.armor_off = field_get_off(f_ar);
                if (f_tm) cfg.team_off  = field_get_off(f_tm);
            }
            LOGI("cxw found hp=0x%x ar=0x%x tm=0x%x", cfg.hp_off, cfg.armor_off, cfg.team_off);
        } else return;
    }
    if (!cached_type_obj) {
        auto class_get_type  = (ClassGetType_t)(g_unity_base + 0x68E1024);
        auto type_get_object = (TypeGetObject_t)(g_unity_base + 0x68E1254);
        cached_type_obj = type_get_object(class_get_type(player_class));
        if (!cached_type_obj) return;
    }

    uintptr_t cam = ((GetMainCamera_t)(g_unity_base + so2::rva::Camera_get_main))(nullptr);
    if (!cam) return;
    auto w2s = (WorldToScreen_t)(g_unity_base + so2::rva::Camera_WorldToScreen);
    auto get_pos = (GetPlayerPos_t)(g_unity_base + so2::rva::Player_get_pos);
    auto find_objs = (FindObjectsOfType_t)(g_unity_base + 0x70AD0B8);
    auto arr_len = (ArrayLength_t)(g_unity_base + 0x68E0ED0);

    uintptr_t arr = (uintptr_t)find_objs(cached_type_obj, nullptr);
    std::vector<PlayerSnap> out;
    if (arr) {
        uint32_t len = arr_len((void*)arr);
        if (len < 256) {
            float screen_h = ImGui::GetIO().DisplaySize.y;
            for (uint32_t i = 0; i < len && i < 64; i++) {
                uintptr_t p_obj = 0;
                if (!rmem(arr + 0x20 + i * 8, p_obj) || !p_obj) continue;
                Vec3 p = get_pos((void*)p_obj, nullptr);
                Vec3 s = w2s(cam, p, nullptr);
                if (s.z <= 0.5f || s.z > 400.0f) continue;

                PlayerSnap ps{{s.x, screen_h - s.y}, s.z, 100, 0, 0, p_obj, false};
                uintptr_t ydk = 0;
                if (rmem(p_obj + so2::off::cxw_stats_ydk, ydk) && ydk) {
                    uint16_t hp = 0, ar = 0, tm = 0;
                    if (rmem(ydk + cfg.hp_off, hp) &&
                        rmem(ydk + cfg.armor_off, ar) &&
                        rmem(ydk + cfg.team_off, tm) && hp <= 200) {
                        ps.hp = hp; ps.armor = ar; ps.team = tm; ps.has_hp = true;
                    }
                }
                out.push_back(ps);
            }
        }
    }
    g_esp_players.swap(out);
}

// ===================== ESP DRAW =====================
static void draw_esp() {
    if (!cfg.esp_enabled) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImU32 enemyCol = ImGui::ColorConvertFloat4ToU32(ImVec4(cfg.box_color[0], cfg.box_color[1], cfg.box_color[2], cfg.box_color[3]));
    ImU32 teamCol  = ImGui::ColorConvertFloat4ToU32(ImVec4(cfg.team_color[0], cfg.team_color[1], cfg.team_color[2], cfg.team_color[3]));
    ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y);

    for (const auto& p : g_esp_players) {
        float h = 14000.0f / (p.depth + 1.0f);
        if (h < 14) h = 14;
        if (h > 700) h = 700;
        float w = h * 0.48f;
        ImVec2 tl(p.screen.x - w * 0.5f, p.screen.y - h * 0.5f);
        ImVec2 br(p.screen.x + w * 0.5f, p.screen.y + h * 0.5f);
        ImU32 col = (cfg.esp_team && p.team == 1) ? teamCol : enemyCol;

        if (cfg.esp_box) dl->AddRect(tl, br, col, 0.0f, 0, cfg.box_thick);
        if (cfg.esp_snapline) dl->AddLine(center, ImVec2(p.screen.x, br.y), col, 1.0f);

        if (cfg.esp_health) {
            float ratio = p.has_hp ? (p.hp / 100.0f) : 1.0f;
            if (ratio > 1.f) ratio = 1.f;
            ImVec2 bar_bg(tl.x - 6, tl.y);
            dl->AddRectFilled(ImVec2(bar_bg.x, bar_bg.y + h*(1.0f-ratio)),
                              ImVec2(bar_bg.x+4, br.y), IM_COL32(40,230,90,255));
            dl->AddRect(ImVec2(bar_bg.x, bar_bg.y),
                        ImVec2(bar_bg.x+4, br.y), IM_COL32(0,0,0,200), 0, 0, 1.0f);
        }
        if (cfg.esp_armor) {
            float ratio = p.has_hp ? (p.armor / 100.0f) : 0.0f;
            if (ratio > 1.f) ratio = 1.f;
            ImVec2 bar_bg(tl.x - 12, tl.y);
            dl->AddRectFilled(ImVec2(bar_bg.x, bar_bg.y + h*(1.0f-ratio)),
                              ImVec2(bar_bg.x+4, br.y), IM_COL32(60,140,255,255));
        }
        if (cfg.esp_name) {
            char buf[64];
            snprintf(buf, sizeof(buf), "%dm HP %d", (int)p.depth, p.hp);
            dl->AddText(ImVec2(tl.x, tl.y - 16), IM_COL32_WHITE, buf);
        }
    }
    if (cfg.esp_fov) {
        ImVec2 c(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
        dl->AddCircle(c, cfg.aim_fov * 0.5f, IM_COL32_WHITE, 72, 1.5f);
    }
}

// ===================== АИМБОТ (set_eulerAngles) =====================
static void aimbot_step() {
    if (!cfg.aimbot) return;
    ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    float best = cfg.aim_fov;
    PlayerSnap* bestP = nullptr;
    for (auto& p : g_esp_players) {
        float d = sqrtf((p.screen.x - center.x)*(p.screen.x - center.x) +
                        (p.screen.y - center.y)*(p.screen.y - center.y));
        if (d < best) { best = d; bestP = &p; }
    }
    if (!bestP) return;

    auto set_euler = (SetEulerAngles_t)(g_unity_base + 0x70AE3A4);
    // bindings из локального игрока (cxw + 0x68), затем cam transform (bindings + 0x30)
    uintptr_t local = 0;
    // пробуем найти локального по совпадению объекта с камерой (упрощённо: первый cxw)
    if (g_local_cxw == 0 && !g_esp_players.empty()) g_local_cxw = g_esp_players[0].obj;
    local = g_local_cxw;
    if (!local) return;
    uintptr_t bindings = 0, camTr = 0;
    if (!rmem(local + so2::off::cxw_bindings_or_state, bindings) || !bindings) return;
    if (!rmem(bindings + so2::off::bind_camera_transform, camTr) || !camTr) return;

    // угол к цели: берём позицию цели и камеры
    uintptr_t cam = ((GetMainCamera_t)(g_unity_base + so2::rva::Camera_get_main))(nullptr);
    if (!cam) return;
    // Позиция цели — через Player_get_pos
    auto get_pos = (GetPlayerPos_t)(g_unity_base + so2::rva::Player_get_pos);
    Vec3 tgt = get_pos((void*)bestP->obj, nullptr);
    // Позиция камеры (через Transform.get_position не стал — используем local pos как приближение)
    Vec3 camPos = get_pos((void*)local, nullptr);
    float dx = tgt.x - camPos.x, dy = tgt.y - camPos.y, dz = tgt.z - camPos.z;
    float yaw = atan2f(dx, dz) * 180.f / M_PI;
    float pitch = atan2f(dy, sqrtf(dx*dx + dz*dz)) * 180.f / M_PI;
    Vec3 ang{ pitch, yaw, 0.f };
    set_euler((void*)camTr, ang);
    LOGI("aim -> depth %.1f hp %d", bestP->depth, bestP->hp);
}

// ===================== ТРИГГЕРБОТ (bvo через klb) =====================
static void triggerbot_step() {
    if (!cfg.triggerbot) return;
    ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    for (const auto& p : g_esp_players) {
        float d = sqrtf((p.screen.x - center.x)*(p.screen.x - center.x) +
                        (p.screen.y - center.y)*(p.screen.y - center.y));
        if (d > cfg.trigger_fov) continue;
        uintptr_t local = g_local_cxw ? g_local_cxw : p.obj;
        uintptr_t bvo = find_bvo_for(local);
        if (!bvo) { LOGI("bvo not found for %p", (void*)local); return; }
        LOGI("bvo found at %p, shooting", (void*)bvo);
        trigger_shoot(bvo);
        return;
    }
}

// ===================== МЕНЮ =====================
static bool g_menu_open = true;

static void render_menu() {
    if (ImGui::Button(g_menu_open ? "RaveCheat [X]" : "RaveCheat", ImVec2(160, 55)))
        g_menu_open = !g_menu_open;
    if (!g_menu_open) return;

    ImGui::SetNextWindowSize(ImVec2(680, 480), ImGuiCond_FirstUseEver);
    ImGui::Begin("RaveCheat | 1.2.0 [no-root]", &g_menu_open, ImGuiWindowFlags_NoCollapse);
    if (ImGui::BeginTabBar("tabs")) {
        if (ImGui::BeginTabItem("ESP")) {
            ImGui::Checkbox("ESP", &cfg.esp_enabled);
            ImGui::Checkbox("Box", &cfg.esp_box); ImGui::SameLine();
            ImGui::Checkbox("HP", &cfg.esp_health); ImGui::SameLine();
            ImGui::Checkbox("Armor", &cfg.esp_armor); ImGui::SameLine();
            ImGui::Checkbox("Team", &cfg.esp_team);
            ImGui::Checkbox("Name/Dist", &cfg.esp_name); ImGui::SameLine();
            ImGui::Checkbox("Snapline", &cfg.esp_snapline); ImGui::SameLine();
            ImGui::Checkbox("FOV", &cfg.esp_fov);
            ImGui::ColorEdit4("Box Color", cfg.box_color);
            ImGui::ColorEdit4("Team Color", cfg.team_color);
            ImGui::SliderFloat("Thickness", &cfg.box_thick, 1.0f, 4.0f);
            ImGui::Text("Players: %zu", g_esp_players.size());
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Aimbot")) {
            ImGui::Checkbox("Aimbot", &cfg.aimbot);
            ImGui::Checkbox("Head only", &cfg.aim_head);
            ImGui::SliderFloat("FOV", &cfg.aim_fov, 20.0f, 400.0f);
            ImGui::SliderFloat("Smooth", &cfg.aim_smooth, 1.0f, 20.0f);
            ImGui::Checkbox("Auto-fire", &cfg.aim_auto_fire);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Trigger")) {
            ImGui::Checkbox("Triggerbot", &cfg.triggerbot);
            ImGui::SliderInt("Delay ms", &cfg.trigger_delay, 0, 200);
            ImGui::SliderFloat("FOV", &cfg.trigger_fov, 5.0f, 100.0f);
            ImGui::Combo("Hitbox", &cfg.trigger_hitbox, "Head\0Body\0Any\0");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Fix")) {
            ImGui::Text("ydk HP off:   +0x%X", cfg.hp_off);
            ImGui::Text("ydk Armor off:+0x%X", cfg.armor_off);
            ImGui::Text("ydk Team off: +0x%X", cfg.team_off);
            ImGui::TextWrapped("Offsets resolved automatically via IL2CPP FieldInfo.");
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

// ===================== ХУК eglSwapBuffers =====================
static bool g_imgui_init = false;
static ANativeWindow* g_window = nullptr;
using SwapBuffers_t = int (*)(EGLDisplay, EGLSurface);
static SwapBuffers_t g_orig_swap = nullptr;

static int my_eglSwapBuffers(EGLDisplay dpy, EGLSurface surf) {
    if (!g_imgui_init) {
        EGLint native_win = 0;
        eglQuerySurface(dpy, surf, 0x305B, &native_win);
        g_window = (ANativeWindow*)native_win;
        if (g_window) {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGui::GetStyle().ScaleAllSizes(1.6f);
            ImGui::GetIO().FontGlobalScale = 1.6f;
            ImGui_ImplAndroid_Init(g_window);
            ImGui_ImplOpenGL3_Init("#version 300 es");
            g_imgui_init = true;
            LOGI("ImGui initialized");
        }
    }
    if (g_imgui_init) {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplAndroid_NewFrame();
        ImGui::NewFrame();
        if (cfg.esp_enabled && g_unity_base) update_esp();
        draw_esp();
        aimbot_step();
        triggerbot_step();
        render_menu();
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
    return g_orig_swap(dpy, surf);
}

static int hook_got_egl() {
    struct HookCtx { uintptr_t found_orig = 0; int patched = 0; };
    HookCtx hc;
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        HookCtx* ctx = (HookCtx*)data;
        if (!info->dlpi_name || !strstr(info->dlpi_name, ".so")) return 0;
        const Elf64_Dyn* dyn = nullptr;
        for (int i = 0; i < info->dlpi_phnum; i++)
            if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
                dyn = (const Elf64_Dyn*)(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
                break;
            }
        if (!dyn) return 0;
        uintptr_t jmprel=0, pltrelsz=0, strtab=0, symtab=0;
        for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) {
            if (d->d_tag == DT_JMPREL)  jmprel  = info->dlpi_addr + d->d_un.d_ptr;
            if (d->d_tag == DT_PLTRELSZ) pltrelsz= d->d_un.d_val;
            if (d->d_tag == DT_STRTAB)  strtab  = info->dlpi_addr + d->d_un.d_ptr;
            if (d->d_tag == DT_SYMTAB)  symtab  = info->dlpi_addr + d->d_un.d_ptr;
        }
        if (!jmprel || !pltrelsz || !strtab || !symtab) return 0;
        size_t count = pltrelsz / sizeof(Elf64_Rela);
        for (size_t i = 0; i < count; i++) {
            const Elf64_Rela* rel = (const Elf64_Rela*)(jmprel + i * sizeof(Elf64_Rela));
            uint32_t sym_idx = ELF64_R_SYM(rel->r_info);
            const Elf64_Sym* sym = (const Elf64_Sym*)(symtab + sym_idx * sizeof(Elf64_Sym));
            const char* sname = (const char*)(strtab + sym->st_name);
            if (strcmp(sname, "eglSwapBuffers") == 0) {
                uintptr_t* got_entry = (uintptr_t*)(info->dlpi_addr + rel->r_offset);
                if (!ctx->found_orig) ctx->found_orig = *got_entry;
                uintptr_t page = (uintptr_t)got_entry & ~(uintptr_t)4095;
                mprotect((void*)page, 4096, PROT_READ | PROT_WRITE);
                *got_entry = (uintptr_t)&my_eglSwapBuffers;
                ctx->patched++;
            }
        }
        return 0;
       }, &hc);
    if (hc.found_orig && hc.patched > 0) {
        g_orig_swap = (SwapBuffers_t)hc.found_orig;
        LOGI("eglSwapBuffers hooked in %d modules", hc.patched);
        return 1;
    }
    return 0;
}

// ===================== ТОЧКА ВХОДА =====================
static void* init_thread(void*) {
    for (int i = 0; i < 60; i++) {
        g_unity_base = find_libunity();
        if (g_unity_base && hook_got_egl()) { g_running = true; return nullptr; }
        usleep(500000);
    }
    while (!g_running) {
        if (hook_got_egl()) { g_running = true; break; }
        usleep(1000000);
    }
    return nullptr;
}

__attribute__((constructor))
static void on_load() {
    LOGI("libravecheat.so loaded");
    pthread_t t;
    pthread_create(&t, nullptr, init_thread, nullptr);
    pthread_detach(t);
}

extern "C" JNIEXPORT void JNICALL
Java_com_ravecheat_loader_Loader_nativeTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    if (!g_imgui_init) return;
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(x, y);
    if (action == 0) io.AddMouseButtonEvent(0, true);
    else if (action == 1) { io.AddMouseButtonEvent(0, false); io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); }
}
