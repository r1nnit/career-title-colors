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

struct TitleFrame { ue::FColor text{}, glow{}; };
struct TitleRule {
	std::wstring match;      // lower case; a title containing it is coloured
	ue::FColor text{}, glow{};
	std::vector<TitleFrame> frames; // an animated title: played over and over, frameMs each; empty = still
	unsigned frameMs = 0;
	TitleFrame at(unsigned long long now) const { return frames.empty() ? TitleFrame{ text, glow } : frames[(now / frameMs) % frames.size()]; }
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
	unsigned long long lastPass = 0, lastFrame = 0, lastRulesCheck = 0;
	struct Moving { uintptr_t row; size_t rule; };
	std::vector<Moving> moving; // the rows the last full pass found with an animated title
	bool dumpNext = false;

	void log(const std::string& m);
	void loadRules(bool force);
	void loadTitles(bool force);
	void pass(uintptr_t hud, bool verbose, unsigned long long now);
	void step(uintptr_t hud, unsigned long long now);
	bool colourRow(uintptr_t row, const TitleFrame& to);
	int32_t colorToInt(void* anyObject, const ue::FColor& c, bool& ok);
};
