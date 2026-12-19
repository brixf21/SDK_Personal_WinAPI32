#pragma once
// =====================================================================================
// nx.hpp - Libreria utilitaria personal para automatizacion y diagnostico en Windows
// C++17, header-only, un solo archivo. Sin dependencias externas fuera de Win32 + STL.
// Mantiene intacta la API previa (NX_Process, NX_Find, NX_Dir, NX_Edit, NX_WriteRaw,
// NX_Start/NX_Close, NX_IsOpen, NX_Path, NX_NamePid, NX_PathPid) y agrega:
// diagnostico (NX_LastError/NX_IsAdmin/NX_Wait/NX_Uptime), memoria tipada
// (NX_Read/NX_ReadBytes/NX_WriteBytes), modulos (NX_Modules), ventanas (NX_Window*)
// e input local (NX_Mouse*/NX_Key*/NX_Type).
// NOTA: No incluye AOB scan, resolucion de cadenas de punteros ni combinacion de
// escritura remota con foco/input forzado sobre terceros: eso queda fuera de alcance.
// =====================================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <type_traits>
#include <ostream>
#include <algorithm>

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i32 = std::int32_t;
using f32 = float;
using f64 = double;
using addr_t = std::uintptr_t;

// =====================================================================================
// === Diagnostico: codigo y mensaje de ultimo error ===
// =====================================================================================
enum class NX_ErrorCode
{
    None,
    ProcessNotFound,
    OpenFailed,
    ReadFailed,
    WriteFailed,
    BadAddress,
    Timeout,
    WindowNotFound,
    StartFailed,
    CloseFailed,
    Unknown
};

inline thread_local NX_ErrorCode g_nx_lastError = NX_ErrorCode::None;

// helper interno: fija el ultimo error
static inline void nx_setError(NX_ErrorCode e) { g_nx_lastError = e; }

// NX_LastError: devuelve el ultimo error como texto legible
inline std::string NX_LastError()
{
    switch (g_nx_lastError)
    {
    case NX_ErrorCode::None:            return "Sin error";
    case NX_ErrorCode::ProcessNotFound:  return "Proceso no encontrado";
    case NX_ErrorCode::OpenFailed:       return "No se pudo abrir el proceso/handle";
    case NX_ErrorCode::ReadFailed:       return "Fallo la lectura de memoria";
    case NX_ErrorCode::WriteFailed:      return "Fallo la escritura de memoria";
    case NX_ErrorCode::BadAddress:       return "Direccion invalida";
    case NX_ErrorCode::Timeout:          return "Tiempo de espera agotado";
    case NX_ErrorCode::WindowNotFound:   return "Ventana no encontrada";
    case NX_ErrorCode::StartFailed:      return "No se pudo iniciar el proceso";
    case NX_ErrorCode::CloseFailed:      return "No se pudo cerrar el proceso";
    default:                             return "Error desconocido";
    }
}

// =====================================================================================
// === Tipos publicos existentes ===
// =====================================================================================
struct NX_ProcessInfo
{
    u32         pid = 0;
    std::string name;
};

inline std::ostream& operator<<(std::ostream& os, const NX_ProcessInfo& p)
{
    os << "[" << p.pid << "] " << p.name;
    return os;
}

inline std::ostream& operator<<(std::ostream& os, const std::vector<NX_ProcessInfo>& v)
{
    for (const auto& p : v)
        os << p << "\n";
    return os;
}

struct NX_Value
{
    u64 bits = 0;

    operator u32()    const { return static_cast<u32>(bits); }
    operator i32()    const { return static_cast<i32>(bits); }
    operator u64()    const { return bits; }
    operator float()  const { f32 v; std::memcpy(&v, &bits, sizeof(v)); return v; }
    operator double() const { f64 v; std::memcpy(&v, &bits, sizeof(v)); return v; }
};

inline std::ostream& operator<<(std::ostream& os, const NX_Value& v)
{
    os << static_cast<u32>(v.bits);
    return os;
}

// === Etiquetas de tipo para NX_Edit ===
struct nx_tag_int_t {};    inline constexpr nx_tag_int_t NX_INT{};
struct nx_tag_float_t {};  inline constexpr nx_tag_float_t NX_FLOAT{};
struct nx_tag_double_t {}; inline constexpr nx_tag_double_t NX_DOUBLE{};
struct nx_tag_byte_t {};   inline constexpr nx_tag_byte_t NX_BYTE{};
struct nx_tag_word_t {};   inline constexpr nx_tag_word_t NX_WORD{};
struct nx_tag_dword_t {};  inline constexpr nx_tag_dword_t NX_DWORD{};
struct nx_tag_qword_t {};  inline constexpr nx_tag_qword_t NX_QWORD{};

