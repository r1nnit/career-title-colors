// Career Garage - see CareerGarage.h.
// Only ever in free play: nothing here runs in an online game, and only the player at this PC sees the change.
// F6 console:
//   garage_test                 the whole test, about half a minute, with a line on screen for each step
//   garage_turn                 the turning camera on / off
//   garage_item <slot> <id>     0 body, 1 decal, 2 wheels, 3 boost, 4 antenna, 5 topper ...
//   garage_skin <picture.png>   a picture from bakkesmod\data\rlcareermode\garage on the car ("off" takes it off)
//   garage_slots                the test picture on each of the car's texture places in turn, to see which is which
//   garage_info                 writes the car's materials to garage\info.txt
#include "CareerGarage.h"
#include "test_picture.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <windows.h>

BAKKESMOD_PLUGIN(CareerGarage, "Career Garage (test)", "0.1.1", PLUGINTYPE_FREEPLAY)

// Rocket League's layouts today. A wrong one reads as "not found" in the log (every read is guarded).
constexpr uintptr_t OBJECT_FLAGS = 0x10;            // UObject, uint64
constexpr uint64_t KEEP_FLAG = 0x4000;              // RF_RootSet: the game's cleanup leaves it alone
constexpr uintptr_t VEHICLE_CARMESH = 0x7F8;        // AVehicle_TA::CarMesh
constexpr uintptr_t MESH_MATERIALS = 0x260;         // UMeshComponent::Materials
constexpr uintptr_t CARMESH_BODY = 0x7B8;           // UCarMeshComponentBase_TA::BodyAsset, then SkinAsset, WheelAsset
constexpr uintptr_t BODY_SKIN_INDEX = 0x250;        // UProductAsset_Body_TA::SkinMaterialIndex, Brakelight, Chassis, Boost
constexpr uintptr_t MATERIAL_PARENT = 0x280;        // UMaterialInstance::Parent
constexpr uintptr_t MATERIAL_TEXTURES = 0x340;      // UMaterialInstanceConstant::TextureParameterValues
constexpr uintptr_t MATERIAL_SCALARS = 0x330, MATERIAL_VECTORS = 0x350;
constexpr uintptr_t PRI_LOADOUTS = 0x5C8;           // APRI_TA::ClientLoadouts, one list of product ids a team
constexpr uintptr_t CAMERA_VIEW = 0x43C;            // ACamera::CameraCache.POV: place, direction, field of view
static_assert(sizeof(POV) == 28, "the game's TPOV is 28 bytes");
constexpr uintptr_t DYNAMIC_SIZE = 0x150, TEXTURE_SIZE = 0x1F0; // width and height of a Texture2DDynamic / Texture2D
constexpr int BODY_OCTANE = 23, BODY_FENNEC = 4284;
constexpr int SLOT_BODY = 0, SLOT_DECAL = 1, SLOTS_MAX = 32;
constexpr size_t PICTURE_MAX = 32 * 1024 * 1024;
constexpr uint8_t PIXELS_ARGB = 2;                  // PF_A8R8G8B8

static std::string narrow(const std::wstring& w) {
	if (w.empty()) return {};
	int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	std::string s(n, 0);
	WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
	return s;
}
static bool number(const std::string& s, int& out) {
	if (s.empty() || s.size() > 7 || s.find_first_not_of("0123456789") != std::string::npos) return false;
	out = std::stoi(s);
	return true;
}
static bool has(std::string text, const char* part) {
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return text.find(part) != std::string::npos;
}

void CareerGarage::log(const std::string& m) {
	if (cvarManager) cvarManager->log("[career garage] " + m);
	std::ofstream out(logFile, std::ios::app);
	if (out) out << m << "\n";
}

