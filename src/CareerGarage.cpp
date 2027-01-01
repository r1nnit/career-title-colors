// Career Garage - see CareerGarage.h.
// The hub and this plugin talk through small text files in bakkesmod\data\rlcareermode\garage:
//   wear.txt   hub -> game: what the car should wear, one "name=value" a line, "end" last
//   view.txt   hub -> game: "<turn> <up> <zoom> ." while you drag the view in the hub
//   now.txt    game -> hub: that this plugin is there, and the number of the change the car wears
//   The editor's own page comes through a pipe wear.txt names: HubWindow.cpp
//   own-body.txt   game -> hub: the body in your garage, and the one it was changed to (the hub reads your body from the car it sees)
//   skins\<id>\body.png, mask.png, chassis.png   your own skins
//   own-item-mod.txt   your BakkesMod item mod as it was, there only while the editor uses it (put back after a crash too)
// F6 console: garage_info writes the car's materials to garage\info.txt.
#include "CareerGarage.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <sstream>
#include <windows.h>

#define VERSION "0.4.0"
BAKKESMOD_PLUGIN(CareerGarage, "Career Garage", VERSION, PLUGINTYPE_FREEPLAY)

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
// What an item is besides its number, its paint among it: a list for each slot, one of these a team. The first is what the game was sent, the
// other two are what it makes of that (APRI_TA::ClientLoadoutsOnline, FullOnlineLoadout, FullLoadoutAttributes).
constexpr uintptr_t PRI_ATTRIBUTES[] = { PRI_LOADOUTS + 0x20, PRI_LOADOUTS - 0x68, PRI_LOADOUTS - 0x88 };
constexpr uintptr_t CARMESH_ATTRIBUTES = 0x878;     // UCarMeshComponentBase_TA::ProductAttributes, the same kind of list on the car
constexpr uintptr_t PAINT_ID = 0x80;                // UProductAttribute_Painted_TA::PaintID
const wchar_t* PAINTED = L"ProductAttribute_Painted_TA";
constexpr uintptr_t CAMERA_VIEW = 0x43C;            // ACamera::CameraCache.POV: place, direction, field of view
static_assert(sizeof(POV) == 28, "the game's TPOV is 28 bytes");
constexpr uintptr_t DYNAMIC_SIZE = 0x150, TEXTURE_SIZE = 0x1F0; // width and height of a Texture2DDynamic / Texture2D
constexpr int SLOT_BODY = 0, SLOT_DECAL = 1, SLOTS_MAX = 32;
constexpr size_t PICTURE_MAX = 32 * 1024 * 1024;
constexpr size_t PICTURES_KEPT = 8;
constexpr uint8_t PIXELS_ARGB = 2;                  // PF_A8R8G8B8
constexpr long long HUB_GONE_S = 20;                // the hub writes every few seconds; after this it was closed or crashed
constexpr int TRIES = 3;                            // how often a look is put on once more when the car did not come out right
constexpr int BUILD_WAIT_MS = 500;                  // the game loads a new item in this time, then the car is built with it
const char *CAMERA = "Function TAGame.Camera_TA.UpdateCamera", *FRAME = "Function Engine.GameViewportClient.Tick";
const char *REPLAY_ON = "Function ReplayDirector_TA.Playing.BeginState", *REPLAY_OFF = "Function ReplayDirector_TA.Playing.EndState", *MATCH_END = "Function TAGame.GameEvent_Soccar_TA.EventMatchEnded";
constexpr int32_t SEEK_FAST = 24000, SEEK_SLOW = 6000; // objects looked at in a frame: until your copy is found, and after

// 4 x 4, black: a paint mask with no paint, for a skin that is one picture
static const uint8_t NO_PAINT[] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x04, 0x08, 0x06, 0x00, 0x00, 0x00, 0xA9, 0xF1, 0x9E, 0x7E, 0x00, 0x00, 0x00, 0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0xDA, 0x63, 0x60, 0x60, 0x60, 0xF8, 0x8F, 0x86, 0x49, 0x15, 0x00, 0x00, 0x06, 0x5A, 0x0F, 0xF1, 0x51, 0x2F, 0x3B, 0x57, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82 };

static std::string narrow(const std::wstring& w) {
	if (w.empty()) return {};
	int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	std::string s(n, 0);
	WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
	return s;
}
static bool has(std::string text, const char* part) {
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return text.find(part) != std::string::npos;
}

