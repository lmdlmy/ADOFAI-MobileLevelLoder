#include "local_chart_key.hpp"
#include "bindings.hpp"
#include "game.hpp"
#include "renderfix.hpp"
#include "hooks.hpp"
#include "input.hpp"
#include "il2cpp.hpp"
#include "util.hpp"
#include <atomic>
#include <string.h>
#include <time.h>

static uint64_t monotonic_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}


// Chart commands and scene callbacks run on UnityMain. Retries retain
// the request number and increment the play attempt.
static unsigned request_seq, active_request, attempt;
static uint64_t requested_ms;
static bool key_reported;

static void report_stage(const char* stage, uint64_t start, bool ok, const void* status) {
    int32_t result = -1;
    if (status) memcpy(&result, status, sizeof(result));
    const auto now = monotonic_ms();
    log_line(ok ? LOG_INFO : LOG_ERROR,
             "chart #%u.%u %s ok=%d result=%d stage_ms=%llu since_request_ms=%llu",
             active_request, attempt, stage, int(ok), result,
             (unsigned long long)(now-start), (unsigned long long)(now-requested_ms));
}

uint64_t g_il2cpp_base = 0;

typedef void* (*pfn_get_controller)(void);
typedef bool  (*pfn_get_paused)(void* self);
typedef bool  (*pfn_is_scn_game)(void);
typedef void  (*pfn_load_custom)(void* self, Il2CppString* path, Il2CppString* id, bool fromBundle);

static pfn_get_controller  fn_get_controller;
static pfn_get_paused      fn_get_paused;
static pfn_is_scn_game     fn_is_scn_game;
static pfn_load_custom     fn_load_custom;

// GCS class statics
static Il2CppClass*  cls_gcs = nullptr;
static FieldInfo*    fld_customLevelIndex = nullptr;   // int32
static FieldInfo*    fld_customLevelPaths = nullptr;   // string[]
static FieldInfo*    fld_internalLevelName = nullptr;  // string
static FieldInfo*    fld_customLevelId = nullptr;      // string
static FieldInfo*    fld_sceneToLoad = nullptr;        // string
static FieldInfo*    fld_useNoFail = nullptr;          // bool
static FieldInfo*    fld_difficulty = nullptr;         // int32 (Difficulty enum)

// methods invoked via il2cpp_runtime_invoke (safe: managed exceptions are
// returned instead of unwinding through our statically-linked libc++abi)
static const MethodInfo* m_TogglePauseGame = nullptr;   // ()

static FieldInfo *scene_data, *scene_path, *scene_song_key, *controller_no_fail;

static void* scene_ref(const void* scene, FieldInfo* field) {
    void* value = nullptr;
    if (scene && field)
        il2cpp.field_get_value((Il2CppObject*)scene, field, &value);
    return value;
}

static std::atomic<bool> g_ready{false};
static bool g_paused_by_us = false;
static std::atomic<Il2CppString*> g_loader_level_path{nullptr};

bool game_prepare_bindings() {
    if (g_ready) return true;
    if (!il2cpp_resolve()) return false;

    Il2CppClass* ctrl = il2cpp_find_class("Assembly-CSharp", "", "scrController");
    if (!ctrl) return false;
    cls_gcs = il2cpp_find_class("Assembly-CSharp", "", "GCS");
    if (!cls_gcs) return false;

    fld_customLevelIndex   = il2cpp.class_get_field_from_name(cls_gcs, "customLevelIndex");
    fld_customLevelPaths   = il2cpp.class_get_field_from_name(cls_gcs, "customLevelPaths");
    fld_internalLevelName  = il2cpp.class_get_field_from_name(cls_gcs, "internalLevelName");
    fld_customLevelId      = il2cpp.class_get_field_from_name(cls_gcs, "customLevelId");
    fld_sceneToLoad        = il2cpp.class_get_field_from_name(cls_gcs, "sceneToLoad");
    fld_useNoFail          = il2cpp.class_get_field_from_name(cls_gcs, "useNoFail");
    fld_difficulty         = il2cpp.class_get_field_from_name(cls_gcs, "difficulty");
    using binding::field_matches;
    if (!field_matches(fld_customLevelIndex,"System.Int32",true) ||
        !field_matches(fld_customLevelPaths,"System.String[]",true) ||
        !field_matches(fld_internalLevelName,"System.String",true) ||
        !field_matches(fld_customLevelId,"System.String",true) ||
        !field_matches(fld_sceneToLoad,"System.String",true)) {
        LOGE("game: GCS chart fields incompatible");
        return false;
    }
    if (!field_matches(fld_useNoFail,"System.Boolean",true)) fld_useNoFail = nullptr;
    if (profile::active == profile::Build::Unknown &&
        !field_matches(fld_difficulty,"Difficulty",true) &&
        !field_matches(fld_difficulty,"ADOFAI.Difficulty",true))
        fld_difficulty = nullptr;

    auto* scene = il2cpp_find_class("Assembly-CSharp", "", "scnGame");
    if (!scene) return false;
    scene_data = il2cpp.class_get_field_from_name(scene, "levelData");
    scene_path = il2cpp.class_get_field_from_name(scene, "levelPath");
    scene_song_key = il2cpp.class_get_field_from_name(scene, "currentSongKey");
    controller_no_fail = il2cpp.class_get_field_from_name(ctrl, "noFail");
    if (!field_matches(controller_no_fail,"System.Boolean",false)) controller_no_fail = nullptr;
    if (!field_matches(scene_path,"System.String",false)) scene_path = nullptr;
    if (!field_matches(scene_data,"ADOFAI.LevelData",false) ||
        !field_matches(scene_song_key,"System.String",false)) {
        LOGE("game: required scnGame fields missing");
        return false;
    }


    m_TogglePauseGame = il2cpp.class_get_method_from_name(ctrl, "TogglePauseGame", 0);


    fn_get_controller = (pfn_get_controller)(binding::scrController_get_instance);
    fn_get_paused     = (pfn_get_paused)(binding::scrController_get_paused);
    fn_is_scn_game    = (pfn_is_scn_game)(binding::ADOBase_get_isScnGame);
    fn_load_custom    = (pfn_load_custom)(binding::scrController_LoadCustomLevel);

    g_ready = true;
    LOGI("game: bindings resolved (GCS=%p scrController=%p)", (void*)cls_gcs, (void*)ctrl);
    return true;
}

