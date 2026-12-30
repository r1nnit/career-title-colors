// Career Garage - engine access (see ue.h). Every read of game memory is guarded, so a wrong layout after a
// Rocket League update shows up as "not found" in the log instead of a crash.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <vector>
#include "ue.h"

namespace ue {

static uintptr_t gNames = 0, gObjects = 0;
constexpr int PROCESS_EVENT_INDEX = 67;
constexpr uintptr_t OUTER = 0x40, NAME = 0x48, CLASS = 0x50;
constexpr uintptr_t NAME_ENTRY_TEXT = 0x18;      // FNameEntry: the wide text starts here
constexpr uintptr_t GOBJECTS_AFTER_GNAMES = 0x48;

bool read(const void* address, void* out, size_t size) {
	if (!address) return false;
	__try { memcpy(out, address, size); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool write(void* address, const void* value, size_t size) {
	if (!address) return false;
	__try { memcpy(address, value, size); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool copyWide(const wchar_t* from, wchar_t* to, int32_t n) {
	__try { for (int32_t i = 0; i < n; i++) { to[i] = from[i]; if (!from[i]) return true; } to[n] = 0; return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
std::wstring readString(uintptr_t at, int32_t maxChars) {
	FString s{};
	if (!read(at, s) || !s.data || s.count <= 0 || s.count > maxChars) return L"";
	std::vector<wchar_t> buf(s.count + 1, 0);
	if (!copyWide(s.data, buf.data(), s.count)) return L"";
	return std::wstring(buf.data());
}

// a byte signature with ?? wildcards, in the game's own module
static uintptr_t findPattern(const char* sig) {
	std::vector<int> bytes;
	for (const char* p = sig; *p;) {
		if (*p == ' ') { p++; continue; }
		if (*p == '?') { bytes.push_back(-1); p += (p[1] == '?') ? 2 : 1; continue; }
		bytes.push_back((int)strtoul(p, nullptr, 16)); p += 2;
	}
	HMODULE mod = GetModuleHandleW(L"RocketLeague.exe");
	MODULEINFO info{};
	if (!mod || !GetModuleInformation(GetCurrentProcess(), mod, &info, sizeof(info))) return 0;
	const uint8_t* base = static_cast<const uint8_t*>(info.lpBaseOfDll);
	const size_t size = info.SizeOfImage, n = bytes.size();
	for (size_t i = 0; i + n <= size; i++) {
		size_t j = 0;
		for (; j < n; j++) { if (bytes[j] >= 0 && base[i + j] != (uint8_t)bytes[j]) break; }
		if (j == n) return reinterpret_cast<uintptr_t>(base + i);
	}
	return 0;
}

std::wstring nameOf(int32_t index) {
	TArray<uintptr_t> names{};
	if (!read(gNames, names) || index < 0 || index >= names.count) return L"";
	uintptr_t entry = 0;
	if (!read(reinterpret_cast<uintptr_t>(names.data) + sizeof(uintptr_t) * index, entry) || !entry) return L"";
	wchar_t buf[256] = {};
	if (!copyWide(reinterpret_cast<const wchar_t*>(entry + NAME_ENTRY_TEXT), buf, 255)) return L"";
	return buf;
}

static std::wstring objectName(uintptr_t obj) {
	FName n{};
	return read(obj + NAME, n) ? nameOf(n.index) : L"";
}
std::wstring className(void* object) {
	uintptr_t cls = 0;
	return read(reinterpret_cast<uintptr_t>(object) + CLASS, cls) && cls ? objectName(cls) : L"";
}

FName findName(const wchar_t* text) {
	TArray<uintptr_t> names{};
	if (!read(gNames, names)) return {};
	for (int32_t i = 0; i < names.count; i++) if (nameOf(i) == text) return FName{ i, 0 };
	return {};
}

void* findFunction(const wchar_t* outer, const wchar_t* name) {
	TArray<uintptr_t> objects{};
	if (!read(gObjects, objects)) return nullptr;
	const FName want = findName(name);
	if (!want.valid()) return nullptr;
	for (int32_t i = 0; i < objects.count; i++) {
		uintptr_t obj = 0;
		if (!read(reinterpret_cast<uintptr_t>(objects.data) + sizeof(uintptr_t) * i, obj) || !obj) continue;
		FName n{};
		if (!read(obj + NAME, n) || n.index != want.index) continue;
		uintptr_t out = 0;
		if (!read(obj + OUTER, out) || !out || objectName(out) != outer) continue;
		if (className(reinterpret_cast<void*>(obj)) != L"Function") continue;
		return reinterpret_cast<void*>(obj);
	}
	return nullptr;
}

void* findClass(const wchar_t* name) {
	TArray<uintptr_t> objects{};
	if (!read(gObjects, objects)) return nullptr;
	const FName want = findName(name);
	if (!want.valid()) return nullptr;
	for (int32_t i = 0; i < objects.count; i++) {
		uintptr_t obj = 0;
		if (!read(reinterpret_cast<uintptr_t>(objects.data) + sizeof(uintptr_t) * i, obj) || !obj) continue;
		FName n{};
		if (!read(obj + NAME, n) || n.index != want.index) continue;
		if (className(reinterpret_cast<void*>(obj)) == L"Class") return reinterpret_cast<void*>(obj);
	}
	return nullptr;
}
void* outerOf(void* object) { uintptr_t out = 0; return object && read(reinterpret_cast<uintptr_t>(object) + OUTER, out) ? reinterpret_cast<void*>(out) : nullptr; }
template <typename F> static void eachObject(F f) { // f answers true to stop
	TArray<uintptr_t> objects{};
	if (!read(gObjects, objects)) return;
	for (int32_t i = 0; i < objects.count; i++) {
		uintptr_t obj = 0;
		if (read(reinterpret_cast<uintptr_t>(objects.data) + sizeof(uintptr_t) * i, obj) && obj && f(obj)) return;
	}
}
void* findObject(const wchar_t* name) {
	const FName want = findName(name);
	void* found = nullptr;
	if (want.valid()) eachObject([&](uintptr_t obj) { FName n{}; if (!read(obj + NAME, n) || n.index != want.index || n.number != 0) return false; found = reinterpret_cast<void*>(obj); return true; });
	return found;
}
std::vector<void*> inside(void* outer) {
	std::vector<void*> out;
	if (outer) eachObject([&](uintptr_t obj) { if (outerOf(reinterpret_cast<void*>(obj)) == outer) out.push_back(reinterpret_cast<void*>(obj)); return out.size() >= 128; });
	return out;
}
std::vector<void*> functionsWith(const wchar_t* part) {
	std::vector<void*> out;
	eachObject([&](uintptr_t obj) { if (objectName(obj).find(part) != std::wstring::npos && className(reinterpret_cast<void*>(obj)) == L"Function") out.push_back(reinterpret_cast<void*>(obj)); return out.size() >= 64; });
	return out;
}
std::wstring objectName(void* object) { return object ? objectName(reinterpret_cast<uintptr_t>(object)) : L""; }

using ProcessEventFn = void (*)(void*, void*, void*);
static bool callEvent(ProcessEventFn fn, void* object, void* function, void* params) {
	__try { fn(object, function, params); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool processEvent(void* object, void* function, void* params) {
	uintptr_t vtable = 0, fn = 0;
	if (!object || !function || !read(reinterpret_cast<uintptr_t>(object), vtable) || !vtable) return false;
	if (!read(vtable + sizeof(uintptr_t) * PROCESS_EVENT_INDEX, fn) || !fn) return false;
	return callEvent(reinterpret_cast<ProcessEventFn>(fn), object, function, params);
}

bool init(std::string& why) {
	// "mov rax, [rip+x]" inside the code that grows the name table: x leads to GNames
	uintptr_t at = findPattern("49 63 4E 08 48 8B 05 ?? ?? ?? ?? 4C 89 34 C8 EB 08");
	if (!at) { why = "the name table signature was not found (a Rocket League update?)"; return false; }
	int32_t disp = 0;
	if (!read(at + 7, disp)) { why = "could not read the name table address"; return false; }
	gNames = at + 7 + 4 + disp;
	gObjects = gNames + GOBJECTS_AFTER_GNAMES;
	if (nameOf(0) != L"None") { why = "the name table does not look right (first name is not None)"; return false; }
	TArray<uintptr_t> objects{};
	if (!read(gObjects, objects) || objects.count <= 0 || objects.max < objects.count) { why = "the object table does not look right"; return false; }
	return true;
}

} // namespace ue
