#pragma once

#include <windows.h>
#include <string>

namespace Sys {
    // Reads a string without creating the key; empty when missing. A null name reads the key's default value.
    // QSettings in NativeFormat opens keys for writing and creates a missing one even for value().
    inline std::wstring readRegistryString(HKEY root, const std::wstring &key, const wchar_t *name) {
        DWORD bytes = 0;
        LSTATUS status = RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes);
        std::wstring text;
        // The value may grow between the two calls.
        while (status == ERROR_SUCCESS || status == ERROR_MORE_DATA) {
            text.resize(bytes / sizeof(wchar_t) + 1);
            bytes = static_cast<DWORD>(text.size() * sizeof(wchar_t));
            status = RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ, nullptr, text.data(), &bytes);
            if (status == ERROR_SUCCESS) {
                text.resize(wcslen(text.c_str()));
                return text;
            }
        }
        return {};
    }
}