bool game_init() {
    return game_ready();
}

bool game_ready() { return binding::charts.load() && g_ready.load(); }

static void set_int_field(FieldInfo* f, int32_t v) {
    il2cpp.field_static_set_value(f, &v);
}
static void set_string_field(FieldInfo* field, Il2CppString* value) {
    // This Unity build's reference setter stores the argument as-is, including
    // nullptr. Taking the address of a local would put a stack pointer in GCS.
    il2cpp.field_static_set_value(field, value);
}

bool game_load_level(const char* level_path) {
    const unsigned id = ++request_seq;
    const auto start = monotonic_ms();
    if (!game_init()) { LOGE("chart #%u unavailable", id); return false; }
    if (profile::active != profile::Build::Unknown) renderfix_install();   // in case the first attempt ran before the class existed
    if (!level_path || !level_path[0]) { LOGE("chart #%u empty path",id); return false; }
    const char* leaf = strrchr(level_path, '/');
    LOGI("chart #%u request file=%s", id, leaf ? leaf+1 : level_path);

    void* controller = fn_get_controller();
    if (!controller) { LOGE("chart #%u no scrController instance", id); return false; }

    Il2CppString* path = il2cpp.string_new(level_path);
    Il2CppString* scene = il2cpp.string_new("scnGame");
    if (!path || !scene) {
        LOGE("chart #%u cannot allocate path or scene name",id);
        return false;
    }

    // PC leftover state that must be sane before entering scnGame:
    //  - GCS.customLevelIndex = 0
    //  - GCS.internalLevelName = levelPath  (non-null so the game's save system
    //    records a valid string instead of null; the internal-level branches
    //    are neutralized by our get_isInternalLevel hook instead)
    //  - GCS.customLevelId = null
    //  - GCS.sceneToLoad = "scnGame"    (LoadTargetScene loads it after the wipe)
    set_int_field(fld_customLevelIndex, 0);
    set_string_field(fld_internalLevelName, path);
    set_string_field(fld_customLevelId, nullptr);
    set_string_field(fld_sceneToLoad, scene);

    // scrController.LoadCustomLevel sets GCS.customLevelPaths=[path] and
    // triggers StartLoadingScene -> wipe -> scnGame -> LoadAndPlayLevel.
    // Called DIRECTLY via its native address (verified signature:
    // void LoadCustomLevel(this, string path, string id, bool fromBundle)):
    // the bool goes in w3, no boxing needed. (il2cpp_value_box proved
    // unreliable on this device/ROM.)
    active_request = id;
    requested_ms = start;
    attempt = 0;
    key_reported = false;
    g_loader_level_path.store(path);
    fn_load_custom(controller, path, nullptr, false);
    LOGI("chart #%u LoadCustomLevel returned dispatch_ms=%llu", id, (unsigned long long)(monotonic_ms()-start));
    return true;
}

bool game_in_gameplay_scene() {
    if (!game_init()) return false;
    return fn_is_scn_game();
}

// Native autoplay for custom levels. The render thread publishes only the
// preference; the game thread owns the current level and the managed flag.

static std::atomic<bool> g_autoplay_requested{false};
static bool g_autoplay_custom_level = false;
static bool g_autoplay_applied = false;
static bool g_previous_auto = false;

static bool game_custom_pending(); // defined with the level-load hooks below

void game_set_custom_autoplay(bool on) {
    g_autoplay_requested.store(on);
}

static void set_native_autoplay(bool on) {
    using GetAuto = bool (*)(const MethodInfo*);
    using SetAuto = void (*)(bool, const MethodInfo*);
    auto get_auto = reinterpret_cast<GetAuto>(binding::RDC_get_auto);
    auto set_auto = reinterpret_cast<SetAuto>(binding::RDC_set_auto);
    if (!get_auto || !set_auto) return;
    if (on) {
        if (!g_autoplay_applied) g_previous_auto = get_auto(nullptr);
        set_auto(true, nullptr);
    } else if (g_autoplay_applied) {
        set_auto(g_previous_auto, nullptr);
    }
    if (on != g_autoplay_applied)
        LOGI("chart #%u.%u autoplay=%s previous=%d", active_request,attempt,
             on ? "on" : "restored",int(g_previous_auto));
    g_autoplay_applied = on;
}

static void end_custom_autoplay() {
    g_autoplay_custom_level = false;
    set_native_autoplay(false);
}

using AnyValidInput = bool (*)(void*, const MethodInfo*);
static AnyValidInput orig_any_valid_input = nullptr;

static bool hk_any_valid_input(void* self, const MethodInfo* method) {
    // Satisfy only the initial start prompt. Other callers handle gameplay
    // and retry input and must continue to read the player's actual taps.
    auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    if (caller == binding::WaitForStart_after_input &&
        g_autoplay_applied && g_autoplay_requested.load() && !input_ui_open()) {
        void* controller = fn_get_controller();
        if (controller && !fn_get_paused(controller)) return true;
    }
    return orig_any_valid_input(self, method);
}

// ------------------------------------------------------------------ NoFail / difficulty

static bool g_queued_no_fail = false;
static bool g_queued_goto_menu_fwd = false; // (see definition below)
static bool g_queued_no_fail_val = false;
static bool g_queued_diff = false;
static int  g_queued_diff_val = 0;
static bool g_queued_quit = false;
static std::atomic<DebugMenuStatus> g_debug_menu{DebugMenuStatus::Idle};

void game_queue_open_debug_menu() {
    g_debug_menu.store(DebugMenuStatus::Pending);
}

DebugMenuStatus game_poll_debug_menu() {
    const auto status = g_debug_menu.load();
    if (status == DebugMenuStatus::Opened) g_debug_menu.store(DebugMenuStatus::Idle);
    return status;
}

