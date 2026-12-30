// Runs the whole test command against a made-up game: a car with a body, a skin material with a parent, and a player.
//   clang++ -std=c++17 -g -fsanitize=address,undefined -I test/inc -I src test/run.cpp src/CareerGarage.cpp -o /tmp/garage && /tmp/garage <empty folder>
#include "CareerGarage.h"
#include <cassert>
#include <fstream>
#include <windows.h>
unsigned long long TICK = 1000; uintptr_t CAR = 0, PRI = 0; bool FREEPLAY = true; int FROZEN = -1;
struct Obj { alignas(8) uint8_t b[0xA00] = {}; std::wstring cls, name; };
std::map<uintptr_t, Obj*> all; std::vector<std::wstring> names{ L"None" };
template <class T> void put(uintptr_t o, size_t at, T v) { memcpy((void*)(o + at), &v, sizeof v); }
template <class T> T get(uintptr_t o, size_t at) { T v; memcpy(&v, (void*)(o + at), sizeof v); return v; }
uintptr_t make(std::wstring cls, std::wstring name) { auto o = new Obj; o->cls = cls; o->name = name; all[(uintptr_t)o->b] = o; return (uintptr_t)o->b; }
int nameId(const std::wstring& t) { for (size_t i = 0; i < names.size(); i++) if (names[i] == t) return (int)i; names.push_back(t); return (int)names.size() - 1; }
struct Entry { ue::FName name; uintptr_t texture; uint8_t guid[16]; };
bool NOTEXTURE = false; int pngSize = 0, respawns = 0; std::map<std::wstring, void*> fns;
int32_t orange[22], blue[22];
uintptr_t texture(std::wstring n) { auto t = make(L"Texture2D", n); put<int32_t>(t, 0x1F0, 2048); put<int32_t>(t, 0x1F4, 1024); return t; }
uintptr_t material(std::wstring n, std::vector<std::pair<std::wstring, uintptr_t>> tx, uintptr_t parent) {
  auto m = make(L"MaterialInstanceConstant", n); auto e = new Entry[8]{}; for (size_t i = 0; i < tx.size(); i++) e[i] = { { nameId(tx[i].first), 0 }, tx[i].second, {} };
  put(m, 0x340, ue::TArray<Entry>{ e, (int)tx.size(), 8 }); put(m, 0x280, parent); return m; }
void buildCar() {
  auto car = make(L"Car_TA", L"car"), mesh = make(L"CarMeshComponent_TA", L"mesh"), body = make(L"ProductAsset_Body_TA", L"Body_" + std::to_wstring(orange[0]));
  auto base = material(L"MIC_Base", { { L"Diffuse", texture(L"body_d") }, { L"CurvatureMap", texture(L"curve") } }, make(L"Material", L"MAT_Body"));
  auto skin = material(L"MIC_Skin", { { L"1_Diffuse_Skin", texture(L"decal") } }, base);
  auto mats = new uintptr_t[2]{ material(L"MIC_Chassis", {}, 0), skin };
  put(body, 0x250, 1); put(body, 0x258, 0); put(mesh, 0x260, ue::TArray<uintptr_t>{ mats, 2, 2 }); put(mesh, 0x7B8, body); put(car, 0x7F8, mesh); CAR = car; }
