#ifndef PLATFORM_H
#define PLATFORM_H

#if !defined(_WIN32)
	#define __declspec(x)
	#define __cdecl
	#define __stdcall
#endif

#endif //PLATFORM_H