static DebugMenuStatus open_debug_menu() {
    if (fn_is_scn_game()) return DebugMenuStatus::RequiresMainMenu;
    if (!il2cpp.type_get_object) return DebugMenuStatus::Unavailable;
    auto* menu_class = il2cpp_find_class("Assembly-CSharp", "MobileMenu", "MobileMenuDebug");
    auto* object_class = il2cpp_find_class("UnityEngine.CoreModule", "UnityEngine", "Object");
    if (!menu_class || !object_class) return DebugMenuStatus::Unavailable;

    const auto* enable = il2cpp.class_get_method_from_name(menu_class, "EnableDebug", 0);
    const auto* find = il2cpp.class_get_method_from_name(object_class, "FindObjectOfType", 2);
    if (!enable || !find) return DebugMenuStatus::Unavailable;
    auto* type = il2cpp.type_get_object(il2cpp.class_get_type(menu_class));
    if (!type) return DebugMenuStatus::Unavailable;

    // Find the current scene's active component afresh. FindObjectOfType takes
    // a managed System.Type and a Boolean includeInactive.
    bool include_inactive = false;
    void* params[] = {type, &include_inactive};
    Il2CppException* exception = nullptr;
    auto* menu = il2cpp.runtime_invoke(find, nullptr, params, &exception);
    if (exception) {
        LOGE("game: finding MobileMenuDebug threw");
        return DebugMenuStatus::Unavailable;
    }
    if (!menu) return DebugMenuStatus::RequiresMainMenu;

    il2cpp.runtime_invoke(enable, menu, nullptr, &exception);
    if (exception) {
        LOGE("game: MobileMenuDebug.EnableDebug threw");
        return DebugMenuStatus::Unavailable;
    }
    return DebugMenuStatus::Opened;
}

bool game_set_no_fail(bool on) {
    g_queued_no_fail = true;
    g_queued_no_fail_val = on;
    return true;
}

bool game_set_difficulty(int level) {
    if (level < 0 || level > 2) return false;
    g_queued_diff = true;
    g_queued_diff_val = level;
    return true;
}

void game_apply_queued_options() {
    if (g_autoplay_custom_level && (!fn_is_scn_game() || !game_custom_pending())) {
        end_custom_autoplay();
    }
    if (g_autoplay_custom_level) {
        bool on = g_autoplay_requested.load();
        if (on != g_autoplay_applied) set_native_autoplay(on);
    }
    if (g_queued_no_fail) {
        g_queued_no_fail = false;
        if (fld_useNoFail) {
            bool b = g_queued_no_fail_val;
            il2cpp.field_static_set_value(fld_useNoFail, &b);
            // mirror into the live controller so mid-run changes apply
            void* controller = fn_get_controller();
            if (controller && controller_no_fail)
                il2cpp.field_set_value((Il2CppObject*)controller, controller_no_fail, &b);
            LOGI("game: noFail set to %d", b ? 1 : 0);
        }
    }
    if (g_queued_diff) {
        g_queued_diff = false;
        if (fld_difficulty) {
            int32_t d = g_queued_diff_val;
            il2cpp.field_static_set_value(fld_difficulty, &d);
            LOGI("game: difficulty set to %d", d);
        }
    }
    if (g_queued_quit) {
        g_queued_quit = false;
        end_custom_autoplay();
        // clear the custom-level state so scnGame won't restart the level
        g_loader_level_path.store(nullptr);
        if (g_ready) {
            il2cpp.field_static_set_value(fld_customLevelPaths, nullptr);
            set_string_field(fld_internalLevelName, nullptr);
        }
        // load the mobile main menu directly (our own clean quit path)
        typedef void (*pfn_ls)(void*);
        ((pfn_ls)(binding::SceneManager_LS1))(il2cpp.string_new("scnMobileMenu"));
        LOGI("chart #%u quit to mobile menu issued",active_request);
        active_request = 0;
    }
    if (g_queued_goto_menu_fwd) {
        g_queued_goto_menu_fwd = false;
        // Do NOT use ADOBase.GoToLevelSelect(): its DOTween.KillAll() walks
        // (and kills) every tween and trips the corrupted-string path -> crash.
        // Clear the custom-level state and load the menu scene directly.
        g_loader_level_path.store(nullptr);
        if (g_ready) {
            il2cpp.field_static_set_value(fld_customLevelPaths, nullptr);
            set_string_field(fld_internalLevelName, nullptr);
        }
        LOGI("chart #%u deferred menu load",active_request);
        active_request = 0;
        ((void (*)(void*))(binding::SceneManager_LS1))(il2cpp.string_new("scnMobileMenu"));
    }
    if (g_debug_menu.load() == DebugMenuStatus::Pending) {
        g_debug_menu.store(open_debug_menu());
    }
}

void game_queue_quit_to_mobile_menu() {
    g_queued_quit = true;
}

bool game_get_no_fail() {
    if (!g_ready || !fld_useNoFail) return false;
    bool b = false;
    il2cpp.field_static_get_value(fld_useNoFail, &b);
    return b;
}

int game_get_difficulty() {
    if (!g_ready || !fld_difficulty) return 1;
    int32_t d = 1;
    il2cpp.field_static_get_value(fld_difficulty, &d);
    return d;
}

bool game_pause_for_overlay() {
    if (!game_init() || !m_TogglePauseGame) return false;
    if (g_paused_by_us) return true;
    void* controller = fn_get_controller();
    if (!controller) return false; // no gameplay scene (menu)
    if (fn_get_paused(controller)) return false;
    Il2CppException* exc = nullptr;
    il2cpp.runtime_invoke(m_TogglePauseGame, controller, nullptr, &exc);
    if (exc) {
        LOGE("game: TogglePauseGame threw");
        return false;
    }
    g_paused_by_us = true;
    LOGI("game: paused for overlay");
    return true;
}

void game_resume_overlay_pause() {
    if (!g_paused_by_us) return;
    if (!game_init()) { g_paused_by_us = false; return; }
    void* controller = fn_get_controller();
    if (controller && fn_get_paused(controller)) {
        Il2CppException* exc = nullptr;
        il2cpp.runtime_invoke(m_TogglePauseGame, controller, nullptr, &exc);
        LOGI("game: resumed after overlay close");
    }
    g_paused_by_us = false;
}