void CareerGarage::onLoad() {
	folder = gameWrapper->GetDataFolder() / "rlcareermode" / "garage";
	logFile = folder / "log.txt";
	std::error_code ec;
	std::filesystem::create_directories(folder, ec);
	std::ofstream(logFile, std::ios::trunc) << "Career Garage 0.1.1\n";
	if (!std::filesystem::exists(folder / "test.png", ec))
		std::ofstream(folder / "test.png", std::ios::binary).write(reinterpret_cast<const char*>(TEST_PICTURE), sizeof(TEST_PICTURE));

	std::string why;
	if (!ue::init(why)) { log("off: " + why); return; }
	clsDynamic = ue::findClass(L"Texture2DDynamic");
	fnCreate = ue::findFunction(L"Texture2DDynamic", L"Create");
	fnPng = ue::findFunction(L"Texture2DDynamic", L"UpdateMipFromPNG");
	fnGetMaterial = ue::findFunction(L"MeshComponent", L"GetMaterial");
	fnSetTexture = ue::findFunction(L"MaterialInstanceConstant", L"SetTextureParameterValue");
	fnReplicated = ue::findFunction(L"PRI_TA", L"ReplicatedEvent");
	fnRespawn = ue::findFunction(L"Car_TA", L"RespawnInPlace");
	nameLoadouts = ue::findName(L"ClientLoadouts");
	const std::pair<const char*, bool> need[] = {
		{ "Texture2DDynamic", clsDynamic != nullptr }, { "Create", fnCreate != nullptr }, { "UpdateMipFromPNG", fnPng != nullptr },
		{ "GetMaterial", fnGetMaterial != nullptr }, { "SetTextureParameterValue", fnSetTexture != nullptr },
		{ "ReplicatedEvent", fnReplicated != nullptr }, { "RespawnInPlace", fnRespawn != nullptr }, { "ClientLoadouts", nameLoadouts.valid() } };
	bool all = true;
	for (auto& n : need) if (!n.second) { log(std::string("not found in the game: ") + n.first); all = false; }
	if (!all) { log("off"); return; }
	ready = true;

	gameWrapper->HookEventWithCallerPost<ActorWrapper>("Function TAGame.Camera_TA.UpdateCamera",
		[this](ActorWrapper caller, void*, std::string) {
			const unsigned long long now = GetTickCount64();
			if (turning && !caller.IsNull()) placeCamera(CameraWrapper(caller.memory_address));
			if (skin && now - lastSkin > 200) {
				// a new car (respawn, another body) comes with fresh materials: put the picture on again
				lastSkin = now;
				if (!allowed()) return;
				const uintptr_t material = manual ? 0 : skinMaterial(carMesh());
				if (material && !wears(material, skin) && material != refusedBy && wearSkin(material, skin, skinOnly) <= 0) refusedBy = material;
			}
		});

	auto onGame = [this](std::function<void()> what) {
		gameWrapper->Execute([this, what](GameWrapper*) { if (allowed()) what(); else log("only in free play"); });
	};
	cvarManager->registerNotifier("garage_test", [this, onGame](std::vector<std::string>) { onGame([this] { test(); }); }, "Career Garage: the whole test", PERMISSION_ALL);
	cvarManager->registerNotifier("garage_info", [this, onGame](std::vector<std::string>) { onGame([this] { info(); }); }, "Career Garage: write down the car's materials", PERMISSION_ALL);
	cvarManager->registerNotifier("garage_slots", [this, onGame](std::vector<std::string>) { onGame([this] { eachSlot(); }); }, "Career Garage: the test picture on each texture place", PERMISSION_ALL);
	cvarManager->registerNotifier("garage_turn", [this, onGame](std::vector<std::string>) { onGame([this] { turntable(!turning); }); }, "Career Garage: turning camera on / off", PERMISSION_ALL);
	cvarManager->registerNotifier("garage_item", [this, onGame](std::vector<std::string> a) {
		int slot = 0, id = 0;
		if (a.size() < 3 || !number(a[1], slot) || !number(a[2], id)) { log("garage_item <slot> <id>"); return; }
		onGame([this, slot, id] { if (setProduct(slot, id)) rebuildCar(); });
	}, "Career Garage: garage_item <slot> <product id>", PERMISSION_ALL);
	cvarManager->registerNotifier("garage_skin", [this, onGame](std::vector<std::string> a) {
		if (a.size() < 2) { log("garage_skin <picture.png> [texture place], or garage_skin off"); return; }
		const std::string file = a[1], place = a.size() > 2 ? a[2] : "";
		onGame([this, file, place] {
			if (skin) keep(skin, false);
			skin = refusedBy = 0;
			if (file == "off") { rebuildCar(); return; }
			// a plain file name in the garage folder, nothing outside it
			const std::filesystem::path name = std::filesystem::path(file).filename();
			skinOnly = place;
			skin = loadPicture(folder / name);
		});
	}, "Career Garage: garage_skin <picture.png>", PERMISSION_ALL);
	log("ready");
}

