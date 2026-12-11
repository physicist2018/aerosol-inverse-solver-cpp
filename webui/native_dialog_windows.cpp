// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_dialog.hpp"

#if defined(_WIN32)

#include <windows.h>
#include <commdlg.h>

#include <cwchar>
#include <string>

namespace webui {

namespace {

std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(),
                                    static_cast<int>(s.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring out(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                      out.data(), n);
  return out;
}

std::string narrow(const std::wstring& s) {
  if (s.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(),
                                    static_cast<int>(s.size()), nullptr, 0,
                                    nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(static_cast<std::size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                      out.data(), n, nullptr, nullptr);
  return out;
}

const wchar_t* titleFor(FileKind kind, bool save) {
  if (kind == FileKind::Batch)
    return save ? L"Сохранить batch-профиль" : L"Открыть batch-профиль";
  return save ? L"Сохранить JSON измерений" : L"Открыть JSON измерений";
}

const wchar_t* filterFor(FileKind kind) {
  static const wchar_t batch[] =
      L"Batch profiles (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
  static const wchar_t measurement[] =
      L"JSON (*.json)\0*.json\0All files (*.*)\0*.*\0";
  return kind == FileKind::Batch ? batch : measurement;
}

bool writeText(const std::wstring& path, const std::string& text) {
  HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const BOOL ok = WriteFile(handle, text.data(),
                            static_cast<DWORD>(text.size()), &written, nullptr);
  CloseHandle(handle);
  return ok != FALSE && written == static_cast<DWORD>(text.size());
}

}  // namespace

std::optional<std::string> openFileDialog(FileKind kind) {
  wchar_t buffer[MAX_PATH] = {};
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.lpstrFile = buffer;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrFilter = filterFor(kind);
  ofn.lpstrTitle = titleFor(kind, false);
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&ofn)) return std::nullopt;
  return narrow(std::wstring(buffer));
}

std::optional<std::string> saveTextDialog(FileKind kind,
                                          const std::string& defaultName,
                                          const std::string& text) {
  wchar_t buffer[MAX_PATH] = {};
  const std::wstring name = widen(defaultName);
  std::wcsncpy(buffer, name.c_str(), MAX_PATH - 1);
  buffer[MAX_PATH - 1] = L'\0';

  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.lpstrFile = buffer;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrFilter = filterFor(kind);
  ofn.lpstrTitle = titleFor(kind, true);
  ofn.lpstrDefExt = kind == FileKind::Batch ? L"txt" : L"json";
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetSaveFileNameW(&ofn)) return std::nullopt;
  if (!writeText(std::wstring(buffer), text)) return std::nullopt;
  return narrow(std::wstring(buffer));
}

}  // namespace webui

#endif  // _WIN32