namespace ue {
bool init(std::string&) { return true; }
std::wstring nameOf(int32_t i) { return i >= 0 && i < (int)names.size() ? names[i] : L""; }
FName findName(const wchar_t* t) { return { nameId(t), 0 }; }
void* findFunction(const wchar_t*, const wchar_t* n) { return fns[n] = (void*)(fns.size() + 1); }
void* findClass(const wchar_t* n) { return (void*)make(L"Class", n); }
void* findObject(const wchar_t* n) { static void* d = (void*)make(L"Texture2DDynamic", n); return d; }
void* outerOf(void*) { return nullptr; } std::vector<void*> inside(void*) { return {}; } std::vector<void*> functionsWith(const wchar_t*) { return {}; }
std::wstring className(void* o) { auto i = all.find((uintptr_t)o); return i == all.end() ? L"" : i->second->cls; }
std::wstring objectName(void* o) { auto i = all.find((uintptr_t)o); return i == all.end() ? L"" : i->second->name; }
bool read(const void* a, void* o, size_t n) { if ((uintptr_t)a < 4096) return false; /* guarded in the game */ memcpy(o, a, n); return true; }
bool write(void* a, const void* v, size_t n) { memcpy(a, v, n); return true; }
bool processEvent(void* o, void* f, void* p) { uintptr_t at = (uintptr_t)p, ob = (uintptr_t)o;
  if (f == fns[L"Create"] && (NOTEXTURE || objectName(o) == L"Default__Texture2DDynamic")) return true; // ignored
  if (f == fns[L"Create"]) { assert(get<uint8_t>(at, 8) == 2); auto t = make(L"Texture2DDynamic", L"dyn"); put(t, 0x150, get<int32_t>(at, 0)); put(t, 0x154, get<int32_t>(at, 4)); put(at, 16, t); }
  else if (f == fns[L"UpdateMipFromPNG"]) { auto d = get<TArray<uint8_t>>(at, 8); assert(d.data[1] == 'P'); pngSize = d.count; }
  else if (f == fns[L"GetMaterial"]) { auto m = get<TArray<uintptr_t>>(ob, 0x260); int i = get<int32_t>(at, 0); put(at, 8, i < m.count ? m.data[i] : (uintptr_t)0); }
  else if (f == fns[L"SetTextureParameterValue"]) { auto l = get<TArray<Entry>>(ob, 0x340); FName n = get<FName>(at, 0); int i = 0; while (i < l.count && l.data[i].name.index != n.index) i++;
    if (i == l.count) { l.data[i].name = n; l.count++; put(ob, 0x340, l); } l.data[i].texture = get<uintptr_t>(at, 8); }
  else if (f == fns[L"RespawnInPlace"]) { respawns++; buildCar(); }
  return true; }
}
int worn() { int n = 0; auto mesh = get<uintptr_t>(CAR, 0x7F8); auto m = get<ue::TArray<uintptr_t>>(mesh, 0x260).data[1]; auto l = get<ue::TArray<Entry>>(m, 0x340); for (int i = 0; i < l.count; i++) n += all[l.data[i].texture]->cls == L"Texture2DDynamic"; return n; }
int main(int, char** v) {
  CareerGarage p; auto& g = *p.gameWrapper; g.dir = v[1]; PRI = make(L"PRI_TA", L"me"); for (int i = 0; i < 22; i++) blue[i] = orange[i] = 100 + i;
  put(PRI, 0x5C8, ue::TArray<int32_t>{ blue, 22, 22 }); put(PRI, 0x5D8, ue::TArray<int32_t>{ orange, 22, 22 }); buildCar(); auto cam = make(L"Camera_TA", L"cam");
  p.onLoad(); assert(p.cvarManager->all.find("ready") != std::string::npos);
  auto run = [&](double s) { for (int i = 0; i < s * 60; i++) { TICK += 17; g.now += 1 / 60.; while (!g.later.empty() && g.later.begin()->first <= g.now) { auto f = g.later.begin()->second; g.later.erase(g.later.begin()); f(&g); } g.hook(ActorWrapper(cam), nullptr, ""); } };
  p.cvarManager->cmd["garage_test"]({ "garage_test" }); run(3); assert(FROZEN == 1);
  Vector a = get<POV>(cam, 0x43C).location; run(1); Vector b = get<POV>(cam, 0x43C).location; assert(a.X != b.X); assert(std::abs(std::hypot(b.X - 100, b.Y - 200) - 330) < 1);
  run(4); assert(pngSize > 1000 && worn() == 2); run(6); assert(blue[0] == 4284 && orange[0] == 4284 && blue[1] == 101 && respawns == 1 && worn() == 2);
  assert(p.cvarManager->all.find("through the default object: nothing") != std::string::npos && p.cvarManager->all.find("through the class: Texture2DDynamic") != std::string::npos);
  run(8); assert(blue[1] == 0 && respawns == 2 && worn() == 2); run(8); assert(blue[0] == 100 && blue[1] == 101 && orange[0] == 100 && orange[1] == 101 && respawns == 3 && worn() == 0); // his own car again
  NOTEXTURE = true; p.cvarManager->cmd["garage_skin"]({ "garage_skin", "test.png" }); run(1); assert(p.cvarManager->all.find("textures.txt written") != std::string::npos); NOTEXTURE = false;
  orange[0] = 4284; p.cvarManager->cmd["garage_turn"]({}); p.cvarManager->cmd["garage_test"]({}); run(14.5); assert(blue[0] == 23 && orange[0] == 23); run(20); assert(blue[0] == 100 && orange[0] == 4284 && blue[1] == 101); // a Fennec gets an Octane
  p.cvarManager->cmd["garage_slots"]({}); run(14); assert(worn() >= 1);
  p.cvarManager->cmd["garage_skin"]({ "garage_skin", "..\\..\\secret.png" }); p.cvarManager->cmd["garage_skin"]({ "garage_skin", "../nope.png" }); run(1);
  p.cvarManager->cmd["garage_skin"]({ "garage_skin", "off" }); run(2); assert(worn() == 0);
  p.cvarManager->cmd["garage_turn"]({}); assert(FROZEN == 0); FREEPLAY = false; p.cvarManager->cmd["garage_item"]({ "garage_item", "0", "23" }); run(1); assert(blue[0] == 100);
  p.onUnload(); std::cout << "OK\n"; }
