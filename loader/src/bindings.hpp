#pragma once
#include "il2cpp.hpp"
#include "build_profile.hpp"
#include <atomic>

// Written once before installing input hooks. No address survives a process restart.
namespace binding {
inline std::atomic<bool> charts{false};
struct Method {
    uintptr_t* slot;
    profile::Rva fallback;
    const char *ns, *klass, *name;
    bool is_static, required;
    const char* result;
    const char* args[5];
};
inline uintptr_t Input_get_touchCount = 0;
inline uintptr_t Input_GetTouch = 0;
inline uintptr_t Input_get_touches = 0;
inline uintptr_t Input_GetMouseButton = 0;
inline uintptr_t Input_GetMouseButtonDown = 0;
inline uintptr_t Input_GetMouseButtonUp = 0;
inline uintptr_t Input_get_mousePosition = 0;
inline uintptr_t scrController_get_instance = 0;
inline uintptr_t scrController_get_paused = 0;
inline uintptr_t scrController_LoadCustomLevel = 0;
inline uintptr_t ADOBase_get_isScnGame = 0;
inline uintptr_t ADOBase_get_isInternalLevel = 0;
inline uintptr_t ADOBase_get_isDLCLevel = 0;
inline uintptr_t ADOBase_get_isBossLevel = 0;
inline uintptr_t ADOBase_get_isCLSBossLevel = 0;
inline uintptr_t ADOBase_get_isOfficialLevel = 0;
inline uintptr_t ADOBase_get_customLevel = 0;
inline uintptr_t RDC_get_auto = 0;
inline uintptr_t RDC_set_auto = 0;
inline uintptr_t scnGame_LoadAndPlayLevel = 0;
inline uintptr_t scnGame_LoadLevel = 0;
inline uintptr_t LevelData_LoadLevel = 0;
inline uintptr_t LevelData_get_songFilename = 0;
inline uintptr_t LevelData_get_Hash = 0;
inline uintptr_t LevelData_get_artist = 0;
inline uintptr_t LevelData_get_song = 0;
inline uintptr_t LevelData_get_author = 0;
inline uintptr_t PauseMenu_UpdateLevelDescriptionAndReload = 0;
inline uintptr_t EndscreenLanterns_Setup = 0;
inline uintptr_t EndscreenLanterns_Hide = 0;
inline uintptr_t SceneManager_LS1 = 0;
inline uintptr_t SceneManager_LS2 = 0;
inline uintptr_t SceneManager_LS3 = 0;
inline uintptr_t SceneManager_LSA1 = 0;
inline uintptr_t SceneManager_LSA2 = 0;
inline uintptr_t TextureManager_LoadTexture = 0;
inline uintptr_t TextureManager_LoadNewSprite = 0;
inline uintptr_t RDFile_Exists = 0;
inline uintptr_t RDFile_ReadAllBytes = 0;
inline uintptr_t string_Concat2 = 0;
inline uintptr_t string_Concat3 = 0;
inline uintptr_t string_Concat4 = 0;
inline uintptr_t string_Split = 0;
inline uintptr_t DetermineDifficultyUIMode = 0;
inline const Method methods[] = {
    {&DetermineDifficultyUIMode, {0x22805A4,0x224AFBC}, "", "scrMisc", "DetermineDifficultyUIMode", true, false,
     "DifficultyUIMode", {"System.Single"}},
    {&Input_get_touchCount, {0x46206DC, 0x45ECF98}, "UnityEngine", "Input", "get_touchCount", true, true,
     "System.Int32", {}},
    {&Input_GetTouch, {0x461FE20, 0x45EC6DC}, "UnityEngine", "Input", "GetTouch", true, true,
     "UnityEngine.Touch", {"System.Int32"}},
    {&Input_get_touches, {0x4620818, 0x45ED0D4}, "UnityEngine", "Input", "get_touches", true, true,
     "UnityEngine.Touch[]", {}},
    {&Input_GetMouseButton, {0x461FD44, 0x45EC600}, "UnityEngine", "Input", "GetMouseButton", true, false,
     "System.Boolean", {"System.Int32"}},
    {&Input_GetMouseButtonDown, {0x461FD80, 0x45EC63C}, "UnityEngine", "Input", "GetMouseButtonDown", true, false,
     "System.Boolean", {"System.Int32"}},
    {&Input_GetMouseButtonUp, {0x461FDBC, 0x45EC678}, "UnityEngine", "Input", "GetMouseButtonUp", true, false,
     "System.Boolean", {"System.Int32"}},
    {&Input_get_mousePosition, {0x4620204, 0x45ECAC0}, "UnityEngine", "Input", "get_mousePosition", true, false,
     "UnityEngine.Vector3", {}},
    {&scrController_get_instance, {0x25351AC, 0x2522928}, "", "scrController", "get_instance", true, true,
     "scrController", {}},
    {&scrController_get_paused, {0x253CEEC, 0x252E7D0}, "", "scrController", "get_paused", false, true,
     "System.Boolean", {}},
    {&scrController_LoadCustomLevel, {0x2547B90, 0x253877C}, "", "scrController", "LoadCustomLevel", false, true,
     "System.Void", {"System.String", "System.String", "System.Boolean"}},
    {&ADOBase_get_isScnGame, {0x241FCAC, 0x241E988}, "", "ADOBase", "get_isScnGame", true, true,
     "System.Boolean", {}},
    {&ADOBase_get_isInternalLevel, {0x2412EA0, 0x2410038}, "", "ADOBase", "get_isInternalLevel", true, true,
     "System.Boolean", {}},
    {&ADOBase_get_isDLCLevel, {0x24200B4, 0x241ED90}, "", "ADOBase", "get_isDLCLevel", true, true,
     "System.Boolean", {}},
    {&ADOBase_get_isBossLevel, {0x242014C, 0x241EE28}, "", "ADOBase", "get_isBossLevel", true, true,
     "System.Boolean", {}},
    {&ADOBase_get_isCLSBossLevel, {0x2420220, 0x241EEFC}, "", "ADOBase", "get_isCLSBossLevel", true, true,
     "System.Boolean", {}},
    {&ADOBase_get_isOfficialLevel, {0x2412CC0, 0x240FE58}, "", "ADOBase", "get_isOfficialLevel", true, false,
     "System.Boolean", {}},
    {&ADOBase_get_customLevel, {0x241FBA4, 0x241E888}, "", "ADOBase", "get_customLevel", true, false,
     "scnGame", {}},
    {&RDC_get_auto, {0x22A2444, 0x22582D8}, "", "RDC", "get_auto", true, false,
     "System.Boolean", {}},
    {&RDC_set_auto, {0x22A2460, 0x2262080}, "", "RDC", "set_auto", true, false,
     "System.Void", {"System.Boolean"}},
    {&scnGame_LoadAndPlayLevel, {0x251DA58, 0x250AFE8}, "", "scnGame", "LoadAndPlayLevel", false, true,
     "System.Boolean", {"System.String"}},
    {&scnGame_LoadLevel, {0x251E060, 0x250B5F0}, "", "scnGame", "LoadLevel", false, true,
     "System.Boolean", {"System.String", "LoadResult&"}},
    {&LevelData_LoadLevel, {0x24BDFA0, 0x24A014C}, "ADOFAI", "LevelData", "LoadLevel", false, true,
     "System.Boolean", {"System.String", "LoadResult&"}},
    {&LevelData_get_songFilename, {0x24C5040, 0x24A71EC}, "ADOFAI", "LevelData", "get_songFilename", false, true,
     "System.String", {}},
    {&LevelData_get_Hash, {0x24BD224, 0x249F3D0}, "ADOFAI", "LevelData", "get_Hash", false, false,
     "System.String", {}},
    {&LevelData_get_artist, {0x24BD398, 0x249F544}, "ADOFAI", "LevelData", "get_artist", false, false,
     "System.String", {}},
    {&LevelData_get_song, {0x24BD40C, 0x249F5B8}, "ADOFAI", "LevelData", "get_song", false, false,
     "System.String", {}},
    {&LevelData_get_author, {0x24BD480, 0x249F62C}, "ADOFAI", "LevelData", "get_author", false, false,
     "System.String", {}},
    {&PauseMenu_UpdateLevelDescriptionAndReload, {0x22C270C, 0x22A4FB8}, "", "PauseMenu", "UpdateLevelDescriptionAndReload", false, false,
     "System.Void", {"System.String", "System.Boolean", "System.Boolean"}},
    {&EndscreenLanterns_Setup, {0x2256780, 0x2214B94}, "", "EndscreenLanterns", "Setup", false, false,
     "System.Void", {}},
    {&EndscreenLanterns_Hide, {0x2256D84, 0x2215198}, "", "EndscreenLanterns", "Hide", false, false,
     "System.Void", {}},
    {&SceneManager_LS1, {0x45D8190, 0x45A48E8}, "UnityEngine.SceneManagement", "SceneManager", "LoadScene", true, true,
     "System.Void", {"System.String"}},
    {&SceneManager_LS2, {0x45D8090, 0x45A47E8}, "UnityEngine.SceneManagement", "SceneManager", "LoadScene", true, false,
     "System.Void", {"System.String", "UnityEngine.SceneManagement.LoadSceneMode"}},
    {&SceneManager_LS3, {0x45D80FC, 0x45A4854}, "UnityEngine.SceneManagement", "SceneManager", "LoadScene", true, false,
     "UnityEngine.SceneManagement.Scene", {"System.String", "UnityEngine.SceneManagement.LoadSceneParameters"}},
    {&SceneManager_LSA1, {0x45D82D4, 0x45A4A2C}, "UnityEngine.SceneManagement", "SceneManager", "LoadSceneAsync", true, false,
     "UnityEngine.AsyncOperation", {"System.String"}},
    {&SceneManager_LSA2, {0x45D832C, 0x45A4A84}, "UnityEngine.SceneManagement", "SceneManager", "LoadSceneAsync", true, false,
     "UnityEngine.AsyncOperation", {"System.String", "UnityEngine.SceneManagement.LoadSceneParameters"}},
    {&TextureManager_LoadTexture, {0x229ED28, 0x2226EE8}, "", "TextureManager", "LoadTexture", true, false,
     "UnityEngine.Texture2D", {"System.String", "LoadResult&", "System.Int32"}},
    {&TextureManager_LoadNewSprite, {0x229EBA8, 0x2226D68}, "", "TextureManager", "LoadNewSprite", true, false,
     "UnityEngine.Sprite", {"System.String", "LoadResult&", "System.Single", "UnityEngine.SpriteMeshType"}},
    {&RDFile_Exists, {0x240AB70, 0x24061C8}, "", "RDFile", "Exists", true, false,
     "System.Boolean", {"System.String"}},
    {&RDFile_ReadAllBytes, {0x2414A80, 0x2411B98}, "", "RDFile", "ReadAllBytes", true, false,
     "System.Byte[]", {"System.String", "LoadResult&"}},
    {&string_Concat2, {0x3AB8898, 0x3A80DD0}, "System", "String", "Concat", true, false,
     "System.String", {"System.String", "System.String"}},
    {&string_Concat3, {0x3AC5674, 0x3A8DBAC}, "System", "String", "Concat", true, false,
     "System.String", {"System.String", "System.String", "System.String"}},
    {&string_Concat4, {0x3AC5BD8, 0x3A8E110}, "System", "String", "Concat", true, false,
     "System.String", {"System.String", "System.String", "System.String", "System.String"}},
    {&string_Split, {0x3AC816C, 0x3A906A4}, "System", "String", "Split", false, false,
     "System.String[]", {"System.Char", "System.StringSplitOptions"}},
};
inline uintptr_t AnyValidInputWasTriggered = 0;
inline uintptr_t WaitForStart_after_input = 0;
inline uintptr_t string_new_size = 0;
inline uintptr_t LoadTexture_exists_fail = 0;
bool field_matches(FieldInfo*, const char*, bool);
bool resolve();
}