// ------------------------------------------------------------------ diagnostics
// Safety fuses (silent in release builds).


typedef void* (*pfn_string_new_size)(int len);
static pfn_string_new_size orig_string_new_size = nullptr;

extern "C" void* hk_string_new_size_c(int len) {
    // Fuse: a corrupted (negative) string length must not reach the
    // allocator (this il2cpp build crashes on it). Clamp negative lengths;
    // large positive lengths are legitimate (multi-MB JSON strings).
    if (len < 0) len = 64;
    return orig_string_new_size(len);
}

static void game_install_diag_hooks() {
    if (!g_il2cpp_base) return;
    hook_bind(orig_string_new_size,
        (void*)(binding::string_new_size), (void*)&hk_string_new_size_c);
}

// string.Concat(str0,str1,str2,str3) - one of its args is a dangling string
// during custom level loading. Log the caller + args to find the source.

typedef void* (*pfn_concat4)(void* s0, void* s1, void* s2, void* s3);
static pfn_concat4 orig_concat4 = nullptr;
static Il2CppString* g_empty_string = nullptr;

// A stack-like pointer passed as a managed string: the il2cpp codegen bug in
// TextureManager.LoadTexture passes &localString instead of the string.
static bool stack_like(void* p) {
    uintptr_t u = (uintptr_t)p;
    uintptr_t sp = (uintptr_t)__builtin_frame_address(0);
    return (u > sp - 8u * 1024 * 1024) && (u < sp + 8u * 1024 * 1024);
}

// GC heap-ish pointer range (observed heap: 0x7000000000-0x7400000000)
static bool heap_like(void* p) {
    uintptr_t u = (uintptr_t)p;
    return u > 0x6000000000ULL && u < 0x7600000000ULL;
}

static bool string_looks_bad(void* s); // defined below

// Resolve a possibly-mispassed string argument: if it is a stack address
// (a pointer to a local string VARIABLE), dereference it to the real string.
// Returns nullptr if it cannot be resolved safely.
static void* resolve_string_arg(void* p) {
    if (!p) return nullptr;
    if (stack_like(p)) {
        void* real = *(void**)p;
        if (heap_like(real) && !string_looks_bad(real)) return real;
        return nullptr;
    }
    return p;
}

// string.Split(char separator, options) - the same codegen bug hits it: the
// string argument can be a stack address. Fix it the same way.

typedef void* (*pfn_split)(void* str, int32_t sep, int32_t options);
static pfn_split orig_split = nullptr;

extern "C" void* hk_split_c(void* str, int32_t sep, int32_t options) {
    if (game_custom_pending()) {
        if (!g_empty_string) g_empty_string = il2cpp.string_new("");
        str = resolve_string_arg(str);
        if (!str) str = g_empty_string;
    }
    return orig_split(str, sep, options);
}

// string.Concat overloads: all of them can receive the mis-passed stack
// pointer (il2cpp codegen bug) - fix every overload.

typedef void* (*pfn_concat2)(void* a, void* b);
typedef void* (*pfn_concat3)(void* a, void* b, void* c);
static pfn_concat2 orig_concat2 = nullptr;
static pfn_concat3 orig_concat3 = nullptr;

extern "C" void* hk_concat2_c(void* a, void* b) {
    if (game_custom_pending()) {
        if (!g_empty_string) g_empty_string = il2cpp.string_new("");
        a = resolve_string_arg(a); if (!a) a = g_empty_string;
        b = resolve_string_arg(b); if (!b) b = g_empty_string;
    }
    return orig_concat2(a, b);
}

extern "C" void* hk_concat3_c(void* a, void* b, void* c) {
    if (game_custom_pending()) {
        if (!g_empty_string) g_empty_string = il2cpp.string_new("");
        a = resolve_string_arg(a); if (!a) a = g_empty_string;
        b = resolve_string_arg(b); if (!b) b = g_empty_string;
        c = resolve_string_arg(c); if (!c) c = g_empty_string;
    }
    return orig_concat3(a, b, c);
}

extern "C" void* hk_concat4_c(void* s0, void* s1, void* s2, void* s3) {
    if (game_custom_pending()) {
        s0 = resolve_string_arg(s0); if (!s0) s0 = g_empty_string;
        s1 = resolve_string_arg(s1); if (!s1) s1 = g_empty_string;
        s2 = resolve_string_arg(s2); if (!s2) s2 = g_empty_string;
        s3 = resolve_string_arg(s3); if (!s3) s3 = g_empty_string;
        // lazy init of the empty string (game thread)
        if (!g_empty_string) g_empty_string = il2cpp.string_new("");
    }
    return orig_concat4(s0, s1, s2, s3);
}

// TextureManager.LoadTexture / LoadNewSprite receive a dangling filePath
// (async UniTask path captures a span over a collected temporary string -
// a PC-leftover bug exposed by mobile GC timing). Validate the string and
// skip the load when it is corrupted.

// LoadTexture(string filePath, out LoadResult status, int maxSideSize) -> Texture2D
typedef void* (*pfn_loadtexture)(void* filePath, void* status, int32_t maxSide);
// LoadNewSprite(string filePath, out LoadResult status, float ppu, SpriteMeshType type) -> Sprite
typedef void* (*pfn_loadsprite)(void* filePath, void* status, float ppu, int32_t type);
static pfn_loadtexture orig_loadtexture = nullptr;
static pfn_loadsprite  orig_loadsprite = nullptr;

static void* g_texture_path = nullptr; // set only while LoadTexture executes

// Absolute file path detection: real filesystem paths start with '/'.
static bool looks_file_path(void* s) {
    if (!s) return false;
    int32_t len = *(int32_t*)((uint8_t*)s + 0x10);
    if (len < 2 || len > 0x400000) return false;
    const uint16_t* chars = (const uint16_t*)((uint8_t*)s + 0x14);
    return chars[0] == '/';
}

// Temporarily null GCS.internalLevelName so LoadTexture takes the PC
// custom-level path (plain file loading, no sprite-metadata rebuild).
// Restores the value afterwards.
//
static void* g_saved_internal_name = nullptr;

