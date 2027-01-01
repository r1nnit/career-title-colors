// Runs the plugin against a made-up game, with the files the hub writes: a car with a body, a skin material with a parent, and a player.
//   clang++ -std=c++17 -g -fsanitize=address,undefined -I test/inc -I src test/run.cpp src/CareerGarage.cpp -o /tmp/garage && /tmp/garage <empty folder>
#include "CareerGarage.h"
#include <cassert>
#include <fstream>
#include <windows.h>
unsigned long long TICK = 1000; uintptr_t CAR = 0, PRI = 0; bool FREEPLAY = true, INGAME = false, ONLINE = false; int CARBODY = 0; int FROZEN = -1; int SLOW = 0;
int MENU = 0; std::function<void()> ONMENU; bool SHOWN = false; std::string PIPE, TROUBLE;   // BakkesMod's window, and ours in it (the real one: window.cpp)
HubWindow::~HubWindow() {} void HubWindow::context(uintptr_t) {} void HubWindow::render() {} std::string HubWindow::trouble() { return TROUBLE; } void HubWindow::want(const std::string& n, const std::string&) { if (n != PIPE) { PIPE = n; drawn = joined = false; } if (SHOWN && !n.empty()) drawn = joined = true; }
struct Obj { alignas(8) uint8_t b[0xA00] = {}; std::wstring cls, name; };
std::map<uintptr_t, Obj*> all; std::vector<uintptr_t> table; std::map<std::wstring, uintptr_t> classes; std::map<uintptr_t, std::pair<std::string, std::string>> PLAYERS; std::map<uintptr_t, uintptr_t> DRIVERS; std::vector<std::wstring> names{ L"None" };
template <class T> void put(uintptr_t o, size_t at, T v) { memcpy((void*)(o + at), &v, sizeof v); }
template <class T> T get(uintptr_t o, size_t at) { T v; memcpy(&v, (void*)(o + at), sizeof v); return v; }
uintptr_t make(std::wstring cls, std::wstring name) { auto o = new Obj; o->cls = cls; o->name = name; all[(uintptr_t)o->b] = o; table.push_back((uintptr_t)o->b); return (uintptr_t)o->b; }
int nameId(const std::wstring& t) { for (size_t i = 0; i < names.size(); i++) if (names[i] == t) return (int)i; names.push_back(t); return (int)names.size() - 1; }
struct Entry { ue::FName name; uintptr_t texture; uint8_t guid[16]; };
int pngSize = 0, respawns = 0; std::map<std::wstring, void*> fns;
int32_t orange[22], blue[22];
uintptr_t texture(std::wstring n) { auto t = make(L"Texture2D", n); put<int32_t>(t, 0x1F0, 2048); put<int32_t>(t, 0x1F4, 1024); return t; }
uintptr_t material(std::wstring n, std::vector<std::pair<std::wstring, uintptr_t>> tx, uintptr_t parent) {
  auto m = make(L"MaterialInstanceConstant", n); auto e = new Entry[8]{}; for (size_t i = 0; i < tx.size(); i++) e[i] = { { nameId(tx[i].first), 0 }, tx[i].second, {} };
  put(m, 0x340, ue::TArray<Entry>{ e, (int)tx.size(), 8 }); put(m, 0x280, parent); return m; }
void buildCar() {
  auto car = make(L"Car_TA", L"car"), mesh = make(L"CarMeshComponent_TA", L"mesh"), body = make(L"ProductAsset_Body_TA", L"Body_" + std::to_wstring(blue[0] == 23 && SLOW > 0 && SLOW-- ? 320 : blue[0]));
  auto base = material(L"MIC_Base", { { L"Diffuse", texture(L"body_d") }, { L"Skin", texture(L"blank") }, { L"CurvatureMap", texture(L"curve") } }, make(L"Material", L"MAT_Body"));
  auto skin = material(L"MIC_Skin", blue[1] ? std::vector<std::pair<std::wstring, uintptr_t>>{ { L"1_Diffuse_Skin", texture(L"decal") }, { L"2_Diffuse_Skin_Mask", texture(L"decal_m") } } : std::vector<std::pair<std::wstring, uintptr_t>>{}, base);
  auto mats = new uintptr_t[2]{ material(L"MIC_Chassis", { { L"Diffuse", texture(L"ch") } }, 0), skin };
  put(body, 0x250, 1); put(body, 0x258, 0); put(mesh, 0x260, ue::TArray<uintptr_t>{ mats, 2, 2 }); put(mesh, 0x7B8, body); put(car, 0x7F8, mesh); CAR = car; CARBODY = blue[0]; }
