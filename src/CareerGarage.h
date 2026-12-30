// Career Garage - the game's side of the Career Mode Modifier's live preset editor. In free play it stands a camera beside your
// car, and the car wears what the hub asks for: items, paints, colours, another body, a picture of yours as its skin.
// Free play only, never online, and only you see it. Closing the editor gives everything back as it was.
#pragma once
#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "ue.h"
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#pragma comment(lib, "pluginsdk.lib")

struct TextureSlot { ue::FName name; std::string text; uintptr_t texture; };

// what the hub asks for (garage\wear.txt)
struct Wish {
	bool open = false;
	int aside = 0;                           // percent of the game's window the editor covers, on the right
	long long n = 0, time = 0;               // the number of this change; when the hub last wrote, in seconds
	int body = 0;                            // 0: your own
	std::map<int, int> items;                // slot -> product, for the slots that are not your own
	std::string code, skin;                  // BakkesMod's item mod code (paints and colours); a folder in garage\skins
};

class CareerGarage : public BakkesMod::Plugin::BakkesModPlugin {
public:
	void onLoad() override;
	void onUnload() override;

private:
	void log(const std::string& m);
	bool inFreeplay();
	bool hasCar();
	void idle();
	void look();
	void tell(const char* state);

	bool readWish(Wish& out);
	void open();
	void close();
	void placeCamera(CameraWrapper camera);
	void readView();

	ue::TArray<int32_t> products(int team);
	void rememberOwn();
	bool dress(const Wish& w);
	bool itemMod(const std::string& code);
	void ownItemModBack();
	void askRebuild(int ms);
	void rebuildCar();

	uintptr_t carMesh();
	uintptr_t materialOf(uintptr_t mesh, uintptr_t indexAt);
	std::vector<TextureSlot> texturesOf(uintptr_t material);
	uintptr_t picture(const std::filesystem::path& file);
	uintptr_t makeTexture(std::vector<uint8_t>& png, const std::string& name);
	bool keep(uintptr_t object, bool on);
	void skinOff();
	void skinOn();
	bool stillOn();
	void forgetChanged();
	void put(uintptr_t material, uintptr_t texture, bool (*fits)(const std::string&));
	void info();

	bool ready = false, editing = false, pending = false;
	unsigned long long lastLook = 0, lastTell = 0, lastFreeze = 0, lastFrame = 0, rebuildAt = 0, loadedAt = 0;
	std::filesystem::path folder, logFile;

	Wish now;
	long long doneN = 0;
	uintptr_t ownPri = 0;
	std::vector<int32_t> own[2];             // your items as they were, for each side: 0 blue, 1 orange
	std::string modCode, modNow;             // your item mod as it was ("1\tcode"), and the code of ours that is on
	bool modOurs = false;

	// the camera: where it should be, and where it is on its way there
	bool moved = false;
	float turn = 210.f, up = 14.f, away = 330.f, turnNow = 210.f, upNow = 14.f, awayNow = 330.f, viewTurn = 0.f;

	struct Changed { uintptr_t material; ue::FName name; uintptr_t before, ours; bool kept; };
	std::vector<Changed> changed;            // what the skin replaced on the car that is there now
	uintptr_t skinnedMesh = 0;
	unsigned long long lastCheck = 0;
	std::string skinWorn;
	struct Loaded { std::string file; long long stamp; uintptr_t texture; };
	std::vector<Loaded> loaded;              // pictures made into textures, the last used at the end

	void *defaultDynamic = nullptr, *clsDynamic = nullptr;
	void *fnCreate = nullptr, *fnPng = nullptr, *fnGetMaterial = nullptr, *fnSetTexture = nullptr, *fnReplicated = nullptr, *fnRespawn = nullptr;
	ue::FName nameLoadouts;
};