static long long whole(const std::string& s) { try { return std::stoll(s); } catch (...) { return 0; } }
static bool plainName(const std::string& s) { // a folder of ours: nothing that could point anywhere else
	return !s.empty() && s.size() <= 60 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == ' ' || c == '_' || c == '-'); });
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
	std::ofstream(logFile, std::ios::trunc) << "Career Garage " VERSION "\n";
	loadedAt = GetTickCount64();

	std::string why;
	if (!ue::init(why)) { log("off: " + why); tell("off"); return; }
	clsDynamic = ue::findClass(L"Texture2DDynamic");
	defaultDynamic = ue::findObject(L"Default__Texture2DDynamic");
	fnCreate = ue::findFunction(L"Texture2DDynamic", L"Create");
	fnPng = ue::findFunction(L"Texture2DDynamic", L"UpdateMipFromPNG");
	fnGetMaterial = ue::findFunction(L"MeshComponent", L"GetMaterial");
	fnSetTexture = ue::findFunction(L"MaterialInstanceConstant", L"SetTextureParameterValue");
	fnReplicated = ue::findFunction(L"PRI_TA", L"ReplicatedEvent");
	fnRespawn = ue::findFunction(L"Car_TA", L"RespawnInPlace");
	nameLoadouts = ue::findName(L"ClientLoadouts");
	defaultPainted = ue::findObject(L"Default__ProductAttribute_Painted_TA");
	clsPainted = ue::findClass(PAINTED);
	fnMakePaint = ue::findFunction(PAINTED, L"CreateInstance");
	fnTakeAttribute = ue::findFunction(L"CarMeshComponentBase_TA", L"RemoveProductAttributeFromProduct");
	fnPaintAgain = ue::findFunction(L"CarMeshComponentBase_TA", L"ApplyPaintSettings");
	const std::pair<const char*, bool> need[] = {
		{ "Texture2DDynamic", defaultDynamic != nullptr }, { "Create", fnCreate != nullptr }, { "UpdateMipFromPNG", fnPng != nullptr },
		{ "GetMaterial", fnGetMaterial != nullptr }, { "SetTextureParameterValue", fnSetTexture != nullptr },
		{ "ReplicatedEvent", fnReplicated != nullptr }, { "RespawnInPlace", fnRespawn != nullptr }, { "ClientLoadouts", nameLoadouts.valid() } };
	bool all = true;
	for (auto& n : need) if (!n.second) { log(std::string("not found in the game: ") + n.first); all = false; }
	if (!all) { log("off"); tell("off"); return; }
	ready = true;

	gameWrapper->HookEventWithCallerPost<ActorWrapper>(CAMERA, [this](ActorWrapper caller, void*, std::string) {
		look();
		copies();
		if (mode == Mode::Edit && !caller.IsNull()) placeCamera(CameraWrapper(caller.memory_address));
	});
	// also where no camera is drawn (the menu): that is where the editor ends when you leave free play
	gameWrapper->HookEventPost(FRAME, [this](std::string) { idle(); });
	gameWrapper->HookEventPost(REPLAY_ON, [this](std::string) { noCopies(); replaying = true; });
	gameWrapper->HookEventPost(REPLAY_OFF, [this](std::string) { noCopies(); });
	gameWrapper->HookEventPost(MATCH_END, [this](std::string) { noCopies(); over = true; });
	cvarManager->registerNotifier("garage_info", [this](std::vector<std::string>) {
		gameWrapper->Execute([this](GameWrapper*) { if (inFreeplay() && hasCar()) info(); else log("only in free play"); });
	}, "Career Garage: write down the car's materials", PERMISSION_ALL);
	log("ready");
}

void CareerGarage::onUnload() {
	if (!ready) return;
	gameWrapper->UnhookEventPost(CAMERA);
	for (const char* f : { FRAME, REPLAY_ON, REPLAY_OFF, MATCH_END }) gameWrapper->UnhookEventPost(f);
	if (mode != Mode::Off) close();
	window.want("", VERSION);
	if (menuOpen) cvarManager->executeCommand("togglemenu careergarage", false);
	for (auto& l : loaded) keep(l.texture, false);
	std::error_code ec;
	std::filesystem::remove(folder / "now.txt", ec);
}

bool CareerGarage::offline() { return ready && !gameWrapper->IsInOnlineGame(); }
bool CareerGarage::inFreeplay() { return offline() && gameWrapper->IsInFreeplay(); }
bool CareerGarage::belongs(Mode m) { return m == Mode::Off || (m == Mode::Match ? offline() && !gameWrapper->IsInFreeplay() && gameWrapper->IsInGame() : inFreeplay()); }
bool CareerGarage::hasCar() { CarWrapper car = gameWrapper->GetLocalCar(); return !car.IsNull() && !car.GetPRI().IsNull(); }

// ---- the hub's wishes -------------------------------------------------------------------------------------------

// every frame, in the menu too
void CareerGarage::idle() {
	menu(mode == Mode::Edit && !now.window.empty());
	if (mode != Mode::Off) { if (!belongs(mode)) close(); return; }
	// after a crash: by now BakkesMod has read its own settings, so what is put back here stays
	if (loadedAt && GetTickCount64() - loadedAt > 8000) { loadedAt = 0; ownItemModBack(); }
}

// BakkesMod knows only "the other way round"
void CareerGarage::menu(bool open) {
	const unsigned long long t = GetTickCount64();
	if (mode == Mode::Edit) window.want(now.window, VERSION);
	if (open) {
		const std::string why = window.shown() ? "on screen" : window.trouble();
		if (!why.empty() && why != windowSaid) { windowSaid = why; log("window: " + why); lastTell = 0; }
	}
	if (open == menuOpen || (lastMenu && t - lastMenu < 1000)) return;
	lastMenu = t;
	cvarManager->executeCommand("togglemenu careergarage", false);
}

