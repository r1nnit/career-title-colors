// Career Title Colors - see CareerTitleColors.h.
// Four times a second while a HUD is drawn, every scoreboard row (GFxData_PRI_TA) whose title text contains a listed
// match gets that rule's text and glow colour, through the row's data store (SetIntValue), the way the game sets them.
// A rule may bring frames (a 4th column in title-colors.txt): its rows get the next one about fifteen times a second. Only the
// rows the last pass matched are touched then, and only while the HUD still holds them.
// The text: the hub writes it into the scoreboard's display only (the row's own XPTitle stays empty), so it is read from
// the hub's titles.txt in the same folder, by player: "@you" for the local player, else the name in a-z 0-9.
#include "CareerTitleColors.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cwctype>
#include <windows.h>

BAKKESMOD_PLUGIN(CareerTitleColors, "Career Title Colors", "1.1.0", PLUGINTYPE_FREEPLAY)

// GFxHUD_TA / GFxData_PRI_TA / GFxDataRow_X / GFxShell_X fields (Rocket League's layouts today)
constexpr uintptr_t HUD_PRIDATA = 0x470;      // TArray<GFxData_PRI_TA*>
constexpr uintptr_t ROW_TABLE = 0x60;         // FName
constexpr uintptr_t ROW_SHELL = 0x88;         // GFxShell_X*
constexpr uintptr_t ROW_INDEX = 0x90;         // int32
constexpr uintptr_t SHELL_DATASTORE = 0xD0;   // GFxDataStore_X*
constexpr uintptr_t PRI_PLAYERNAME = 0x98;    // FString
constexpr uintptr_t PRI_XPTITLE = 0x118;      // FString
constexpr uintptr_t PRI_TITLECOLOR = 0x128;   // FColor
constexpr uintptr_t PRI_TITLEGLOW = 0x12C;    // FColor
constexpr uintptr_t PRI_FLAGS = 0xF0;         // uint32 bit field
constexpr uint32_t PRI_LOCALPLAYER = 0x40;    // bLocalPlayer
constexpr unsigned long long PASS_MS = 250, FRAME_MS = 60, RULES_MS = 2000;
constexpr size_t FRAMES_MAX = 400;