// === Etiquetas de consulta para NX_Find ===
struct nx_tag_pid_t {};    inline constexpr nx_tag_pid_t   NX_PID{};
struct nx_tag_name_t {};   inline constexpr nx_tag_name_t  NX_NAME{};
struct nx_tag_exist_t {};  inline constexpr nx_tag_exist_t NX_EXIST{};
struct nx_tag_path_t {};   inline constexpr nx_tag_path_t  NX_PATH{};

// =====================================================================================
// === Tipos nuevos ===
// =====================================================================================
struct NX_Point { int x = 0; int y = 0; };

struct NX_ModuleInfo
{
    u64         base = 0;
    u64         size = 0;
    std::string name;
};

struct NX_Rect { int left = 0; int top = 0; int right = 0; int bottom = 0; };

// =====================================================================================
// === Helpers internos ===
// =====================================================================================

// RAII minimo para HANDLE: cierra siempre, sin importar el camino de retorno
struct NxHandle
{
    HANDLE h = nullptr;
    NxHandle() = default;
    explicit NxHandle(HANDLE h_) : h(h_) {}
    ~NxHandle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    NxHandle(const NxHandle&) = delete;
    NxHandle& operator=(const NxHandle&) = delete;
    NxHandle(NxHandle&& o) noexcept : h(o.h) { o.h = nullptr; }
    NxHandle& operator=(NxHandle&& o) noexcept { if (this != &o) { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); h = o.h; o.h = nullptr; } return *this; }
    operator HANDLE() const { return h; }
    explicit operator bool() const { return h != nullptr && h != INVALID_HANDLE_VALUE; }
};

static std::string nx_wideToAnsi(const wchar_t* w)
{
    if (!w || w[0] == L'\0') return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<std::size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), len, nullptr, nullptr);
    return out;
}

static std::wstring nx_ansiToWide(const std::string& s)
{
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<std::size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

static bool nx_ieq(const std::string& a, const std::string& b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return false;
    }
    return true;
}

static std::string nx_toLower(const std::string& s)
{
    std::string r = s;
    for (char& c : r)
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return r;
}

static std::string nx_toUpper(const std::string& s)
{
    std::string r = s;
    for (char& c : r)
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    return r;
}

static u64 nx_parseAddress(const std::string& s)
{
    if (s.empty()) return 0;
    return std::strtoull(s.c_str(), nullptr, 0);
}

// Enumera procesos vivos aplicando un predicado; corta si el predicado devuelve false.
// pred(const PROCESSENTRY32W&) -> bool (false detiene la enumeracion)
template <typename Pred>
static void nx_enumProcesses(Pred&& pred)
{
    NxHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snap) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe))
    {
        do
        {
            if (!pred(pe)) return;
        } while (Process32NextW(snap, &pe));
    }
}

// =====================================================================================
// === NX_Process: listado de procesos ===
// =====================================================================================
inline std::vector<NX_ProcessInfo> NX_Process()
{
    std::vector<NX_ProcessInfo> list;
    nx_enumProcesses([&](const PROCESSENTRY32W& pe) {
        NX_ProcessInfo info;
        info.pid = static_cast<u32>(pe.th32ProcessID);
        info.name = nx_wideToAnsi(pe.szExeFile);
        list.push_back(std::move(info));
        return true;
        });
    return list;
}

inline std::vector<NX_ProcessInfo> NX_Process(const std::string& filter)
{
    std::vector<NX_ProcessInfo> all = NX_Process();
    if (filter.empty()) return all;

    std::string f = nx_toLower(filter);
    std::vector<NX_ProcessInfo> out;
    for (auto& p : all)
        if (nx_toLower(p.name).find(f) != std::string::npos)
            out.push_back(p);
    return out;
}

// === NX_PidName: PID por nombre de ejecutable ===
inline u32 NX_PidName(const std::string& processName)
{
    if (processName.empty()) { nx_setError(NX_ErrorCode::BadAddress); return 0; }
    u32 pid = 0;
    nx_enumProcesses([&](const PROCESSENTRY32W& pe) {
        if (nx_ieq(nx_wideToAnsi(pe.szExeFile), processName))
        {
            pid = static_cast<u32>(pe.th32ProcessID);
            return false;
        }
        return true;
        });
    if (pid == 0) nx_setError(NX_ErrorCode::ProcessNotFound);
    return pid;
}