// every frame of the camera
void CareerGarage::look() {
	const unsigned long long t = GetTickCount64();
	if (t - lastLook < (mode == Mode::Edit ? 30u : mode == Mode::Off || now.skin.empty() ? 250u : 60u) || !offline()) return;
	lastLook = t;

	Wish w;
	const bool read = readWish(w);
	Mode want = read ? w.mode : mode;
	if (std::time(nullptr) - (read ? w.time : now.time) >= HUB_GONE_S || !belongs(want)) want = Mode::Off;
	if (mode != Mode::Off && (want == Mode::Off || (want == Mode::Match) != (mode == Mode::Match))) close();
	if (want == Mode::Off) { noteOwnBody(); return; }
	const bool match = want == Mode::Match, car = hasCar();
	if (match ? !myPri() : !car) { if (t - lastTell > 1000) { lastTell = t; tell("nocar"); } return; }
	if (mode != want) open(want);
	if (mode == Mode::Edit) readView();

	if (read && w.n == now.n) { now.time = w.time; now.aside = w.aside; now.window = w.window; }
	// also for a new player: the next game of a series, free play started again
	if ((read && w.n != now.n) || myPri() != ownPri) {
		if (read) now = w;
		pending = true;
		over = false;
		carSeen = 0;
		lastSure = t;
		wrongSince = 0;
		again = 0;
		if (dress(now)) { tellGame(); if (car) rebuildAt = t + BUILD_WAIT_MS; }
	}
	// in a match the list is changed before the car is there, so it comes out right by itself; if not, it is built once more
	if (match && car && now.body > 0 && carSeen != 1) {
		if (!carSeen) carSeen = t;
		else if (t - carSeen > 400) { carSeen = 1; if (!rebuildAt && gameWrapper->GetLocalCar().GetLoadoutBody() != now.body) { log("match: the car came with another body, built again"); tellGame(); rebuildAt = t + BUILD_WAIT_MS; } }
	}
	if (!car) return;
	// Free play that has only just started can put its own list over ours a moment later, or draw the old car while the new body still loads: an
	// Octane's skin was on the Fennec from the garage (seen in the game, 2026-12-30). So both are looked at again, and put right a few times at most.
	if (!match && !rebuildAt && t - lastSure > 250) {
		lastSure = t;
		if (!wrongBody()) wrongSince = 0; else if (!wrongSince) wrongSince = t;
		const bool lost = again < TRIES && listLost();
		if (lost || (again < TRIES && wrongSince && t - wrongSince > 900)) {
			log(lost ? "the game put your own items back: put on again" : "still another car: built again");
			again++;
			wrongSince = 0;
			tellGame();
			rebuildAt = t + BUILD_WAIT_MS;
		}
	}
	if (rebuildAt && t >= rebuildAt) { rebuildAt = 0; rebuildCar(); }
	else if (mode == Mode::Edit && t - lastFreeze > 300) { lastFreeze = t; CarWrapper mine = gameWrapper->GetLocalCar(); mine.Stop(); mine.SetFrozen(1); }
	if (!rebuildAt) {
		const bool check = t - lastCheck > 300;
		if (check) lastCheck = t;
		if (carMesh() != skinnedMesh || now.skin != skinWorn || (check && !stillOn(changed))) { if (match || again >= TRIES || !wrongBody()) skinOn(); }   // never on another car than it is made for
		if (pending) { pending = false; doneN = now.n; lastTell = 0; paintsAt = t + 700; }
		if (paintsAt && t >= paintsAt) { paintsAt = 0; checkPaints(); }
	}
	if (t - lastTell > 1000) { lastTell = t; tell("ready"); }
}

void CareerGarage::tell(const char* state) {
	const auto list = mode != Mode::Off ? products(0) : ue::TArray<int32_t>{};
	int32_t body = 0;
	if (list.count > 0) ue::read(reinterpret_cast<uintptr_t>(list.data), body);
	std::ofstream out(folder / "now.txt", std::ios::trunc);
	out << "version=" VERSION "\nstate=" << state << "\nmode=" << (mode == Mode::Edit ? "edit" : mode == Mode::Stay ? "stay" : mode == Mode::Match ? "match" : "off") << "\nn=" << doneN << "\ntime=" << (long long)std::time(nullptr) << "\nbody=" << body << "\nwindow=" << (window.shown() ? 1 : 0) << "\nend\n";
}

