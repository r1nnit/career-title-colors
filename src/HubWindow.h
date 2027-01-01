// The hub's editor inside the game's own picture. The hub draws its page where nobody sees it and sends it through a named pipe; this keeps it as a
// texture, draws it over the game's frame and sends back what the mouse and the keys did on it. What goes through the pipe is described in the
// Modifier's live-inside.js. Nothing in here knows the game, so test/window.cpp runs it on its own.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;

class HubWindow {
public:
	~HubWindow();
	// the pipe to draw from, "" for none. Any thread.
	void want(const std::string& pipe, const std::string& version);
	std::string wanted();
	// BakkesMod's own ImGui, so both draw into the same frame
	static void context(uintptr_t ctx);
	// within an ImGui frame, on the thread that draws
	void render();
	// the page is on screen, and the hub is there to answer
	bool shown() const { return drawn && joined; }
	// why it is not, for the log: "" while all is well
	std::string trouble();

private:
	void run(std::wstring pipe);
	void say(const std::string& line);
	void input(float width, float height);
	bool texture();
	void drop();
	void fail(const std::string& why);

	std::thread thread;
	void* stop = nullptr;                    // events
	void* more = nullptr;
	std::atomic<bool> joined{ false }, drawn{ false }, greeted{ false };
	std::atomic<int> pointer{ 0 };

	std::mutex guard;                        // for what follows
	std::string name, mine, lines, problem;  // mine: the plugin's version
	std::vector<uint8_t> page;               // BGRA, one picture
	int width = 0, height = 0;
	int left = 0, top = 0, right = 0, bottom = 0;    // the part that changed since it was last drawn
	bool fresh = false;

	// the drawing thread's own
	ID3D11Device* device = nullptr;
	ID3D11Texture2D* picture = nullptr;
	ID3D11ShaderResourceView* view = nullptr;
	int madeWidth = 0, madeHeight = 0;
	float screenWidth = 0, screenHeight = 0, mouseX = -1, mouseY = -1;
	bool held[3] = {}, holding = false;
};