void CareerGarage::onUnload() {
	if (!ready) return;
	gameWrapper->UnhookEventPost("Function TAGame.Camera_TA.UpdateCamera");
	if (turning) turntable(false);
	if (skin) keep(skin, false);
}

bool CareerGarage::allowed() {
	return ready && gameWrapper->IsInFreeplay() && !gameWrapper->IsInOnlineGame() && !gameWrapper->GetLocalCar().IsNull();
}

// ---- the camera -------------------------------------------------------------------------------------------------

void CareerGarage::turntable(bool on) {
	turning = on;
	lastTick = GetTickCount64();
	CarWrapper car = gameWrapper->GetLocalCar();
	if (!car.IsNull()) { if (on) car.Stop(); car.SetFrozen(on ? 1 : 0); }
	log(on ? "camera: turning" : "camera: back to normal");
}

void CareerGarage::placeCamera(CameraWrapper camera) {
	if (!gameWrapper->IsInFreeplay()) { turning = false; return; }
	CarWrapper car = gameWrapper->GetLocalCar();
	if (car.IsNull() || camera.IsNull()) return;
	const unsigned long long now = GetTickCount64();
	angle = std::fmod(angle + 24.f * (float)std::min<unsigned long long>(now - lastTick, 100) / 1000.f, 360.f);
	lastTick = now;

	constexpr float PI = 3.14159265f, DISTANCE = 330.f, HEIGHT = 95.f, FOV = 60.f;
	const Vector at = car.GetLocation();
	const float a = angle * PI / 180.f;
	const Vector from(at.X + std::cos(a) * DISTANCE, at.Y + std::sin(a) * DISTANCE, at.Z + HEIGHT);
	const float yaw = std::atan2(at.Y - from.Y, at.X - from.X);
	const float pitch = std::atan2(at.Z + 15.f - from.Z, DISTANCE);
	// 32768 is half a turn. Looking a little to the car's right leaves it on the left, clear of the editor's panel.
	const Rotator look((int)(pitch / PI * 32768.f), (int)((yaw / PI) * 32768.f + 2300.f), 0);
	POV pov;
	pov.location = from; pov.rotation = look; pov.FOV = FOV;
	camera.SetPOV(pov);
	// SetPOV does not hold in every camera state; this is the view the game draws the frame with
	ue::write(reinterpret_cast<void*>(camera.memory_address + CAMERA_VIEW), &pov, sizeof(pov));
}

// ---- items ------------------------------------------------------------------------------------------------------

// The player's own list of product ids, one a team. The next car that is built reads it.
// both sides have a loadout of their own: 0 blue, 1 orange
int CareerGarage::productAt(int team, int slot) {
	CarWrapper car = gameWrapper->GetLocalCar();
	if (car.IsNull()) return -1;
	PriWrapper pri = car.GetPRI();
	ue::TArray<int32_t> list{};
	int32_t id = -1;
	if (pri.IsNull() || !ue::read(pri.memory_address + PRI_LOADOUTS + team * sizeof(list), list) || !list.data || list.count <= slot || list.count > SLOTS_MAX * 2) return -1;
	return ue::read(reinterpret_cast<uintptr_t>(list.data + slot), id) ? id : -1;
}

bool CareerGarage::setProduct(int slot, int id, int only) {
	CarWrapper car = gameWrapper->GetLocalCar();
	PriWrapper pri = car.GetPRI();
	if (pri.IsNull() || slot < 0 || slot >= SLOTS_MAX) return false;
	int written = 0;
	for (int team = 0; team < 2; team++) {
		if (only >= 0 && team != only) continue;
		ue::TArray<int32_t> list{};
		if (!ue::read(pri.memory_address + PRI_LOADOUTS + team * sizeof(list), list) || !list.data || list.count <= slot || list.count > SLOTS_MAX * 2) continue;
		int32_t before = 0;
		if (!ue::read(reinterpret_cast<uintptr_t>(list.data + slot), before)) continue;
		if (ue::write(list.data + slot, &id, sizeof(id))) { written++; log("team " + std::to_string(team) + " slot " + std::to_string(slot) + ": " + std::to_string(before) + " -> " + std::to_string(id)); }
	}
	if (!written) log("the player's item list was not where it should be");
	return written > 0;
}