// === NX_NamePid: nombre de ejecutable por PID ===
inline std::string NX_NamePid(u32 pid)
{
    std::string result;
    nx_enumProcesses([&](const PROCESSENTRY32W& pe) {
        if (pe.th32ProcessID == pid)
        {
            result = nx_wideToAnsi(pe.szExeFile);
            return false;
        }
        return true;
        });
    if (result.empty()) nx_setError(NX_ErrorCode::ProcessNotFound);
    return result;
}

// === NX_PidExist / NX_IsOpen: existencia por nombre ===
inline bool NX_PidExist(const std::string& processName)
{
    return NX_PidName(processName) != 0;
}

inline bool NX_IsOpen(const std::string& processName)
{
    return NX_PidName(processName) != 0;
}

// === NX_PathPid: ruta del ejecutable por PID ===
inline std::string NX_PathPid(u32 pid)
{
    NxHandle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!h) { nx_setError(NX_ErrorCode::OpenFailed); return {}; }

    wchar_t wpath[MAX_PATH]{};
    DWORD chars = MAX_PATH;
    std::string result;
    if (QueryFullProcessImageNameW(h, 0, wpath, &chars))
        result = nx_wideToAnsi(wpath);
    else
        nx_setError(NX_ErrorCode::ReadFailed);
    return result;
}

// === NX_Path: ruta del ejecutable por nombre ===
inline std::string NX_Path(const std::string& processName)
{
    u32 pid = NX_PidName(processName);
    if (pid == 0) return {};
    return NX_PathPid(pid);
}

// === NX_Find: dispatcher unificado por etiqueta (nombre o PID) ===
inline u32 NX_Find(const std::string& processName, nx_tag_pid_t)
{
    return NX_PidName(processName);
}

inline bool NX_Find(const std::string& processName, nx_tag_exist_t)
{
    return NX_PidExist(processName);
}

inline std::string NX_Find(const std::string& processName, nx_tag_name_t)
{
    u32 pid = NX_PidName(processName);
    return pid == 0 ? std::string{} : NX_NamePid(pid);
}

inline std::string NX_Find(const std::string& processName, nx_tag_path_t)
{
    return NX_Path(processName);
}

inline bool NX_Find(u32 pid, nx_tag_exist_t)
{
    if (pid == 0) return false;
    return !NX_NamePid(pid).empty();
}

inline std::string NX_Find(u32 pid, nx_tag_name_t)
{
    return NX_NamePid(pid);
}

inline std::string NX_Find(u32 pid, nx_tag_path_t)
{
    return NX_PathPid(pid);
}

// === NX_Start: iniciar un proceso (por nombre/ruta o por lista) ===
inline bool NX_Start(const std::string& exeOrPath)
{
    if (exeOrPath.empty()) { nx_setError(NX_ErrorCode::BadAddress); return false; }
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::string cmd = exeOrPath;
    BOOL ok = CreateProcessA(nullptr, cmd.data(), nullptr, nullptr,
        FALSE, 0, nullptr, nullptr, &si, &pi);
    if (!ok) { nx_setError(NX_ErrorCode::StartFailed); return false; }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

inline bool NX_Start(const std::vector<std::string>& exesOrPaths)
{
    bool all = true;
    for (const auto& e : exesOrPaths)
        if (!NX_Start(e)) all = false;
    return all;
}

// === NX_Close: terminar proceso(s) por nombre, PID o lista ===
inline bool NX_Close(const std::string& processName)
{
    if (processName.empty()) { nx_setError(NX_ErrorCode::BadAddress); return false; }
    bool any = false;
    nx_enumProcesses([&](const PROCESSENTRY32W& pe) {
        if (nx_ieq(nx_wideToAnsi(pe.szExeFile), processName))
        {
            NxHandle h(OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID));
            if (h && TerminateProcess(h, 1)) any = true;
        }
        return true;
        });
    if (!any) nx_setError(NX_ErrorCode::CloseFailed);
    return any;
}

inline bool NX_Close(u32 pid)
{
    NxHandle h(OpenProcess(PROCESS_TERMINATE, FALSE, pid));
    if (!h) { nx_setError(NX_ErrorCode::OpenFailed); return false; }
    BOOL ok = TerminateProcess(h, 1);
    if (!ok) nx_setError(NX_ErrorCode::CloseFailed);
    return ok != FALSE;
}

