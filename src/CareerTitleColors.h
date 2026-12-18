// Career Title Colors - a BakkesMod plugin for the RL Career Hub Career Mode Modifier (MIT, r1nnit).
// The hub writes career titles under players' names on the scoreboard but cannot colour them; this plugin colours the
// ones listed in title-colors.txt (BakkesMod data folder, rlcareermode), which the Modifier writes.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include "bakkesmod/plugin/bakkesmodplugin.h"
#include <filesystem>
#include <string>
#include <vector>
#include <map>
#include "ue.h"

struct TitleRule {
	std::wstring match;      // lower case; a title containing it is coloured
	ue::FColor text{}, glow{};
};

class CareerTitleColors : public BakkesMod::Plugin::BakkesModPlugin {
public:
	void onLoad() override;
	void onUnload() override;

private:
	bool ready = false;
	void* fnSetIntValue = nullptr;
	void* fnColorToInt = nullptr;
	ue::FName colTitleColor, colTitleGlow;
	std::filesystem::path rulesFile, titlesFile;
	std::filesystem::file_time_type rulesStamp{}, titlesStamp{};
	std::vector<TitleRule> rules;
	std::map<std::wstring, std::wstring> titles; // the hub's titles.txt: player key ("@you" or the name, a-z 0-9) -> text
	unsigned long long lastPass = 0, lastRulesCheck = 0;
	bool dumpNext = false;

	void log(const std::string& m);
	void loadRules(bool force);
	void loadTitles(bool force);
	void pass(uintptr_t hud, bool verbose);
	bool colourRow(uintptr_t row, const TitleRule& rule);
	int32_t colorToInt(void* anyObject, const ue::FColor& c, bool& ok);
};