static void begin_texture_load_window(void* filePath) {
    if (!looks_file_path(filePath)) return; // internal/resource sprites unaffected
    if (!g_ready || !cls_gcs) return;
    il2cpp.field_static_get_value(fld_internalLevelName, &g_saved_internal_name);
    set_string_field(fld_internalLevelName, nullptr);
}
static void end_texture_load_window() {
    if (!g_saved_internal_name) return;
    il2cpp.field_static_set_value(fld_internalLevelName, g_saved_internal_name);
    g_saved_internal_name = nullptr;
}

static bool string_looks_bad(void* s) {
    if (!s) return true;
    int32_t len = *(int32_t*)((uint8_t*)s + 0x10);
    return (len < 0 || len > 0x400000);
}

extern "C" void* hk_LoadTexture_c(void* filePath, void* status, int32_t maxSide) {
    if (game_custom_pending()) {
        filePath = resolve_string_arg(filePath);
        if (!filePath || string_looks_bad(filePath)) {
            // signal an error result (LoadResult.Error = 3) and return null
            if (status) *(int32_t*)status = 3;
            return nullptr;
        }
        // log what is being loaded (content of the resolved path)
        g_texture_path = filePath; // guard window for the path substitution
        begin_texture_load_window(filePath);
        void* result = orig_loadtexture(filePath, status, maxSide);
        end_texture_load_window();
        g_texture_path = nullptr;
        return result;
    }
    return orig_loadtexture(filePath, status, maxSide);
}

extern "C" void* hk_LoadNewSprite_c(void* filePath, void* status, float ppu, int32_t type) {
    if (game_custom_pending()) {
        filePath = resolve_string_arg(filePath);
        if (!filePath || string_looks_bad(filePath)) {
            if (status) *(int32_t*)status = 3;
            return nullptr;
        }
        begin_texture_load_window(filePath);
        void* r = orig_loadsprite(filePath, status, ppu, type);
        end_texture_load_window();
        return r;
    }
    return orig_loadsprite(filePath, status, ppu, type);
}

// LoadTexture rebuilds the texture path from GCS.internalLevelName (PC logic:
// internal levels live in world folders). We set internalLevelName to the
// level path, so the rebuilt path is garbage -> RDFile.Exists fails ->
// MissingFile. Fix: while LoadTexture runs, substitute the ORIGINAL path in
// RDFile.Exists / RDFile.ReadAllBytes. Additionally force the Exists-failure
// branch to fall through (the ReadAllBytes hook substitutes the path anyway).

typedef bool (*pfn_exists)(void* path);
typedef void* (*pfn_readallbytes)(void* path, void* status);
static pfn_exists orig_rd_exists = nullptr;
static pfn_readallbytes orig_rd_readall = nullptr;

extern "C" bool hk_RDFile_Exists_c(void* path) {
    if (g_texture_path && path != g_texture_path) path = g_texture_path;
    return orig_rd_exists(path);
}

extern "C" void* hk_RDFile_ReadAllBytes_c(void* path, void* status) {
    if (g_texture_path && path != g_texture_path) path = g_texture_path;
    return orig_rd_readall(path, status);
}

// Difficulty UI: for custom levels force ShowAll so the bottom-right
// difficulty indicator appears (PC behavior the mobile build skips).

typedef int32_t (*pfn_difmode)(float bpm);
static pfn_difmode  orig_difmode = nullptr;

extern "C" int32_t hk_DetermineDifficultyUIMode_c(float bpm) {
    if (game_custom_pending()) return 3; // ShowAll
    return orig_difmode(bpm);
}



// ---------------------------------------------------------------- scnCLS fix
// QuitToMainMenu / Portal.CustomLevelsScene / LoadAndPlayLevel's failure path
// all load the PC-only "scnCLS" scene (absent from the mobile build) through
// SceneManager, which throws and breaks the transition. Intercept the 5
// name-based load overloads and route to the game's own
// ADOBase.GoToLevelSelect() (it uses GCNS.sceneLevelSelect, which ADOStartup
// rewrites to "scnMobileMenu" on mobile - no managed string needed).

typedef void    (*pfn_ls1)(void* name);
typedef void    (*pfn_ls2)(void* name, int32_t mode);
typedef int32_t (*pfn_ls3)(void* name, int32_t mode, int32_t phys);
typedef void*   (*pfn_lsa1)(void* name);
typedef void*   (*pfn_lsa2)(void* name, int32_t mode, int32_t phys);

static pfn_ls1  orig_ls1 = nullptr;
static pfn_ls2  orig_ls2 = nullptr;
static pfn_ls3  orig_ls3 = nullptr;
static pfn_lsa1 orig_lsa1 = nullptr;
static pfn_lsa2 orig_lsa2 = nullptr;

// case-insensitive compare with "scncls"
static bool scene_is_scncls(void* name) {
    if (!name) return false;
    int32_t len = *(int32_t*)((uint8_t*)name + 0x10);
    if (len != 6) return false;
    const uint16_t* c = (const uint16_t*)((uint8_t*)name + 0x14);
    static const char k[] = "scncls";
    for (int i = 0; i < 6; i++) {
        uint16_t ch = c[i];
        if (ch >= 'A' && ch <= 'Z') ch = (uint16_t)(ch + 32);
        if (ch != (uint16_t)(unsigned char)k[i]) return false;
    }
    return true;
}

// NOTE: ADOBase.GoToLevelSelect() calls DOTween.KillAll(). The scnCLS load
// happens inside a DOTween tween callback (the wipe transition), so calling
// it directly re-enters/kills the running tween -> crash. Queue it and run
// it from the main-thread action processor instead (next frame, outside the
// tween callback stack).
static void go_to_level_select() {
    end_custom_autoplay();
    g_queued_goto_menu_fwd = true;
    static uint64_t last = 0;
    uint64_t now = monotonic_ms();
    if (now - last >= 500) {
        last = now;
        LOGI("game: scnCLS intercepted -> queued GoToLevelSelect");
    }
}