uintptr_t painted(int id);
namespace ue {
bool init(std::string&) { return true; }
std::wstring nameOf(int32_t i) { return i >= 0 && i < (int)names.size() ? names[i] : L""; }
FName findName(const wchar_t* t) { return { nameId(t), 0 }; }
void* findFunction(const wchar_t*, const wchar_t* n) { return fns[n] = (void*)(fns.size() + 1); }
void* findClass(const wchar_t* n) { return (void*)make(L"Class", n); }
void* findObject(const wchar_t* n) { static std::map<std::wstring, void*> d; if (!d.count(n)) d[n] = (void*)make(std::wstring(n).find(L"Painted") != std::wstring::npos ? L"ProductAttribute_Painted_TA" : L"Texture2DDynamic", n); return d[n]; }
int32_t objectCount() { return (int32_t)table.size(); } uintptr_t objectAt(int32_t i) { return table[i]; } uintptr_t classOf(uintptr_t o) { auto n = className((void*)o); if (n.empty() || n == L"Class") return 0; if (!classes.count(n)) classes[n] = make(L"Class", n); return classes[n]; }
std::wstring className(void* o) { auto i = all.find((uintptr_t)o); return i == all.end() ? L"" : i->second->cls; }
std::wstring objectName(void* o) { auto i = all.find((uintptr_t)o); return i == all.end() ? L"" : i->second->name; }
bool read(const void* a, void* o, size_t n) { if ((uintptr_t)a < 4096) return false; /* guarded in the game */ memcpy(o, a, n); return true; }
bool write(void* a, const void* v, size_t n) { memcpy(a, v, n); return true; }
bool processEvent(void* o, void* f, void* p) { uintptr_t at = (uintptr_t)p, ob = (uintptr_t)o;
  if (f == fns[L"Create"]) { if (className(o) == L"Class") return true; // the real game does nothing there
    assert(get<uint8_t>(at, 8) == 2); auto t = make(L"Texture2DDynamic", L"dyn"); put(t, 0x150, get<int32_t>(at, 0)); put(t, 0x154, get<int32_t>(at, 4)); put(at, 16, t); }
  else if (f == fns[L"UpdateMipFromPNG"]) { auto d = get<TArray<uint8_t>>(at, 8); assert(d.data[1] == 'P'); pngSize = d.count; }
  else if (f == fns[L"GetMaterial"]) { auto m = get<TArray<uintptr_t>>(ob, 0x260); int i = get<int32_t>(at, 0); put(at, 8, i < m.count ? m.data[i] : (uintptr_t)0); }
  else if (f == fns[L"SetTextureParameterValue"]) { auto l = get<TArray<Entry>>(ob, 0x340); FName n = get<FName>(at, 0); int i = 0; while (i < l.count && l.data[i].name.index != n.index) i++;
    if (i == l.count) { l.data[i].name = n; l.count++; put(ob, 0x340, l); } l.data[i].texture = get<uintptr_t>(at, 8); }
  else if (f == fns[L"CreateInstance"]) { put(at, 8, ::painted(get<int32_t>(at, 0))); }
  else if (f == fns[L"RespawnInPlace"]) { respawns++; buildCar(); }
  return true; }
}
// a slot's attributes, as the game and BakkesMod keep them: a list of lists for each team, three of them in the player and one on the car
struct Slots { ue::TArray<uintptr_t> s[22]; }; Slots attrs[3][2]; int noAttribute = 0;
uintptr_t painted(int id) { auto o = make(L"ProductAttribute_Painted_TA", L"p"); put<int32_t>(o, 0x80, id); return o; }
void paint(int slot, int id, uintptr_t beside = 0) { for (auto& a : attrs) for (auto& t : a) { auto d = new uintptr_t[4]{}; int n = 0; if (beside) d[n++] = beside; if (id) d[n++] = painted(id); t.s[slot] = { d, n, 4 }; } }
std::string paintsOn(uintptr_t list) { std::string out; auto l = get<ue::TArray<ue::TArray<uintptr_t>>>(list, 0); for (int i = 0; i < l.count; i++) for (int k = 0; k < l.data[i].count; k++) if (all[l.data[i].data[k]]->cls == L"ProductAttribute_Painted_TA") out += std::to_string(i) + ":" + std::to_string(get<int32_t>(l.data[i].data[k], 0x80)) + " "; return out; }
void lists(uintptr_t pri) { const int at[3] = { 0x5E8, 0x560, 0x540 }; for (int p = 0; p < 3; p++) for (int t = 0; t < 2; t++) put(pri, at[p] + t * 16, ue::TArray<ue::TArray<uintptr_t>>{ attrs[p][t].s, 22, 22 }); }
std::string dressed(int mat = 1, uintptr_t car = 0) { std::string out; if (!car && !CAR) return "-"; auto mesh = get<uintptr_t>(car ? car : CAR, 0x7F8); auto m = get<ue::TArray<uintptr_t>>(mesh, 0x260).data[mat]; auto l = get<ue::TArray<Entry>>(m, 0x340);
  for (int i = 0; i < l.count; i++) if (all[l.data[i].texture]->cls == L"Texture2DDynamic") { auto n = names[l.data[i].name.index]; out += std::string(n.begin(), n.end()) + ":" + std::to_string(get<int32_t>(l.data[i].texture, 0x150)) + " "; } return out; }
