// Career Garage - the little of Rocket League's engine this plugin needs, written for this plugin.
// Facts used (layouts of the game's Unreal Engine 3 objects, as Rocket League has them today):
//   UObject: Outer at 0x40, Name (FName) at 0x48, Class at 0x50; ProcessEvent is virtual function 67.
//   The name table (GNames) is found from a code signature; the object table (GObjects) sits 0x48 after it.
// If a Rocket League update moves any of these, init() fails its checks and the plugin does nothing.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ue {

struct FName { int32_t index = -1; int32_t number = 0; bool valid() const { return index >= 0; } };
struct FColor { uint8_t B, G, R, A; };
struct FString { wchar_t* data; int32_t count; int32_t max; };
template <typename T> struct TArray { T* data; int32_t count; int32_t max; };

bool init(std::string& why);                      // find the tables and check them
std::wstring nameOf(int32_t index);               // the text of a name ("" if out of range)
FName findName(const wchar_t* text);              // a name's index, by its text
void* findFunction(const wchar_t* outer, const wchar_t* name); // "Function <...>.<outer>.<name>"
void* findClass(const wchar_t* name);              // "Class <...>.<name>"
void* findObject(const wchar_t* name);             // the first object of that name
std::vector<void*> inside(void* outer);            // the objects directly inside this one (a function's parameters, a class's functions)
void* outerOf(void* object);
std::vector<void*> functionsWith(const wchar_t* part); // functions with this in their name
std::wstring objectName(void* object);            // the object's own name ("" if unreadable)
bool processEvent(void* object, void* function, void* params); // false if it faulted
std::wstring className(void* object);             // the object's class name ("" if unreadable)

// guarded reads: false instead of a crash on a bad address
bool read(const void* address, void* out, size_t size);
template <typename T> bool read(uintptr_t address, T& out) { return read(reinterpret_cast<const void*>(address), &out, sizeof(T)); }
bool write(void* address, const void* value, size_t size);
std::wstring readString(uintptr_t fstringAddress, int32_t maxChars = 256);

} // namespace ue
