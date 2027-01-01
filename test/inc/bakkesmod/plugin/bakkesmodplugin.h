// Stand-in for the BakkesMod SDK: just enough to run the plugin's logic without the game
#pragma once
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>
#define BAKKESMOD_PLUGIN(a, b, c, d)
#define PERMISSION_ALL 0
struct Vector { float X = 0, Y = 0, Z = 0; Vector() {} Vector(float x, float y, float z) : X(x), Y(y), Z(z) {} };
struct Rotator { int Pitch = 0, Yaw = 0, Roll = 0; Rotator() {} Rotator(int p, int y, int r) : Pitch(p), Yaw(y), Roll(r) {} };
struct POV { Vector location; Rotator rotation; float FOV = 0; };
struct Base { uintptr_t memory_address = 0; bool IsNull() const { return !memory_address; } };
extern int FROZEN; extern uintptr_t CAR;
struct UniqueIDWrapper { std::string s; std::string str() const { return s; } };
struct UnrealStringWrapper { std::string s; bool IsNull() { return false; } std::string ToString() { return s; } };
extern std::map<uintptr_t, std::pair<std::string, std::string>> PLAYERS; extern std::map<uintptr_t, uintptr_t> DRIVERS;
struct PriWrapper : Base { PriWrapper(uintptr_t a) { memory_address = a; } UniqueIDWrapper GetUniqueIdWrapper() { return { PLAYERS[memory_address].first }; } UnrealStringWrapper GetPlayerName() { return { PLAYERS[memory_address].second }; } };
extern uintptr_t PRI; extern int CARBODY;
struct CarWrapper : Base { CarWrapper(uintptr_t a) { memory_address = a; } Vector GetLocation() { return { 100, 200, 17 }; } void Stop() {} void SetFrozen(unsigned long f) { FROZEN = (int)f; } PriWrapper GetPRI() { auto d = DRIVERS.find(memory_address); return d == DRIVERS.end() ? PRI : d->second; } unsigned long GetbDeleteMe() { return !DRIVERS.count(memory_address) && memory_address != CAR; } int GetLoadoutBody() { return CARBODY; } };
struct PlayerControllerWrapper : Base { PlayerControllerWrapper(uintptr_t a) { memory_address = a; } PriWrapper GetPRI() { return PRI; } };
struct ActorWrapper : Base { ActorWrapper(uintptr_t a) { memory_address = a; } };
struct CameraWrapper : Base { CameraWrapper(uintptr_t a) { memory_address = a; } void SetPOV(POV) {} };
struct GameWrapper;
struct CVar { std::string v; };
struct CVarWrapper { CVar* c; std::string getStringValue() { return c->v; } bool getBoolValue() { return c->v == "1"; } void setValue(std::string s) { c->v = s; } void setValue(int i) { c->v = std::to_string(i); } explicit operator bool() { return c; } };
extern int MENU; extern std::function<void()> ONMENU;
struct CVarManagerWrapper { void executeCommand(std::string c, bool) { if (c == "togglemenu careergarage") { MENU ^= 1; ONMENU(); } } std::map<std::string, std::function<void(std::vector<std::string>)>> cmd; std::string all; std::map<std::string, CVar> cvars; CVarWrapper getCvar(std::string n) { return { cvars.count(n) ? &cvars[n] : nullptr }; } void log(const std::string& m) { all += m + "\n"; std::cout << m << "\n"; }
  void registerNotifier(std::string n, std::function<void(std::vector<std::string>)> f, std::string, unsigned char) { cmd[n] = f; } };
extern uintptr_t CAR; extern bool FREEPLAY, INGAME, ONLINE;
struct GameWrapper { std::filesystem::path dir; std::function<void(ActorWrapper, void*, std::string)> hook; std::multimap<double, std::function<void(GameWrapper*)>> later; double now = 0;
  std::filesystem::path GetDataFolder() { return dir; } bool IsInFreeplay() { return FREEPLAY; } bool IsInOnlineGame() { return ONLINE; } bool IsInGame() { return INGAME; } PlayerControllerWrapper GetPlayerController() { return INGAME || FREEPLAY ? 1 : 0; } CarWrapper GetLocalCar() { return CAR; }
  void Execute(std::function<void(GameWrapper*)> f) { f(this); } void SetTimeout(std::function<void(GameWrapper*)> f, float s) { later.emplace(now + s, f); }
  void Toast(std::string, std::string, std::string, float) {} std::function<void(std::string)> frame; std::map<std::string, std::function<void(std::string)>> events; void HookEventPost(std::string n, std::function<void(std::string)> f) { if (n == "Function Engine.GameViewportClient.Tick") frame = f; else events[n] = f; } void UnhookEventPost(std::string n) { hook = nullptr; frame = nullptr; events.erase(n); }
  template <class T> void HookEventWithCallerPost(std::string, std::function<void(T, void*, std::string)> f) { hook = f; } };
namespace BakkesMod::Plugin { struct BakkesModPlugin { std::shared_ptr<CVarManagerWrapper> cvarManager = std::make_shared<CVarManagerWrapper>(); std::shared_ptr<GameWrapper> gameWrapper = std::make_shared<GameWrapper>(); virtual void onLoad() {} virtual void onUnload() {} virtual ~BakkesModPlugin() {} }; }