extern "C" void hk_LS1_c(void* name) {
    if (game_ready() && scene_is_scncls(name)) { go_to_level_select(); return; }
    orig_ls1(name);
}
extern "C" void hk_LS2_c(void* name, int32_t mode) {
    if (game_ready() && scene_is_scncls(name)) { go_to_level_select(); return; }
    orig_ls2(name, mode);
}
extern "C" int32_t hk_LS3_c(void* name, int32_t mode, int32_t phys) {
    if (game_ready() && scene_is_scncls(name)) { go_to_level_select(); return 0; }
    return orig_ls3(name, mode, phys);
}
extern "C" void* hk_LSA1_c(void* name) {
    if (game_ready() && scene_is_scncls(name)) { go_to_level_select(); return nullptr; }
    return orig_lsa1(name);
}
extern "C" void* hk_LSA2_c(void* name, int32_t mode, int32_t phys) {
    if (game_ready() && scene_is_scncls(name)) { go_to_level_select(); return nullptr; }
    return orig_lsa2(name, mode, phys);
}

// ---------------------------------------------------------------- load hooks
// The game's LevelData.LoadLevel takes the INTERNAL-level branch (WorldData
// dictionary lookups keyed by the level path, path.Split('-'), ...) whenever
// ADOBase.get_isInternalLevel() == (GCS.internalLevelName != null). The game's
// own load pipeline keeps writing internalLevelName, so instead of fighting
// it we leave internalLevelName = levelPath (keeps the save system happy) and
// force get_isInternalLevel() to report FALSE whenever a custom level is
// pending. Entry hooks additionally swap in customLevelPaths[0] if a bogus
// path was passed.


// LoadCustomLevel installs a single-element array containing the exact
// managed string we pass in. An official level can still use scnGame.
static Il2CppString* loader_level_path() {
    auto* expected = g_loader_level_path.load();
    if (!game_ready() || !expected) return nullptr;
    void* paths = nullptr;
    il2cpp.field_static_get_value(fld_customLevelPaths, &paths);
    if (!paths) return nullptr;
    auto* array = static_cast<const uint8_t*>(paths);
    if (*reinterpret_cast<const uintptr_t*>(array + 0x18) != 1 ||
        *reinterpret_cast<Il2CppString* const*>(array + 0x20) != expected) return nullptr;

    Il2CppString* internal = nullptr;
    il2cpp.field_static_get_value(fld_internalLevelName, &internal);
    // Texture loading may temporarily clear the name. A different name
    // indicates another level, even if the previous array is still around.
    return !internal || internal == expected ? expected : nullptr;
}

static bool game_custom_pending() {
    return loader_level_path() != nullptr;
}

void* game_fix_level_path(void* path) {
    auto* expected = loader_level_path();
    if (expected && expected != path) {
        LOGI("game: level path swapped (%p -> %p)", path, static_cast<void*>(expected));
        return expected;
    }
    return path;
}

// scnGame.LoadAndPlayLevel(string levelPath) -> bool
typedef bool (*pfn_loadandplay)(void* self, void* path);
// scnGame.LoadLevel / LevelData.LoadLevel(string levelPath, out LoadResult) -> bool
typedef bool (*pfn_loadlevel2)(void* self, void* path, void* status);
// ADOBase.get_isInternalLevel() -> bool
typedef bool (*pfn_isinternal)(void);
// ADOFAI.LevelData.get_songFilename() -> string (instance)
typedef Il2CppString* (*pfn_get_song_filename)(void* self);

// RVA: public System.String ADOFAI.LevelData.get_songFilename(); // 0x24c5040

static pfn_loadandplay orig_loadandplay = nullptr;
static pfn_loadlevel2  orig_scngame_loadlevel = nullptr;
static pfn_loadlevel2  orig_leveldata_loadlevel = nullptr;
static pfn_isinternal  orig_get_isinternal = nullptr;

// On the custom-level path nothing ever sets scnGame.currentSongKey.
// ReloadSongCo loops on IsNullOrEmpty(currentSongKey) forever,
// reloading the song each iteration (memory explosion -> crash). Set it to
// the level's song filename after scnGame.LoadLevel finishes.
static void game_set_current_song_key(void* self) {
    if (!g_ready || !self) return;
    if (!game_custom_pending()) return;
    void* levelData = scene_ref(self, scene_data); // scnGame.levelData
    if (!levelData) return;
    Il2CppString* fn = ((pfn_get_song_filename)(binding::LevelData_get_songFilename))(levelData);
    if (!fn) {
        // no song setting: fall back to the level path (still non-empty)
        fn = (Il2CppString*)scene_ref(self, scene_path); // scnGame.levelPath
    }
    if (fn && !scene_ref(self, scene_song_key)) {
        il2cpp.field_set_value((Il2CppObject*)self, scene_song_key, fn); // scnGame.currentSongKey
        LOGI("game: currentSongKey set (len=%d)", fn->length);
    }
}

extern "C" bool hk_LoadAndPlayLevel_c(void* self, void* path) {
    const bool trace = active_request && game_custom_pending();
    const auto start = monotonic_ms();
    if (trace) {
        ++attempt;
        LOGI("chart #%u.%u LoadAndPlayLevel begin autoplay_requested=%d", active_request,
             attempt, int(g_autoplay_requested.load()));
    }
    g_autoplay_custom_level = game_custom_pending() && fn_is_scn_game();
    // The controller resets RDC.auto while the scene starts. Apply it here
    // before scnGame.Play reads it, including when the player retries a level.
    set_native_autoplay(g_autoplay_custom_level && g_autoplay_requested.load());
    bool r = orig_loadandplay(self, game_fix_level_path(path));
    if (trace) report_stage("LoadAndPlayLevel",start,r,nullptr);
    if (!r) end_custom_autoplay();
    game_set_current_song_key(self);
    return r;
}

extern "C" bool hk_LoadLevel_c(void* self, void* path, void* status) {
    const bool trace = active_request && game_custom_pending();
    const auto start = monotonic_ms();
    bool r = orig_scngame_loadlevel(self, game_fix_level_path(path), status);
    if (trace) report_stage("scnGame.LoadLevel",start,r,status);
    game_set_current_song_key(self);
    return r;
}