inline bool NX_Close(const std::vector<std::string>& processNames)
{
    bool all = true;
    for (const auto& n : processNames)
        if (!NX_Close(n)) all = false;
    return all;
}

// =====================================================================================
// === Diagnostico adicional: NX_Wait, NX_Uptime, NX_IsAdmin ===
// =====================================================================================

// NX_Wait: espera hasta que el proceso exista o se agote el tiempo (ms)
inline bool NX_Wait(const std::string& processName, int timeoutMs)
{
    ULONGLONG start = GetTickCount64();
    for (;;)
    {
        if (NX_PidExist(processName)) return true;
        if (timeoutMs >= 0 && (GetTickCount64() - start) >= static_cast<ULONGLONG>(timeoutMs))
        {
            nx_setError(NX_ErrorCode::Timeout);
            return false;
        }
        Sleep(50);
    }
}

// NX_Uptime: milisegundos desde que el proceso inicio; 0 si falla
inline u64 NX_Uptime(const std::string& processName)
{
    u32 pid = NX_PidName(processName);
    if (pid == 0) return 0;

    NxHandle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!h) { nx_setError(NX_ErrorCode::OpenFailed); return 0; }

    FILETIME created{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(h, &created, &exit, &kernel, &user))
    {
        nx_setError(NX_ErrorCode::ReadFailed);
        return 0;
    }

    FILETIME nowFt{};
    GetSystemTimeAsFileTime(&nowFt);

    ULARGE_INTEGER createdU{}, nowU{};
    createdU.LowPart = created.dwLowDateTime;
    createdU.HighPart = created.dwHighDateTime;
    nowU.LowPart = nowFt.dwLowDateTime;
    nowU.HighPart = nowFt.dwHighDateTime;

    if (nowU.QuadPart <= createdU.QuadPart) return 0;
    // FILETIME esta en unidades de 100ns
    return static_cast<u64>((nowU.QuadPart - createdU.QuadPart) / 10000ULL);
}

// NX_IsAdmin: indica si el proceso actual corre con privilegios de administrador
inline bool NX_IsAdmin()
{
    BOOL isAdmin = FALSE;
    PSID adminGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;

    if (AllocateAndInitializeSid(&ntAuthority, 2,
        SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
        0, 0, 0, 0, 0, 0, &adminGroup))
    {
        CheckTokenMembership(nullptr, adminGroup, &isAdmin);
        FreeSid(adminGroup);
    }
    return isAdmin != FALSE;
}

// =====================================================================================
// === Memoria: lectura/escritura (API original + adiciones tipadas) ===
// =====================================================================================

// Lectura interna "best effort" usada por NX_Dir (compatibilidad con API original)
static NX_Value nx_readFromProcess(u64 address, const std::string& processName)
{
    NX_Value v;
    u32 pid = NX_PidName(processName);
    if (pid == 0) return v;

    NxHandle h(OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!h) { nx_setError(NX_ErrorCode::OpenFailed); return v; }

    u64 buffer = 0;
    SIZE_T got = 0;
    if (ReadProcessMemory(h, reinterpret_cast<LPCVOID>(address), &buffer, 8, &got) && got == 8)
        v.bits = buffer;
    else if (ReadProcessMemory(h, reinterpret_cast<LPCVOID>(address), &buffer, 4, &got) && got == 4)
        v.bits = buffer;
    else if (ReadProcessMemory(h, reinterpret_cast<LPCVOID>(address), &buffer, 2, &got) && got == 2)
        v.bits = buffer;
    else if (ReadProcessMemory(h, reinterpret_cast<LPCVOID>(address), &buffer, 1, &got) && got == 1)
        v.bits = buffer;
    else
        nx_setError(NX_ErrorCode::ReadFailed);

    return v;
}

// === NX_Dir (texto) ===
inline NX_Value NX_Dir(const std::string& address, const std::string& processName)
{
    u64 addr = nx_parseAddress(address);
    if (addr == 0) { nx_setError(NX_ErrorCode::BadAddress); return {}; }
    return nx_readFromProcess(addr, processName);
}

// === NX_Dir (numero) ===
inline NX_Value NX_Dir(u64 address, const std::string& processName)
{
    return nx_readFromProcess(address, processName);
}