void CareerGarage::rebuildCar() {
	CarWrapper car = gameWrapper->GetLocalCar();
	PriWrapper pri = car.GetPRI();
	if (pri.IsNull()) return;
	// tells the game the list changed, so it loads the new items first
	struct { ue::FName name; } changed{ nameLoadouts };
	if (!ue::processEvent(reinterpret_cast<void*>(pri.memory_address), fnReplicated, &changed)) log("the game did not take the new list");
	gameWrapper->SetTimeout([this](GameWrapper*) {
		if (!allowed()) return;
		uint8_t params[64] = {};
		if (!ue::processEvent(reinterpret_cast<void*>(gameWrapper->GetLocalCar().memory_address), fnRespawn, params)) log("the car could not be built again");
		if (turning) gameWrapper->SetTimeout([this](GameWrapper*) {
			CarWrapper fresh = gameWrapper->GetLocalCar();
			if (turning && !fresh.IsNull()) { fresh.Stop(); fresh.SetFrozen(1); }
		}, 0.3f);
	}, 0.7f);
}

// ---- the skin ---------------------------------------------------------------------------------------------------

uintptr_t CareerGarage::carMesh() {
	CarWrapper car = gameWrapper->GetLocalCar();
	uintptr_t mesh = 0;
	return !car.IsNull() && ue::read(car.memory_address + VEHICLE_CARMESH, mesh) ? mesh : 0;
}

static uintptr_t materialAt(void* fn, uintptr_t mesh, int index) {
	struct { int32_t index; int32_t pad; uintptr_t result; } params{ index, 0, 0 };
	return ue::processEvent(reinterpret_cast<void*>(mesh), fn, &params) ? params.result : 0;
}

uintptr_t CareerGarage::skinMaterial(uintptr_t mesh) {
	uintptr_t body = 0;
	int32_t index = -1;
	if (!mesh || !ue::read(mesh + CARMESH_BODY, body) || !body || !ue::read(body + BODY_SKIN_INDEX, index) || index < 0 || index > 32) return 0;
	const uintptr_t material = materialAt(fnGetMaterial, mesh, index);
	return material && ue::className(reinterpret_cast<void*>(material)) == L"MaterialInstanceConstant" ? material : 0;
}

// every texture place of a material, its own first, then the ones it takes from its parents
std::vector<TextureSlot> CareerGarage::texturesOf(uintptr_t material) {
	std::vector<TextureSlot> out;
	for (int depth = 0; material && depth < 8; depth++) {
		if (ue::className(reinterpret_cast<void*>(material)) != L"MaterialInstanceConstant") break;
		struct Entry { ue::FName name; uintptr_t texture; uint8_t guid[16]; };
		ue::TArray<Entry> list{};
		if (ue::read(material + MATERIAL_TEXTURES, list) && list.count > 0 && list.count < 64) {
			for (int i = 0; i < list.count; i++) {
				Entry e{};
				if (!ue::read(reinterpret_cast<uintptr_t>(list.data + i), e)) break;
				const std::string text = narrow(ue::nameOf(e.name.index));
				const bool known = std::any_of(out.begin(), out.end(), [&](const TextureSlot& t) { return t.name.index == e.name.index && t.name.number == e.name.number; });
				if (!text.empty() && !known) out.push_back({ e.name, text, e.texture });
			}
		}
		uintptr_t parent = 0;
		if (!ue::read(material + MATERIAL_PARENT, parent)) break;
		material = parent;
	}
	return out;
}

void CareerGarage::keep(uintptr_t object, bool on) {
	uint64_t flags = 0;
	if (!object || !ue::read(object + OBJECT_FLAGS, flags)) return;
	flags = on ? (flags | KEEP_FLAG) : (flags & ~KEEP_FLAG);
	ue::write(reinterpret_cast<void*>(object + OBJECT_FLAGS), &flags, sizeof(flags));
}

