// PhreeDaw-Setup.exe: the files of an installation, embedded as resources
// (see make-installer.ps1, which writes setup.rc). Unpacks them into a fresh
// folder under %TEMP%, runs install.ps1 from there and removes the folder.
// No admin rights: the manifest asks for the user's own level, which also
// stops Windows from elevating an exe named "Setup" on its own.
#include <windows.h>

#include <string>

namespace
{
    // Resource ids 101.. in this order; make-installer.ps1 uses the same list.
    const wchar_t* const files[] = {
        L"PhreeDawM3.exe", L"msvcp140.dll", L"vcruntime140.dll", L"vcruntime140_1.dll",
        L"install.ps1", L"uninstall.ps1", L"version.txt"
    };

    void fail (const wchar_t* what)
    {
        MessageBoxW (nullptr, what, L"PhreeDaw Setup", MB_OK | MB_ICONERROR);
    }

    bool unpack (const std::wstring& folder)
    {
        for (int i = 0; i < (int) (sizeof (files) / sizeof (files[0])); ++i)
        {
            const HRSRC found = FindResourceW (nullptr, MAKEINTRESOURCEW (101 + i), RT_RCDATA);
            const HGLOBAL loaded = found != nullptr ? LoadResource (nullptr, found) : nullptr;
            const void* data = loaded != nullptr ? LockResource (loaded) : nullptr;
            const DWORD size = found != nullptr ? SizeofResource (nullptr, found) : 0;

            if (data == nullptr)
                return false;

            const auto path = folder + L"\\" + files[i];
            const HANDLE file = CreateFileW (path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                             FILE_ATTRIBUTE_NORMAL, nullptr);

            if (file == INVALID_HANDLE_VALUE)
                return false;

            DWORD written = 0;
            const bool ok = WriteFile (file, data, size, &written, nullptr) && written == size;
            CloseHandle (file);

            if (! ok)
                return false;
        }

        return true;
    }

    void removeFolder (const std::wstring& folder)
    {
        for (const auto* name : files)
            DeleteFileW ((folder + L"\\" + name).c_str());

        RemoveDirectoryW (folder.c_str());
    }
}

int WINAPI wWinMain (HINSTANCE, HINSTANCE, PWSTR commandLine, int)
{
    wchar_t temp[MAX_PATH] {};
    GetTempPathW (MAX_PATH, temp);
    const std::wstring folder = std::wstring (temp) + L"PhreeDaw-setup-" + std::to_wstring (GetCurrentProcessId());

    if (! CreateDirectoryW (folder.c_str(), nullptr) || ! unpack (folder))
    {
        removeFolder (folder);
        fail (L"The setup could not unpack its files into the temporary folder.");
        return 1;
    }

    // "/quiet" installs without the closing message (for scripted installs).
    std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" + folder + L"\\install.ps1\""
                         + (commandLine != nullptr && wcsstr (commandLine, L"/quiet") != nullptr ? L" -Quiet" : L"");
    STARTUPINFOW startup { sizeof (startup) };
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process {};

    if (! CreateProcessW (nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                          folder.c_str(), &startup, &process))
    {
        removeFolder (folder);
        fail (L"The setup could not start Windows PowerShell.");
        return 1;
    }

    WaitForSingleObject (process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess (process.hProcess, &code);
    CloseHandle (process.hThread);
    CloseHandle (process.hProcess);
    removeFolder (folder);

    if (code != 0)
        fail (L"PhreeDaw was not installed. If it is running, close it and run the setup again.");

    return (int) code;
}