extern "C" bool hk_LevelData_LoadLevel_c(void* self, void* path, void* status) {
    const bool trace = active_request && game_custom_pending();
    const auto start = monotonic_ms();
    bool ok = orig_leveldata_loadlevel(self, game_fix_level_path(path), status);
    if (trace) report_stage("LevelData.LoadLevel",start,ok,status);
    return ok;
}

extern "C" bool hk_get_isInternalLevel_c() {
    bool r = orig_get_isinternal();
    if (r && game_custom_pending()) return false;
    return r;
}

// ADOBase.get_isDLCLevel / get_isBossLevel / get_isCLSBossLevel do
// WorldData.dict[scrController.currentWorldString] lookups; for custom levels
// currentWorldString is null on mobile -> ArgumentNullException("key").
// Custom levels are never DLC/boss levels, so short-circuit them to false.

typedef bool (*pfn_boolgetter)(void);
static pfn_boolgetter orig_get_isdlclevel = nullptr;
static pfn_boolgetter orig_get_isbosslevel = nullptr;
static pfn_boolgetter orig_get_isclsbosslevel = nullptr;
extern "C" bool hk_get_isDLCLevel_c() {
    if (game_custom_pending()) return false;
    return orig_get_isdlclevel();
}
extern "C" bool hk_get_isBossLevel_c() {
    if (game_custom_pending()) return false;
    return orig_get_isbosslevel();
}
extern "C" bool hk_get_isCLSBossLevel_c() {
    if (game_custom_pending()) return false;
    return orig_get_isclsbosslevel();
}

// Android 3.3.1: the native pause handler parses a numeric index in CLS
// mode. Loader sessions contain one chart, and the only valid index is zero.
using PauseLevelClick = void (*)(void*, Il2CppString*, bool, bool, const MethodInfo*);
using ManagedFlag = bool (*)(const MethodInfo*);
static PauseLevelClick orig_pause_level_click = nullptr;
static ManagedFlag fn_is_official_level = nullptr;

static bool loader_pause_index(const Il2CppString* level) {
    if (!level || level->length < 1 || level->length > 10) return false;
    for (int i = 0; i < level->length; ++i) {
        if (level->chars[i] != u'0') return false;
    }
    return true;
}

static void hk_pause_level_click(void* self, Il2CppString* level, bool ignore_restart,
                                 bool ignore_select, const MethodInfo* method) {
    if (game_custom_pending() && fn_is_scn_game() && !fn_is_official_level(nullptr) &&
        !loader_pause_index(level)) {
        LOGW("game: ignored an incompatible pause-menu level selection for a local chart");
        return;
    }
    orig_pause_level_click(self, level, ignore_restart, ignore_select, method);
}

using LanternsAction = void (*)(void*, const MethodInfo*);
using GetCustomScene = void* (*)(const MethodInfo*);
using LevelMetadata = Il2CppString* (*)(void*, const MethodInfo*);
static LanternsAction orig_lanterns_setup = nullptr;
static LanternsAction fn_lanterns_hide = nullptr;
static GetCustomScene fn_get_custom_scene = nullptr;
static LevelMetadata fn_get_artist = nullptr, fn_get_song = nullptr, fn_get_author = nullptr;

static bool has_text(const Il2CppString* text) {
    return text && text->length > 0;
}

// FinishCustomLevelLoading reads Hash before the endscreen exists.
// Only substitute a key for the exact Loader scene and its active LevelData.
static LevelMetadata orig_level_hash = nullptr;
static Il2CppString* hk_level_hash(void* self, const MethodInfo* method) {
    auto* path = loader_level_path();
    if (self && has_text(path) && fn_is_scn_game() && !fn_is_official_level(nullptr)) {
        auto* current = scene_ref(fn_get_custom_scene(nullptr), scene_data);
        if (current == self && local_chart::needs_key(self, current, false,
                has_text(fn_get_artist(self, nullptr)), has_text(fn_get_song(self, nullptr)),
                has_text(fn_get_author(self, nullptr)))) {
            char key[32];
            local_chart::make_key(path->chars, path->length, key);
            auto* result = il2cpp.string_new(key);
            if (result) {
                if (!key_reported) {
                    LOGI("chart #%u local chart key used for empty metadata",active_request);
                    key_reported = true;
                }
                return result;
            }
        }
    }
    return orig_level_hash(self, method);
}

static void hk_lanterns_setup(void* self, const MethodInfo* method) {
    if (game_custom_pending() && fn_is_scn_game() && !fn_is_official_level(nullptr)) {
        const auto* scene = static_cast<const uint8_t*>(fn_get_custom_scene(nullptr));
        void* level = scene_ref(scene, scene_data);
        // LevelData.Hash logs an error when all three metadata fields are
        // empty. The lanterns are optional for a local chart without a hash.
        if (!level || (!has_text(fn_get_artist(level, nullptr)) &&
                       !has_text(fn_get_song(level, nullptr)) &&
                       !has_text(fn_get_author(level, nullptr)))) {
            fn_lanterns_hide(self, nullptr);
            LOGI("game: hid endscreen lanterns for a local chart without hash metadata");
            return;
        }
    }
    orig_lanterns_setup(self, method);
}

