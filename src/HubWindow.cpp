// The hub's editor inside the game's own picture - see HubWindow.h.
#include "HubWindow.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <windows.h>
#include <d3d11.h>
#include "imgui.h"
#include "imgui_internal.h"

constexpr size_t HEAD = 40, CHUNK = 1 << 20;
constexpr int SIDE_MAX = 8192;
constexpr float PLACE = 100000.f;       // the page's width and height, in what is sent

HubWindow::~HubWindow() { want("", ""); drop(); }
void HubWindow::context(uintptr_t ctx) { ImGui::SetCurrentContext(reinterpret_cast<ImGuiContext*>(ctx)); }

void HubWindow::want(const std::string& pipe, const std::string& version) {
	{ std::lock_guard<std::mutex> lock(guard); if (pipe == name) return; }
	if (thread.joinable()) { SetEvent(stop); thread.join(); }
	if (stop) { CloseHandle(stop); CloseHandle(more); stop = more = nullptr; }
	joined = drawn = greeted = false;
	{
		std::lock_guard<std::mutex> lock(guard);
		name = pipe;
		mine = version;
		lines.clear();
		problem.clear();
		page.clear();
		width = height = 0;
		fresh = false;
		if (pipe.empty()) return;
		stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		more = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	}
	thread = std::thread(&HubWindow::run, this, L"\\\\.\\pipe\\" + std::wstring(pipe.begin(), pipe.end()));   // letters, digits and "-" only (CareerGarage::readWish)
}
std::string HubWindow::wanted() { std::lock_guard<std::mutex> lock(guard); return name; }
std::string HubWindow::trouble() { std::lock_guard<std::mutex> lock(guard); return problem; }
void HubWindow::fail(const std::string& why) { std::lock_guard<std::mutex> lock(guard); problem = why; }
void HubWindow::say(const std::string& line) {
	std::lock_guard<std::mutex> lock(guard);
	if (!joined || lines.size() > 65536) return;   // a hub that does not read any more
	lines += line + "\n";
	SetEvent(more);
}

// ---- the pipe, on a thread of its own ----------------------------------------------------------------------------