// A PNG as one of the game's own textures. The size is read from the file first: a texture is made at one size.
uintptr_t CareerGarage::loadPicture(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary | std::ios::ate);
	const std::string name = file.filename().string();
	if (!in) { log(name + ": not in the garage folder"); return 0; }
	const std::streamoff size = in.tellg();
	if (size < 33 || (size_t)size > PICTURE_MAX) { log(name + ": not a picture this can use (32 MB at most)"); return 0; }
	std::vector<uint8_t> bytes((size_t)size);
	in.seekg(0);
	in.read(reinterpret_cast<char*>(bytes.data()), size);
	static const uint8_t PNG[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	if (!std::equal(PNG, PNG + 8, bytes.begin())) { log(name + ": not a PNG"); return 0; }
	auto be = [&](size_t at) { return (int)((bytes[at] << 24) | (bytes[at + 1] << 16) | (bytes[at + 2] << 8) | bytes[at + 3]); };
	const int width = be(16), height = be(20);
	if (width < 4 || height < 4 || width > 4096 || height > 4096) { log(name + ": " + std::to_string(width) + "x" + std::to_string(height) + " is outside 4 to 4096"); return 0; }

	struct Make { int32_t x, y; uint8_t format; uint8_t pad[3]; uint32_t resolve; uintptr_t result; };
	Make make{};
	// a static function: which object it is asked through should not matter, but the game ignored it on the class (0.1.0, 2026-12-29)
	const std::pair<const char*, void*> through[] = { { "default object", ue::findObject(L"Default__Texture2DDynamic") }, { "class", clsDynamic },
		{ "car mesh", reinterpret_cast<void*>(carMesh()) }, { "material", reinterpret_cast<void*>(skinMaterial(carMesh())) } };
	for (auto& t : through) {
		if (make.result) break;
		if (!t.second) { log(std::string("texture through the ") + t.first + ": there is none"); continue; }
		make = Make{ width, height, PIXELS_ARGB, {}, 0, 0 };
		const bool ran = ue::processEvent(t.second, fnCreate, &make);
		const std::string cls = make.result ? narrow(ue::className(reinterpret_cast<void*>(make.result))) : "";
		log(std::string("texture through the ") + t.first + ": " + (!ran ? "failed" : make.result ? cls : "nothing"));
		if (cls != "Texture2DDynamic") make.result = 0;
	}
	if (!make.result) { log("the game did not make a texture"); tellAbout(); return 0; }
	keep(make.result, true);
	struct { int32_t mip; int32_t pad; ue::TArray<uint8_t> data; } fill{ 0, 0, { bytes.data(), (int32_t)bytes.size(), (int32_t)bytes.size() } };
	if (!ue::processEvent(reinterpret_cast<void*>(make.result), fnPng, &fill)) { log("the game did not read the picture"); keep(make.result, false); return 0; }
	int32_t got[2] = {};
	ue::read(reinterpret_cast<const void*>(make.result + DYNAMIC_SIZE), got, sizeof(got));
	log(name + ": texture ready, " + std::to_string(got[0]) + "x" + std::to_string(got[1]));
	return make.result;
}

// what the game has for making textures: only written when it did not work
void CareerGarage::tellAbout() {
	std::ofstream out(folder / "textures.txt", std::ios::trunc);
	auto raw = [&](void* object, int from, int to) { for (int at = from; at < to; at += 4) { uint32_t v = 0; if (!ue::read(reinterpret_cast<uintptr_t>(object) + at, v)) break; char b[24]; snprintf(b, sizeof(b), " %02X:%X", at, v); out << b; } out << "\n"; };
	for (void* f : { fnCreate, fnPng, fnSetTexture, fnGetMaterial }) {
		out << "function " << narrow(ue::objectName(f)) << " in " << narrow(ue::objectName(ue::outerOf(f))) << "\n ";
		raw(f, 0x58, 0x160);
		for (void* p : ue::inside(f)) { out << "  " << narrow(ue::className(p)) << " " << narrow(ue::objectName(p)) << "\n   "; raw(p, 0x58, 0xC0); }
	}
	out << "\ninside Texture2DDynamic\n";
	for (void* o : ue::inside(clsDynamic)) out << "  " << narrow(ue::className(o)) << " " << narrow(ue::objectName(o)) << "\n";
	for (const wchar_t* part : { L"PNG", L"JPEG", L"CreateTexture", L"LoadTexture", L"Texture2DDynamic", L"DynamicTexture" })
		for (void* f : ue::functionsWith(part)) { out << narrow(ue::objectName(ue::outerOf(f))) << "." << narrow(ue::objectName(f)) << " ("; for (void* p : ue::inside(f)) out << " " << narrow(ue::className(p)) << " " << narrow(ue::objectName(p)) << ";"; out << " )\n"; }
	log("textures.txt written");
}