#define CHECK(x) do { if (!(x)) { std::cout << "FAILED line " << __LINE__ << ": " #x "  [" << dressed() << "| " << dressed(0) << "| blue " << blue[0] << " " << blue[1] << " respawns " << respawns << "]\n"; exit(1); } } while (0)
int main(int, char** v) {
  namespace fs = std::filesystem; const fs::path dir = fs::path(v[1]) / "rlcareermode" / "garage"; fs::create_directories(dir / "skins" / "full"); fs::create_directories(dir / "skins" / "one");
  auto file = [&](fs::path f, std::string t) { std::ofstream(dir / f, std::ios::binary) << t; }; auto text = [&](fs::path f) { std::ifstream in(dir / f); return std::string(std::istreambuf_iterator<char>(in), {}); };
  auto png = [&](fs::path f, int w) { std::string b("\x89PNG\r\n\x1a\n", 8); b.resize(64); b[18] = (char)(w >> 8); b[19] = (char)w; b[22] = (char)(w >> 8); b[23] = (char)w; file(f, b); };
  png("skins/full/body.png", 1024); png("skins/full/mask.png", 512); png("skins/full/chassis.png", 256); png("skins/one/body.png", 2048);
  long long n = 0; auto wishes = [&](std::string mode, std::string more, long long ago = 0) { file("wear.txt", "v=1\nmode=" + mode + "\naside=38\nn=" + std::to_string(++n) + "\ntime=" + std::to_string(time(nullptr) - ago) + "\n" + more + "end\n"); };
  auto wish = [&](std::string more, bool on = true, long long ago = 0) { wishes(on ? "edit" : "off", more, ago); };
  CareerGarage p; ONMENU = [&] { if (MENU) p.OnOpen(); else p.OnClose(); }; auto& g = *p.gameWrapper; auto& cv = p.cvarManager->cvars; g.dir = v[1]; cv["cl_itemmod_enabled"].v = "0"; cv["cl_itemmod_code"].v = "MINE";
  PRI = make(L"PRI_TA", L"me"); for (int i = 0; i < 22; i++) blue[i] = orange[i] = 100 + i; orange[0] = 77;
  put(PRI, 0x5C8, ue::TArray<int32_t>{ blue, 22, 22 }); put(PRI, 0x5D8, ue::TArray<int32_t>{ orange, 22, 22 }); buildCar(); auto cam = make(L"Camera_TA", L"cam");
  file("own-item-mod.txt", "1\tCRASHED\nend\n");
  p.onLoad(); assert(p.cvarManager->all.find("ready") != std::string::npos);
  auto run = [&](double s) { for (int i = 0; i < s * 60; i++) { TICK += 17; g.frame(""); if (CAR) g.hook(ActorWrapper(cam), nullptr, ""); } }; auto view = [&] { return get<POV>(cam, 0x43C); };
  auto said = [&](std::string k) { auto t = text("now.txt"); auto i = t.find("\n" + k + "="); return i == std::string::npos ? std::string("?") : t.substr(i + k.size() + 2, t.find('\n', i + 1) - i - k.size() - 2); };
  // no editor: nothing of the player's is touched, only what a crash left behind is put back
  run(2); CHECK(!fs::exists(dir / "now.txt") && FROZEN == -1 && view().FOV == 0 && cv["cl_itemmod_code"].v == "MINE"); run(8); CHECK(cv["cl_itemmod_code"].v == "CRASHED" && cv["cl_itemmod_enabled"].v == "1" && !fs::exists(dir / "own-item-mod.txt")); cv["cl_itemmod_enabled"].v = "0"; cv["cl_itemmod_code"].v = "MINE";
  // open with nothing changed: the camera, no new car
  wish(""); run(1); CHECK(FROZEN == 1 && respawns == 0 && said("state") == "ready" && said("n") == "1" && said("body") == "100"); Vector a = view().location; run(1); CHECK(view().location.X != a.X); CHECK(std::abs(std::hypot(std::hypot(view().location.X - 100, view().location.Y - 200), view().location.Z - 32) - 330) < 2);
  // body, items, paints: one new car, and the answer only once it is there
  wish("body=4284\nitems=1:0,2:55\ncode=ABC+/=\n"); run(0.3); CHECK(respawns == 0 && said("n") == "1" && blue[0] == 4284); run(0.6); CHECK(respawns == 1 && said("n") == "2" && blue[0] == 4284 && orange[0] == 4284 && blue[1] == 0 && orange[2] == 55 && blue[3] == 103); CHECK(cv["cl_itemmod_code"].v == "ABC+/=" && cv["cl_itemmod_enabled"].v == "1" && text("own-item-mod.txt") == "0\tMINE\nend\n");
  // the editor's page in the game: BakkesMod's window opens for it, keeps your clicks once it is on screen, comes back when it was closed, and goes with the editor
  { const std::string look = "body=4284\nitems=1:0,2:55\ncode=ABC+/=\n"; CHECK(MENU == 0 && PIPE == ""); wish(look + "window=rlcm-garage-12ab\n"); run(0.5); CHECK(MENU == 1 && PIPE == "rlcm-garage-12ab" && !p.ShouldBlockInput()); TROUBLE = "no graphics device"; run(0.3); CHECK(p.cvarManager->all.find("window: no graphics device") != std::string::npos);
    SHOWN = true; run(1.5); CHECK(p.ShouldBlockInput() && said("window") == "1" && respawns == 1); MENU = 0; p.OnClose(); run(1.5); CHECK(MENU == 1); wish(look + "window=..\\x\n"); run(1.5); CHECK(PIPE == "" && MENU == 0); wish(look + "window=b\n"); run(1.2); CHECK(MENU == 1); wish(look); run(1.5); CHECK(MENU == 0 && !p.ShouldBlockInput() && said("window") == "0" && respawns == 1); TROUBLE = ""; SHOWN = false; }
  // pointing across several items: one new car for the last
  for (int i = 0; i < 4; i++) { wish("body=4284\nitems=1:0,2:" + std::to_string(60 + i) + "\ncode=ABC\n"); run(0.15); } run(1); CHECK(respawns == 2 && blue[2] == 63);
  // a skin: no new car, each picture in its place; another; none
  const std::string same = "body=4284\nitems=1:0,2:63\ncode=ABC\n"; wish(same + "skin=full\n"); run(0.3); CHECK(respawns == 2 && dressed() == "Diffuse:1024 Skin:512 " && dressed(0) == "Diffuse:256 " && said("n") == std::to_string(n));
  wish(same + "skin=one\n"); run(0.3); CHECK(dressed() == "Diffuse:2048 Skin:4 " && dressed(0) == ""); buildCar(); run(0.2); CHECK(dressed() == "Diffuse:2048 Skin:4 "); wish(same); run(0.3); CHECK(dressed() == "" && respawns == 2);
  wish("body=4284\nitems=1:9,2:63\ncode=ABC\nskin=full\n"); run(1); CHECK(respawns == 3 && dressed() == "1_Diffuse_Skin:1024 2_Diffuse_Skin_Mask:512 Diffuse:1024 Skin:512 " && dressed(0) == "Diffuse:256 ");
  // nothing from outside the skins folder, nothing half written
  wish(same + "skin=..\n"); run(1); CHECK(dressed() == ""); file("wear.txt", "mode=edit\nn=999\ntime=" + std::to_string(time(nullptr)) + "\nbody=23\n"); run(1); CHECK(blue[0] == 4284);
  // the view: dragged, and it stops turning by itself
  file("view.txt", "0 14 330 .\n"); run(1); a = view().location; run(1); CHECK(std::abs(view().location.X - a.X) < 0.5); file("view.txt", "90 40 200 .\n"); run(2); CHECK(view().location.Z > 150 && std::abs(std::hypot(std::hypot(view().location.X - 100, view().location.Y - 200), view().location.Z - 32) - 200) < 2); file("view.txt", "x"); run(0.2);
  // closed: everything as it was
  wish("", false); run(1); CHECK(blue[0] == 100 && orange[0] == 77 && blue[1] == 101 && blue[2] == 102 && FROZEN == 0 && cv["cl_itemmod_code"].v == "MINE" && cv["cl_itemmod_enabled"].v == "0" && !fs::exists(dir / "own-item-mod.txt") && !fs::exists(dir / "now.txt")); int cars = respawns; run(2); CHECK(respawns == cars && cars == 5);
  // the hub closed or crashed; free play left with the editor open: the settings go back at once
  wish("items=2:9\ncode=Z\n"); run(1); CHECK(blue[2] == 9); wish("items=2:9\ncode=Z\n", true, 30); run(1); CHECK(blue[2] == 102 && cv["cl_itemmod_code"].v == "MINE"); wish("window=c\n"); run(1.5); CHECK(MENU == 1); wish("window=c\n", false); run(1.5); CHECK(MENU == 0 && PIPE == "");
  wish("items=2:9\ncode=Z\nskin=one\n"); run(1); CHECK(cv["cl_itemmod_code"].v == "Z"); FREEPLAY = false; CAR = 0; run(0.2); CHECK(cv["cl_itemmod_code"].v == "MINE" && !fs::exists(dir / "now.txt")); buildCar(); cars = respawns; run(1); CHECK(respawns == cars && dressed() == "");
  FREEPLAY = true; for (int i = 0; i < 22; i++) blue[i] = orange[i] = 200 + i; PRI = make(L"PRI_TA", L"me2"); put(PRI, 0x5C8, ue::TArray<int32_t>{ blue, 22, 22 }); put(PRI, 0x5D8, ue::TArray<int32_t>{ orange, 22, 22 });
  wish("items=2:9\n"); run(1); CHECK(blue[2] == 9 && blue[3] == 203); p.cvarManager->cmd["garage_info"]({}); g.now = 0; CHECK(text("info.txt").find("MIC_Chassis") != std::string::npos);
  // saved: the preset stays on in this free play, with your own camera, until you leave it; opened again, your own items are still known
  wishes("edit", "body=23\nitems=2:9\ncode=Q\nskin=full\n"); run(1.5); wishes("stay", "body=23\nitems=2:9\ncode=Q\nskin=full\n"); run(0.3); a = view().location; run(1); CHECK(said("mode") == "stay" && FROZEN == 0 && blue[0] == 23 && dressed() != "" && cv["cl_itemmod_code"].v == "Q" && view().location.X == a.X); cars = respawns; run(2); CHECK(respawns == cars); CHECK(text("own-body.txt") == "200 23\nend\n");
  wishes("edit", "body=23\nitems=2:9\ncode=Q\nskin=full\n"); run(1); CHECK(FROZEN == 1 && respawns == cars); wish("", false); run(1); CHECK(blue[0] == 200 && cv["cl_itemmod_code"].v == "MINE" && FROZEN == 0 && text("own-body.txt") == "200 0\nend\n");
  // free play started again with the editor open: dressed again
  auto fresh = [&](int from) { for (int i = 0; i < 22; i++) blue[i] = orange[i] = from + i; PRI = make(L"PRI_TA", L"p"); put(PRI, 0x5C8, ue::TArray<int32_t>{ blue, 22, 22 }); put(PRI, 0x5D8, ue::TArray<int32_t>{ orange, 22, 22 }); };
  wish("body=23\n"); run(1); fresh(300); buildCar(); run(1); CHECK(blue[0] == 23 && dressed() == ""); wish("", false); run(1); CHECK(blue[0] == 300);
  // free play that only just started puts its own list and car back a moment later: the skin never goes on that car, and the preset comes back
  { fresh(320); buildCar(); run(0.5); wish("body=23\nitems=1:0\nskin=full\n"); run(0.7); for (int i = 0; i < 22; i++) blue[i] = orange[i] = 320 + i; buildCar(); cars = respawns; for (int i = 0; i < 60; i++) { run(0.017); CHECK(CARBODY == 23 || dressed() == ""); }
    CHECK(blue[0] == 23 && orange[0] == 23 && CARBODY == 23 && respawns == cars + 1 && dressed() == "Diffuse:1024 Skin:512 "); run(3); CHECK(respawns == cars + 1); wish("", false); run(1); CHECK(blue[0] == 320 && blue[1] == 321 && dressed() == ""); }
  // the new body is slow to load: the game names it, but draws your own car. No skin on it; the car is built again, and not forever
  { fresh(320); buildCar(); run(0.5); SLOW = 1; cars = respawns; wish("body=23\nitems=1:0\nskin=full\n"); run(1); CHECK(CARBODY == 23 && dressed() == "" && respawns == cars + 1); run(1.2); CHECK(respawns == cars + 2 && dressed() == "Diffuse:1024 Skin:512 "); run(3); CHECK(respawns == cars + 2);
    wish("", false); run(1); SLOW = 99; cars = respawns; wish("body=23\nitems=1:0\nskin=full\n"); run(12); CHECK(respawns == cars + 4); SLOW = 0; wish("", false); run(1); CHECK(blue[0] == 320); }
  // an item the game itself takes out stays out: no car after car
  { wish("body=23\nitems=2:9\n"); run(1.5); cars = respawns; blue[2] = 0; run(3); CHECK(respawns == cars && blue[2] == 0); wish("", false); run(1); CHECK(blue[2] == 322); fresh(300); buildCar(); run(0.5); }
  // paints: BakkesMod leaves the last one on an item that has none any more, so it is taken off here; another attribute stays, your own paint comes back
  { fresh(320); auto other = make(L"ProductAttribute_Certified_TA", L"c"); paint(0, 0); paint(2, 7, other); lists(PRI); buildCar(); run(0.5); const uintptr_t c = PRI + 0x5E8, o = PRI + 0x5F8, f = PRI + 0x540; CHECK(paintsOn(c) == "2:7 ");
    wish("body=23\nitems=2:55\npaints=0:12,2:0\ncode=ABC\n"); run(0.2); paint(0, 12); run(1); cars = respawns; CHECK(paintsOn(c) == "0:12 " && paintsOn(o) == "0:12 " && paintsOn(f) == "0:12 " && attrs[0][0].s[2].count == 1 && attrs[0][0].s[2].data[0] == other);
    wish("body=23\nitems=2:55\npaints=0:0,2:0\ncode=ABD\n"); run(1.5); CHECK(paintsOn(c) == "" && paintsOn(o) == "" && paintsOn(f) == "" && respawns == cars + 1); run(2); CHECK(respawns == cars + 1);
    paint(0, 12); wish("items=2:55\npaints=2:0\n"); run(1); CHECK(paintsOn(c) == "" && blue[0] == 320); wish("", false); run(1); CHECK(paintsOn(c) == "2:7 " && paintsOn(f) == "2:7 " && attrs[0][0].s[2].data[0] == other && blue[2] == 322);
    paint(0, 5); wish("body=23\n"); run(1); CHECK(paintsOn(c) == "0:5 2:7 "); wish("", false); run(1); CHECK(paintsOn(c) == "0:5 2:7 "); // a hub that says nothing about paints
    put(PRI, 0x5E8, ue::TArray<ue::TArray<uintptr_t>>{ (ue::TArray<uintptr_t>*)blue, 5000, 22 }); wish("body=23\npaints=0:0\n"); run(1); CHECK(blue[0] == 23 && blue[1] == 321); wish("", false); run(1); CHECK(blue[0] == 320); fresh(300); buildCar(); run(0.5); } // something else in its place: left alone
  // a match: free play is left alone and its settings go back first; then the body before the first car, the skin on it, BakkesMod's item mod untouched
  wish("body=23\ncode=Q\n"); run(1); wishes("match", "body=23\nitems=1:0\ncode=Q\nskin=full\n"); run(1); CHECK(cv["cl_itemmod_code"].v == "MINE" && blue[0] == 300 && !fs::exists(dir / "now.txt")); FREEPLAY = false; INGAME = true; CAR = 0; fresh(400); cv["cl_itemmod_code"].v = "HUBS"; cars = respawns; auto noCar = [&](double s) { for (int i = 0; i < s * 60; i++) { TICK += 17; g.frame(""); g.hook(ActorWrapper(cam), nullptr, ""); } };
  noCar(1); CHECK(blue[0] == 23 && blue[1] == 0 && blue[2] == 402 && respawns == cars); buildCar(); run(2); CHECK(respawns == cars && dressed() == "Diffuse:1024 Skin:512 " && FROZEN == 0 && cv["cl_itemmod_code"].v == "HUBS"); buildCar(); run(0.4); CHECK(dressed() == "Diffuse:1024 Skin:512 "); // after a goal
  // a goal's replay: copies of the cars, with players of their own. Yours gets the skin, the bots' do not; a new one in the middle of it too
  { auto me = std::make_pair(std::string("765"), std::string("r1nnit")), bot = std::make_pair(std::string("0"), std::string("Bot")); PLAYERS[PRI] = me; const uintptr_t real = CAR; auto copyOf = [&](std::pair<std::string, std::string> who) { buildCar(); const uintptr_t car = CAR, pri = make(L"PRI_TA", L"copy"); PLAYERS[pri] = who; DRIVERS[car] = pri; return car; };
    const uintptr_t a1 = copyOf(bot), a2 = copyOf(me); CAR = 0; g.events["Function ReplayDirector_TA.Playing.BeginState"](""); noCar(0.5); CHECK(dressed(1, a2) == "Diffuse:1024 Skin:512 " && dressed(0, a2) == "Diffuse:256 " && dressed(1, a1) == ""); CHECK(p.cvarManager->all.find("replay: your car found") != std::string::npos);
    const uintptr_t a3 = copyOf(me); CAR = 0; noCar(0.5); CHECK(dressed(1, a3) == "Diffuse:1024 Skin:512 "); g.events["Function ReplayDirector_TA.Playing.EndState"](""); CAR = real; const uintptr_t a4 = copyOf(me); CAR = real; run(1); CHECK(dressed(1, a4) == "" && dressed() == "Diffuse:1024 Skin:512 ");
    g.events["Function TAGame.GameEvent_Soccar_TA.EventMatchEnded"](""); run(0.5); CHECK(dressed(1, a4) != ""); g.events["Function ReplayDirector_TA.Playing.BeginState"](""); PLAYERS[PRI] = { "999", "x" }; run(0.3); g.events["Function ReplayDirector_TA.Playing.EndState"](""); CHECK(p.cvarManager->all.find("not found among") != std::string::npos); PLAYERS[PRI] = me; }
  fresh(500); CARBODY = 0; { int b = blue[0]; buildCar(); CARBODY = b; } run(2); CHECK(blue[0] == 23 && respawns == cars + 1 && CARBODY == 23); // the next game of the series, its car there first
  ONLINE = true; fresh(600); buildCar(); run(2); CHECK(blue[0] == 600 && !fs::exists(dir / "now.txt")); ONLINE = false; INGAME = false; FREEPLAY = true; run(1); CHECK(blue[0] == 600 && FROZEN == 0 && cv["cl_itemmod_code"].v == "HUBS"); cv["cl_itemmod_code"].v = "MINE"; fresh(200); buildCar(); wish("items=2:9\n"); run(1); CHECK(blue[2] == 9);
  p.onUnload(); CHECK(blue[2] == 202 && !g.hook && !g.frame); std::cout << "OK\n"; }