void HubWindow::run(std::wstring path) {
	HANDLE pipe = INVALID_HANDLE_VALUE;
	while (pipe == INVALID_HANDLE_VALUE) {   // the hub's side is there before its name is, but a busy one can need a second try
		pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
		if (pipe == INVALID_HANDLE_VALUE && WaitForSingleObject(stop, 200) == WAIT_OBJECT_0) return;
	}
	OVERLAPPED in{}, out{};
	in.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	out.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	std::vector<uint8_t> head(HEAD), body;
	std::string sending;
	size_t have = 0;
	bool inHead = true, writing = false, good = true;
	uint32_t h[9] = {};
	joined = true;
	SetEvent(more);

	auto took = [&](size_t n) -> bool {      // n bytes more; false: this is not the hub we know
		have += n;
		if (inHead) {
			if (have < HEAD) return true;
			if (std::memcmp(head.data(), "CGW1", 4) != 0) return false;
			std::memcpy(h, head.data() + 4, sizeof(h));
			have = 0;
			if (h[0] == 3) return false;                       // the end: the editor was closed
			if (h[0] == 2) { pointer = (int)h[3]; return true; }
			if (h[0] != 1 || !h[1] || !h[2] || h[1] > SIDE_MAX || h[2] > SIDE_MAX || h[3] >= h[1] || h[4] >= h[2] || !h[5] || !h[6] || h[5] > h[1] - h[3] || h[6] > h[2] - h[4] || h[7] != h[5] * h[6] * 4) return false;
			body.resize(h[7]);
			inHead = false;
			return true;
		}
		if (have < body.size()) return true;
		have = 0;
		inHead = true;
		// Electron's see-through pixels are already darkened by how see-through they are; ImGui does that itself
		for (size_t i = 0; i < body.size(); i += 4) { const int a = body[i + 3]; if (a && a < 255) for (int c = 0; c < 3; c++) body[i + c] = (uint8_t)std::min(255, (body[i + c] * 255 + a / 2) / a); }
		std::lock_guard<std::mutex> lock(guard);
		if (width != (int)h[1] || height != (int)h[2]) { width = (int)h[1]; height = (int)h[2]; page.assign((size_t)width * height * 4, 0); left = top = 0; right = width; bottom = height; fresh = true; }
		for (uint32_t y = 0; y < h[6]; y++) std::memcpy(page.data() + ((size_t)(h[4] + y) * width + h[3]) * 4, body.data() + (size_t)y * h[5] * 4, (size_t)h[5] * 4);
		const int x0 = (int)h[3], y0 = (int)h[4], x1 = x0 + (int)h[5], y1 = y0 + (int)h[6];
		if (!fresh) { left = x0; top = y0; right = x1; bottom = y1; }
		else { left = std::min(left, x0); top = std::min(top, y0); right = std::max(right, x1); bottom = std::max(bottom, y1); }
		fresh = true;
		return true;
	};
	auto read = [&]() -> bool {
		uint8_t* to = inHead ? head.data() + have : body.data() + have;
		const size_t left2 = (inHead ? HEAD : body.size()) - have;
		ResetEvent(in.hEvent);
		return ReadFile(pipe, to, (DWORD)std::min(left2, CHUNK), nullptr, &in) || GetLastError() == ERROR_IO_PENDING;
	};

	good = read();
	while (good) {
		if (!writing) {
			if (sending.empty()) { std::lock_guard<std::mutex> lock(guard); sending.swap(lines); }
			if (!sending.empty()) {
				ResetEvent(out.hEvent);
				if (!WriteFile(pipe, sending.data(), (DWORD)sending.size(), nullptr, &out) && GetLastError() != ERROR_IO_PENDING) break;
				writing = true;
			}
		}
		HANDLE wait[] = { stop, in.hEvent, writing ? out.hEvent : more };
		const DWORD which = WaitForMultipleObjects(3, wait, FALSE, INFINITE);
		DWORD n = 0;
		if (which == WAIT_OBJECT_0 + 1) good = GetOverlappedResult(pipe, &in, &n, FALSE) && n && took(n) && read();
		else if (which != WAIT_OBJECT_0 + 2) break;
		else if (writing) { writing = false; good = GetOverlappedResult(pipe, &out, &n, FALSE) != 0; sending.erase(0, n); }
	}
	joined = false;
	CancelIoEx(pipe, nullptr);
	DWORD n = 0;
	GetOverlappedResult(pipe, &in, &n, TRUE);          // what is still on its way writes into what goes away here
	if (writing) GetOverlappedResult(pipe, &out, &n, TRUE);
	CloseHandle(pipe);
	CloseHandle(in.hEvent);
	CloseHandle(out.hEvent);
	{ std::lock_guard<std::mutex> lock(guard); problem = "the hub closed it"; }
}

// ---- drawing ------------------------------------------------------------------------------------------------------

void HubWindow::drop() {
	if (view) view->Release();
	if (picture) picture->Release();
	if (device) device->Release();
	view = nullptr; picture = nullptr; device = nullptr;
	madeWidth = madeHeight = 0;
}

// The page as a texture on the game's own graphics device. ImGui's letters are on it already, so the device is asked from them.
bool HubWindow::texture() {
	auto letters = reinterpret_cast<ID3D11ShaderResourceView*>(ImGui::GetIO().Fonts->TexID);
	if (!letters) { fail("no graphics device"); return false; }
	ID3D11Device* now = nullptr;
	letters->GetDevice(&now);
	if (!now) { fail("no graphics device"); return false; }
	std::lock_guard<std::mutex> lock(guard);
	if (now != device || madeWidth != width || madeHeight != height) {   // also after the game made its graphics anew
		drop();
		device = now;
		if (page.empty()) return false;
		D3D11_TEXTURE2D_DESC d{};
		d.Width = width; d.Height = height; d.MipLevels = d.ArraySize = 1;
		d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		d.SampleDesc.Count = 1;
		d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		D3D11_SUBRESOURCE_DATA data{ page.data(), (UINT)width * 4, 0 };
		if (FAILED(device->CreateTexture2D(&d, &data, &picture)) || FAILED(device->CreateShaderResourceView(picture, nullptr, &view))) { problem = "the page's texture could not be made"; drop(); return false; }
		madeWidth = width; madeHeight = height;
		fresh = false;
	} else now->Release();
	if (fresh) {
		ID3D11DeviceContext* to = nullptr;
		device->GetImmediateContext(&to);
		const D3D11_BOX box{ (UINT)left, (UINT)top, 0, (UINT)right, (UINT)bottom, 1 };
		to->UpdateSubresource(picture, 0, &box, page.data() + ((size_t)top * width + left) * 4, (UINT)width * 4, 0);
		to->Release();
		fresh = false;
	}
	return view != nullptr;
}