bool CareerGarage::wears(uintptr_t material, uintptr_t texture) {
	for (auto& t : texturesOf(material)) if (t.texture == texture) return true;
	return false;
}

// only = "" puts it on the places that hold the car's look (their name says "diffuse"), else on that one place
int CareerGarage::wearSkin(uintptr_t material, uintptr_t texture, const std::string& only) {
	int done = 0;
	for (auto& t : texturesOf(material)) {
		if (only.empty() ? !has(t.text, "diffuse") : t.text != only) continue;
		struct { ue::FName name; uintptr_t value; } params{ t.name, texture };
		if (ue::processEvent(reinterpret_cast<void*>(material), fnSetTexture, &params)) { done++; log("picture on \"" + t.text + "\""); }
	}
	if (!done) log("no texture place for the picture on this car (see garage_info)");
	return done;
}

// ---- the test ---------------------------------------------------------------------------------------------------

void CareerGarage::info() {
	const uintptr_t mesh = carMesh();
	if (!mesh) { log("no car mesh"); return; }
	std::ofstream out(folder / "info.txt", std::ios::app);
	uintptr_t assets[3] = {};
	ue::read(reinterpret_cast<const void*>(mesh + CARMESH_BODY), assets, sizeof(assets));
	int32_t indices[4] = { -1, -1, -1, -1 };
	if (assets[0]) ue::read(reinterpret_cast<const void*>(assets[0] + BODY_SKIN_INDEX), indices, sizeof(indices));
	out << "mesh " << narrow(ue::className(reinterpret_cast<void*>(mesh)));
	for (uintptr_t a : assets) out << " | " << narrow(ue::objectName(reinterpret_cast<void*>(a)));
	out << "\nskin " << indices[0] << ", brake light " << indices[1] << ", chassis " << indices[2] << ", boost " << indices[3] << "\n";
	ue::TArray<uintptr_t> materials{};
	ue::read(mesh + MESH_MATERIALS, materials);
	for (int i = 0; i < std::min(std::max(materials.count, 0), 16); i++) {
		uintptr_t material = materialAt(fnGetMaterial, mesh, i);
		out << "material " << i << "\n";
		for (int depth = 0; material && depth < 8; depth++) {
			const std::wstring cls = ue::className(reinterpret_cast<void*>(material));
			out << "  " << std::string(depth, '>') << " " << narrow(cls) << " " << narrow(ue::objectName(reinterpret_cast<void*>(material))) << "\n";
			if (cls != L"MaterialInstanceConstant") break;
			struct Texture { ue::FName name; uintptr_t value; uint8_t guid[16]; };
			struct Scalar { ue::FName name; float value; uint8_t guid[16]; };
			struct Colour { ue::FName name; float value[4]; uint8_t guid[16]; };
			ue::TArray<Texture> textures{}; ue::TArray<Scalar> scalars{}; ue::TArray<Colour> colours{};
			ue::read(material + MATERIAL_TEXTURES, textures);
			ue::read(material + MATERIAL_SCALARS, scalars);
			ue::read(material + MATERIAL_VECTORS, colours);
			for (int k = 0; k < std::min(textures.count, 64); k++) { Texture e{}; if (!ue::read(reinterpret_cast<uintptr_t>(textures.data + k), e)) break;
				int32_t size[2] = {}; if (e.value) ue::read(reinterpret_cast<const void*>(e.value + (ue::className(reinterpret_cast<void*>(e.value)) == L"Texture2D" ? TEXTURE_SIZE : DYNAMIC_SIZE)), size, sizeof(size));
				out << "     texture " << narrow(ue::nameOf(e.name.index)) << " = " << narrow(ue::objectName(reinterpret_cast<void*>(e.value))) << " (" << size[0] << "x" << size[1] << ")\n"; }
			for (int k = 0; k < std::min(scalars.count, 64); k++) { Scalar e{}; if (!ue::read(reinterpret_cast<uintptr_t>(scalars.data + k), e)) break;
				out << "     number " << narrow(ue::nameOf(e.name.index)) << " = " << e.value << "\n"; }
			for (int k = 0; k < std::min(colours.count, 64); k++) { Colour e{}; if (!ue::read(reinterpret_cast<uintptr_t>(colours.data + k), e)) break;
				out << "     colour " << narrow(ue::nameOf(e.name.index)) << " = " << e.value[0] << " " << e.value[1] << " " << e.value[2] << " " << e.value[3] << "\n"; }
			uintptr_t parent = 0;
			ue::read(material + MATERIAL_PARENT, parent);
			material = parent;
		}
	}
	out << "\n";
	log("info.txt written");
}

