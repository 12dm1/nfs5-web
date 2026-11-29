// nfs5-web PUR-W: the PC wrapper's hot_pursuit_menu.cpp (_mod 6b84805; evidence docs/findings/PUR9-hot-pursuit-menu.md in
// the PC mod): "hot pursuit..." in the Single Player menu (layouts singleplayer.lay + HotPursuit.lay from the mod layer),
// SETTYPEHOTPURSUIT = the Quick Race setup with two AI racers, the way back after a race, GT1-3 out of the track lists.
// Hooks: runtime/pu_pur.c overrides 0050D6D0 (the FE command dispatcher), 004FBC10 (track lists) and serves the strings
// 30101..30103 from the 004E06D0 override in runtime/pu_ext.c. The test drive of the PC (hp_menu_test) is not ported.
#include "pur_compat.h"
#include "hot_pursuit_menu.h"

namespace {

HotPursuitMenuConfig g_cfg;
bool g_installed = false;
bool g_selected = false;

const char kHpCommand[] = "SETTYPEHOTPURSUIT";
const char kQrCommand[] = "SETTYPEQUICKRACE";
const uint32_t kIdFirst = 30101;
const char* const kText[3] = {
    "hot pursuit...",                                        // 30101 Single Player button (as "quick race...")
    "Race against two rivals with the police on your tail",  // 30102 its help line
    "hot pursuit",                                           // 30103 setup screen header (as 15006 "quick race")
};

// The way back after a race: the FE init 004D3420 reopens "quickrace" (005D9348) for Game.GameType 0 through three
// immediates; patches/exe_v35.txt points them at this guest buffer (PUR-W), which holds "quickrace" or "hotpursuit".
const uint32_t kReturnName = 0x006E2F00;
const uint32_t kLayoutDir = 0x0065B344;   // char*: the layouts folder
const uint32_t kFindAccessor = 0x004B7AB0;
const uint32_t kDynCast      = 0x005A134B;
const uint32_t kRttiAccessor = 0x005CD6A8;
const uint32_t kRttiInt      = 0x005CD6C8;
const uint32_t kRttiOpponent = 0x005D9A18;
const int kHpOpponents = 2;      // two AI racers
const int kHpOpponentMode = 0;   // OS1 "similar"

uint32_t Accessor(const char* name, uint32_t rtti) {
    const uint32_t acc = GCall(kFindAccessor, name);
    if (!acc) return 0;
    return GCall(kDynCast, acc, 0, kRttiAccessor, rtti, 0);
}
uint32_t VFn(uint32_t obj, int off) { return *(const uint32_t*)(uintptr_t)(*(const uint32_t*)(uintptr_t)obj + (uint32_t)off); }
int VInt(uint32_t obj, int off) { return (int)GThis(VFn(obj, off), obj); }
void VSet(uint32_t obj, int off, int value) { GThis(VFn(obj, off), obj, value); }

bool g_saved = false;
int g_savedOpponents = -1;
int g_savedMode = -1;

void ForceSetup() {
    const uint32_t num = Accessor("Game.NumOpponents", kRttiInt);
    const uint32_t opp = Accessor("OpponentCar.Car", kRttiOpponent);
    if (!g_saved) {
        g_savedOpponents = num ? VInt(num, 0x6C) : -1;
        g_savedMode = opp ? VInt(opp, 0x28) : -1;
        g_saved = true;
    }
    if (num) VSet(num, 0x70, kHpOpponents);
    if (opp) VSet(opp, 0x2C, kHpOpponentMode);
    if (g_cfg.log)
        Log("PUR9 menu: Hot Pursuit setup: Game.NumOpponents %d -> %d, OpponentCar.Car mode %d -> %d",
            g_savedOpponents, num ? VInt(num, 0x6C) : -1, g_savedMode, opp ? VInt(opp, 0x28) : -1);
}

void RestoreSetup() {
    if (!g_saved) return;
    const uint32_t num = Accessor("Game.NumOpponents", kRttiInt);
    const uint32_t opp = Accessor("OpponentCar.Car", kRttiOpponent);
    if (num && g_savedOpponents >= 0) VSet(num, 0x70, g_savedOpponents);
    if (opp && g_savedMode >= 0) VSet(opp, 0x2C, g_savedMode);
    if (g_cfg.log)
        Log("PUR9 menu: player's values restored: Game.NumOpponents %d, OpponentCar.Car mode %d",
            num ? VInt(num, 0x6C) : -1, opp ? VInt(opp, 0x28) : -1);
    g_saved = false;
}

bool HotPursuitLayoutExists() {
    const char* dir = *(const char* const*)(uintptr_t)kLayoutDir;
    char path[MAX_PATH];
    if (!dir) return false;
    snprintf(path, sizeof path, "%shotpursuit.lay", dir);
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

void SetReturnScreen(bool hp) {
    const bool want = hp && HotPursuitLayoutExists();
    char* name = (char*)(uintptr_t)kReturnName;
    snprintf(name, 16, "%s", want ? "hotpursuit" : "quickrace");
    if (hp && !want && g_cfg.log) Log("PUR9 menu: after a race the frontend returns to quickrace (no hotpursuit.lay)");
}

bool Excluded(const char* dir) {
    const char* p = g_cfg.excludeTracks;
    while (*p) {
        const char* e = strchr(p, ',');
        const size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n && strlen(dir) == n && _strnicmp(dir, p, n) == 0) return true;
        if (!e) break;
        p = e + 1;
    }
    return false;
}

int FilterTrackVector(uint32_t at) {
    uint32_t* vec = *(uint32_t**)(uintptr_t)at;
    if (!vec || !vec[0] || vec[1] < vec[0]) return 0;
    uint32_t* b = (uint32_t*)(uintptr_t)vec[0];
    uint32_t* e = (uint32_t*)(uintptr_t)vec[1];
    uint32_t* w = b;
    for (uint32_t* r = b; r != e; ++r)
        if (!(*r && Excluded((const char*)(uintptr_t)(*r + 8)))) *w++ = *r;
    const int removed = (int)(e - w);
    vec[1] = (uint32_t)(uintptr_t)w;
    return removed;
}

// after the game's 004FBC10 rebuilt the lists
void FilterLists() {
    if (!g_selected || !g_cfg.excludeTracks[0]) return;
    const int a = FilterTrackVector(0x00691D04), b = FilterTrackVector(0x00691D08);
    if (g_cfg.log && (a || b)) Log("PUR9 menu: Hot Pursuit track lists without %s (%d / %d removed)", g_cfg.excludeTracks, a, b);
}

void RebuildTrackLists() { GCall(0x004FBC10); }      // the override runs FilterLists

unsigned g_commands = 0;

void Dispatch(uint32_t self, const char* cmd, uint32_t cmdAddr) {
    if (g_cfg.log && cmd && ++g_commands <= 400) Log("PUR9 menu: FE command '%s'", cmd);
    if (cmd && _stricmp(cmd, kHpCommand) == 0) {
        GOrigThis(0x0050D6D0, self, kQrCommand);    // Game.GameType 0, car lists: the Quick Race setup
        g_selected = true;
        SetReturnScreen(true);
        ForceSetup();
        RebuildTrackLists();
        if (g_cfg.log) Log("PUR9 menu: Hot Pursuit selected (ran %s, return screen '%s')", kQrCommand,
                           (const char*)(uintptr_t)kReturnName);
        return;
    }
    if (cmd && _strnicmp(cmd, "SETTYPE", 7) == 0 && (g_selected || g_saved)) {
        g_selected = false;
        SetReturnScreen(false);
        RestoreSetup();
        if (g_cfg.log) Log("PUR9 menu: Hot Pursuit cleared by %s", cmd);
        GOrigThis(0x0050D6D0, self, cmdAddr);
        RebuildTrackLists();
        return;
    }
    GOrigThis(0x0050D6D0, self, cmdAddr);
}

} // namespace