// === NX_WriteRaw ===
inline bool NX_WriteRaw(u64 address, const std::string& processName, const void* data, std::size_t size)
{
    if (processName.empty() || !data || size == 0) { nx_setError(NX_ErrorCode::BadAddress); return false; }
    u32 pid = NX_PidName(processName);
    if (pid == 0) return false;

    NxHandle h(OpenProcess(PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_QUERY_LIMITED_INFORMATION,
        FALSE, pid));
    if (!h) { nx_setError(NX_ErrorCode::OpenFailed); return false; }

    SIZE_T written = 0;
    BOOL ok = WriteProcessMemory(h, reinterpret_cast<LPVOID>(address), data,
        static_cast<SIZE_T>(size), &written);
    if (!ok || written != static_cast<SIZE_T>(size)) nx_setError(NX_ErrorCode::WriteFailed);
    return ok != FALSE && written == static_cast<SIZE_T>(size);
}

// === NX_Edit generico (template, direccion como string o numero) ===
template <typename T, typename = std::enable_if_t<!std::is_pointer_v<std::decay_t<T>>>>
bool NX_Edit(const std::string& address, const std::string& processName, T value)
{
    u64 addr = static_cast<u64>(std::strtoull(address.c_str(), nullptr, 0));
    return NX_WriteRaw(addr, processName, &value, sizeof(T));
}

template <typename T, typename = std::enable_if_t<!std::is_pointer_v<std::decay_t<T>>>>
bool NX_Edit(u64 address, const std::string& processName, T value)
{
    return NX_WriteRaw(address, processName, &value, sizeof(T));
}

// === NX_Edit con texto + etiqueta de tipo ===
inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value, nx_tag_int_t)
{
    if (!value) return false;
    return NX_Edit(nx_parseAddress(address), processName, static_cast<i32>(std::strtoll(value, nullptr, 0)));
}

inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value, nx_tag_float_t)
{
    if (!value) return false;
    return NX_Edit(nx_parseAddress(address), processName, std::strtof(value, nullptr));
}

inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value, nx_tag_double_t)
{
    if (!value) return false;
    return NX_Edit(nx_parseAddress(address), processName, std::strtod(value, nullptr));
}

inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value, nx_tag_byte_t)
{
    if (!value) return false;
    return NX_Edit(nx_parseAddress(address), processName, static_cast<u8>(std::strtoul(value, nullptr, 0)));
}

inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value, nx_tag_word_t)
{
    if (!value) return false;
    return NX_Edit(nx_parseAddress(address), processName, static_cast<u16>(std::strtoul(value, nullptr, 0)));
}

inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value, nx_tag_dword_t)
{
    if (!value) return false;
    return NX_Edit(nx_parseAddress(address), processName, static_cast<u32>(std::strtoul(value, nullptr, 0)));
}

inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value, nx_tag_qword_t)
{
    if (!value) return false;
    return NX_Edit(nx_parseAddress(address), processName, static_cast<u64>(std::strtoull(value, nullptr, 0)));
}

// === NX_Edit auto (texto sin etiqueta: detecta int vs float por presencia de punto) ===
inline bool NX_Edit(const std::string& address, const std::string& processName, const char* value)
{
    if (!value) return false;
    if (std::strchr(value, '.') != nullptr)
        return NX_Edit(nx_parseAddress(address), processName, std::strtof(value, nullptr));
    return NX_Edit(nx_parseAddress(address), processName, static_cast<i32>(std::strtoll(value, nullptr, 0)));
}

// === NX_Read<T>: lectura tipada (adicional, sin heuristica de tamano) ===
template <typename T, typename = std::enable_if_t<!std::is_pointer_v<std::decay_t<T>>>>
bool NX_Read(u64 address, const std::string& processName, T& out)
{
    u32 pid = NX_PidName(processName);
    if (pid == 0) return false;

    NxHandle h(OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!h) { nx_setError(NX_ErrorCode::OpenFailed); return false; }

    SIZE_T got = 0;
    T tmp{};
    if (!ReadProcessMemory(h, reinterpret_cast<LPCVOID>(address), &tmp, sizeof(T), &got) || got != sizeof(T))
    {
        nx_setError(NX_ErrorCode::ReadFailed);
        return false;
    }
    out = tmp;
    return true;
}

template <typename T, typename = std::enable_if_t<!std::is_pointer_v<std::decay_t<T>>>>
bool NX_Read(const std::string& address, const std::string& processName, T& out)
{
    u64 addr = nx_parseAddress(address);
    if (addr == 0) { nx_setError(NX_ErrorCode::BadAddress); return false; }
    return NX_Read<T>(addr, processName, out);
}