static std::string narrow(const std::wstring& w) {
	if (w.empty()) return {};
	int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	std::string s(n, 0);
	WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
	return s;
}
static std::wstring widen(const std::string& s) {
	if (s.empty()) return {};
	int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
	std::wstring w(n, 0);
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
	return w;
}
static std::wstring lower(std::wstring s) { for (auto& c : s) c = (wchar_t)std::towlower(c); return s; }
static bool hexColor(std::string s, ue::FColor& out) {
	if (!s.empty() && s[0] == '#') s.erase(0, 1);
	if (s.size() != 6 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
	unsigned v = std::stoul(s, nullptr, 16);
	out = ue::FColor{ (uint8_t)(v & 0xFF), (uint8_t)((v >> 8) & 0xFF), (uint8_t)((v >> 16) & 0xFF), 255 };
	return true;
}
// "66 FF8DDDFF3CAE,FFA6E4FF3DAE": anything that does not read as that leaves the title still
static void readFrames(const std::string& s, TitleRule& r) {
	const size_t space = s.find(' ');
	if (space == std::string::npos || space == 0 || space > 4 || s.find_first_not_of("0123456789") != space) return;
	const unsigned ms = (unsigned)std::stoul(s.substr(0, space));
	if (ms < 30 || ms > 2000) return;
	std::vector<TitleFrame> frames;
	std::stringstream list(s.substr(space + 1));
	std::string one;
	while (std::getline(list, one, ',')) {
		TitleFrame f;
		if (one.size() != 12 || frames.size() >= FRAMES_MAX || !hexColor(one.substr(0, 6), f.text) || !hexColor(one.substr(6), f.glow)) return;
		frames.push_back(f);
	}
	if (frames.size() < 2) return;
	r.frames = std::move(frames);
	r.frameMs = ms;
}
// the hub's player key: lower case, only a-z and 0-9 (engine/titles.js keyOf)
static std::wstring keyOf(const std::wstring& name) {
	std::wstring k;
	for (wchar_t c : lower(name)) if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')) k += c;
	return k;
}
static bool sameColor(const ue::FColor& a, const ue::FColor& b) { return a.R == b.R && a.G == b.G && a.B == b.B; }

void CareerTitleColors::log(const std::string& m) { if (cvarManager) cvarManager->log("[career title colors] " + m); }

void CareerTitleColors::onLoad() {
	std::string why;
	if (!ue::init(why)) { log("off: " + why); return; }
	fnSetIntValue = ue::findFunction(L"GFxDataStore_X", L"SetIntValue");
	fnColorToInt = ue::findFunction(L"Object", L"ColorToInt");
	colTitleColor = ue::findName(L"TitleColor");
	colTitleGlow = ue::findName(L"TitleGlowColor");
	if (!fnSetIntValue || !fnColorToInt || !colTitleColor.valid() || !colTitleGlow.valid()) {
		log("off: the game's functions were not found (a Rocket League update?)");
		return;
	}
	rulesFile = gameWrapper->GetDataFolder() / "rlcareermode" / "title-colors.txt";
	titlesFile = gameWrapper->GetDataFolder() / "rlcareermode" / "titles.txt";
	loadRules(true);
	loadTitles(true);
	ready = true;

	gameWrapper->HookEventWithCallerPost<ActorWrapper>("Function TAGame.HUDBase_TA.DrawHUD",
		[this](ActorWrapper caller, void*, std::string) {
			const unsigned long long now = GetTickCount64();
			if (now - lastPass < PASS_MS) {
				if (!moving.empty() && now - lastFrame >= FRAME_MS) { lastFrame = now; step(caller.memory_address, now); }
				return;
			}
			lastPass = lastFrame = now;
			if (now - lastRulesCheck > RULES_MS) { lastRulesCheck = now; loadRules(false); loadTitles(false); }
			if (!rules.empty() || dumpNext) pass(caller.memory_address, false, now);
		});
	cvarManager->registerNotifier("titlecolors_reload", [this](std::vector<std::string>) { loadRules(true); }, "Read title-colors.txt again", PERMISSION_ALL);
	cvarManager->registerNotifier("titlecolors_dump", [this](std::vector<std::string>) { dumpNext = true; }, "Log every scoreboard title once", PERMISSION_ALL);
	log("ready, " + std::to_string(rules.size()) + " rule(s) from " + rulesFile.string());
}

void CareerTitleColors::onUnload() {
	if (ready) gameWrapper->UnhookEventPost("Function TAGame.HUDBase_TA.DrawHUD");
}

// title-colors.txt: one rule a line, tab separated: <text the title contains> <text colour #RRGGBB> <glow colour #RRGGBB>, and
// for an animated title "<ms a frame> <RRGGBB text><RRGGBB glow>,<RRGGBB><RRGGBB>,..."
// Lines starting with // are notes. Read again when the file changes.
void CareerTitleColors::loadRules(bool force) {
	std::error_code ec;
	auto stamp = std::filesystem::last_write_time(rulesFile, ec);
	if (ec) { if (!rules.empty() || force) { moving.clear(); rules.clear(); if (force) log("no " + rulesFile.filename().string() + " yet"); } return; }
	if (!force && stamp == rulesStamp) return;
	rulesStamp = stamp;
	std::ifstream in(rulesFile);
	std::vector<TitleRule> next;
	std::string line;
	while (std::getline(in, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.empty() || line.rfind("//", 0) == 0) continue;
		std::stringstream ss(line);
		std::string match, text, glow, moves;
		if (!std::getline(ss, match, '\t') || !std::getline(ss, text, '\t')) continue;
		if (!std::getline(ss, glow, '\t')) glow = text;
		std::getline(ss, moves, '\t');
		TitleRule r;
		r.match = lower(widen(match));
		if (r.match.empty() || !hexColor(text, r.text) || !hexColor(glow, r.glow)) { log("skipped a line: " + line); continue; }
		readFrames(moves, r);
		next.push_back(r);
	}
	moving.clear(); // it points into the old list
	rules = std::move(next);
	log(std::to_string(rules.size()) + " rule(s) read");
}

// titles.txt (the hub's): "<key>\t<title id>\t<text>" a line; lines starting with // are notes
void CareerTitleColors::loadTitles(bool force) {
	std::error_code ec;
	auto stamp = std::filesystem::last_write_time(titlesFile, ec);
	if (ec) { titles.clear(); return; }
	if (!force && stamp == titlesStamp) return;
	titlesStamp = stamp;
	std::ifstream in(titlesFile);
	std::map<std::wstring, std::wstring> next;
	std::string line;
	while (std::getline(in, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.empty() || line.rfind("//", 0) == 0) continue;
		std::stringstream ss(line);
		std::string key, id, text;
		if (!std::getline(ss, key, '\t') || !std::getline(ss, id, '\t')) continue;
		std::getline(ss, text);
		next[widen(key)] = widen(text);
	}
	titles = std::move(next);
}

int32_t CareerTitleColors::colorToInt(void* anyObject, const ue::FColor& c, bool& ok) {
	struct { ue::FColor C; int32_t ReturnValue; } params{ c, 0 };
	ok = ue::processEvent(anyObject, fnColorToInt, &params);
	return params.ReturnValue;
}

bool CareerTitleColors::colourRow(uintptr_t row, const TitleFrame& rule) {
	ue::FColor now{}, glowNow{};
	if (ue::read(row + PRI_TITLECOLOR, now) && ue::read(row + PRI_TITLEGLOW, glowNow) && sameColor(now, rule.text) && sameColor(glowNow, rule.glow)) return true;
	ue::FName table{}; int32_t index = -1; uintptr_t shell = 0, store = 0;
	if (!ue::read(row + ROW_TABLE, table) || !ue::read(row + ROW_INDEX, index) || !ue::read(row + ROW_SHELL, shell) || !shell
		|| !ue::read(shell + SHELL_DATASTORE, store) || !store || index < 0) return false;
	bool ok1 = false, ok2 = false;
	const int32_t text = colorToInt(reinterpret_cast<void*>(row), rule.text, ok1), glow = colorToInt(reinterpret_cast<void*>(row), rule.glow, ok2);
	if (!ok1 || !ok2) return false;
#pragma pack(push, 4)
	struct SetInt { ue::FName Table; int32_t Row; ue::FName Column; int32_t Value; };
#pragma pack(pop)
	SetInt a{ table, index, colTitleColor, text }, b{ table, index, colTitleGlow, glow };
	if (!ue::processEvent(reinterpret_cast<void*>(store), fnSetIntValue, &a) || !ue::processEvent(reinterpret_cast<void*>(store), fnSetIntValue, &b)) return false;
	ue::write(reinterpret_cast<void*>(row + PRI_TITLECOLOR), &rule.text, sizeof(ue::FColor)); // the row's own copy, so the next pass sees it is done
	ue::write(reinterpret_cast<void*>(row + PRI_TITLEGLOW), &rule.glow, sizeof(ue::FColor));
	return true;
}

// the next frame for the rows the last pass matched. The list of rows is read again first: a row the HUD let go is left alone
void CareerTitleColors::step(uintptr_t hud, unsigned long long now) {
	if (!ready || !hud) return;
	ue::TArray<uintptr_t> rows{};
	if (!ue::read(hud + HUD_PRIDATA, rows) || rows.count <= 0 || rows.count > 64) return;
	for (const auto& m : moving) {
		if (m.rule >= rules.size()) continue;
		for (int32_t i = 0; i < rows.count; i++) {
			uintptr_t row = 0;
			if (ue::read(reinterpret_cast<uintptr_t>(rows.data) + sizeof(uintptr_t) * i, row) && row == m.row) { colourRow(row, rules[m.rule].at(now)); break; }
		}
	}
}

void CareerTitleColors::pass(uintptr_t hud, bool verbose, unsigned long long now) {
	moving.clear();
	if (!ready || !hud) return;
	verbose = verbose || dumpNext;
	dumpNext = false;
	if (ue::className(reinterpret_cast<void*>(hud)).rfind(L"GFxHUD", 0) != 0) { if (verbose) log("this HUD has no scoreboard rows"); return; }
	ue::TArray<uintptr_t> rows{};
	if (!ue::read(hud + HUD_PRIDATA, rows) || rows.count < 0 || rows.count > 64) return;
	for (int32_t i = 0; i < rows.count; i++) {
		uintptr_t row = 0;
		if (!ue::read(reinterpret_cast<uintptr_t>(rows.data) + sizeof(uintptr_t) * i, row) || !row) continue;
		if (ue::className(reinterpret_cast<void*>(row)) != L"GFxData_PRI_TA") continue;
		uint32_t flags = 0;
		ue::read(row + PRI_FLAGS, flags);
		const std::wstring name = ue::readString(row + PRI_PLAYERNAME);
		const std::wstring key = (flags & PRI_LOCALPLAYER) ? L"@you" : keyOf(name);
		std::wstring title = ue::readString(row + PRI_XPTITLE);
		auto it = titles.find(key);
		if (it != titles.end() && !it->second.empty()) title = it->second;
		const std::wstring low = lower(title);
		const TitleRule* hit = nullptr;
		if (!low.empty()) for (const auto& r : rules) if (low.find(r.match) != std::wstring::npos) { hit = &r; break; }
		const bool done = hit ? colourRow(row, hit->at(now)) : false;
		if (done && !hit->frames.empty()) moving.push_back({ row, (size_t)(hit - rules.data()) });
		if (verbose) log(narrow(name) + " (" + narrow(key) + "): \"" + narrow(title) + "\"" + (hit ? (done ? " coloured" : " matched, NOT coloured") : ""));
	}
}