bool game_install_load_level_hooks() {
    if (binding::charts) return true;
    if (!g_il2cpp_base) return false;

    game_install_diag_hooks();

    if (binding::AnyValidInputWasTriggered && binding::WaitForStart_after_input) {
        // The scoped start hook is optional. If installation fails, the
        // normal start prompt still works with native autoplay.
        hook_bind(orig_any_valid_input,
            reinterpret_cast<void*>(binding::AnyValidInputWasTriggered),
            reinterpret_cast<void*>(&hk_any_valid_input));
    }

    fn_is_official_level = reinterpret_cast<ManagedFlag>(binding::ADOBase_get_isOfficialLevel);
    fn_get_custom_scene = reinterpret_cast<GetCustomScene>(binding::ADOBase_get_customLevel);
    fn_get_artist = reinterpret_cast<LevelMetadata>(binding::LevelData_get_artist);
    fn_get_song = reinterpret_cast<LevelMetadata>(binding::LevelData_get_song);
    fn_get_author = reinterpret_cast<LevelMetadata>(binding::LevelData_get_author);
    fn_lanterns_hide = reinterpret_cast<LanternsAction>(binding::EndscreenLanterns_Hide);
    if (binding::LevelData_get_Hash && fn_is_official_level && fn_get_custom_scene &&
        fn_get_artist && fn_get_song && fn_get_author && !orig_level_hash) {
        hook_bind(orig_level_hash, reinterpret_cast<void*>(binding::LevelData_get_Hash),
                  reinterpret_cast<void*>(&hk_level_hash));
    }
    if (!orig_level_hash) LOGW("game: local chart key fallback unavailable");
    if (fn_is_official_level && !orig_pause_level_click) {
        hook_bind(orig_pause_level_click,
            reinterpret_cast<void*>(binding::PauseMenu_UpdateLevelDescriptionAndReload),  // PauseMenu.UpdateLevelDescriptionAndReload
            reinterpret_cast<void*>(&hk_pause_level_click));
    }
    if (fn_is_official_level && fn_get_custom_scene && fn_get_artist && fn_get_song &&
        fn_get_author && fn_lanterns_hide && !orig_lanterns_setup) {
        hook_bind(orig_lanterns_setup,
            reinterpret_cast<void*>(binding::EndscreenLanterns_Setup),  // EndscreenLanterns.Setup
            reinterpret_cast<void*>(&hk_lanterns_setup));
    }

    hook_bind(orig_concat2,
        (void*)(binding::string_Concat2), (void*)&hk_concat2_c);
    hook_bind(orig_split,
        (void*)(binding::string_Split), (void*)&hk_split_c);
    hook_bind(orig_concat3,
        (void*)(binding::string_Concat3), (void*)&hk_concat3_c);
    hook_bind(orig_concat4,
        (void*)(binding::string_Concat4), (void*)&hk_concat4_c);
    hook_bind(orig_loadtexture,
        (void*)(binding::TextureManager_LoadTexture), (void*)&hk_LoadTexture_c);
    hook_bind(orig_loadsprite,
        (void*)(binding::TextureManager_LoadNewSprite), (void*)&hk_LoadNewSprite_c);
    hook_bind(orig_rd_exists,
        (void*)(binding::RDFile_Exists), (void*)&hk_RDFile_Exists_c);
    hook_bind(orig_rd_readall,
        (void*)(binding::RDFile_ReadAllBytes), (void*)&hk_RDFile_ReadAllBytes_c);
    hook_bind(orig_difmode,
        (void*)(binding::DetermineDifficultyUIMode), (void*)&hk_DetermineDifficultyUIMode_c);
    // NOP the "Exists failed -> return" branch inside LoadTexture
    if (binding::LoadTexture_exists_fail && orig_loadtexture && orig_rd_exists && orig_rd_readall) {
        auto* site = reinterpret_cast<uint32_t*>(binding::LoadTexture_exists_fail);
        if (*site == 0x3607fde8) patch_write_u32(site, 0xD503201F);
        if (*site != 0xD503201F) binding::LoadTexture_exists_fail = 0;
    } else {
        binding::LoadTexture_exists_fail = 0;
    }
    // NOTE: no unconditional patches inside ReloadSongCo anymore. The
    // conditional get_isInternalLevel hook handles custom levels, and the
    // original code paths stay intact for official levels (their internal
    // song loading must not be touched).
    // (The Exists-fail NOP below only affects LoadTexture's file branch.)

    hook_bind(orig_loadandplay,
        (void*)(binding::scnGame_LoadAndPlayLevel), (void*)&hk_LoadAndPlayLevel_c);
    hook_bind(orig_scngame_loadlevel,
        (void*)(binding::scnGame_LoadLevel), (void*)&hk_LoadLevel_c);
    hook_bind(orig_leveldata_loadlevel,
        (void*)(binding::LevelData_LoadLevel), (void*)&hk_LevelData_LoadLevel_c);
    hook_bind(orig_get_isinternal,
        (void*)(binding::ADOBase_get_isInternalLevel), (void*)&hk_get_isInternalLevel_c);

    // DLC/boss getters: null-key crash guards
    hook_bind(orig_get_isdlclevel,
        (void*)(binding::ADOBase_get_isDLCLevel), (void*)&hk_get_isDLCLevel_c);
    hook_bind(orig_get_isbosslevel,
        (void*)(binding::ADOBase_get_isBossLevel), (void*)&hk_get_isBossLevel_c);
    hook_bind(orig_get_isclsbosslevel,
        (void*)(binding::ADOBase_get_isCLSBossLevel), (void*)&hk_get_isCLSBossLevel_c);


    // scnCLS -> ADOBase.GoToLevelSelect (mobile main menu)
    hook_bind(orig_ls1, (void*)(binding::SceneManager_LS1), (void*)&hk_LS1_c);
    hook_bind(orig_ls2, (void*)(binding::SceneManager_LS2), (void*)&hk_LS2_c);
    hook_bind(orig_ls3, (void*)(binding::SceneManager_LS3), (void*)&hk_LS3_c);
    hook_bind(orig_lsa1, (void*)(binding::SceneManager_LSA1), (void*)&hk_LSA1_c);
    hook_bind(orig_lsa2, (void*)(binding::SceneManager_LSA2), (void*)&hk_LSA2_c);
    LOGI("game: scnCLS hooks ok (ls1=%p ls2=%p ls3=%p lsa1=%p lsa2=%p)",
         (void*)orig_ls1, (void*)orig_ls2, (void*)orig_ls3, (void*)orig_lsa1, (void*)orig_lsa2);

    bool ok = orig_loadandplay && orig_scngame_loadlevel && orig_leveldata_loadlevel &&
              orig_get_isinternal && orig_get_isdlclevel && orig_get_isbosslevel &&
              orig_get_isclsbosslevel && orig_ls1;
    LOGI("hooks: chart=%d hash=%d lanterns=%d pause=%d autoStart=%d texture=%d sprite=%d rdFile=%d",
         int(ok), int(!!orig_level_hash), int(!!orig_lanterns_setup), int(!!orig_pause_level_click),
         int(!!orig_any_valid_input), int(!!orig_loadtexture), int(!!orig_loadsprite),
         int(orig_rd_exists && orig_rd_readall));
    return ok;
}
