// Career Garage - the game's side of the Career Mode Modifier's car presets. While their live editor is open, a camera stands beside
// your car in free play and the car wears what you click in the hub: items, paints, colours, another body, a picture of yours as its skin.
// What you saved stays on for that free play, and in your career matches the car gets the preset's body and skin.
// Never in an online game, and only you see it. Afterwards everything is as it was.
#pragma once
#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/plugin/pluginwindow.h"
#include "HubWindow.h"
#include "ue.h"
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#pragma comment(lib, "pluginsdk.lib")

struct TextureSlot { ue::FName name; std::string text; uintptr_t texture; };

// Edit: free play with the editor open. Stay: that free play afterwards. Match: a game against bots that the hub started.
enum class Mode { Off, Edit, Stay, Match };

// what the hub asks for (garage\wear.txt)
struct Wish {
	Mode mode = Mode::Off;
	int aside = 0;                           // percent of the game's window the editor covers, on the right
	long long n = 0, time = 0;               // the number of this change; when the hub last wrote, in seconds
	int body = 0;                            // 0: your own
	std::map<int, int> items;                // slot -> product, for the slots that are not your own
	bool saysPaints = false;                 // the hub named the paints: slot -> paint, 0 for an item that has none
	std::map<int, int> paints;
	std::string code, skin;                  // BakkesMod's item mod code (paints and colours); a folder in garage\skins
	std::string window;                      // the pipe the editor's page comes through (HubWindow.h); empty: the hub shows it over the game
};

class CareerGarage : public BakkesMod::Plugin::BakkesModPlugin, public BakkesMod::Plugin::PluginWindow {
public:
	void onLoad() override;
	void onUnload() override;

	// the editor's page, as a window of BakkesMod's: that way it is drawn in the game, and the game gets no clicks or keys meanwhile
	void Render() override { window.render(); }
	std::string GetMenuName() override { return "careergarage"; }
	std::string GetMenuTitle() override { return "Career Garage"; }
	void SetImGuiContext(uintptr_t ctx) override { HubWindow::context(ctx); }
	bool ShouldBlockInput() override { return window.shown(); }
	bool IsActiveOverlay() override { return false; }
	void OnOpen() override { menuOpen = true; }
	void OnClose() override { menuOpen = false; }

private:
	void log(const std::string& m);
	bool offline();
	bool inFreeplay();
	bool belongs(Mode m);
	bool hasCar();
	void idle();
	void look();
	void tell(const char* state);

	bool readWish(Wish& out);
	void open(Mode m);
	void close();
	void menu(bool open);
	void noteOwnBody();
	void placeCamera(CameraWrapper camera);
	void readView();

	uintptr_t myPri();
	ue::TArray<int32_t> products(int team);
	void rememberOwn();
	int32_t wanted(const Wish& w, int team, int slot);
	bool dress(const Wish& w);
	bool listLost();
	bool wrongBody();
	std::string bodyThere();
	void knowBody(int32_t body);
	std::vector<uintptr_t> paintLists(int team);
	bool attributes(uintptr_t list, int slot, ue::TArray<uintptr_t>& out);
	int paintIn(uintptr_t list, int slot);
	bool paintTo(uintptr_t list, int slot, int paint);
	void rememberPaints();
	bool paints(const Wish& w);
	void checkPaints();
	bool itemMod(const std::string& code);
	void ownItemModBack();
	void tellGame();
	void rebuildCar();

	uintptr_t carMesh();
	uintptr_t materialOf(uintptr_t mesh, uintptr_t indexAt);
	std::vector<TextureSlot> texturesOf(uintptr_t material);
	uintptr_t picture(const std::filesystem::path& file);
	uintptr_t makeTexture(std::vector<uint8_t>& png, const std::string& name);
	bool keep(uintptr_t object, bool on);
	void skinOff();
	void skinOn();
	struct Changed { uintptr_t material; ue::FName name; uintptr_t before, ours; bool kept; };
	bool stillOn(const std::vector<Changed>& on);
	bool wearSkin(uintptr_t mesh, std::vector<Changed>& to);
	void copies();
	void noCopies();
	std::string whoIs(uintptr_t pri);
	void forget(std::vector<Changed>& on);
	void put(uintptr_t material, uintptr_t texture, bool (*fits)(const std::string&), std::vector<Changed>& to);
	void info();

	HubWindow window;
	std::atomic<bool> menuOpen{ false };
	unsigned long long lastMenu = 0;
	std::string windowSaid;                  // what the log last said about it

	Mode mode = Mode::Off;
	bool ready = false, pending = false;
	unsigned long long lastLook = 0, lastTell = 0, lastFreeze = 0, lastFrame = 0, rebuildAt = 0, lastSure = 0, wrongSince = 0, paintsAt = 0, carSeen = 0, loadedAt = 0;
	std::filesystem::path folder, logFile;

	Wish now;
	long long doneN = 0;
	uintptr_t ownPri = 0, notedPri = 0;
	std::vector<int32_t> own[2];             // your items as they were, for each side: 0 blue, 1 orange
	std::map<int, int> ownPaint[2];          // and their paints, by slot
	std::string paintsSaid = "?";            // what the log last said about the car's paints
	std::string modCode, modNow;             // your item mod as it was ("1\tcode"), and the code of ours that is on
	bool modOurs = false;
	std::string ownBody;                     // your garage's body as the game names the car that is drawn, and its product
	int32_t ownBodyId = 0;
	int again = 0;                           // how often this look had to be put on once more

	// the camera: where it should be, and where it is on its way there
	bool moved = false;
	float turn = 210.f, up = 14.f, away = 330.f, turnNow = 210.f, upNow = 14.f, awayNow = 330.f, viewTurn = 0.f;

	std::vector<Changed> changed;            // what the skin replaced on the car that is there now
	uintptr_t skinnedMesh = 0;
	unsigned long long lastCheck = 0;
	std::string skinWorn, skinLogged;
	// a goal's replay, and the winners afterwards, are played by copies of the cars: yours is looked for, a part of the game's objects each frame
	struct Copy { uintptr_t mesh; std::vector<Changed> changed; };
	std::vector<Copy> mine;
	bool replaying = false, over = false;
	int32_t seekAt = 0;
	unsigned long long carGone = 0;
	int copiesSeen = 0;
	std::string copiesTold;
	std::map<uintptr_t, bool> carClass;

	struct Loaded { std::string file; long long stamp; uintptr_t texture; };
	std::vector<Loaded> loaded;              // pictures made into textures, the last used at the end

	void *defaultDynamic = nullptr, *clsDynamic = nullptr;
	void *defaultPainted = nullptr, *clsPainted = nullptr, *fnMakePaint = nullptr, *fnTakeAttribute = nullptr, *fnPaintAgain = nullptr;   // without them only a paint of your own can't come back
	void *fnCreate = nullptr, *fnPng = nullptr, *fnGetMaterial = nullptr, *fnSetTexture = nullptr, *fnReplicated = nullptr, *fnRespawn = nullptr;
	ue::FName nameLoadouts;
};