// === NX_ReadBytes / NX_WriteBytes: bloques crudos de tamano explicito ===
inline std::vector<u8> NX_ReadBytes(const std::string& processName, u64 address, std::size_t size)
{
    std::vector<u8> out;
    if (size == 0) return out;

    u32 pid = NX_PidName(processName);
    if (pid == 0) return out;

    NxHandle h(OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!h) { nx_setError(NX_ErrorCode::OpenFailed); return out; }

    out.resize(size);
    SIZE_T got = 0;
    if (!ReadProcessMemory(h, reinterpret_cast<LPCVOID>(address), out.data(), size, &got) || got != size)
    {
        nx_setError(NX_ErrorCode::ReadFailed);
        out.clear();
    }
    return out;
}

inline bool NX_WriteBytes(const std::string& processName, u64 address, const std::vector<u8>& data)
{
    if (data.empty()) { nx_setError(NX_ErrorCode::BadAddress); return false; }
    return NX_WriteRaw(address, processName, data.data(), data.size());
}

// =====================================================================================
// === Modulos: enumeracion de solo lectura (sin scan ni resolucion de offsets) ===
// =====================================================================================
inline std::vector<NX_ModuleInfo> NX_Modules(const std::string& processName)
{
    std::vector<NX_ModuleInfo> list;
    u32 pid = NX_PidName(processName);
    if (pid == 0) return list;

    NxHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
    if (!snap) { nx_setError(NX_ErrorCode::OpenFailed); return list; }

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    if (Module32FirstW(snap, &me))
    {
        do
        {
            NX_ModuleInfo info;
            info.base = reinterpret_cast<u64>(me.modBaseAddr);
            info.size = static_cast<u64>(me.modBaseSize);
            info.name = nx_wideToAnsi(me.szModule);
            list.push_back(std::move(info));
        } while (Module32NextW(snap, &me));
    }
    return list;
}

// =====================================================================================
// === Ventanas: consulta y foco (sin acoplarse a memoria) ===
// =====================================================================================
namespace nx_detail
{
    struct NxWindowSearch
    {
        DWORD targetPid = 0;
        HWND  result = nullptr;
    };

    inline BOOL CALLBACK nx_enumWindowsByPid(HWND hwnd, LPARAM lparam)
    {
        auto* ctx = reinterpret_cast<NxWindowSearch*>(lparam);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != ctx->targetPid) return TRUE;
        if (!IsWindowVisible(hwnd)) return TRUE;
        if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE; // solo ventanas top-level
        if (GetWindowTextLengthW(hwnd) == 0) return TRUE;
        ctx->result = hwnd;
        return FALSE;
    }

    struct NxWindowTitleSearch
    {
        std::wstring needleLower;
        HWND result = nullptr;
    };

    inline BOOL CALLBACK nx_enumWindowsByTitle(HWND hwnd, LPARAM lparam)
    {
        auto* ctx = reinterpret_cast<NxWindowTitleSearch*>(lparam);
        if (!IsWindowVisible(hwnd)) return TRUE;
        int len = GetWindowTextLengthW(hwnd);
        if (len == 0) return TRUE;
        std::wstring title(static_cast<std::size_t>(len), L'\0');
        GetWindowTextW(hwnd, title.data(), len + 1);
        std::wstring titleLower = title;
        std::transform(titleLower.begin(), titleLower.end(), titleLower.begin(), ::towlower);
        if (titleLower.find(ctx->needleLower) != std::wstring::npos)
        {
            ctx->result = hwnd;
            return FALSE;
        }
        return TRUE;
    }
}

// NX_Window: HWND (como u64) de la ventana principal visible del proceso; 0 si no hay
inline u64 NX_Window(const std::string& processName)
{
    u32 pid = NX_PidName(processName);
    if (pid == 0) return 0;

    nx_detail::NxWindowSearch ctx;
    ctx.targetPid = static_cast<DWORD>(pid);
    EnumWindows(nx_detail::nx_enumWindowsByPid, reinterpret_cast<LPARAM>(&ctx));
    if (!ctx.result) nx_setError(NX_ErrorCode::WindowNotFound);
    return reinterpret_cast<u64>(ctx.result);
}

// NX_WindowFind: busca por subcadena (sin distincion mayus/minus) en el titulo
inline u64 NX_WindowFind(const std::string& titleContains)
{
    std::wstring needle = nx_ansiToWide(titleContains);
    std::transform(needle.begin(), needle.end(), needle.begin(), ::towlower);

    nx_detail::NxWindowTitleSearch ctx;
    ctx.needleLower = needle;
    EnumWindows(nx_detail::nx_enumWindowsByTitle, reinterpret_cast<LPARAM>(&ctx));
    if (!ctx.result) nx_setError(NX_ErrorCode::WindowNotFound);
    return reinterpret_cast<u64>(ctx.result);
}

