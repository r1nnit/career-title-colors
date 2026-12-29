#pragma once
#include <cstdint>
#include <string>
#define CP_UTF8 65001
extern unsigned long long TICK; inline unsigned long long GetTickCount64() { return TICK; }
inline int WideCharToMultiByte(int,int,const wchar_t* w,int n,char* o,int on,const char*,int*) { if(!o) return n; for(int i=0;i<n;i++) o[i]=(char)w[i]; return n; }
inline int MultiByteToWideChar(int,int,const char* s,int n,wchar_t* o,int on) { if(!o) return n; for(int i=0;i<n;i++) o[i]=(unsigned char)s[i]; return n; }