static std::string num(float v) { return std::to_string((int)std::lround(v)); }

void HubWindow::input(float w, float h) {
	ImGuiIO& io = ImGui::GetIO();
	const std::string mods = std::to_string((io.KeyCtrl ? 1 : 0) + (io.KeyShift ? 2 : 0) + (io.KeyAlt ? 4 : 0));
	const bool here = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);   // another BakkesMod window in front has its own mouse
	const bool known = ImGui::IsMousePosValid(&io.MousePos);
	const std::string at = known ? num(std::clamp(io.MousePos.x / w, 0.f, 1.f) * PLACE) + " " + num(std::clamp(io.MousePos.y / h, 0.f, 1.f) * PLACE) + " " : "";
	if (known && (here || holding) && (io.MousePos.x != mouseX || io.MousePos.y != mouseY)) {
		mouseX = io.MousePos.x; mouseY = io.MousePos.y;
		say("m " + at + std::to_string(std::stoi(mods) + (held[0] ? 8 : 0)));
	}
	holding = false;
	for (int b = 0; b < 3; b++) {
		if (known && here && ImGui::IsMouseClicked(b) && !held[b]) { held[b] = true; say("d " + at + std::to_string(b) + " " + (io.MouseDoubleClicked[b] ? "2 " : "1 ") + mods); }
		else if (held[b] && !io.MouseDown[b]) { held[b] = false; if (known) say("u " + at + std::to_string(b) + " " + mods); }
		holding = holding || held[b];
	}
	if (known && here && io.MouseWheel != 0.f) { char n[32]; snprintf(n, sizeof(n), "%.3f", io.MouseWheel); say("w " + at + n); }
	for (int vk = 8; vk < 256; vk++) {
		if (vk >= 16 && vk <= 18) continue;    // Shift, Ctrl and Alt go along with the others
		if (ImGui::IsKeyPressed(vk, true)) say("k " + std::to_string(vk) + " 1 " + mods);   // a held key again and again
		else if (ImGui::IsKeyReleased(vk)) say("k " + std::to_string(vk) + " 0 " + mods);
	}
	for (int i = 0; i < io.InputQueueCharacters.Size; i++) say("c " + std::to_string((unsigned)io.InputQueueCharacters[i]));
}

void HubWindow::render() {
	if (!joined) { drawn = false; greeted = false; return; }
	ImGuiIO& io = ImGui::GetIO();
	const float w = io.DisplaySize.x, h = io.DisplaySize.y;
	if (w < 1 || h < 1) return;                                // minimised
	if (!greeted) { std::string hello; greeted = true; mouseX = mouseY = -1; held[0] = held[1] = held[2] = holding = false; screenWidth = w; screenHeight = h; { std::lock_guard<std::mutex> lock(guard); hello = "hello " + mine + " "; } say(hello + num(w) + " " + num(h)); }
	else if (w != screenWidth || h != screenHeight) { screenWidth = w; screenHeight = h; say("size " + num(w) + " " + num(h)); }
	if (!texture()) return;

	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(io.DisplaySize);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	if (ImGui::Begin("##career-garage", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav)) {
		ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(view), ImVec2(0, 0), io.DisplaySize);
		if (ImGui::IsWindowHovered() || holding) { const int p = pointer; ImGui::SetMouseCursor(p == 1 ? ImGuiMouseCursor_Hand : p == 2 ? ImGuiMouseCursor_TextInput : p == 3 ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Arrow); }
		ImGui::CaptureKeyboardFromApp(true);
		ImGui::CaptureMouseFromApp(true);
		ImGui::GetCurrentContext()->WantTextInputNextFrame = 1;   // or the letters would not be passed on
		input(w, h);
	}
	ImGui::End();
	ImGui::PopStyleVar(3);
	if (!drawn) { drawn = true; say("shown"); fail(""); }
}