// NX_Focus: trae al frente la ventana principal del proceso (mejor esfuerzo)
inline bool NX_Focus(const std::string& processName)
{
    u64 hwndRaw = NX_Window(processName);
    if (hwndRaw == 0) return false;
    HWND hwnd = reinterpret_cast<HWND>(hwndRaw);
    ShowWindow(hwnd, SW_RESTORE);
    return SetForegroundWindow(hwnd) != FALSE;
}

inline std::string NX_WindowTitle(u64 hwnd)
{
    HWND h = reinterpret_cast<HWND>(hwnd);
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return {};
    std::wstring title(static_cast<std::size_t>(len), L'\0');
    GetWindowTextW(h, title.data(), len + 1);
    return nx_wideToAnsi(title.c_str());
}

inline NX_Rect NX_WindowRect(u64 hwnd)
{
    NX_Rect r;
    RECT rc{};
    if (GetWindowRect(reinterpret_cast<HWND>(hwnd), &rc))
    {
        r.left = rc.left; r.top = rc.top; r.right = rc.right; r.bottom = rc.bottom;
    }
    else
    {
        nx_setError(NX_ErrorCode::WindowNotFound);
    }
    return r;
}

inline void NX_WindowSize(u64 hwnd, int& width, int& height)
{
    NX_Rect r = NX_WindowRect(hwnd);
    width = r.right - r.left;
    height = r.bottom - r.top;
}

inline void NX_ScreenSize(int& width, int& height)
{
    width = GetSystemMetrics(SM_CXSCREEN);
    height = GetSystemMetrics(SM_CYSCREEN);
}

// =====================================================================================
// === Input local: mouse y teclado (para macros propias / UI testing) ===
// =====================================================================================

// NX_Mouse: mueve el cursor a una posicion absoluta de pantalla
inline void NX_Mouse(int x, int y)
{
    SetCursorPos(x, y);
}

// NX_MouseRel: mueve el cursor en forma relativa a su posicion actual
inline void NX_MouseRel(int dx, int dy)
{
    POINT p{};
    GetCursorPos(&p);
    SetCursorPos(p.x + dx, p.y + dy);
}

// NX_MouseGet: posicion actual del cursor
inline NX_Point NX_MouseGet()
{
    POINT p{};
    GetCursorPos(&p);
    return NX_Point{ p.x, p.y };
}

// NX_MouseClick: click local con boton "left" | "right" | "middle"
inline void NX_MouseClick(const std::string& button)
{
    std::string b = nx_toLower(button);
    DWORD down = MOUSEEVENTF_LEFTDOWN, up = MOUSEEVENTF_LEFTUP;
    if (b == "right") { down = MOUSEEVENTF_RIGHTDOWN;  up = MOUSEEVENTF_RIGHTUP; }
    else if (b == "middle") { down = MOUSEEVENTF_MIDDLEDOWN; up = MOUSEEVENTF_MIDDLEUP; }

    INPUT in[2]{};
    in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = down;
    in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = up;
    SendInput(2, in, sizeof(INPUT));
}

// NX_MouseWheel: desplaza la rueda (delta en "notches", 1 = WHEEL_DELTA)
inline void NX_MouseWheel(int delta)
{
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = static_cast<DWORD>(delta * WHEEL_DELTA);
    SendInput(1, &in, sizeof(INPUT));
}