bool CareerGarage::readWish(Wish& out) {
	std::ifstream in(folder / "wear.txt", std::ios::binary);
	std::string line;
	bool complete = false;
	while (std::getline(in, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line == "end") { complete = true; break; }
		const size_t eq = line.find('=');
		if (eq == std::string::npos) continue;
		const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
		if (key == "mode") out.mode = value == "edit" ? Mode::Edit : value == "stay" ? Mode::Stay : value == "match" ? Mode::Match : Mode::Off;
		else if (key == "aside") out.aside = (int)std::clamp(whole(value), 0ll, 70ll);
		else if (key == "n") out.n = whole(value);
		else if (key == "time") out.time = whole(value);
		else if (key == "body") out.body = (int)whole(value);
		else if (key == "window") out.window = plainName(value) && value.find(' ') == std::string::npos ? value : "";
		else if (key == "skin") out.skin = plainName(value) ? value : "";
		else if (key == "code") { if (value.size() < 1000 && value.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=_-") == std::string::npos) out.code = value; }
		else if (key == "items" || key == "paints") {
			if (key == "paints") out.saysPaints = true;
			std::stringstream list(value);
			std::string one;
			while (std::getline(list, one, ',')) {
				const size_t c = one.find(':');
				if (c == std::string::npos) continue;
				const long long slot = whole(one.substr(0, c)), id = whole(one.substr(c + 1));
				if (key == "paints") { if (slot >= SLOT_BODY && slot < SLOTS_MAX && id >= 0 && id < 64) out.paints[(int)slot] = (int)id; }
				else if (slot > SLOT_BODY && slot < SLOTS_MAX && id >= 0 && id < 65536) out.items[(int)slot] = (int)id;
			}
		}
	}
	return complete;   // without "end" the hub is still writing it: next time
}

void CareerGarage::open(Mode m) {
	if (mode == Mode::Off) { now = Wish(); now.time = std::time(nullptr); ownPri = 0; doneN = 0; carSeen = 0; }
	mode = m;
	if (m == Mode::Edit) {
		moved = false;
		turn = turnNow = 210.f; up = upNow = 14.f; away = awayNow = 330.f; viewTurn = 0.f;
		lastFrame = GetTickCount64();
		std::error_code ec;
		std::filesystem::remove(folder / "view.txt", ec);
	} else if (hasCar() && m == Mode::Stay) gameWrapper->GetLocalCar().SetFrozen(0);
	log(m == Mode::Edit ? "editor open" : m == Mode::Stay ? "editor closed, the preset stays on" : "a career match");
}

// Everything as it was: also when free play was left, where the car is gone already. A match just ends: its player goes with it.
void CareerGarage::close() {
	const Mode was = mode;
	if (was != Mode::Match) {
		skinOff();
		bool any = modOurs;
		ownItemModBack();
		if (inFreeplay() && hasCar()) {
			Wish mine;
			mine.saysPaints = now.saysPaints;
			any = dress(mine) || any;
			if (any || rebuildAt) rebuildCar();
			gameWrapper->GetLocalCar().SetFrozen(0);
		}
	}
	noCopies();
	forget(changed);
	skinWorn.clear();
	skinLogged.clear();
	skinnedMesh = 0;
	mode = Mode::Off;
	window.want("", VERSION);
	windowSaid.clear();
	pending = false;
	rebuildAt = paintsAt = 0;
	ownPri = 0;
	paintsSaid = "?";
	std::error_code ec;
	std::filesystem::remove(folder / "now.txt", ec);
	log(was == Mode::Match ? "the match is over" : "your own car again");
}

// The body in your garage, for the hub, from a player this plugin has not dressed
void CareerGarage::noteOwnBody() {
	const uintptr_t pri = myPri();
	if (!pri || pri == notedPri) return;
	const auto list = products(0);
	int32_t body = 0;
	if (!list.count || !ue::read(reinterpret_cast<uintptr_t>(list.data), body) || body <= 0) return;
	notedPri = pri;
	std::ofstream(folder / "own-body.txt", std::ios::trunc) << body << " 0\nend\n";
}

// ---- the camera -------------------------------------------------------------------------------------------------

void CareerGarage::readView() {
	std::ifstream in(folder / "view.txt");
	float a = 0, b = 0, c = 0;
	std::string end;
	if (!(in >> a >> b >> c >> end) || end != "." || !std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c)) return;
	if (!moved) { moved = true; turn = turnNow; viewTurn = 0.f; }
	turn += a - viewTurn;           // the hub counts from where the editor opened
	viewTurn = a;
	up = std::clamp(b, 2.f, 70.f);
	away = std::clamp(c, 170.f, 600.f);
}

void CareerGarage::placeCamera(CameraWrapper camera) {
	if (!inFreeplay() || camera.IsNull()) return;
	CarWrapper car = gameWrapper->GetLocalCar();
	if (car.IsNull()) return;
	const unsigned long long t = GetTickCount64();
	const float s = (float)std::min<unsigned long long>(t - lastFrame, 100) / 1000.f, ease = 1.f - std::exp(-14.f * s);
	lastFrame = t;
	if (!moved) turn += 12.f * s;   // turns by itself until you take the view
	turnNow += (turn - turnNow) * ease; upNow += (up - upNow) * ease; awayNow += (away - awayNow) * ease;

	constexpr float PI = 3.14159265f, FOV = 60.f;
	const Vector at = car.GetLocation();
	const float a = turnNow * PI / 180.f, h = upNow * PI / 180.f, flat = awayNow * std::cos(h);
	const Vector from(at.X + std::cos(a) * flat, at.Y + std::sin(a) * flat, at.Z + 15.f + awayNow * std::sin(h));
	const float yaw = std::atan2(at.Y - from.Y, at.X - from.X), pitch = std::atan2(at.Z + 15.f - from.Z, flat);
	// 32768 is half a turn. Looking to the car's right leaves it in the middle of what the editor does not cover.
	const float aside = std::atan(now.aside / 100.f * std::tan(FOV / 2.f * PI / 180.f)) / PI * 32768.f;
	const Rotator look((int)(pitch / PI * 32768.f), (int)(yaw / PI * 32768.f + aside), 0);
	POV pov;
	pov.location = from; pov.rotation = look; pov.FOV = FOV;
	camera.SetPOV(pov);
	// SetPOV does not hold in every camera state; this is the view the game draws the frame with
	ue::write(reinterpret_cast<void*>(camera.memory_address + CAMERA_VIEW), &pov, sizeof(pov));
}

// ---- items ------------------------------------------------------------------------------------------------------

uintptr_t CareerGarage::myPri() {
	CarWrapper car = gameWrapper->GetLocalCar();
	if (!car.IsNull()) { PriWrapper pri = car.GetPRI(); if (!pri.IsNull()) return pri.memory_address; }
	if (mode == Mode::Edit || mode == Mode::Stay) return 0;
	PlayerControllerWrapper me = gameWrapper->GetPlayerController();   // before a match's first car
	if (me.IsNull()) return 0;
	PriWrapper pri = me.GetPRI();
	return pri.IsNull() ? 0 : pri.memory_address;
}

// The player's own list of product ids, one a side (0 blue, 1 orange). The next car that is built reads it.
ue::TArray<int32_t> CareerGarage::products(int team) {
	ue::TArray<int32_t> list{};
	const uintptr_t pri = myPri();
	if (!pri || !ue::read(pri + PRI_LOADOUTS + team * sizeof(list), list) || !list.data || list.count <= SLOT_DECAL || list.count > SLOTS_MAX * 2) return {};
	return list;
}

// Free play started again makes a new player with your own items, so they are read again.
void CareerGarage::rememberOwn() {
	const uintptr_t pri = myPri();
	if (pri == ownPri) return;
	ownPri = notedPri = pri;
	for (int team = 0; team < 2; team++) {
		own[team].clear();
		const auto list = products(team);
		for (int i = 0; i < list.count; i++) { int32_t id = 0; if (!ue::read(reinterpret_cast<uintptr_t>(list.data + i), id)) { own[team].clear(); break; } own[team].push_back(id); }
	}
	if (mode != Mode::Match && !own[0].empty()) knowBody(own[0][SLOT_BODY]);
	rememberPaints();
	if (own[0].empty() && own[1].empty()) { ownPri = 0; if (mode != Mode::Match) log("the player's item list was not where it should be"); }   // a match's list can come a moment later
}

// the product a slot should have: what the hub asked for, else your own
int32_t CareerGarage::wanted(const Wish& w, int team, int slot) {
	if (slot == SLOT_BODY) return w.body > 0 ? w.body : own[team][slot];
	const auto it = w.items.find(slot);
	return it != w.items.end() ? it->second : own[team][slot];
}

// true: the game wrote its own list over ours, and ours is in it again
bool CareerGarage::listLost() {
	bool lost = false;
	for (int team = 0; team < 2; team++) {
		const auto list = products(team);
		if (!list.count) continue;
		std::vector<int32_t> there(list.count);
		bool read = true;
		for (int i = 0; i < list.count && read; i++) read = ue::read(reinterpret_cast<uintptr_t>(list.data + i), there[i]);
		if (!read) continue;
		// all of it is new: what is not ours in there is yours
		if (there.size() != own[team].size()) { own[team] = there; lost = true; continue; }
		if (there[SLOT_BODY] != wanted(now, team, SLOT_BODY)) {
			for (int slot = 0; slot < list.count && slot < SLOTS_MAX; slot++) if (there[slot] != wanted(now, team, slot)) own[team][slot] = there[slot];
			lost = true;
			rememberPaints();
			continue;
		}
		// your own item is back in a place of ours. Anything else there is the game's doing and stays.
		for (int slot = 0; slot < list.count && slot < SLOTS_MAX; slot++) if (there[slot] != wanted(now, team, slot) && there[slot] == own[team][slot]) lost = true;
	}
	return lost && dress(now);
}

std::string CareerGarage::bodyThere() {
	uintptr_t body = 0;
	const uintptr_t mesh = carMesh();
	return mesh && ue::read(mesh + CARMESH_BODY, body) && body ? narrow(ue::objectName(reinterpret_cast<void*>(body))) : "";
}

// Called while the car is still your own. Once known it stays: later the car can be a preset's that is about to go.
void CareerGarage::knowBody(int32_t body) {
	if (body <= 0 || body == ownBodyId) return;
	CarWrapper car = gameWrapper->GetLocalCar();
	const std::string there = bodyThere();
	if (there.empty() || car.IsNull() || car.GetLoadoutBody() != body) return;
	ownBody = there;
	ownBodyId = body;
}

// The car on the field is another one than asked for. The game can name the new body while it still draws the old one, so what is drawn counts too.
bool CareerGarage::wrongBody() {
	CarWrapper car = gameWrapper->GetLocalCar();
	const int there = car.IsNull() ? 0 : car.GetLoadoutBody();
	if (now.body <= 0) return there > 0 && !own[0].empty() && !own[1].empty() && there != own[0][SLOT_BODY] && there != own[1][SLOT_BODY];   // your own can differ a side
	if (there > 0 && there != now.body) return true;
	return ownBodyId > 0 && now.body != ownBodyId && bodyThere() == ownBody;
}

// true: the car has to be built again
bool CareerGarage::dress(const Wish& w) {
	rememberOwn();
	bool change = false;
	for (int team = 0; team < 2; team++) {
		const auto list = products(team);
		if (!list.count || list.count != (int32_t)own[team].size()) continue;
		for (int slot = 0; slot < list.count && slot < SLOTS_MAX; slot++) {
			const int32_t want = wanted(w, team, slot);
			int32_t there = 0;
			if (!ue::read(reinterpret_cast<uintptr_t>(list.data + slot), there) || there == want) continue;
			change = ue::write(list.data + slot, &want, sizeof(want)) || change;
		}
	}
	if (ownPri && !own[0].empty()) std::ofstream(folder / "own-body.txt", std::ios::trunc) << own[0][SLOT_BODY] << " " << (w.body > 0 && w.body != own[0][SLOT_BODY] ? w.body : 0) << "\nend\n";
	change = paints(w) || change;            // before the item mod's code: what it paints is not touched here
	if (mode == Mode::Match) return change;   // there the hub's own plugin has its item mod code on
	return itemMod(w.code) || change;
}

// ---- paints -----------------------------------------------------------------------------------------------------
// BakkesMod's item mod puts a paint on, but for an item without one it leaves the last paint where it was (seen in the game, 2026-12-30).
// So a paint is taken off here, and your own item gets its own back.

std::vector<uintptr_t> CareerGarage::paintLists(int team) {
	const uintptr_t pri = myPri();
	std::vector<uintptr_t> out;
	if (pri) for (const uintptr_t at : PRI_ATTRIBUTES) out.push_back(pri + at + team * sizeof(ue::TArray<uintptr_t>));
	return out;
}

// what a slot of such a list holds; false: this is no such list, so nothing is read from it or written to it
bool CareerGarage::attributes(uintptr_t list, int slot, ue::TArray<uintptr_t>& out) {
	ue::TArray<ue::TArray<uintptr_t>> slots{};
	if (!ue::read(list, slots) || !slots.data || slots.count <= slot || slots.count > SLOTS_MAX * 2 || slots.max < slots.count || slots.max > 256) return false;
	if (!ue::read(reinterpret_cast<uintptr_t>(slots.data + slot), out) || out.count < 0 || out.count > 16 || out.max < out.count || out.max > 64 || (out.count && !out.data)) return false;
	for (int i = 0; i < out.count; i++) {
		uintptr_t one = 0;
		if (!ue::read(reinterpret_cast<uintptr_t>(out.data + i), one) || (one && ue::className(reinterpret_cast<void*>(one)).compare(0, 17, L"ProductAttribute_") != 0)) return false;
	}
	return true;
}

static uintptr_t attributeAt(const ue::TArray<uintptr_t>& list, int i) {
	uintptr_t one = 0;
	return ue::read(reinterpret_cast<uintptr_t>(list.data + i), one) && one && ue::className(reinterpret_cast<void*>(one)) == PAINTED ? one : 0;
}

// 0: none, or no such list
int CareerGarage::paintIn(uintptr_t list, int slot) {
	ue::TArray<uintptr_t> here{};
	int32_t paint = 0;
	if (attributes(list, slot, here)) for (int i = 0; i < here.count; i++) if (const uintptr_t one = attributeAt(here, i)) if (ue::read(one + PAINT_ID, paint) && paint > 0 && paint < 64) return paint;
	return 0;
}

// true: this changed it. The list keeps its place in memory: only what is in it changes.
bool CareerGarage::paintTo(uintptr_t list, int slot, int paint) {
	ue::TArray<uintptr_t> here{};
	if (!attributes(list, slot, here) || paintIn(list, slot) == paint) return false;
	ue::TArray<ue::TArray<uintptr_t>> slots{};
	if (!ue::read(list, slots)) return false;
	uintptr_t make = 0;
	if (paint) {
		struct { int32_t id; int32_t pad; uintptr_t result; } params{ paint, 0, 0 };
		if (!defaultPainted || !fnMakePaint || !ue::processEvent(defaultPainted, fnMakePaint, &params) || ue::className(reinterpret_cast<void*>(params.result)) != PAINTED) return false;
		make = params.result;
	}
	std::vector<uintptr_t> left;
	for (int i = 0; i < here.count; i++) if (!attributeAt(here, i)) { uintptr_t one = 0; if (!ue::read(reinterpret_cast<uintptr_t>(here.data + i), one)) return false; left.push_back(one); }
	if (make) left.push_back(make);
	if ((int)left.size() > here.max) return false;
	for (size_t i = 0; i < left.size(); i++) if (!ue::write(here.data + i, &left[i], sizeof(left[i]))) return false;
	const int32_t count = (int32_t)left.size();
	return ue::write(&slots.data[slot].count, &count, sizeof(count));
}

// your own items' paints, read together with the items
void CareerGarage::rememberPaints() {
	for (int team = 0; team < 2; team++) {
		ownPaint[team].clear();
		for (const uintptr_t list : paintLists(team)) for (int slot = 0; slot < SLOTS_MAX; slot++) {
			const auto ours = now.paints.find(slot);
			if (modOurs && ours != now.paints.end() && ours->second) continue;   // the item mod was quicker: that one is not yours
			if (const int paint = paintIn(list, slot)) ownPaint[team].emplace(slot, paint);
		}
	}
}

// true: the car has to be built again
bool CareerGarage::paints(const Wish& w) {
	if (!w.saysPaints) return false;
	std::map<int, int> off;
	bool change = false;
	for (int team = 0; team < 2; team++) for (const uintptr_t list : paintLists(team)) for (int slot = 0; slot < SLOTS_MAX; slot++) {
		const auto says = w.paints.find(slot);
		if (says != w.paints.end() && says->second) continue;                    // the item mod's part
		const bool yours = says == w.paints.end() && (slot == SLOT_BODY ? w.body <= 0 : !w.items.count(slot));
		const auto mine = ownPaint[team].find(slot);
		const int was = paintIn(list, slot);
		if (paintTo(list, slot, yours && mine != ownPaint[team].end() ? mine->second : 0)) { change = true; if (was) off[slot] = was; }
	}
	if (!off.empty()) { std::string text; for (auto& o : off) text += " " + std::to_string(o.first) + ":" + std::to_string(o.second); log("paint taken off, slot:paint" + text); }
	return change;
}

// After the car was built: what is on it, for a report, and a paint that came along anyway is taken off the car itself.
void CareerGarage::checkPaints() {
	const uintptr_t mesh = carMesh();
	if (!mesh || !now.saysPaints || mode == Mode::Match) return;
	const uintptr_t list = mesh + CARMESH_ATTRIBUTES;
	std::string text;
	bool stays = false;
	for (int slot = 0; slot < SLOTS_MAX; slot++) {
		const int paint = paintIn(list, slot);
		if (!paint) continue;
		text += " " + std::to_string(slot) + ":" + std::to_string(paint);
		const auto says = now.paints.find(slot);
		if (says == now.paints.end() || says->second || !fnTakeAttribute || !clsPainted) continue;
		struct { uintptr_t cls; int32_t slot; int32_t pad; } params{ reinterpret_cast<uintptr_t>(clsPainted), slot, 0 };
		stays = ue::processEvent(reinterpret_cast<void*>(mesh), fnTakeAttribute, &params) || stays;
		text += " (should be none)";
	}
	if (stays && fnPaintAgain) { uint8_t params[16] = {}; ue::processEvent(reinterpret_cast<void*>(mesh), fnPaintAgain, &params); }
	if (text != paintsSaid) { paintsSaid = text; log("paints on the car, slot:paint" + (text.empty() ? std::string(" none") : text)); }
}

// Paints and colours are not in that list: BakkesMod's own item mod puts them on. Yours is kept in a file first.
bool CareerGarage::itemMod(const std::string& code) {
	if (code.empty()) { const bool was = modOurs; if (was) ownItemModBack(); return was; }
	if (modOurs && modNow == code) return false;
	CVarWrapper on = cvarManager->getCvar("cl_itemmod_enabled"), text = cvarManager->getCvar("cl_itemmod_code");
	if (!on || !text) { if (modNow != "none") log("BakkesMod's item mod is not there: no paints"); modNow = "none"; return false; }
	if (!modOurs) {
		if (std::error_code ec; std::filesystem::exists(folder / "own-item-mod.txt", ec)) ownItemModBack();   // left from a crash: that one is yours
		modCode = std::string(on.getBoolValue() ? "1" : "0") + "\t" + text.getStringValue();
		std::ofstream out(folder / "own-item-mod.txt", std::ios::trunc);
		out << modCode << "\nend\n";
		out.close();
		if (!out) { log("your item mod could not be kept, so it is left alone: no paints"); return false; }
		modOurs = true;
	}
	modNow = code;
	text.setValue(code);
	on.setValue(1);
	return true;
}

void CareerGarage::ownItemModBack() {
	const auto file = folder / "own-item-mod.txt";
	std::string mine = modOurs ? modCode : "";
	if (!modOurs) { std::string end; std::ifstream in(file); if (!in || !std::getline(in, mine) || !std::getline(in, end) || end != "end") mine.clear(); }
	if (mine.size() >= 2) {
		CVarWrapper on = cvarManager->getCvar("cl_itemmod_enabled"), text = cvarManager->getCvar("cl_itemmod_code");
		if (!on || !text) return;
		text.setValue(mine.substr(2));
		on.setValue(mine[0] == '1' ? 1 : 0);
		log("your item mod is back");
	}
	modOurs = false;
	modNow.clear();
	std::error_code ec;
	std::filesystem::remove(file, ec);
}

// tells the game the list changed, so it loads the new items; a car that is there is built with them a moment later
void CareerGarage::tellGame() {
	const uintptr_t pri = myPri();
	struct { ue::FName name; uint8_t more[24]; } params{ nameLoadouts, {} };
	if (!pri || !ue::processEvent(reinterpret_cast<void*>(pri), fnReplicated, &params)) log("the game did not take the new list");
}

void CareerGarage::rebuildCar() {
	if (!hasCar()) return;
	forget(changed);                 // the old car's materials go with it
	skinnedMesh = 0;
	uint8_t params[64] = {};
	if (!ue::processEvent(reinterpret_cast<void*>(gameWrapper->GetLocalCar().memory_address), fnRespawn, params)) log("the car could not be built again");
	lastFreeze = GetTickCount64();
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

uintptr_t CareerGarage::materialOf(uintptr_t mesh, uintptr_t indexAt) {
	uintptr_t body = 0;
	int32_t index = -1;
	if (!mesh || !ue::read(mesh + CARMESH_BODY, body) || !body || !ue::read(body + indexAt, index) || index < 0 || index > 32) return 0;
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

// true: this changed it
bool CareerGarage::keep(uintptr_t object, bool on) {
	uint64_t flags = 0;
	if (!object || !ue::read(object + OBJECT_FLAGS, flags) || ((flags & KEEP_FLAG) != 0) == on) return false;
	flags = on ? (flags | KEEP_FLAG) : (flags & ~KEEP_FLAG);
	return ue::write(reinterpret_cast<void*>(object + OBJECT_FLAGS), &flags, sizeof(flags));
}

// The size is read from the picture first: a texture is made at one size.
uintptr_t CareerGarage::makeTexture(std::vector<uint8_t>& png, const std::string& name) {
	static const uint8_t PNG[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	if (png.size() < 33 || !std::equal(PNG, PNG + 8, png.begin())) { log(name + ": not a PNG"); return 0; }
	auto be = [&](size_t at) { return (int)((png[at] << 24) | (png[at + 1] << 16) | (png[at + 2] << 8) | png[at + 3]); };
	const int width = be(16), height = be(20);
	if (width < 4 || height < 4 || width > 4096 || height > 4096) { log(name + ": " + std::to_string(width) + "x" + std::to_string(height) + " is outside 4 to 4096"); return 0; }
	// asked through the class's default object: on the class itself the game does nothing (0.1.0 in the game, 2026-12-29)
	struct { int32_t x, y; uint8_t format; uint8_t pad[3]; uint32_t resolve; uintptr_t result; } make{ width, height, PIXELS_ARGB, {}, 0, 0 };
	if (!ue::processEvent(defaultDynamic, fnCreate, &make) || !make.result || ue::className(reinterpret_cast<void*>(make.result)) != L"Texture2DDynamic") { log(name + ": the game did not make a texture"); return 0; }
	keep(make.result, true);
	struct { int32_t mip; int32_t pad; ue::TArray<uint8_t> data; } fill{ 0, 0, { png.data(), (int32_t)png.size(), (int32_t)png.size() } };
	if (!ue::processEvent(reinterpret_cast<void*>(make.result), fnPng, &fill)) { log(name + ": the game did not read the picture"); keep(make.result, false); return 0; }
	return make.result;
}

// "" is the mask with no paint. The last few stay ready, so pointing from skin to skin is quick.
uintptr_t CareerGarage::picture(const std::filesystem::path& file) {
	std::error_code ec;
	const std::string key = file.empty() ? "" : file.string();
	const long long stamp = key.empty() ? 0 : (long long)std::filesystem::last_write_time(file, ec).time_since_epoch().count();
	if (ec) return 0;
	for (size_t i = 0; i < loaded.size(); i++) if (loaded[i].file == key && loaded[i].stamp == stamp) { std::rotate(loaded.begin() + i, loaded.begin() + i + 1, loaded.end()); return loaded.back().texture; }
	std::vector<uint8_t> bytes(NO_PAINT, NO_PAINT + sizeof(NO_PAINT));
	if (!key.empty()) {
		std::ifstream in(file, std::ios::binary | std::ios::ate);
		const std::streamoff size = in ? (std::streamoff)in.tellg() : 0;
		if (size <= 0 || (size_t)size > PICTURE_MAX) return 0;
		bytes.resize((size_t)size);
		in.seekg(0);
		in.read(reinterpret_cast<char*>(bytes.data()), size);
	}
	const uintptr_t texture = makeTexture(bytes, key.empty() ? "mask" : file.parent_path().filename().string() + "/" + file.filename().string());
	if (!texture) return 0;
	loaded.push_back({ key, stamp, texture });
	if (loaded.size() > PICTURES_KEPT) { keep(loaded.front().texture, false); loaded.erase(loaded.begin()); }
	return texture;
}

void CareerGarage::put(uintptr_t material, uintptr_t texture, bool (*fits)(const std::string&), std::vector<Changed>& to) {
	if (!material || !texture) return;
	for (auto& t : texturesOf(material)) {
		if (!fits(t.text) || t.texture == texture) continue;
		struct { ue::FName name; uintptr_t value; } params{ t.name, texture };
		if (ue::processEvent(reinterpret_cast<void*>(material), fnSetTexture, &params)) to.push_back({ material, t.name, t.texture, texture, keep(t.texture, true) }); // kept, or the game could clean it up meanwhile
	}
}

void CareerGarage::skinOff() {
	if (skinnedMesh && carMesh() == skinnedMesh) {
		for (auto& c : changed) {
			struct { ue::FName name; uintptr_t value; } params{ c.name, c.before };
			ue::processEvent(reinterpret_cast<void*>(c.material), fnSetTexture, &params);
		}
	}
	forget(changed);
}
void CareerGarage::forget(std::vector<Changed>& on) {
	for (auto& c : on) if (c.kept) keep(c.before, false);
	on.clear();
}
// the game can put a car's own look back on the same car, when an item finished loading late
bool CareerGarage::stillOn(const std::vector<Changed>& on) {
	return std::all_of(on.begin(), on.end(), [this](const Changed& c) { for (auto& t : texturesOf(c.material)) if (t.name.index == c.name.index && t.texture == c.ours) return true; return false; });
}

// false: the body is still loading, or this is no car with a paint
bool CareerGarage::wearSkin(uintptr_t mesh, std::vector<Changed>& to) {
	const auto dir = folder / "skins" / now.skin;
	std::error_code ec;
	const bool hasMask = std::filesystem::exists(dir / "mask.png", ec), hasChassis = std::filesystem::exists(dir / "chassis.png", ec), hasBody = std::filesystem::exists(dir / "body.png", ec);
	const uintptr_t paint = materialOf(mesh, BODY_SKIN_INDEX);
	if (!paint) return false;
	// the names Rocket League uses: "Diffuse" and "1_Diffuse_Skin" are the look, "Skin" and "2_Diffuse_Skin_Mask" say where paint goes
	const auto look = [](const std::string& n) { return has(n, "diffuse") && !has(n, "mask"); };
	const auto where = [](const std::string& n) { return n == "Skin" || has(n, "skin_mask"); };
	if (hasBody) put(paint, picture(dir / "body.png"), look, to);
	if (hasMask) put(paint, picture(dir / "mask.png"), where, to);
	else if (hasBody && !hasChassis) put(paint, picture({}), where, to);   // one picture: it is the whole look
	if (hasChassis) put(materialOf(mesh, BODY_SKIN_INDEX + 8), picture(dir / "chassis.png"), [](const std::string& n) { return n == "Diffuse"; }, to);
	return true;
}

// A new car (a respawn, another body) comes with fresh materials, so this runs again for each one.
void CareerGarage::skinOn() {
	const uintptr_t mesh = carMesh();
	skinOff();
	skinnedMesh = mesh;
	skinWorn = now.skin;
	if (!mesh || now.skin.empty()) return;
	if (!wearSkin(mesh, changed)) { skinnedMesh = 0; return; }   // again in a moment
	if (skinLogged != now.skin) { skinLogged = now.skin; std::string names; for (auto& c : changed) names += " " + narrow(ue::nameOf(c.name.index)); log("skin " + now.skin + ":" + (names.empty() ? " no place for it on this car" : names)); }
}

// ---- a goal's replay, and the winners after a match ---------------------------------------------------------------

std::string CareerGarage::whoIs(uintptr_t at) {
	PriWrapper pri(at);
	if (pri.IsNull()) return "";
	std::string id = pri.GetUniqueIdWrapper().str();
	if (id == "0") id.clear();
	auto name = pri.GetPlayerName();
	return id + "|" + (name.IsNull() ? "" : name.ToString());
}

// These cars have players of their own, with your id and name on yours. A replay can bring new ones at any time, so the search goes on.
void CareerGarage::copies() {
	if (mode != Mode::Match || now.skin.empty()) return;
	const unsigned long long t = GetTickCount64();
	if (hasCar()) carGone = 0; else if (!carGone) carGone = t;
	if (!replaying && !over && !(carGone && t - carGone > 700)) { if (!mine.empty()) noCopies(); return; }
	const uintptr_t me = myPri();
	const std::string own = me ? whoIs(me) : "";
	if (own.size() < 2) return;
	const int32_t count = ue::objectCount();
	if (seekAt >= count) seekAt = 0;
	for (const int32_t stop = std::min(count, seekAt + (mine.empty() ? SEEK_FAST : SEEK_SLOW)); seekAt < stop; seekAt++) {
		const uintptr_t object = ue::objectAt(seekAt), cls = ue::classOf(object);
		if (!cls) continue;
		auto known = carClass.find(cls);
		if (known == carClass.end()) {
			const std::wstring name = ue::objectName(reinterpret_cast<void*>(cls));
			known = carClass.emplace(cls, name.compare(0, 4, L"Car_") == 0 && name.size() >= 6 && name.compare(name.size() - 3, 3, L"_TA") == 0 && ue::className(reinterpret_cast<void*>(cls)) == L"Class").first;
		}
		if (!known->second || ue::objectName(reinterpret_cast<void*>(object)).compare(0, 9, L"Default__") == 0) continue;
		CarWrapper car(object);
		uintptr_t mesh = 0, body = 0;
		if (!ue::read(object + VEHICLE_CARMESH, mesh) || !mesh || mesh == skinnedMesh || ue::className(reinterpret_cast<void*>(mesh)).empty() || !ue::read(mesh + CARMESH_BODY, body) || !body || car.GetbDeleteMe()) continue;
		PriWrapper pri = car.GetPRI();
		if (pri.IsNull()) continue;
		const std::string who = whoIs(pri.memory_address), id = who.substr(0, who.find('|')), ownId = own.substr(0, own.find('|'));
		copiesSeen++;
		if (pri.memory_address != me && (id.empty() || ownId.empty() ? who.substr(who.find('|')) != own.substr(own.find('|')) : id != ownId)) { if (copiesTold.size() < 200 && copiesTold.find(who) == std::string::npos) copiesTold += " [" + who + "]"; continue; }
		auto old = std::find_if(mine.begin(), mine.end(), [&](const Copy& c) { return c.mesh == mesh; });
		if (old != mine.end()) { if (stillOn(old->changed)) continue; forget(old->changed); mine.erase(old); }
		Copy copy{ mesh, {} };
		if (!wearSkin(mesh, copy.changed)) continue;
		if (mine.empty()) log(replaying ? "replay: your car found, the skin is on" : "after the match: your car found, the skin is on");
		mine.push_back(std::move(copy));
	}
}
void CareerGarage::noCopies() {
	if (mode == Mode::Match && !now.skin.empty() && (replaying || over) && mine.empty()) log(std::string(replaying ? "replay" : "after the match") + ": your car was not found among " + std::to_string(copiesSeen) + ":" + copiesTold);
	for (auto& c : mine) forget(c.changed);
	mine.clear();
	replaying = over = false;
	carGone = 0;
	seekAt = copiesSeen = 0;
	copiesTold.clear();
}

// ---- for a report -----------------------------------------------------------------------------------------------

void CareerGarage::info() {
	const uintptr_t mesh = carMesh();
	if (!mesh) { log("no car mesh"); return; }
	std::ofstream out(folder / "info.txt", std::ios::trunc);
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

