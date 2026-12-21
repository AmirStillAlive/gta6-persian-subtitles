#ifndef WIN_MINIMAL_H
#define WIN_MINIMAL_H

#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32

typedef int BOOL;
typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef uint64_t QWORD;
typedef int32_t LONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef uintptr_t DWORD_PTR;
typedef void *HANDLE;
typedef void *HINSTANCE;
typedef void *HMODULE;
typedef void *LPVOID;
typedef const void *LPCVOID;
typedef uint16_t WCHAR;
typedef const WCHAR *LPCWSTR;
typedef WCHAR *LPWSTR;
typedef char *LPSTR;
typedef const char *LPCSTR;
typedef DWORD *LPDWORD;
typedef SIZE_T *PSIZE_T;
typedef uint32_t (__stdcall *LPTHREAD_START_ROUTINE)(LPVOID lpThreadParameter);

#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)

#define DLL_PROCESS_DETACH 0
#define DLL_PROCESS_ATTACH 1
#define DLL_THREAD_ATTACH  2
#define DLL_THREAD_DETACH  3

#define MEM_COMMIT  0x00001000u
#define MEM_RESERVE 0x00002000u
#define MEM_RELEASE 0x00008000u

#define PAGE_NOACCESS          0x01u
#define PAGE_READONLY          0x02u
#define PAGE_READWRITE         0x04u
#define PAGE_WRITECOPY         0x08u
#define PAGE_EXECUTE           0x10u
#define PAGE_EXECUTE_READ      0x20u
#define PAGE_EXECUTE_READWRITE 0x40u

#define GENERIC_READ  0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ  0x00000001u
#define FILE_SHARE_WRITE 0x00000002u
#define OPEN_EXISTING    3u
#define CREATE_ALWAYS    2u
#define FILE_ATTRIBUTE_NORMAL 0x00000080u

typedef struct {
    LPVOID BaseAddress;
    LPVOID AllocationBase;
    DWORD  AllocationProtect;
    WORD   PartitionId;
    WORD   _pad0;
    SIZE_T RegionSize;
    DWORD  State;
    DWORD  Protect;
    DWORD  Type;
    DWORD  _pad1;
} MEMORY_BASIC_INFORMATION;

typedef struct {
    void *DebugInfo;
    LONG LockCount;
    LONG RecursionCount;
    HANDLE OwningThread;
    HANDLE LockSemaphore;
    ULONG_PTR SpinCount;
} CRITICAL_SECTION;

typedef union {
    struct {
        DWORD LowPart;
        LONG HighPart;
    } u;
    LONGLONG QuadPart;
} LARGE_INTEGER;

#define WINAPI __stdcall
#define DLLIMPORT __declspec(dllimport)

DLLIMPORT LPVOID WINAPI VirtualAlloc(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect);
DLLIMPORT BOOL   WINAPI VirtualFree(LPVOID lpAddress, SIZE_T dwSize, DWORD dwFreeType);
DLLIMPORT BOOL   WINAPI VirtualProtect(LPVOID lpAddress, SIZE_T dwSize, DWORD flNewProtect, DWORD *lpflOldProtect);
DLLIMPORT SIZE_T WINAPI VirtualQuery(LPCVOID lpAddress, MEMORY_BASIC_INFORMATION *lpBuffer, SIZE_T dwLength);
DLLIMPORT BOOL   WINAPI ReadProcessMemory(HANDLE hProcess, LPCVOID lpBaseAddress, LPVOID lpBuffer, SIZE_T nSize, SIZE_T *lpNumberOfBytesRead);
DLLIMPORT HANDLE WINAPI GetCurrentProcess(void);
DLLIMPORT HMODULE WINAPI GetModuleHandleW(LPCWSTR lpModuleName);
DLLIMPORT DWORD  WINAPI GetModuleFileNameW(HMODULE hModule, LPWSTR lpFilename, DWORD nSize);
DLLIMPORT HANDLE WINAPI CreateThread(LPVOID lpThreadAttributes, SIZE_T dwStackSize, LPTHREAD_START_ROUTINE lpStartAddress, LPVOID lpParameter, DWORD dwCreationFlags, DWORD *lpThreadId);
DLLIMPORT BOOL   WINAPI CloseHandle(HANDLE hObject);
DLLIMPORT void   WINAPI Sleep(DWORD dwMilliseconds);
DLLIMPORT HANDLE WINAPI CreateFileW(LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPVOID lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
DLLIMPORT BOOL   WINAPI GetFileSizeEx(HANDLE hFile, LARGE_INTEGER *lpFileSize);
DLLIMPORT BOOL   WINAPI ReadFile(HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, DWORD *lpNumberOfBytesRead, LPVOID lpOverlapped);
DLLIMPORT BOOL   WINAPI WriteFile(HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, DWORD *lpNumberOfBytesWritten, LPVOID lpOverlapped);
DLLIMPORT BOOL   WINAPI FlushFileBuffers(HANDLE hFile);
DLLIMPORT void   WINAPI OutputDebugStringA(LPCSTR lpOutputString);
DLLIMPORT void   WINAPI InitializeCriticalSection(CRITICAL_SECTION *lpCriticalSection);
DLLIMPORT void   WINAPI EnterCriticalSection(CRITICAL_SECTION *lpCriticalSection);
DLLIMPORT void   WINAPI LeaveCriticalSection(CRITICAL_SECTION *lpCriticalSection);
DLLIMPORT ULONGLONG WINAPI GetTickCount64(void);
DLLIMPORT DWORD  WINAPI GetCurrentThreadId(void);
DLLIMPORT BOOL   WINAPI FlushInstructionCache(HANDLE hProcess, LPCVOID lpBaseAddress, SIZE_T dwSize);

#endif /* _WIN32 */

void *ps_memcpy(void *dst, const void *src, size_t n);
void *ps_memset(void *dst, int c, size_t n);
int   ps_memcmp(const void *a, const void *b, size_t n);
size_t ps_strlen(const char *s);
int   ps_strcmp(const char *a, const char *b);
int   ps_stricmp(const char *a, const char *b);
int   ps_strncmp(const char *a, const char *b, size_t n);
int   ps_strnicmp(const char *a, const char *b, size_t n);
int   ps_str_contains_ci(const char *hay, const char *needle);

#endif /* WIN_MINIMAL_H */