// nx_vkFromName: mapea nombres de tecla comunes a codigos virtuales (VK_*)
static int nx_vkFromName(const std::string& keyRaw)
{
    std::string key = nx_toUpper(keyRaw);

    if (key.size() == 1)
    {
        char c = key[0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    if (key.size() >= 2 && key[0] == 'F')
    {
        int n = std::atoi(key.c_str() + 1);
        if (n >= 1 && n <= 12) return VK_F1 + (n - 1);
    }
    if (key == "SHIFT")                 return VK_SHIFT;
    if (key == "CTRL" || key == "CONTROL") return VK_CONTROL;
    if (key == "ALT")                   return VK_MENU;
    if (key == "SPACE")                 return VK_SPACE;
    if (key == "ENTER" || key == "RETURN") return VK_RETURN;
    if (key == "ESC" || key == "ESCAPE")   return VK_ESCAPE;
    if (key == "TAB")                   return VK_TAB;
    if (key == "BACKSPACE")             return VK_BACK;
    if (key == "UP")                    return VK_UP;
    if (key == "DOWN")                  return VK_DOWN;
    if (key == "LEFT")                  return VK_LEFT;
    if (key == "RIGHT")                 return VK_RIGHT;

    return 0;
}

// NX_KeyDown / NX_KeyUp: presiona o suelta una tecla (input local)
inline void NX_KeyDown(const std::string& key)
{
    int vk = nx_vkFromName(key);
    if (vk == 0) return;
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = static_cast<WORD>(vk);
    SendInput(1, &in, sizeof(INPUT));
}

inline void NX_KeyUp(const std::string& key)
{
    int vk = nx_vkFromName(key);
    if (vk == 0) return;
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = static_cast<WORD>(vk);
    in.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(INPUT));
}

// NX_KeyPress: pulsacion corta (down + up)
inline void NX_KeyPress(const std::string& key)
{
    NX_KeyDown(key);
    Sleep(10);
    NX_KeyUp(key);
}

// NX_KeyHold: mantiene una tecla presionada durante ms milisegundos
inline void NX_KeyHold(const std::string& key, int ms)
{
    NX_KeyDown(key);
    Sleep(ms > 0 ? static_cast<DWORD>(ms) : 0);
    NX_KeyUp(key);
}

// NX_Type: escribe texto simulando pulsaciones (usa VkKeyScanA para mayus/caracteres)
inline void NX_Type(const std::string& text)
{
    for (char c : text)
    {
        SHORT vkScan = VkKeyScanA(c);
        if (vkScan == -1) continue;
        BYTE vk = LOBYTE(vkScan);
        BYTE shiftState = HIBYTE(vkScan);
        bool needShift = (shiftState & 1) != 0;

        if (needShift)
        {
            INPUT shiftDown{};
            shiftDown.type = INPUT_KEYBOARD;
            shiftDown.ki.wVk = VK_SHIFT;
            SendInput(1, &shiftDown, sizeof(INPUT));
        }

        INPUT down{};
        down.type = INPUT_KEYBOARD;
        down.ki.wVk = vk;
        SendInput(1, &down, sizeof(INPUT));

        INPUT up{};
        up.type = INPUT_KEYBOARD;
        up.ki.wVk = vk;
        up.ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(1, &up, sizeof(INPUT));

        if (needShift)
        {
            INPUT shiftUp{};
            shiftUp.type = INPUT_KEYBOARD;
            shiftUp.ki.wVk = VK_SHIFT;
            shiftUp.ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(1, &shiftUp, sizeof(INPUT));
        }

        Sleep(5);
    }
}

// =====================================================================================
// === main() de ejemplo minimo ===
// Descomentar NX_MAIN_EXAMPLE antes de incluir este header en un solo .cpp si se quiere
// compilar este ejemplo directamente.
// =====================================================================================
#ifdef NX_MAIN_EXAMPLE
#include <iostream>

int main()
{
    // 1) Listar procesos que contengan "notepad" en el nombre
    auto procs = NX_Process("notepad");
    std::cout << "Procesos encontrados:\n" << procs;

    if (!procs.empty())
    {
        const std::string proc = procs.front().name;

        // 2) Listar modulos cargados del primer proceso encontrado
        auto mods = NX_Modules(proc);
        std::cout << "Modulos de " << proc << ":\n";
        for (const auto& m : mods)
            std::cout << "  " << m.name << " base=0x" << std::hex << m.base
            << " size=0x" << m.size << std::dec << "\n";

        // 3) Leer un valor de memoria (direccion de ejemplo, ajustar segun el caso real)
        NX_Value v = NX_Dir("0x00400000", proc);
        std::cout << "Valor leido (u32): " << static_cast<u32>(v) << "\n";
        if (g_nx_lastError != NX_ErrorCode::None)
            std::cout << "NX_LastError: " << NX_LastError() << "\n";
    }

    // 4) Mover el mouse a una posicion fija
    NX_Mouse(200, 200);
    std::cout << "Mouse movido a: (" << NX_MouseGet().x << ", " << NX_MouseGet().y << ")\n";

    // 5) Esperar a que aparezca un proceso (ejemplo: calc.exe), 3 segundos de timeout
    bool appeared = NX_Wait("calc.exe", 3000);
    std::cout << "calc.exe aparecio: " << (appeared ? "si" : "no (timeout)") << "\n";

    return 0;
}
#endif