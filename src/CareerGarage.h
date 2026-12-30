// Career Garage - a live car editor for free play. TEST VERSION: proves the three risky parts on a real car
// (a camera that turns around it, a changed body, a picture as its skin) and writes down what it finds.
#pragma once
#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "ue.h"
#include <filesystem>
#include <string>
#include <vector>

#pragma comment(lib, "pluginsdk.lib")

struct TextureSlot { ue::FName name; std::string text; uintptr_t texture; };

class CareerGarage : public BakkesMod::Plugin::BakkesModPlugin {
public:
	void onLoad() override;
	void onUnload() override;

private:
	void log(const std::string& m);
	bool allowed();
	void onTick(uintptr_t camera);
	void turntable(bool on);
	void placeCamera(CameraWrapper camera);

	int productAt(int team, int slot);
	bool setProduct(int slot, int id, int only = -1);
	void rebuildCar();

	uintptr_t carMesh();
	uintptr_t skinMaterial(uintptr_t mesh);
	std::vector<TextureSlot> texturesOf(uintptr_t material);
	uintptr_t loadPicture(const std::filesystem::path& file);
	void keep(uintptr_t object, bool on);
	bool wears(uintptr_t material, uintptr_t texture);
	int wearSkin(uintptr_t material, uintptr_t texture, const std::string& only);
	void info();
	void tellAbout();
	void test();
	void eachSlot();

	bool ready = false, turning = false, manual = false;
	float angle = 210.f;
	unsigned long long lastTick = 0, lastSkin = 0;
	uintptr_t skin = 0, refusedBy = 0;      // the picture on the car; a material that has no place for it
	int own[2][2] = { { -1, -1 }, { -1, -1 } }; // body and decal before the test, for each side
	std::string skinOnly;
	std::filesystem::path folder, logFile;

	void* clsDynamic = nullptr;
	void *fnCreate = nullptr, *fnPng = nullptr, *fnGetMaterial = nullptr, *fnSetTexture = nullptr, *fnReplicated = nullptr, *fnRespawn = nullptr;
	ue::FName nameLoadouts;
};
