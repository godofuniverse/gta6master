#pragma once

#include <windows.h>
#include <tlhelp32.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace process_windows {

constexpr DWORD scarlett_timestamp = 0x6AF783D4;
constexpr DWORD scarlett_image_size = 0x0B06D000;

struct Target {
    DWORD pid{};
    HWND window{};
    std::wstring path;
    std::wstring process_name;
    std::wstring title;
    LONG64 area{};
};

inline std::wstring process_path(HANDLE process) {
    std::wstring path(32768, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &size)) return {};
    path.resize(size);
    return path;
}

inline bool module_matches_scarlett(HANDLE process, const MODULEENTRY32W& module) {
    if (!process || module.modBaseSize != scarlett_image_size) return false;

    IMAGE_DOS_HEADER dos{};
    SIZE_T bytes_read{};
    if (!ReadProcessMemory(process, module.modBaseAddr, &dos, sizeof(dos), &bytes_read) ||
        bytes_read != sizeof(dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
        dos.e_lfanew > 0x1000 ||
        static_cast<std::uint64_t>(dos.e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > module.modBaseSize) {
        return false;
    }

    IMAGE_NT_HEADERS64 nt{};
    const auto* header = reinterpret_cast<const BYTE*>(module.modBaseAddr) + dos.e_lfanew;
    if (!ReadProcessMemory(process, header, &nt, sizeof(nt), &bytes_read) ||
        bytes_read != sizeof(nt)) return false;

    return nt.Signature == IMAGE_NT_SIGNATURE &&
        nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
        nt.FileHeader.TimeDateStamp == scarlett_timestamp &&
        nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
        nt.OptionalHeader.SizeOfImage == scarlett_image_size;
}

inline bool has_scarlett_game_image(HANDLE process, DWORD pid) {
    if (!process || !pid) return false;

    HANDLE snapshot = INVALID_HANDLE_VALUE;
    for (int retry = 0; retry < 8; ++retry) {
        snapshot = CreateToolhelp32Snapshot(
            TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snapshot != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (snapshot == INVALID_HANDLE_VALUE) return false;

    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    bool found = false;
    if (Module32FirstW(snapshot, &module)) {
        do {
            if (module_matches_scarlett(process, module)) {
                found = true;
                break;
            }
        } while (Module32NextW(snapshot, &module));
    }
    CloseHandle(snapshot);
    return found;
}

inline BOOL CALLBACK collect_window(HWND window, LPARAM param) {
    if (!IsWindowVisible(window) || !GetWindowTextLengthW(window) ||
        GetWindow(window, GW_OWNER)) return TRUE;

    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(
        PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) return TRUE;

    const auto path = process_path(process);
    USHORT process_machine{}, native_machine{};
    const bool supported_architecture =
        IsWow64Process2(process, &process_machine, &native_machine) &&
        process_machine == IMAGE_FILE_MACHINE_UNKNOWN &&
        native_machine == IMAGE_FILE_MACHINE_AMD64;
    const bool supported_game = supported_architecture &&
        has_scarlett_game_image(process, pid);
    CloseHandle(process);

    if (path.empty() || !supported_game) return TRUE;

    wchar_t title[512]{};
    GetWindowTextW(window, title, 512);
    RECT bounds{};
    if (!GetClientRect(window, &bounds) || bounds.right <= 0 || bounds.bottom <= 0) return TRUE;
    const auto area = static_cast<LONG64>(bounds.right) * bounds.bottom;
    const auto process_name = std::filesystem::path(path).filename().wstring();
    auto& targets = *reinterpret_cast<std::vector<Target>*>(param);
    for (auto& existing : targets) {
        if (existing.pid != pid) continue;
        if (existing.area < area) existing = Target{pid, window, path, process_name, title, area};
        return TRUE;
    }
    targets.push_back(Target{pid, window, path, process_name, title, area});
    return TRUE;
}

inline std::vector<Target> find_targets() {
    std::vector<Target> targets;
    EnumWindows(collect_window, reinterpret_cast<LPARAM>(&targets));
    return targets;
}

} // namespace process_windows
