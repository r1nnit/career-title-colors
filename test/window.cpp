// The editor's window on its own: real Windows graphics (WARP, no card needed), BakkesMod's ImGui and a real pipe. window.js is the hub.
#include "HubWindow.h"
#include <cstdio>
#include <cstdlib>
#include <windows.h>
#include <d3d11.h>
#include "imgui.h"
#include "imgui_impl_dx11.h"
static ID3D11Device* dev; static ID3D11DeviceContext* ctx; static ID3D11Texture2D *target, *back; static ID3D11RenderTargetView* rtv; static int W = 1600, H = 900;
#define MUST(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); fflush(stdout); exit(1); } } while (0)
static void screen(int w, int h) {
	if (rtv) rtv->Release(); if (target) target->Release(); if (back) back->Release(); W = w; H = h;
	D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET;
	MUST(SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &target))); MUST(SUCCEEDED(dev->CreateRenderTargetView(target, nullptr, &rtv)));
	d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; MUST(SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &back)));
}
static HubWindow window_;
static void frame() {
	ImGui_ImplDX11_NewFrame(); ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)W, (float)H); io.DeltaTime = 1.f / 60; ImGui::NewFrame();
	const float game[4] = { 0.f, 0.f, 1.f, 1.f }; ctx->OMSetRenderTargets(1, &rtv, nullptr); ctx->ClearRenderTargetView(rtv, game);   // the game: blue
	window_.render(); ImGui::Render(); ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData()); ctx->Flush(); Sleep(8);
}
static void frames(int n) { while (n--) frame(); }
static unsigned at(int x, int y) { ctx->CopyResource(back, target); D3D11_MAPPED_SUBRESOURCE m{}; MUST(SUCCEEDED(ctx->Map(back, 0, D3D11_MAP_READ, 0, &m))); const unsigned char* p = (unsigned char*)m.pData + y * m.RowPitch + x * 4; const unsigned v = p[0] << 16 | p[1] << 8 | p[2]; ctx->Unmap(back, 0); return v; }
static bool near_(unsigned a, unsigned b) { for (int i = 0; i < 24; i += 8) if (abs((int)(a >> i & 255) - (int)(b >> i & 255)) > 3) return false; return true; }
static void expect(int x, int y, unsigned want, int line) { for (int i = 0; i < 200; i++) { frame(); if (near_(at(x, y), want)) return; } printf("FAILED line %d: %d,%d is %06x, not %06x; %s\n", line, x, y, at(x, y), want, window_.trouble().c_str()); fflush(stdout); exit(1); }
#define EXPECT(x, y, c) expect(x, y, c, __LINE__)
static void picture(const char* file) { ctx->CopyResource(back, target); D3D11_MAPPED_SUBRESOURCE m{}; ctx->Map(back, 0, D3D11_MAP_READ, 0, &m); FILE* f = fopen(file, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H); for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) fwrite((char*)m.pData + y * m.RowPitch + x * 4, 1, 3, f); fclose(f); ctx->Unmap(back, 0); }
int main(int argc, char** v) {
	MUST(argc == 3); const std::string pipe = v[1]; ImGui::CreateContext(); ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr;
	MUST(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx))); ImGui_ImplDX11_Init(dev, ctx); screen(1600, 900);
	io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX); frames(3); MUST(!window_.shown() && at(5, 5) == 0x0000ff);
	window_.want(pipe, "0.4.0"); window_.want(pipe, "0.4.0");
	EXPECT(100, 100, 0x0000ff); EXPECT(1500, 100, 0xff0000); EXPECT(1500, 500, 0x808000 | 0); MUST(window_.shown() && window_.trouble().empty());   // see-through on the left, red, then half-seen yellow over the game
	EXPECT(800, 850, 0x00ff00);                                       // only a small part was sent again
	io.MousePos = ImVec2(800, 450); frames(2); io.MouseDown[0] = true; frames(2); io.MousePos = ImVec2(1600, 900); frames(2); io.MouseDown[0] = false; frames(2);
	io.MousePos = ImVec2(400, 225); io.MouseWheel = -1.f; frame(); io.MouseWheel = 0; io.KeyCtrl = io.KeysDown[17] = io.KeysDown['A'] = true; frame(); io.KeysDown['A'] = io.KeysDown[17] = io.KeyCtrl = false; frame();
	io.AddInputCharacter(233); io.KeysDown[8] = true; frames(40); io.KeysDown[8] = false; frame();
	{ ImGui_ImplDX11_NewFrame(); }                                     // (a frame the game did not draw)
	picture((std::string(v[2]) + "/window.ppm").c_str());
	screen(1280, 720); EXPECT(1200, 80, 0xff0000); EXPECT(640, 360, 0xffffff);   // another size, and the page comes back as large
	// how quick: whole pictures, one after another
	io.MousePos = ImVec2(1, 1); frame(); io.AddInputCharacter('F'); const DWORD t = GetTickCount(); EXPECT(640, 360, 0x010203); printf("a hundred whole pictures in %lu ms\n", GetTickCount() - t);
	io.AddInputCharacter('X'); for (int i = 0; i < 300 && window_.shown(); i++) frame(); MUST(!window_.shown()); frames(3); MUST(at(1200, 80) == 0x0000ff);   // the hub is gone: nothing of it stays
	for (int i = 0; i < 3; i++) { window_.want(pipe + (i ? "2" : "1"), "0.4.0"); frames(5); }   // nobody there: no waiting
	const DWORD q = GetTickCount(); window_.want("", ""); MUST(GetTickCount() - q < 500); printf("OK\n"); return 0;
}
