// nfs5-web PUR-W: the PC wrapper's cop_cars.cpp (N1, _mod 6b84805): police cars in the car list, so a player can drive
// one (in a Hot Pursuit race the classify hook then makes that player a HumanCop: hunts the racers, siren key, cop HUD).
//
// 004F3E40 rebuilds the car lists from the master list 006919E8 and sorts every record by its kind (word at +1F4):
//   0 racer -> catalogue 006919EC (what the car list shows) and, when its model file exists, 006919F0
//   1 traffic -> 006919FC
//   2 cop -> 006919F8, where 004F43A0 looks a police car up by id when a race spawns cops
// So a police car reaches neither the catalogue nor 006919F0. After the build the cops are appended to the catalogue,
// and the "is this car installed" test that reads 006919F0 (004F4450, "You will need to download this car to Race")
// is taught about them. 006919F8 keeps its entries and nfs5.car is not touched.
// Entered from runtime/pu_pur.c (overrides of 004F3E40 / 004F4450, pursuit module on).
#include "pur_compat.h"
#include <cstdint>
#include <cstring>

namespace {

struct Vec { uint32_t begin, end, cap; };          // std::vector<const Rec*> of the game (guest addresses)
const uint32_t kCatalogue = 0x006919EC;            // holds a Vec*
const uint32_t kCopList   = 0x006919F8;
const uint32_t kPushBack  = 0x0047FB80;            // thiscall (vec, at, &value): the build's own push_back when full
const int kRecId = 0x000, kRecName = 0x002, kRecModel = 0x07F;
const int kModelRoom = 0xB1 - 0x7F;

unsigned g_builds = 0;
uint32_t g_value = 0;                              // guest cell for push_back's value argument

Vec* VecAt(uint32_t global) {
    const uint32_t p = *(const uint32_t*)(uintptr_t)global;
    return p ? (Vec*)(uintptr_t)p : nullptr;
}

void Append(uint32_t global, uint32_t rec) {
    Vec* v = VecAt(global);
    if (!v) return;
    if (v->end != v->cap) { *(uint32_t*)(uintptr_t)v->end = rec; v->end += 4; return; }     // 004F40BB
    if (!g_value) g_value = gheap_alloc(1, 4, 1);
    if (!g_value) return;
    *(uint32_t*)(uintptr_t)g_value = rec;
    GThis(kPushBack, (uint32_t)(uintptr_t)v, v->end, g_value);                               // 004F40C8
}

// nfs5.car ships the two 356 police records pointing at the civilian model ("356B"), although cop356.crp /
// cop356_german.crp are there. Corrected in the loaded record, not in the file.
void FixModelNames(const Vec* cops) {
    for (uint32_t it = cops->begin; it != cops->end; it += 4) {
        uint8_t* rec = (uint8_t*)(uintptr_t)*(const uint32_t*)(uintptr_t)it;
        if (!rec) continue;
        char* model = (char*)(rec + kRecModel);
        if (_stricmp(model, "356B") != 0) continue;
        const char* fixed = strstr((const char*)rec + kRecName, "German") ? "cop356_german" : "cop356";
        snprintf(model, kModelRoom, "%s", fixed);
        Log("N1 cop cars: \"%.40s\" model 356B -> %s", (const char*)rec + kRecName, fixed);
    }
}

} // namespace

// after 004F3E40
extern "C" void pur_cop_cars_add(void) {
    const Vec* cat = VecAt(kCatalogue);
    const Vec* cops = VecAt(kCopList);
    if (!cat || !cops || !cat->begin || !cops->begin) return;
    if (cops->end < cops->begin || cat->end < cat->begin || cops->end - cops->begin > 64 * 4) return;
    if (g_builds == 0) FixModelNames(cops);
    unsigned added = 0;
    for (uint32_t it = cops->begin; it != cops->end; it += 4) {
        const uint32_t rec = *(const uint32_t*)(uintptr_t)it;
        if (!rec) continue;
        cat = VecAt(kCatalogue);                    // push_back may have moved the storage
        if (!cat) return;
        bool present = false;
        for (uint32_t c = cat->begin; c != cat->end && !present; c += 4) present = *(const uint32_t*)(uintptr_t)c == rec;
        if (present) continue;
        Append(kCatalogue, rec);
        ++added;
    }
    cat = VecAt(kCatalogue);
    if (++g_builds <= 3 && cat)
        Log("N1 cop cars: car list rebuilt, %u police cars added (%d cars in the list)", added, (int)((cat->end - cat->begin) / 4));
}

// 004F4450(id) said "not installed": a police car is (it searches 006919F0, which never holds one)
extern "C" int pur_cop_cars_installed(int id) {
    const Vec* cops = VecAt(kCopList);
    if (!cops || !cops->begin || cops->end < cops->begin) return 0;
    for (uint32_t it = cops->begin; it != cops->end; it += 4) {
        const uint8_t* rec = (const uint8_t*)(uintptr_t)*(const uint32_t*)(uintptr_t)it;
        if (rec && *(const uint16_t*)(rec + kRecId) == (uint16_t)id) return 1;
    }
    return 0;
}