void HotPursuitMenu_Configure(const HotPursuitMenuConfig& cfg) { g_cfg = cfg; }
bool HotPursuitMenu_Wanted() { return g_cfg.enabled; }
bool HotPursuit_Selected() { return g_installed && g_selected; }

bool HotPursuitMenu_Install() {
    if (g_installed || !g_cfg.enabled) return g_installed;
    snprintf((char*)(uintptr_t)kReturnName, 16, "quickrace");
    g_installed = true;
    Log("PUR9 menu: Hot Pursuit menu -> installed (strings %u..%u, return name at %08X)", kIdFirst, kIdFirst + 2, kReturnName);
    return true;
}

void HotPursuit_SetOpponents(int n) {
    if (!g_installed || !g_selected) return;
    const uint32_t num = Accessor("Game.NumOpponents", kRttiInt);
    if (num && VInt(num, 0x6C) != n) {
        VSet(num, 0x70, n);
        if (g_cfg.log) Log("PUR9 menu: Game.NumOpponents -> %d (%s)", n, n == 3 ? "police car: 3 racers" : "racer");
    }
}

int HotPursuit_NumOpponents() {
    const uint32_t num = Accessor("Game.NumOpponents", kRttiInt);
    return num ? VInt(num, 0x6C) : -1;
}

// ---- web entry points (runtime/pu_pur.c) ----
extern "C" int pur_menu_on(void) { return g_installed; }
extern "C" void pur_menu_dispatch(uint32_t self, uint32_t cmd) { Dispatch(self, (const char*)(uintptr_t)cmd, cmd); }
extern "C" void pur_menu_track_lists(void) { FilterLists(); }
extern "C" const char* pur_menu_string(uint32_t id) {
    if (!g_installed || id < kIdFirst || id >= kIdFirst + 3) return nullptr;
    return kText[id - kIdFirst];
}
extern "C" int pur_menu_selected(void) { return HotPursuit_Selected(); }