// One step after another, so a video or a few screenshots show which part works
void CareerGarage::test() {
	auto at = [this](float seconds, const std::string& text, std::function<void()> what) {
		gameWrapper->SetTimeout([this, text, what](GameWrapper*) {
			if (!allowed()) return;
			log("test: " + text);
			gameWrapper->Toast("Career Garage", text, "default", 4.f);
			what();
		}, seconds);
	};
	at(0.1f, "1. The camera turns around your car", [this] { if (!turning) turntable(true); info(); });
	at(6.f, "2. A test picture on your car", [this] { skinOnly.clear(); refusedBy = 0; if (!skin) skin = loadPicture(folder / "test.png"); });
	// a body you are not driving already, and at the end your own car again
	for (int team = 0; team < 2; team++) for (int slot : { SLOT_BODY, SLOT_DECAL }) own[team][slot] = productAt(team, slot);
	const bool fennec = own[0][SLOT_BODY] == BODY_FENNEC || own[1][SLOT_BODY] == BODY_FENNEC;
	at(13.f, fennec ? "3. Another body: an Octane" : "3. Another body: a Fennec", [this, fennec] { if (setProduct(SLOT_BODY, fennec ? BODY_OCTANE : BODY_FENNEC)) rebuildCar(); });
	at(20.f, "4. No decal: your paint colour shows", [this] { info(); if (setProduct(SLOT_DECAL, 0)) rebuildCar(); });
	at(27.f, "5. Your own car again. garage_turn gives your camera back", [this] {
		info();
		if (skin) keep(skin, false);
		skin = refusedBy = 0;
		bool back = false;
		for (int team = 0; team < 2; team++) for (int slot : { SLOT_BODY, SLOT_DECAL }) if (own[team][slot] >= 0) back = setProduct(slot, own[team][slot], team) || back;
		if (back) rebuildCar();
	});
}

void CareerGarage::eachSlot() {
	const uintptr_t material = skinMaterial(carMesh());
	const uintptr_t picture = skin ? skin : (skin = loadPicture(folder / "test.png"));
	if (!material || !picture) return;
	manual = true;
	const auto places = texturesOf(material);
	float when = 0.1f;
	for (const auto& t : places) {
		gameWrapper->SetTimeout([this, t, picture](GameWrapper*) {
			const uintptr_t now = allowed() ? skinMaterial(carMesh()) : 0;
			if (!now || skin != picture) return;
			gameWrapper->Toast("Career Garage", t.text, "default", 2.5f);
			if (wearSkin(now, picture, t.text) <= 0) return;
			gameWrapper->SetTimeout([this, t, now](GameWrapper*) {
				if (!allowed() || skinMaterial(carMesh()) != now || !t.texture) return;
				struct { ue::FName name; uintptr_t value; } back{ t.name, t.texture };
				ue::processEvent(reinterpret_cast<void*>(now), fnSetTexture, &back);
			}, 2.5f);
		}, when);
		when += 3.f;
	}
	gameWrapper->SetTimeout([this](GameWrapper*) { manual = false; }, when);
}
