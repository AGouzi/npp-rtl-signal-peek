#define WIN32_LEAN_AND_MEAN
#define _RICHEDIT_VER 0x0500
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <richedit.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cwctype>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "PluginInterface.h"

namespace {

constexpr int kCmdPeekAtCaret = 0;
constexpr int kCmdShowPanel = 1;
constexpr int kCmdSettings = 2;
constexpr int kCmdPinProjectRoot = 3;
constexpr int kCmdClearProjectRoot = 4;
constexpr int kFuncCount = 5;
constexpr UINT kIdList = 1001;
constexpr UINT kIdPreview = 1002;
constexpr UINT kIdHeader = 1003;
constexpr UINT kIdStatus = 1004;
constexpr UINT kIdSearch = 1005;
constexpr UINT kIdScopeCurrent = 1006;
constexpr UINT kIdScopeDirect = 1007;
constexpr UINT kIdScopeAll = 1008;
constexpr UINT kIdSameOnly = 1009;
constexpr UINT kIdKindPort = 1010;
constexpr UINT kIdKindAssign = 1011;
constexpr UINT kIdKindUse = 1012;
constexpr UINT kIdKindInstance = 1013;
constexpr UINT kIdExpandAll = 1014;
constexpr UINT kIdCollapseAll = 1015;
constexpr int kIdSettingsUpLevels = 3001;
constexpr int kIdSettingsDownLevels = 3002;
constexpr int kIdSettingsMaxFiles = 3003;
constexpr int kIdSettingsMaxIndexMs = 3004;
constexpr int kIdSettingsExcludeDirs = 3005;
constexpr int kIdSettingsClickModifier = 3006;
constexpr int kIdSettingsDefaults = 3007;
constexpr int kPanelPadding = 8;
constexpr int kHeaderHeight = 28;
constexpr int kFilterRowHeight = 30;
constexpr int kTypeRowHeight = 28;
constexpr int kStatusHeight = 20;
constexpr int kListGap = 6;
constexpr int kThemeStyleCount = STYLE_LINENUMBER + 1;
constexpr int kPreviewFontHeight = 160;
constexpr int kListItemHeight = 46;
constexpr int kCategoryBadgeWidth = 44;
constexpr UINT_PTR kCenterTimerId = 0x5250;
constexpr UINT kEditSetCueBanner = 0x1501;

const wchar_t kPluginName[] = L"RTL Signal Peek";
const wchar_t kPanelClass[] = L"RtlSignalPeekPanelClass";
const wchar_t kSettingsClass[] = L"RtlSignalPeekSettingsClass";
const wchar_t kPanelTitle[] = L"RTL Signal Peek";
const wchar_t kListPlaceholder[] = L"";

NppData g_nppData{};
FuncItem g_funcItems[kFuncCount]{};
HINSTANCE g_instance = nullptr;
std::wstring g_pluginDir;

struct Settings {
  std::wstring nodeExe = L"node.exe";
  std::wstring queryScript;
  std::vector<std::wstring> sourceRoots;
  std::wstring netgraphDir;
  std::wstring netgraphSourceRoot;
  std::wstring topModule = L"demo_top";
  int upLevels = 0;
  int downLevels = 8;
  int maxFiles = 2000;
  int maxIndexMs = 2000;
  std::wstring excludeDirs = L"archive;backup;doc;ai_output;.Xil";
  bool ctrlClick = true;
  bool altClick = false;
  bool requireBothModifiers = false;
};

Settings g_settings;
FILETIME g_iniWriteTime{};
bool g_settingsLoaded = false;
bool g_iniSeen = false;

struct Location {
  std::wstring file;
  int line = 1;
  std::wstring module;
  std::wstring instancePath;
  std::wstring kind;
  std::wstring lookupSignal;
  std::wstring detail;
  std::wstring highlightSignals;
};

struct QueryMeta {
  std::wstring signal;
  std::wstring module;
  std::wstring instancePath;
  int count = 0;
  std::wstring mode;
};

struct DisplayRow {
  bool group = false;
  int locationIndex = -1;
  std::wstring key;
  std::wstring module;
  std::wstring file;
  std::wstring branch;
  int depth = 0;
  int count = 0;
  bool expanded = true;
};

struct ListSelection {
  std::wstring groupKey;
  int locationIndex = -1;
};

HWND g_panel = nullptr;
HWND g_settingsWindow = nullptr;
HWND g_header = nullptr;
HWND g_status = nullptr;
HWND g_list = nullptr;
HWND g_preview = nullptr;
HWND g_search = nullptr;
HWND g_sameOnlyCheck = nullptr;
HWND g_scopeButtons[3]{};
HWND g_kindChecks[4]{};
HWND g_expandAll = nullptr;
HWND g_collapseAll = nullptr;
WNDPROC g_oldListProc = nullptr;
WNDPROC g_oldPreviewProc = nullptr;
WNDPROC g_oldSearchProc = nullptr;
HFONT g_uiFont = nullptr;
HFONT g_boldFont = nullptr;
HFONT g_codeFont = nullptr;
HFONT g_smallFont = nullptr;
HBRUSH g_backgroundBrush = nullptr;
HBRUSH g_hoverBrush = nullptr;
HBRUSH g_selectedBrush = nullptr;
int g_hoverIndex = -1;
int g_previewIndex = -1;
int g_previewTargetLine = -1;
bool g_trackingListMouse = false;
ULONGLONG g_groupToggleTick = 0;
bool g_hasPopupAnchor = false;
POINT g_popupAnchor{};
std::wstring g_richClass = L"RICHEDIT50W";
std::wstring g_querySignal;
QueryMeta g_meta;
std::vector<Location> g_locations;
std::vector<DisplayRow> g_listRows;
int g_filteredCount = 0;
int g_scope = 0;
bool g_kindEnabled[4] = {true, true, true, true};
bool g_sameOnly = false;
std::wstring g_searchText;
bool g_updatingFilterControls = false;
std::map<std::wstring, bool> g_groupExpanded;
std::map<std::wstring, COLORREF> g_moduleColors;
std::wstring g_pendingCenterFile;
int g_pendingCenterLine = 0;
int g_pendingCenterAttempts = 0;
std::map<std::wstring, std::vector<std::wstring>> g_lineCache;
std::map<HWND, WNDPROC> g_scintillaProc;

bool CreatePanel();
void HidePanel();
void CenterPreviewLine(int targetLine);
void ResetFilterControls();
void RebuildDisplayList(const ListSelection& prefer, bool forceFirst);

std::wstring Lower(std::wstring value) {
  for (wchar_t& ch : value) ch = static_cast<wchar_t>(towlower(ch));
  return value;
}

bool EndsWithNoCase(const std::wstring& value, const std::wstring& suffix) {
  if (value.size() < suffix.size()) return false;
  return Lower(value.substr(value.size() - suffix.size())) == Lower(suffix);
}

bool FileExists(const std::wstring& path) {
  if (path.empty()) return false;
  const DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  if (a.back() == L'\\' || a.back() == L'/') return a + b;
  return a + L"\\" + b;
}

std::wstring BaseName(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring FileStem(const std::wstring& path) {
  const std::wstring name = BaseName(path);
  const size_t dot = name.find_last_of(L'.');
  return dot == std::wstring::npos ? name : name.substr(0, dot);
}

std::wstring ParentPath(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

std::wstring AbsolutePath(const std::wstring& value) {
  if (value.empty()) return value;
  std::filesystem::path p(value);
  if (p.is_relative()) p = std::filesystem::path(g_pluginDir) / p;
  return p.lexically_normal().wstring();
}

std::wstring IniPath() {
  return JoinPath(g_pluginDir, L"RtlSignalPeek.ini");
}

std::wstring ReadIni(const wchar_t* key, const wchar_t* fallback) {
  std::vector<wchar_t> buffer(32768);
  GetPrivateProfileStringW(L"rtl", key, fallback, buffer.data(), static_cast<DWORD>(buffer.size()), IniPath().c_str());
  return std::wstring(buffer.data());
}

std::wstring Trim(std::wstring value) {
  size_t first = 0;
  while (first < value.size() && iswspace(value[first])) ++first;
  size_t last = value.size();
  while (last > first && iswspace(value[last - 1])) --last;
  value = value.substr(first, last - first);
  if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"') {
    value = value.substr(1, value.size() - 2);
  }
  return value;
}

int ReadIniInt(const wchar_t* key, int fallback, int minValue, int maxValue) {
  const std::wstring fallbackText = std::to_wstring(fallback);
  const std::wstring text = Trim(ReadIni(key, fallbackText.c_str()));
  if (text.empty()) return fallback;
  return std::clamp(_wtoi(text.c_str()), minValue, maxValue);
}

std::wstring ScopesFilePath() {
  std::vector<wchar_t> appData(32768);
  const DWORD length = GetEnvironmentVariableW(L"APPDATA", appData.data(), static_cast<DWORD>(appData.size()));
  const std::wstring directory = (length > 0 && length < appData.size())
    ? JoinPath(std::wstring(appData.data()), L"RtlSignalPeek")
    : g_pluginDir;
  CreateDirectoryW(directory.c_str(), nullptr);
  return JoinPath(directory, L"scopes.txt");
}

std::vector<std::wstring> SplitPathList(const std::wstring& value) {
  std::vector<std::wstring> paths;
  size_t start = 0;
  while (start <= value.size()) {
    size_t end = value.find(L';', start);
    if (end == std::wstring::npos) end = value.size();
    const std::wstring path = Trim(value.substr(start, end - start));
    if (!path.empty()) paths.push_back(AbsolutePath(path));
    if (end == value.size()) break;
    start = end + 1;
  }
  return paths;
}

std::wstring JoinPathList(const std::vector<std::wstring>& paths) {
  std::wstring text;
  for (const std::wstring& path : paths) {
    if (!text.empty()) text += L";";
    text += path;
  }
  return text;
}

void LoadSettings() {
  g_settings.nodeExe = ReadIni(L"nodeExe", L"node.exe");
  g_settings.queryScript = AbsolutePath(ReadIni(L"queryScript", L"js\\query.js"));
  g_settings.sourceRoots = SplitPathList(ReadIni(L"sourceRoot", L"demo\\rtl"));
  if (g_settings.sourceRoots.empty()) g_settings.sourceRoots.push_back(AbsolutePath(L"demo\\rtl"));
  g_settings.netgraphDir = AbsolutePath(ReadIni(L"netgraphDir", L"demo\\netgraph"));
  const std::wstring netgraphSourceRoot = Trim(ReadIni(L"netgraphSourceRoot", L""));
  g_settings.netgraphSourceRoot = netgraphSourceRoot.empty()
    ? g_settings.sourceRoots.front()
    : AbsolutePath(netgraphSourceRoot);
  g_settings.topModule = ReadIni(L"topModule", L"demo_top");
  g_settings.upLevels = ReadIniInt(L"upLevels", 0, 0, 8);
  g_settings.downLevels = ReadIniInt(L"downLevels", 8, 0, 32);
  g_settings.maxFiles = ReadIniInt(L"maxFiles", 2000, 10, 20000);
  g_settings.maxIndexMs = ReadIniInt(L"maxIndexMs", 2000, 100, 15000);
  g_settings.excludeDirs = Trim(ReadIni(L"excludeDirs", L"archive;backup;doc;ai_output;.Xil"));

  std::wstring modifier = Lower(ReadIni(L"clickModifier", L"Ctrl"));
  if (modifier == L"alt") {
    g_settings.ctrlClick = false;
    g_settings.altClick = true;
    g_settings.requireBothModifiers = false;
  } else if (modifier == L"ctrl+alt" || modifier == L"both") {
    g_settings.ctrlClick = true;
    g_settings.altClick = true;
    g_settings.requireBothModifiers = true;
  } else {
    g_settings.ctrlClick = true;
    g_settings.altClick = false;
    g_settings.requireBothModifiers = false;
  }
}

void LoadSettingsIfChanged() {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  const std::wstring ini = IniPath();
  if (!GetFileAttributesExW(ini.c_str(), GetFileExInfoStandard, &data)) {
    if (!g_settingsLoaded || g_iniSeen) {
      LoadSettings();
      g_settingsLoaded = true;
      g_iniSeen = false;
      g_iniWriteTime = {};
    }
    return;
  }
  g_iniSeen = true;
  if (!g_settingsLoaded || CompareFileTime(&data.ftLastWriteTime, &g_iniWriteTime) != 0) {
    g_iniWriteTime = data.ftLastWriteTime;
    LoadSettings();
    g_settingsLoaded = true;
  }
}

std::wstring ClickHint() {
  if (g_settings.ctrlClick && g_settings.altClick) return L"Ctrl+Alt+单击信号查看相关片段";
  if (g_settings.altClick) return L"Alt+单击信号查看相关片段";
  return L"Ctrl+单击信号查看相关片段";
}

std::wstring ResolveNodeExe() {
  if (!g_settings.nodeExe.empty() && _wcsicmp(g_settings.nodeExe.c_str(), L"node.exe") != 0) {
    return AbsolutePath(g_settings.nodeExe);
  }
  wchar_t found[MAX_PATH]{};
  const DWORD length = SearchPathW(nullptr, L"node.exe", nullptr, MAX_PATH, found, nullptr);
  if (length > 0 && length < MAX_PATH) return found;
  return L"node.exe";
}

std::string WideToUtf8(const std::wstring& value) {
  if (value.empty()) return {};
  const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
  if (length <= 0) return {};
  std::string result(static_cast<size_t>(length), '\0');
  WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), length, nullptr, nullptr);
  return result;
}

std::wstring BytesToText(const std::string& bytes) {
  if (bytes.empty()) return {};
  const char* data = bytes.data();
  size_t length = bytes.size();
  if (length >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
      static_cast<unsigned char>(data[1]) == 0xBB &&
      static_cast<unsigned char>(data[2]) == 0xBF) {
    data += 3;
    length -= 3;
  }
  int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, static_cast<int>(length), nullptr, 0);
  if (chars > 0) {
    std::wstring result(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, static_cast<int>(length), result.data(), chars);
    return result;
  }
  chars = MultiByteToWideChar(CP_ACP, 0, data, static_cast<int>(length), nullptr, 0);
  if (chars <= 0) return {};
  std::wstring result(static_cast<size_t>(chars), L'\0');
  MultiByteToWideChar(CP_ACP, 0, data, static_cast<int>(length), result.data(), chars);
  return result;
}

std::string ReadBytes(const std::wstring& path) {
  HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return {};
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > 64 * 1024 * 1024) {
    CloseHandle(file);
    return {};
  }
  std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
  DWORD total = 0;
  while (total < bytes.size()) {
    DWORD got = 0;
    const DWORD request = static_cast<DWORD>(std::min<size_t>(bytes.size() - total, 1 << 20));
    if (!ReadFile(file, bytes.data() + total, request, &got, nullptr) || got == 0) break;
    total += got;
  }
  CloseHandle(file);
  bytes.resize(total);
  return bytes;
}

std::wstring ReadTextFile(const std::wstring& path) {
  return BytesToText(ReadBytes(path));
}

std::vector<std::wstring> SplitLines(const std::wstring& text) {
  std::vector<std::wstring> lines;
  std::wstring current;
  for (size_t i = 0; i < text.size(); ++i) {
    const wchar_t ch = text[i];
    if (ch == L'\r') {
      if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
      lines.push_back(current);
      current.clear();
    } else if (ch == L'\n') {
      lines.push_back(current);
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  if (!current.empty() || !text.empty()) lines.push_back(current);
  return lines;
}

bool IsPathWithin(const std::wstring& file, const std::wstring& root) {
  if (file.empty() || root.empty()) return false;
  std::wstring child = Lower(std::filesystem::path(file).lexically_normal().wstring());
  std::wstring parent = Lower(std::filesystem::path(root).lexically_normal().wstring());
  while (!parent.empty() && (parent.back() == L'\\' || parent.back() == L'/')) parent.pop_back();
  if (parent.empty()) return false;
  return child == parent ||
         child.rfind(parent + L"\\", 0) == 0 ||
         child.rfind(parent + L"/", 0) == 0;
}

using ScopePin = std::pair<std::wstring, std::wstring>;

std::vector<ScopePin> ReadScopePins() {
  std::vector<ScopePin> pins;
  const std::vector<std::wstring> lines = SplitLines(ReadTextFile(ScopesFilePath()));
  for (std::wstring line : lines) {
    if (!line.empty() && line.back() == L'\r') line.pop_back();
    const std::wstring trimmed = Trim(line);
    if (trimmed.empty() || trimmed.front() == L'#') continue;
    const size_t tab = trimmed.find(L'\t');
    if (tab == std::wstring::npos || tab == 0) continue;
    const std::wstring directory = Trim(trimmed.substr(0, tab));
    const std::wstring rootText = Trim(trimmed.substr(tab + 1));
    if (directory.empty()) continue;
    pins.emplace_back(AbsolutePath(directory), AbsolutePath(rootText.empty() ? directory : rootText));
  }
  return pins;
}

bool WriteScopePins(const std::vector<ScopePin>& pins) {
  std::wstring text = L"# RtlSignalPeek pinned project roots\r\n";
  for (const ScopePin& pin : pins) {
    text += pin.first + L"\t" + pin.second + L"\r\n";
  }
  const std::string bytes = WideToUtf8(text);
  HANDLE file = CreateFileW(ScopesFilePath().c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const BOOL ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
  CloseHandle(file);
  return ok && written == bytes.size();
}

HWND CurrentScintilla() {
  int which = -1;
  SendMessageW(g_nppData._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, reinterpret_cast<LPARAM>(&which));
  if (which == 0) return g_nppData._scintillaMainHandle;
  if (which == 1) return g_nppData._scintillaSecondHandle;
  return nullptr;
}

std::wstring CurrentFilePath() {
  std::vector<wchar_t> path(32768);
  SendMessageW(g_nppData._nppHandle, NPPM_GETFULLCURRENTPATH, path.size(), reinterpret_cast<LPARAM>(path.data()));
  return std::wstring(path.data());
}

std::wstring ReadScintillaText(HWND scintilla) {
  if (!scintilla) return {};
  const Sci_Position length = static_cast<Sci_Position>(SendMessageW(scintilla, SCI_GETTEXTLENGTH, 0, 0));
  if (length <= 0) return {};
  std::vector<char> bytes(static_cast<size_t>(length) + 1, '\0');
  Sci_TextRangeFull range{};
  range.chrg.cpMin = 0;
  range.chrg.cpMax = length;
  range.lpstrText = bytes.data();
  SendMessageW(scintilla, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
  return BytesToText(std::string(bytes.data(), static_cast<size_t>(length)));
}

std::vector<std::wstring> LoadLines(const std::wstring& file, bool useLiveBuffer) {
  if (file.empty()) return {};
  if (useLiveBuffer) {
    const std::wstring current = CurrentFilePath();
    if (!current.empty() && _wcsicmp(current.c_str(), file.c_str()) == 0) {
      return SplitLines(ReadScintillaText(CurrentScintilla()));
    }
  }
  auto it = g_lineCache.find(file);
  if (it != g_lineCache.end()) return it->second;
  std::vector<std::wstring> lines = SplitLines(ReadTextFile(file));
  g_lineCache.emplace(file, lines);
  return lines;
}

std::wstring LineAt(const std::vector<std::wstring>& lines, int line) {
  if (line < 1 || static_cast<size_t>(line) > lines.size()) return {};
  return lines[static_cast<size_t>(line - 1)];
}

bool IsRtlFile(const std::wstring& path) {
  return EndsWithNoCase(path, L".v") || EndsWithNoCase(path, L".sv") ||
         EndsWithNoCase(path, L".vh") || EndsWithNoCase(path, L".svh");
}

bool ReadWordAtPosition(HWND scintilla, Sci_Position position, std::wstring& word) {
  if (!scintilla || position < 0) return false;
  const Sci_Position start = static_cast<Sci_Position>(SendMessageW(scintilla, SCI_WORDSTARTPOSITION, position, 1));
  const Sci_Position end = static_cast<Sci_Position>(SendMessageW(scintilla, SCI_WORDENDPOSITION, position, 1));
  if (end <= start) return false;
  std::vector<char> bytes(static_cast<size_t>(end - start) + 1, '\0');
  Sci_TextRangeFull range{};
  range.chrg.cpMin = start;
  range.chrg.cpMax = end;
  range.lpstrText = bytes.data();
  SendMessageW(scintilla, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
  word = BytesToText(std::string(bytes.data(), static_cast<size_t>(end - start)));
  if (word.empty()) return false;
  const wchar_t first = word.front();
  return iswalpha(first) || first == L'_';
}

std::wstring KindLabel(const std::wstring& kind) {
  if (kind == L"port") return L"端口";
  if (kind == L"instance") return L"例化";
  if (kind == L"assign-lhs") return L"赋值";
  if (kind == L"assign-rhs") return L"使用";
  return L"引用";
}

std::wstring QuoteArg(const std::wstring& value) {
  if (value.empty()) return L"\"\"";
  if (value.find_first_of(L" \t\"") == std::wstring::npos) return value;
  std::wstring result = L"\"";
  for (wchar_t ch : value) {
    if (ch == L'"') result += L"\\\"";
    else result.push_back(ch);
  }
  result += L"\"";
  return result;
}

std::wstring GetTempError(const std::wstring& message) {
  return message;
}

bool RunProcessCapture(const std::wstring& application, const std::wstring& commandLine, std::string& output, std::wstring& error) {
  SECURITY_ATTRIBUTES attributes{};
  attributes.nLength = sizeof(attributes);
  attributes.bInheritHandle = TRUE;

  HANDLE readPipe = nullptr;
  HANDLE writePipe = nullptr;
  if (!CreatePipe(&readPipe, &writePipe, &attributes, 0)) {
    error = L"CreatePipe 失败";
    return false;
  }
  SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  startup.wShowWindow = SW_HIDE;
  startup.hStdOutput = writePipe;
  startup.hStdError = writePipe;
  startup.hStdInput = nullptr;

  PROCESS_INFORMATION process{};
  std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
  mutableCommand.push_back(L'\0');
  const wchar_t* app = application.empty() ? nullptr : application.c_str();
  if (!CreateProcessW(app, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                      g_pluginDir.c_str(), &startup, &process)) {
    error = L"无法启动 Node 查询进程";
    CloseHandle(readPipe);
    CloseHandle(writePipe);
    return false;
  }

  CloseHandle(writePipe);
  char buffer[4096];
  DWORD got = 0;
  while (ReadFile(readPipe, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
    output.append(buffer, got);
  }
  CloseHandle(readPipe);

  const DWORD wait = WaitForSingleObject(process.hProcess, 15000);
  if (wait == WAIT_TIMEOUT) {
    TerminateProcess(process.hProcess, 124);
    error = L"Node 查询超时";
  }
  DWORD exitCode = 0;
  GetExitCodeProcess(process.hProcess, &exitCode);
  CloseHandle(process.hProcess);
  CloseHandle(process.hThread);
  if (exitCode != 0) {
    if (error.empty()) error = L"Node 查询退出码 " + std::to_wstring(exitCode);
    if (output.empty()) return false;
  }
  return true;
}

std::vector<std::wstring> SplitTabs(const std::wstring& line) {
  std::vector<std::wstring> fields;
  std::wstring current;
  for (wchar_t ch : line) {
    if (ch == L'\t') {
      fields.push_back(current);
      current.clear();
    } else if (ch != L'\r') {
      current.push_back(ch);
    }
  }
  fields.push_back(current);
  return fields;
}

bool ParseQueryOutput(const std::wstring& text, QueryMeta& meta, std::vector<Location>& records) {
  records.clear();
  std::wstringstream stream(text);
  std::wstring line;
  while (std::getline(stream, line)) {
    if (!line.empty() && line.back() == L'\r') line.pop_back();
    const std::vector<std::wstring> fields = SplitTabs(line);
    if (fields.empty()) continue;
    if (fields[0] == L"META" && fields.size() >= 6) {
      meta.signal = fields[1];
      meta.module = fields[2];
      meta.instancePath = fields[3];
      meta.count = _wtoi(fields[4].c_str());
      meta.mode = fields[5];
      continue;
    }
    if (fields[0] != L"R" || fields.size() < 9) continue;
    Location location;
    location.file = fields[1];
    location.line = std::max(1, _wtoi(fields[2].c_str()));
    location.module = fields[3];
    location.instancePath = fields[4];
    location.kind = fields[5];
    location.lookupSignal = fields[6];
    location.detail = fields[7];
    location.highlightSignals = fields[8];
    records.push_back(std::move(location));
  }
  return !meta.signal.empty();
}

struct PreviewThemeStyle {
  COLORREF fore = RGB(0, 0, 0);
  COLORREF back = RGB(255, 255, 255);
  bool bold = false;
  bool italic = false;
};

struct PreviewTheme {
  PreviewThemeStyle styles[kThemeStyleCount];
  COLORREF background = RGB(255, 255, 255);
  COLORREF highlight = RGB(224, 239, 255);
};

COLORREF BlendColor(COLORREF front, COLORREF back, int frontWeight) {
  frontWeight = std::clamp(frontWeight, 0, 255);
  const int backWeight = 255 - frontWeight;
  const int red = (GetRValue(front) * frontWeight + GetRValue(back) * backWeight + 127) / 255;
  const int green = (GetGValue(front) * frontWeight + GetGValue(back) * backWeight + 127) / 255;
  const int blue = (GetBValue(front) * frontWeight + GetBValue(back) * backWeight + 127) / 255;
  return RGB(red, green, blue);
}

int ColorDistance(COLORREF a, COLORREF b) {
  int red = static_cast<int>(GetRValue(a)) - static_cast<int>(GetRValue(b));
  int green = static_cast<int>(GetGValue(a)) - static_cast<int>(GetGValue(b));
  int blue = static_cast<int>(GetBValue(a)) - static_cast<int>(GetBValue(b));
  if (red < 0) red = -red;
  if (green < 0) green = -green;
  if (blue < 0) blue = -blue;
  return red + green + blue;
}

void InitializeDefaultPreviewTheme(PreviewTheme& theme) {
  for (PreviewThemeStyle& style : theme.styles) {
    style.fore = RGB(0, 0, 0);
    style.back = RGB(255, 255, 255);
    style.bold = false;
    style.italic = false;
  }
  theme.styles[1].fore = RGB(0, 128, 0);
  theme.styles[2].fore = RGB(0, 128, 0);
  theme.styles[3].fore = RGB(0, 128, 128);
  theme.styles[4].fore = RGB(255, 128, 0);
  theme.styles[5].fore = RGB(0, 0, 255);
  theme.styles[5].bold = true;
  theme.styles[6].fore = RGB(128, 128, 128);
  theme.styles[7].fore = RGB(128, 0, 255);
  theme.styles[9].fore = RGB(128, 64, 0);
  theme.styles[10].fore = RGB(0, 0, 128);
  theme.styles[10].bold = true;
  theme.styles[11].fore = RGB(0, 0, 0);
  theme.styles[STYLE_LINENUMBER].fore = RGB(128, 128, 128);
  theme.styles[STYLE_LINENUMBER].back = RGB(228, 228, 228);
  theme.background = RGB(255, 255, 255);
  theme.highlight = RGB(224, 239, 255);
}

PreviewTheme LoadPreviewTheme() {
  PreviewTheme theme;
  InitializeDefaultPreviewTheme(theme);
  const HWND scintilla = CurrentScintilla();
  if (!scintilla) return theme;

  constexpr int usedStyles[] = {0, 5, STYLE_DEFAULT, STYLE_LINENUMBER};
  for (int style : usedStyles) {
    const COLORREF fore = static_cast<COLORREF>(SendMessageW(scintilla, SCI_STYLEGETFORE, style, 0));
    const COLORREF back = static_cast<COLORREF>(SendMessageW(scintilla, SCI_STYLEGETBACK, style, 0));
    if (fore != CLR_INVALID) theme.styles[style].fore = fore;
    if (back != CLR_INVALID) theme.styles[style].back = back;
    theme.styles[style].bold = SendMessageW(scintilla, SCI_STYLEGETBOLD, style, 0) != 0;
    theme.styles[style].italic = SendMessageW(scintilla, SCI_STYLEGETITALIC, style, 0) != 0;
  }

  theme.background = theme.styles[STYLE_DEFAULT].back;
  const COLORREF caretBack = static_cast<COLORREF>(SendMessageW(scintilla, SCI_GETCARETLINEBACK, 0, 0));
  const int caretAlpha = static_cast<int>(SendMessageW(scintilla, SCI_GETCARETLINEBACKALPHA, 0, 0));
  if (caretBack != CLR_INVALID && ColorDistance(caretBack, theme.background) > 16 && caretAlpha > 0) {
    theme.highlight = caretAlpha >= SC_ALPHA_NOALPHA
      ? caretBack
      : BlendColor(caretBack, theme.background, caretAlpha);
  } else {
    theme.highlight = BlendColor(theme.styles[5].fore, theme.background, 34);
  }
  return theme;
}

void SetPreviewRangeFormat(int start, int end, const PreviewThemeStyle& style) {
  if (!g_preview || end <= start) return;
  CHARRANGE range{start, end};
  SendMessageW(g_preview, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
  CHARFORMAT2W format{};
  format.cbSize = sizeof(format);
  format.dwMask = CFM_COLOR | CFM_BOLD | CFM_ITALIC;
  format.dwEffects = (style.bold ? CFE_BOLD : 0) | (style.italic ? CFE_ITALIC : 0);
  format.crTextColor = style.fore;
  SendMessageW(g_preview, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&format));
}

constexpr WPARAM kFindDown = 0x00000001;
constexpr WPARAM kFindWholeWord = 0x00000002;
constexpr WPARAM kFindMatchCase = 0x00000004;
constexpr WPARAM kPreviewFindFlags = kFindDown | kFindWholeWord | kFindMatchCase;

void HighlightPreviewSignal(const std::wstring& signal, const PreviewThemeStyle& style) {
  if (!g_preview || signal.empty()) return;
  const LONG textLength = GetWindowTextLengthW(g_preview);
  if (textLength <= 0) return;

  FINDTEXTEXW find{};
  find.chrg.cpMin = 0;
  find.chrg.cpMax = textLength;
  find.lpstrText = const_cast<wchar_t*>(signal.c_str());
  while (find.chrg.cpMin < textLength) {
    const LRESULT found = SendMessageW(g_preview, EM_FINDTEXTEXW,
      kPreviewFindFlags,
      reinterpret_cast<LPARAM>(&find));
    if (found < 0 || find.chrgText.cpMax <= find.chrgText.cpMin) break;
    SetPreviewRangeFormat(find.chrgText.cpMin, find.chrgText.cpMax, style);
    find.chrg.cpMin = find.chrgText.cpMax;
    find.chrg.cpMax = textLength;
  }
}

void SetPreviewMessage(const std::wstring& message) {
  if (!g_preview) return;
  g_previewTargetLine = -1;
  const PreviewTheme theme = LoadPreviewTheme();
  SendMessageW(g_preview, EM_SETBKGNDCOLOR, 0, theme.background);
  SetWindowTextW(g_preview, message.c_str());
  CHARFORMAT2W format{};
  format.cbSize = sizeof(format);
  format.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_CHARSET | CFM_BACKCOLOR;
  wcscpy_s(format.szFaceName, L"Consolas");
  format.yHeight = kPreviewFontHeight;
  format.crTextColor = theme.styles[0].fore;
  format.crBackColor = theme.background;
  format.bCharSet = DEFAULT_CHARSET;
  SendMessageW(g_preview, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&format));
}

void ClearResults() {
  g_querySignal.clear();
  g_meta = QueryMeta{};
  g_locations.clear();
  g_listRows.clear();
  g_filteredCount = 0;
  g_moduleColors.clear();
  g_hoverIndex = -1;
  g_previewIndex = -1;
  g_trackingListMouse = false;
  g_groupToggleTick = 0;
  ResetFilterControls();
  if (g_list) SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
  if (g_header) SetWindowTextW(g_header, kPanelTitle);
  if (g_status) SetWindowTextW(g_status, ClickHint().c_str());
  if (g_preview) {
    SetPreviewMessage(L"在 RTL 源码中 " + ClickHint() + L"。\r\n\r\n"
      L"悬浮窗会列出端口、例化、赋值和使用片段；双击片段跳转到源码。");
  }
}

void LayoutPanel(HWND panel) {
  if (!panel) return;
  RECT rect{};
  GetClientRect(panel, &rect);
  const int width = std::max(1L, rect.right - rect.left);
  const int height = std::max(1L, rect.bottom - rect.top);
  const int filterTop = kPanelPadding + kHeaderHeight + 4;
  const int typeTop = filterTop + kFilterRowHeight + 2;
  const int contentTop = typeTop + kTypeRowHeight + 5;
  const int contentBottom = height - kPanelPadding - kStatusHeight;
  const int contentHeight = std::max(1, contentBottom - contentTop);
  const int contentWidth = std::max(1, width - kPanelPadding * 2);
  const int leftWidth = std::max(260, contentWidth * 42 / 100);
  const int rightWidth = std::max(1, contentWidth - leftWidth - kListGap);
  MoveWindow(g_header, kPanelPadding, kPanelPadding, contentWidth, kHeaderHeight, TRUE);
  const int scopeWidth = 74;
  const int scopeGap = 4;
  for (int i = 0; i < 3; ++i) {
    if (g_scopeButtons[i]) {
      MoveWindow(g_scopeButtons[i],
        kPanelPadding + i * (scopeWidth + scopeGap), filterTop,
        scopeWidth, 26, TRUE);
    }
  }
  const int sameWidth = 88;
  const int searchLeft = kPanelPadding + 3 * scopeWidth + 2 * scopeGap + 6;
  const int searchRight = width - kPanelPadding - sameWidth - 6;
  if (g_search) {
    MoveWindow(g_search, searchLeft, filterTop + 1,
      std::max(80, searchRight - searchLeft), 24, TRUE);
  }
  if (g_sameOnlyCheck) {
    MoveWindow(g_sameOnlyCheck, width - kPanelPadding - sameWidth, filterTop + 2,
      sameWidth, 22, TRUE);
  }
  const int kindWidth = 56;
  for (int i = 0; i < 4; ++i) {
    if (g_kindChecks[i]) {
      MoveWindow(g_kindChecks[i], kPanelPadding + i * kindWidth, typeTop,
        kindWidth, 22, TRUE);
    }
  }
  const int actionWidth = 68;
  if (g_expandAll) {
    MoveWindow(g_expandAll, width - kPanelPadding - actionWidth * 2 - 6,
      typeTop, actionWidth, 22, TRUE);
  }
  if (g_collapseAll) {
    MoveWindow(g_collapseAll, width - kPanelPadding - actionWidth,
      typeTop, actionWidth, 22, TRUE);
  }
  MoveWindow(g_list, kPanelPadding, contentTop, leftWidth, contentHeight, TRUE);
  MoveWindow(g_preview, kPanelPadding + leftWidth + kListGap, contentTop, rightWidth, contentHeight, TRUE);
  MoveWindow(g_status, kPanelPadding, height - kPanelPadding - kStatusHeight, contentWidth, kStatusHeight, TRUE);
  if (g_previewTargetLine >= 0) CenterPreviewLine(g_previewTargetLine);
}

void PositionPopup(HWND panel) {
  if (!panel) return;
  RECT owner{};
  if (!GetWindowRect(g_nppData._nppHandle, &owner)) {
    owner.left = 0;
    owner.top = 0;
    owner.right = GetSystemMetrics(SM_CXSCREEN);
    owner.bottom = GetSystemMetrics(SM_CYSCREEN);
  }
  RECT window{};
  GetWindowRect(panel, &window);
  int width = std::max(620, static_cast<int>(window.right - window.left));
  int height = std::max(380, static_cast<int>(window.bottom - window.top));
  const POINT ownerCenter{
    owner.left + (owner.right - owner.left) / 2,
    owner.top + (owner.bottom - owner.top) / 2};
  const HMONITOR monitor = MonitorFromPoint(ownerCenter, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  RECT work{};
  if (GetMonitorInfoW(monitor, &info)) {
    work = info.rcWork;
  } else {
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  }

  width = std::min(width, std::max(400, static_cast<int>(work.right - work.left) - 16));
  height = std::min(height, std::max(300, static_cast<int>(work.bottom - work.top) - 16));
  int x = owner.left + (owner.right - owner.left - width) / 2;
  int y = owner.top + (owner.bottom - owner.top - height) / 2;
  x = std::max(static_cast<int>(work.left), std::min(x, static_cast<int>(work.right - width)));
  y = std::max(static_cast<int>(work.top), std::min(y, static_cast<int>(work.bottom - height)));
  SetWindowPos(panel, HWND_TOP, x, y, width, height, SWP_NOOWNERZORDER);
}

void ApplyPreviewFont(const PreviewTheme& theme) {
  if (!g_preview) return;
  CHARFORMAT2W format{};
  format.cbSize = sizeof(format);
  format.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_CHARSET | CFM_BACKCOLOR;
  wcscpy_s(format.szFaceName, L"Consolas");
  format.yHeight = kPreviewFontHeight;
  format.crTextColor = theme.styles[0].fore;
  format.crBackColor = theme.background;
  format.bCharSet = DEFAULT_CHARSET;
  SendMessageW(g_preview, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&format));
}

int PreviewLineHeightPx() {
  if (!g_preview) return 0;
  const int lineCount = static_cast<int>(SendMessageW(g_preview, EM_GETLINECOUNT, 0, 0));
  if (lineCount >= 2) {
    int probeLine = static_cast<int>(SendMessageW(g_preview, EM_GETFIRSTVISIBLELINE, 0, 0));
    probeLine = std::clamp(probeLine, 0, lineCount - 2);
    const LONG firstStart = static_cast<LONG>(SendMessageW(
      g_preview, EM_LINEINDEX, static_cast<WPARAM>(probeLine), 0));
    const LONG nextStart = static_cast<LONG>(SendMessageW(
      g_preview, EM_LINEINDEX, static_cast<WPARAM>(probeLine + 1), 0));
    if (firstStart >= 0 && nextStart > firstStart) {
      const int firstY = GET_Y_LPARAM(SendMessageW(
        g_preview, EM_POSFROMCHAR, static_cast<WPARAM>(firstStart), 0));
      const int nextY = GET_Y_LPARAM(SendMessageW(
        g_preview, EM_POSFROMCHAR, static_cast<WPARAM>(nextStart), 0));
      if (nextY > firstY) return nextY - firstY;
    }
  }

  HDC dc = GetDC(g_preview);
  if (!dc) return 0;
  HGDIOBJ oldFont = SelectObject(dc, g_codeFont ? g_codeFont : g_uiFont);
  TEXTMETRICW metrics{};
  const int lineHeight = GetTextMetricsW(dc, &metrics)
    ? metrics.tmHeight + metrics.tmExternalLeading
    : 0;
  if (oldFont) SelectObject(dc, oldFont);
  ReleaseDC(g_preview, dc);
  return lineHeight;
}

int PreviewVisibleLineCount() {
  if (!g_preview) return 1;
  RECT rect{};
  SendMessageW(g_preview, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&rect));
  int height = rect.bottom - rect.top;
  if (height <= 0) {
    GetClientRect(g_preview, &rect);
    height = rect.bottom - rect.top;
  }
  const int lineHeight = PreviewLineHeightPx();
  if (height <= 0 || lineHeight <= 0) return 1;
  return std::max(1, (height + lineHeight / 2) / lineHeight);
}

void CenterPreviewLine(int targetLine) {
  if (!g_preview || targetLine < 0) return;
  const int lineCount = static_cast<int>(SendMessageW(g_preview, EM_GETLINECOUNT, 0, 0));
  if (lineCount <= 0) return;
  targetLine = std::clamp(targetLine, 0, lineCount - 1);
  const int firstVisible = static_cast<int>(SendMessageW(
    g_preview, EM_GETFIRSTVISIBLELINE, 0, 0));
  const int visibleLines = PreviewVisibleLineCount();
  const int desiredFirst = std::max(0, targetLine - visibleLines / 2);
  if (desiredFirst != firstVisible) {
    SendMessageW(g_preview, EM_LINESCROLL, 0, desiredFirst - firstVisible);
  }
}

void UpdatePreview(int index, bool force = false) {
  if (!g_preview) return;
  if (index < 0 || static_cast<size_t>(index) >= g_locations.size()) {
    g_previewIndex = -1;
    return;
  }
  if (!force && index == g_previewIndex && GetWindowTextLengthW(g_preview) > 0) return;
  g_previewIndex = index;
  const Location& location = g_locations[static_cast<size_t>(index)];
  std::vector<std::wstring> lines = LoadLines(location.file, true);
  if (lines.empty()) {
    SetPreviewMessage(L"无法读取源码文件：\r\n" + location.file);
  } else {
    const PreviewTheme theme = LoadPreviewTheme();
    const int lineCount = static_cast<int>(lines.size());
    int digits = 3;
    for (int count = lineCount; count >= 1000; count /= 10) ++digits;
    const int paddingLines = std::max(1, PreviewVisibleLineCount() + 2);
    std::wstring text;
    text.reserve(static_cast<size_t>(lineCount + paddingLines * 2) * 40);
    for (int i = 0; i < paddingLines; ++i) text += L"\r\n";
    for (int i = 0; i < lineCount; ++i) {
      const int number = i + 1;
      const std::wstring numberText = std::to_wstring(number);
      text.append(static_cast<size_t>(std::max(0, digits - static_cast<int>(numberText.size()))), L' ');
      text += numberText;
      text += (number == location.line) ? L" > " : L"   ";
      text += lines[static_cast<size_t>(i)];
      text += L"\r\n";
    }
    for (int i = 0; i < paddingLines; ++i) text += L"\r\n";

    SendMessageW(g_preview, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_preview, EM_SETBKGNDCOLOR, 0, theme.background);
    SetWindowTextW(g_preview, text.c_str());
    ApplyPreviewFont(theme);
    HighlightPreviewSignal(g_querySignal, theme.styles[5]);
    if (!location.lookupSignal.empty() && location.lookupSignal != g_querySignal) {
      HighlightPreviewSignal(location.lookupSignal, theme.styles[5]);
    }

    const int maxLine = static_cast<int>(SendMessageW(g_preview, EM_GETLINECOUNT, 0, 0));
    const int targetLine = std::max(0, std::min(location.line - 1 + paddingLines, maxLine - 1));
    const LONG start = static_cast<LONG>(SendMessageW(g_preview, EM_LINEINDEX, targetLine, 0));
    LONG end = static_cast<LONG>(SendMessageW(g_preview, EM_LINEINDEX, targetLine + 1, 0));
    if (end < 0) end = static_cast<LONG>(GetWindowTextLengthW(g_preview));
    SendMessageW(g_preview, EM_SETSEL, start, end);
    CHARFORMAT2W highlight{};
    highlight.cbSize = sizeof(highlight);
    highlight.dwMask = CFM_BACKCOLOR;
    highlight.crBackColor = theme.highlight;
    SendMessageW(g_preview, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&highlight));
    SendMessageW(g_preview, EM_SETSEL, 0, 0);
    SendMessageW(g_preview, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_preview, nullptr, TRUE);
    g_previewTargetLine = targetLine;
    CenterPreviewLine(targetLine);
  }

  if (g_status) {
    const std::wstring detail = BaseName(location.file) + L":" + std::to_wstring(location.line) +
      L"  ·  " + KindLabel(location.kind) +
      (location.module.empty() ? L"" : L"  ·  " + location.module) +
      L"  ·  双击跳转";
    SetWindowTextW(g_status, detail.c_str());
  }
}

int ScopeIndexFromId(UINT id) {
  if (id == kIdScopeCurrent) return 0;
  if (id == kIdScopeDirect) return 1;
  if (id == kIdScopeAll) return 2;
  return -1;
}

std::wstring ScopeLabel(int index) {
  if (index == 0) return L"当前模块";
  if (index == 1) return L"直接连接";
  return L"全部层级";
}

int KindFilterIndex(const std::wstring& kind) {
  if (kind == L"port") return 0;
  if (kind == L"assign-lhs") return 1;
  if (kind == L"assign-rhs" || kind == L"use") return 2;
  if (kind == L"instance") return 3;
  return -1;
}

bool KindEnabled(const std::wstring& kind) {
  const int index = KindFilterIndex(kind);
  return index < 0 || g_kindEnabled[index];
}

std::wstring ModuleNameForLocation(const Location& location) {
  return location.module.empty() ? FileStem(location.file) : location.module;
}

std::wstring LocationDisplayText(const Location& location) {
  const std::wstring kindLabel = KindLabel(location.kind);
  if (!location.detail.empty() && location.detail != kindLabel &&
      location.detail != location.lookupSignal) {
    return location.detail;
  }
  if (!location.lookupSignal.empty()) return location.lookupSignal;
  return location.detail;
}

std::wstring NormalizePathKey(const std::wstring& path) {
  if (path.empty()) return {};
  return Lower(std::filesystem::path(path).lexically_normal().wstring());
}

std::wstring BaseSignalToken(std::wstring value) {
  value = Trim(std::move(value));
  while (!value.empty() && value.back() == L']') {
    const size_t open = value.find_last_of(L'[');
    if (open == std::wstring::npos) break;
    value.erase(open);
  }
  return value;
}

bool SignalListContainsExact(const std::wstring& signalList, const std::wstring& signal) {
  const std::wstring target = BaseSignalToken(signal);
  if (target.empty()) return false;
  size_t start = 0;
  while (start <= signalList.size()) {
    const size_t comma = signalList.find(L',', start);
    const std::wstring token = signalList.substr(
      start, comma == std::wstring::npos ? std::wstring::npos : comma - start);
    if (BaseSignalToken(token) == target) return true;
    if (comma == std::wstring::npos) break;
    start = comma + 1;
  }
  return false;
}

bool LocationHasSameName(const Location& location) {
  if (BaseSignalToken(location.lookupSignal) == BaseSignalToken(g_querySignal)) {
    return true;
  }
  return SignalListContainsExact(location.highlightSignals, g_querySignal) ||
         SignalListContainsExact(location.lookupSignal, g_querySignal);
}

std::vector<std::wstring> HierarchyParts(const std::wstring& value) {
  std::vector<std::wstring> parts;
  std::wstring current;
  for (wchar_t ch : value) {
    if (ch == L'/' || ch == L'\\') {
      if (!current.empty()) {
        parts.push_back(current);
        current.clear();
      }
    } else {
      current.push_back(ch);
    }
  }
  if (!current.empty()) parts.push_back(current);
  return parts;
}

bool IsDirectInstancePath(const std::wstring& candidate, const std::wstring& current) {
  if (candidate.empty() || current.empty()) return false;
  const std::vector<std::wstring> left = HierarchyParts(candidate);
  const std::vector<std::wstring> right = HierarchyParts(current);
  if (left.empty() || right.empty()) return false;
  const std::vector<std::wstring>& shorter = left.size() <= right.size() ? left : right;
  const std::vector<std::wstring>& longer = left.size() <= right.size() ? right : left;
  if (longer.size() - shorter.size() > 1) return false;
  return std::equal(shorter.begin(), shorter.end(), longer.begin());
}

std::wstring ReadControlText(HWND control) {
  if (!control) return {};
  const int length = GetWindowTextLengthW(control);
  if (length <= 0) return {};
  std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1, L'\0');
  GetWindowTextW(control, buffer.data(), static_cast<int>(buffer.size()));
  return std::wstring(buffer.data());
}

bool LocationMatchesSearch(const Location& location) {
  if (g_searchText.empty()) return true;
  const std::wstring haystack = Lower(
    ModuleNameForLocation(location) + L" " + location.lookupSignal + L" " +
    location.detail + L" " + BaseName(location.file) + L" " +
    location.instancePath + L" " + location.highlightSignals + L" " +
    KindLabel(location.kind) + L" " + std::to_wstring(location.line));
  return haystack.find(Lower(g_searchText)) != std::wstring::npos;
}

void UpdateResultHeader() {
  if (!g_header) return;
  std::wstring header = g_meta.signal;
  if (!g_meta.module.empty()) header += L"  ·  " + g_meta.module;
  header += L"  ·  " + std::to_wstring(g_locations.size()) + L" 处片段";
  header += L"  ·  " + ScopeLabel(g_scope);
  if (g_filteredCount != static_cast<int>(g_locations.size())) {
    header += L"（筛选后 " + std::to_wstring(g_filteredCount) + L"）";
  }
  SetWindowTextW(g_header, header.c_str());
}

ListSelection CurrentListSelection() {
  ListSelection selection;
  if (!g_list) return selection;
  const int selected = static_cast<int>(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
  if (selected < 0 || static_cast<size_t>(selected) >= g_listRows.size()) return selection;
  const DisplayRow& row = g_listRows[static_cast<size_t>(selected)];
  if (row.group) selection.groupKey = row.key;
  else selection.locationIndex = row.locationIndex;
  return selection;
}

void InvalidateScopeButtons() {
  for (HWND button : g_scopeButtons) {
    if (button) InvalidateRect(button, nullptr, TRUE);
  }
}

void ResetFilterControls() {
  const bool previousUpdating = g_updatingFilterControls;
  g_updatingFilterControls = true;
  g_scope = 0;
  g_sameOnly = false;
  g_searchText.clear();
  g_groupExpanded.clear();
  for (bool& enabled : g_kindEnabled) enabled = true;
  if (g_search) SetWindowTextW(g_search, L"");
  if (g_sameOnlyCheck) SendMessageW(g_sameOnlyCheck, BM_SETCHECK, BST_UNCHECKED, 0);
  for (HWND check : g_kindChecks) {
    if (check) SendMessageW(check, BM_SETCHECK, BST_CHECKED, 0);
  }
  InvalidateScopeButtons();
  g_updatingFilterControls = previousUpdating;
}

void RebuildDisplayList(const ListSelection& prefer, bool forceFirst) {
  if (!g_list) return;
  ListSelection target = forceFirst ? ListSelection{} : prefer;
  g_listRows.clear();
  g_filteredCount = 0;
  g_hoverIndex = -1;
  g_trackingListMouse = false;

  std::wstring currentName = g_meta.module;
  if (currentName.empty() && !g_locations.empty()) {
    currentName = ModuleNameForLocation(g_locations.front());
  }
  const std::wstring currentKey = Lower(currentName);
  const std::wstring search = Lower(g_searchText);
  std::wstring currentInstancePath = g_meta.instancePath;
  if (currentInstancePath.empty()) {
    for (const Location& location : g_locations) {
      if (Lower(ModuleNameForLocation(location)) == currentKey && !location.instancePath.empty()) {
        currentInstancePath = location.instancePath;
        break;
      }
    }
  }
  const bool haveHierarchy = !currentInstancePath.empty();

  struct GroupBucket {
    std::wstring key;
    std::wstring name;
    std::wstring file;
    std::vector<int> locations;
    bool hasInstance = false;
    bool directConnected = false;
  };
  std::map<std::wstring, GroupBucket> buckets;
  std::map<std::wstring, bool> seenRows;
  for (size_t i = 0; i < g_locations.size(); ++i) {
    const Location& location = g_locations[i];
    const std::wstring name = ModuleNameForLocation(location);
    const std::wstring key = Lower(name);
    const bool isCurrent = key == currentKey;
    if (g_scope == 0 && !isCurrent) continue;
    if (!KindEnabled(location.kind)) continue;
    if (g_sameOnly && !LocationHasSameName(location)) continue;
    if (!search.empty() && !LocationMatchesSearch(location)) continue;
    const std::wstring rowKey = key + L"\n" + NormalizePathKey(location.file) + L"\n" +
      std::to_wstring(location.line) + L"\n" + location.kind + L"\n" +
      location.lookupSignal + L"\n" + location.detail;
    if (!seenRows.emplace(rowKey, true).second) continue;
    GroupBucket& bucket = buckets[key];
    if (bucket.key.empty()) {
      bucket.key = key;
      bucket.name = name;
      bucket.file = BaseName(location.file);
    }
    bucket.locations.push_back(static_cast<int>(i));
    if (location.kind == L"instance") bucket.hasInstance = true;
    if (haveHierarchy && IsDirectInstancePath(location.instancePath, currentInstancePath)) {
      bucket.directConnected = true;
    }
  }

  std::vector<GroupBucket> groups;
  auto currentIt = buckets.find(currentKey);
  if (currentIt != buckets.end()) groups.push_back(currentIt->second);
  for (const auto& entry : buckets) {
    if (entry.first != currentKey) groups.push_back(entry.second);
  }

  const bool haveCurrentGroup = currentIt != buckets.end();
  auto effectiveOpen = [&](const std::wstring& key, bool defaultOpen) {
    const auto found = g_groupExpanded.find(key);
    if (found != g_groupExpanded.end()) return found->second;
    if (!g_searchText.empty()) return true;
    return defaultOpen;
  };
  const bool rootOpen = haveCurrentGroup && g_scope == 2
    ? effectiveOpen(currentKey, true)
    : true;

  int includedCount = 0;
  for (size_t groupIndex = 0; groupIndex < groups.size(); ++groupIndex) {
    const GroupBucket& bucket = groups[groupIndex];
    const bool isCurrent = bucket.key == currentKey;
    const bool fallbackDirect = !haveHierarchy && bucket.hasInstance;
    if (g_scope == 1 && !isCurrent && !bucket.directConnected && !fallbackDirect) continue;
    includedCount += static_cast<int>(bucket.locations.size());
    const int depth = (g_scope == 2 && haveCurrentGroup && !isCurrent) ? 1 : 0;
    if (g_scope == 2 && haveCurrentGroup && !isCurrent && !rootOpen) continue;
    const bool defaultOpen = (g_scope == 2) ? isCurrent : true;
    const bool open = effectiveOpen(bucket.key, defaultOpen);

    DisplayRow header;
    header.group = true;
    header.key = bucket.key;
    header.module = bucket.name;
    header.file = bucket.file;
    header.depth = depth;
    header.count = static_cast<int>(bucket.locations.size());
    header.expanded = open;
    if (depth > 0) header.branch = (groupIndex + 1 == groups.size()) ? L"└─" : L"├─";
    g_listRows.push_back(header);
    if (!open) continue;

    std::vector<int> ordered = bucket.locations;
    std::stable_sort(ordered.begin(), ordered.end(), [&](int left, int right) {
      const Location& a = g_locations[static_cast<size_t>(left)];
      const Location& b = g_locations[static_cast<size_t>(right)];
      const std::wstring af = Lower(BaseName(a.file));
      const std::wstring bf = Lower(BaseName(b.file));
      if (af != bf) return af < bf;
      if (a.line != b.line) return a.line < b.line;
      const int ak = KindFilterIndex(a.kind);
      const int bk = KindFilterIndex(b.kind);
      if (ak != bk) return ak < bk;
      return Lower(a.detail) < Lower(b.detail);
    });
    for (int locationIndex : ordered) {
      DisplayRow row;
      row.locationIndex = locationIndex;
      g_listRows.push_back(row);
    }
  }
  g_filteredCount = includedCount;

  SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
  for (size_t rowIndex = 0; rowIndex < g_listRows.size(); ++rowIndex) {
    const LRESULT item = SendMessageW(g_list, LB_ADDSTRING, 0,
      reinterpret_cast<LPARAM>(kListPlaceholder));
    if (item == LB_ERR) continue;
    SendMessageW(g_list, LB_SETITEMDATA, static_cast<WPARAM>(item),
      static_cast<LPARAM>(rowIndex));
  }

  int targetRow = -1;
  if (!target.groupKey.empty()) {
    for (size_t i = 0; i < g_listRows.size(); ++i) {
      if (g_listRows[i].group && g_listRows[i].key == target.groupKey) {
        targetRow = static_cast<int>(i);
        break;
      }
    }
  }
  if (targetRow < 0 && target.locationIndex >= 0) {
    for (size_t i = 0; i < g_listRows.size(); ++i) {
      if (!g_listRows[i].group && g_listRows[i].locationIndex == target.locationIndex) {
        targetRow = static_cast<int>(i);
        break;
      }
    }
  }
  if (targetRow < 0) {
    for (size_t i = 0; i < g_listRows.size(); ++i) {
      if (!g_listRows[i].group) {
        targetRow = static_cast<int>(i);
        break;
      }
    }
  }
  if (targetRow < 0 && !g_listRows.empty()) targetRow = 0;

  if (targetRow >= 0) {
    SendMessageW(g_list, LB_SETCURSEL, static_cast<WPARAM>(targetRow), 0);
    const int locationIndex = g_listRows[static_cast<size_t>(targetRow)].locationIndex;
    if (locationIndex >= 0) UpdatePreview(locationIndex);
  } else if (!g_locations.empty()) {
    g_previewIndex = -1;
    SetPreviewMessage(L"当前筛选条件下没有匹配片段。");
  }
  UpdateResultHeader();
  InvalidateRect(g_list, nullptr, TRUE);
}

void ToggleGroup(const std::wstring& key, bool currentlyOpen) {
  g_groupExpanded[key] = !currentlyOpen;
  ListSelection selection;
  selection.groupKey = key;
  RebuildDisplayList(selection, false);
}

void SetAllGroupsExpanded(bool expanded) {
  for (const Location& location : g_locations) {
    g_groupExpanded[Lower(ModuleNameForLocation(location))] = expanded;
  }
  RebuildDisplayList(CurrentListSelection(), false);
}

struct CategoryBadgeColors {
  COLORREF background;
  COLORREF foreground;
  COLORREF border;
};

CategoryBadgeColors GetCategoryBadgeColors(const std::wstring& kind) {
  if (kind == L"port") return {RGB(218, 235, 252), RGB(18, 74, 132), RGB(154, 194, 234)};
  if (kind == L"instance") return {RGB(222, 244, 226), RGB(29, 104, 52), RGB(158, 207, 170)};
  if (kind == L"assign-lhs") return {RGB(255, 235, 205), RGB(133, 78, 0), RGB(231, 191, 130)};
  if (kind == L"assign-rhs") return {RGB(238, 229, 252), RGB(82, 48, 140), RGB(191, 171, 226)};
  return {RGB(236, 238, 241), RGB(75, 85, 99), RGB(196, 201, 208)};
}

constexpr COLORREF kMorandiPalette[] = {
  RGB(230, 238, 242),
  RGB(232, 239, 230),
  RGB(244, 236, 226),
  RGB(242, 230, 233),
  RGB(237, 232, 242),
  RGB(228, 240, 237),
  RGB(242, 235, 228),
  RGB(233, 235, 244),
  RGB(238, 242, 228),
  RGB(245, 233, 228),
  RGB(236, 240, 243),
  RGB(246, 241, 226),
};

std::wstring ModuleColorKey(const Location& location) {
  std::wstring key = location.module.empty() ? FileStem(location.file) : location.module;
  return Lower(key);
}

void RebuildModuleColors() {
  g_moduleColors.clear();
  std::vector<std::wstring> keys;
  for (const Location& location : g_locations) {
    const std::wstring key = ModuleColorKey(location);
    if (g_moduleColors.emplace(key, RGB(0, 0, 0)).second) keys.push_back(key);
  }
  std::sort(keys.begin(), keys.end());
  constexpr size_t paletteSize = sizeof(kMorandiPalette) / sizeof(kMorandiPalette[0]);
  for (size_t i = 0; i < keys.size(); ++i) {
    g_moduleColors[keys[i]] = kMorandiPalette[i % paletteSize];
  }
}

COLORREF ModuleBackgroundColor(const Location& location) {
  const auto found = g_moduleColors.find(ModuleColorKey(location));
  if (found != g_moduleColors.end()) return found->second;
  return kMorandiPalette[0];
}

void DrawCategoryBadge(HDC dc, const RECT& rect, const std::wstring& kind, HFONT font) {
  const CategoryBadgeColors colors = GetCategoryBadgeColors(kind);
  HBRUSH brush = CreateSolidBrush(colors.background);
  HPEN pen = CreatePen(PS_SOLID, 1, colors.border);
  HGDIOBJ oldBrush = SelectObject(dc, brush);
  HGDIOBJ oldPen = SelectObject(dc, pen);
  RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, 10, 10);
  SelectObject(dc, oldPen);
  SelectObject(dc, oldBrush);
  DeleteObject(pen);
  DeleteObject(brush);

  SetTextColor(dc, colors.foreground);
  HGDIOBJ oldFont = SelectObject(dc, font ? font : g_boldFont);
  RECT textRect = rect;
  DrawTextW(dc, KindLabel(kind).c_str(), -1, &textRect,
    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(dc, oldFont);
}

COLORREF ModuleBackgroundColorForKey(const std::wstring& key) {
  const auto found = g_moduleColors.find(key);
  return found != g_moduleColors.end() ? found->second : kMorandiPalette[0];
}

void DrawGroupRow(const DRAWITEMSTRUCT* draw, const DisplayRow& row) {
  RECT rect = draw->rcItem;
  const int rowIndex = static_cast<int>(draw->itemData);
  const bool hovered = rowIndex == g_hoverIndex;
  const bool selected = (draw->itemState & ODS_SELECTED) != 0;
  const COLORREF moduleBackground = ModuleBackgroundColorForKey(row.key);
  const COLORREF rowBackground = selected
    ? RGB(43, 58, 74)
    : (hovered ? BlendColor(RGB(255, 255, 255), moduleBackground, 56) : moduleBackground);
  HBRUSH brush = CreateSolidBrush(rowBackground);
  FillRect(draw->hDC, &rect, brush);
  DeleteObject(brush);

  RECT accent = rect;
  accent.right = accent.left + 3;
  HBRUSH accentBrush = CreateSolidBrush(selected
    ? RGB(214, 169, 88)
    : BlendColor(RGB(80, 95, 112), moduleBackground, 41));
  FillRect(draw->hDC, &accent, accentBrush);
  DeleteObject(accentBrush);

  SetBkMode(draw->hDC, TRANSPARENT);
  int left = rect.left + 9 + row.depth * 18;
  HGDIOBJ oldFont = SelectObject(draw->hDC, g_uiFont ? g_uiFont : g_boldFont);
  SetTextColor(draw->hDC, selected ? RGB(201, 213, 226) : RGB(96, 108, 122));
  if (!row.branch.empty()) {
    RECT branchRect{left, rect.top, left + 18, rect.bottom};
    DrawTextW(draw->hDC, row.branch.c_str(), -1, &branchRect,
      DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    left += 16;
  }
  RECT chevronRect{left, rect.top, left + 14, rect.bottom};
  DrawTextW(draw->hDC, row.expanded ? L"▾" : L"▸", -1, &chevronRect,
    DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
  left += 16;

  const int countWidth = 44;
  RECT countRect{rect.right - countWidth - 8, rect.top + 9,
    rect.right - 8, rect.top + 29};
  RECT fileRect{rect.right - countWidth - 8 - 120, rect.top + 8,
    rect.right - countWidth - 14, rect.bottom - 4};
  RECT nameRect{left, rect.top + 3, fileRect.left - 8, rect.bottom - 4};
  SelectObject(draw->hDC, g_boldFont ? g_boldFont : g_uiFont);
  SetTextColor(draw->hDC, selected ? RGB(248, 250, 252) : RGB(44, 54, 70));
  if (nameRect.right > nameRect.left) {
    DrawTextW(draw->hDC, row.module.c_str(), -1, &nameRect,
      DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  }
  SelectObject(draw->hDC, g_smallFont ? g_smallFont : g_uiFont);
  SetTextColor(draw->hDC, selected ? RGB(199, 211, 223) : RGB(105, 115, 126));
  if (fileRect.right > fileRect.left) {
    DrawTextW(draw->hDC, row.file.c_str(), -1, &fileRect,
      DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  }
  HBRUSH badgeBrush = CreateSolidBrush(selected
    ? RGB(62, 79, 97)
    : BlendColor(RGB(255, 255, 255), moduleBackground, 150));
  FillRect(draw->hDC, &countRect, badgeBrush);
  DeleteObject(badgeBrush);
  SelectObject(draw->hDC, g_smallFont ? g_smallFont : g_uiFont);
  SetTextColor(draw->hDC, selected ? RGB(240, 198, 119) : RGB(70, 82, 96));
  DrawTextW(draw->hDC, std::to_wstring(row.count).c_str(), -1, &countRect,
    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(draw->hDC, oldFont);
}

void DrawListItem(const DRAWITEMSTRUCT* draw) {
  if (!draw || !g_list) return;
  const int rowIndex = static_cast<int>(draw->itemData);
  if (rowIndex < 0 || static_cast<size_t>(rowIndex) >= g_listRows.size()) return;
  const DisplayRow& row = g_listRows[static_cast<size_t>(rowIndex)];
  if (row.group) {
    DrawGroupRow(draw, row);
    return;
  }
  const int index = row.locationIndex;
  if (index < 0 || static_cast<size_t>(index) >= g_locations.size()) return;
  const Location& location = g_locations[static_cast<size_t>(index)];
  RECT rect = draw->rcItem;
  const bool selected = (draw->itemState & ODS_SELECTED) != 0;
  const bool hovered = rowIndex == g_hoverIndex;
  const COLORREF moduleBackground = ModuleBackgroundColor(location);
  const COLORREF rowBackground = selected
    ? RGB(43, 58, 74)
    : (hovered ? BlendColor(RGB(255, 255, 255), moduleBackground, 56) : moduleBackground);
  HBRUSH brush = CreateSolidBrush(rowBackground);
  FillRect(draw->hDC, &rect, brush);
  DeleteObject(brush);

  RECT accent = rect;
  accent.right = accent.left + 3;
  HBRUSH accentBrush = CreateSolidBrush(selected
    ? RGB(214, 169, 88)
    : BlendColor(RGB(80, 95, 112), moduleBackground, 41));
  FillRect(draw->hDC, &accent, accentBrush);
  DeleteObject(accentBrush);

  SetBkMode(draw->hDC, TRANSPARENT);
  const COLORREF primaryText = selected ? RGB(248, 250, 252) : RGB(44, 54, 70);
  const COLORREF secondaryText = selected ? RGB(199, 211, 223) : RGB(105, 115, 126);
  const COLORREF lineNumberText = selected ? RGB(240, 198, 119) : RGB(74, 86, 99);

  RECT badgeRect = rect;
  badgeRect.left += 8;
  badgeRect.right = badgeRect.left + kCategoryBadgeWidth;
  badgeRect.top += 4;
  badgeRect.bottom = badgeRect.top + 18;
  DrawCategoryBadge(draw->hDC, badgeRect, location.kind, g_boldFont ? g_boldFont : g_uiFont);

  RECT titleRect = rect;
  titleRect.left = badgeRect.right + 8;
  titleRect.right -= 8;
  titleRect.top += 2;
  titleRect.bottom = titleRect.top + 18;
  const std::wstring moduleName = ModuleNameForLocation(location);
  const std::wstring locationText = BaseName(location.file) + L":" + std::to_wstring(location.line);
  RECT lineRect = titleRect;
  lineRect.left = std::max(titleRect.left + 80, titleRect.right - 135);
  RECT moduleRect = titleRect;
  moduleRect.right = lineRect.left - 6;
  if (moduleRect.right <= moduleRect.left) {
    moduleRect.right = std::min(titleRect.right, moduleRect.left + 48);
  }

  HGDIOBJ oldFont = SelectObject(draw->hDC, g_boldFont ? g_boldFont : g_uiFont);
  SetTextColor(draw->hDC, primaryText);
  DrawTextW(draw->hDC, moduleName.c_str(), -1, &moduleRect,
    DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  SelectObject(draw->hDC, g_uiFont ? g_uiFont : g_boldFont);
  SetTextColor(draw->hDC, lineNumberText);
  DrawTextW(draw->hDC, locationText.c_str(), -1, &lineRect,
    DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

  RECT chainRect = rect;
  chainRect.left = badgeRect.right + 8;
  chainRect.right -= 8;
  chainRect.top += 23;
  chainRect.bottom -= 3;
  SelectObject(draw->hDC, g_codeFont ? g_codeFont : g_uiFont);
  SetTextColor(draw->hDC, selected ? RGB(225, 232, 240) : secondaryText);
  const std::wstring chain = LocationDisplayText(location);
  DrawTextW(draw->hDC, chain.c_str(), -1, &chainRect,
    DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  SelectObject(draw->hDC, oldFont);
}

void DrawScopeButton(const DRAWITEMSTRUCT* draw) {
  if (!draw) return;
  const int index = ScopeIndexFromId(draw->CtlID);
  if (index < 0) return;
  const bool selected = index == g_scope;
  RECT rect = draw->rcItem;
  const bool pressed = (draw->itemState & ODS_SELECTED) != 0;
  const COLORREF back = selected
    ? RGB(45, 108, 223)
    : (pressed ? RGB(226, 234, 246) : RGB(255, 255, 255));
  const COLORREF fore = selected ? RGB(255, 255, 255) : RGB(45, 55, 72);
  HBRUSH brush = CreateSolidBrush(back);
  FillRect(draw->hDC, &rect, brush);
  DeleteObject(brush);
  HPEN pen = CreatePen(PS_SOLID, 1, selected ? RGB(45, 108, 223) : RGB(194, 202, 214));
  HGDIOBJ oldPen = SelectObject(draw->hDC, pen);
  HGDIOBJ oldBrush = SelectObject(draw->hDC, GetStockObject(NULL_BRUSH));
  Rectangle(draw->hDC, rect.left, rect.top, rect.right, rect.bottom);
  SelectObject(draw->hDC, oldBrush);
  SelectObject(draw->hDC, oldPen);
  DeleteObject(pen);
  SetBkMode(draw->hDC, TRANSPARENT);
  SetTextColor(draw->hDC, fore);
  HGDIOBJ oldFont = SelectObject(draw->hDC, g_uiFont ? g_uiFont : g_boldFont);
  DrawTextW(draw->hDC, ScopeLabel(index).c_str(), -1, &rect,
    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(draw->hDC, oldFont);
  if ((draw->itemState & ODS_FOCUS) != 0) {
    RECT focusRect = draw->rcItem;
    InflateRect(&focusRect, -3, -3);
    DrawFocusRect(draw->hDC, &focusRect);
  }
}

bool SameFilePath(const std::wstring& left, const std::wstring& right) {
  if (left.empty() || right.empty()) return false;
  const std::wstring normalizedLeft = Lower(std::filesystem::path(left).lexically_normal().wstring());
  const std::wstring normalizedRight = Lower(std::filesystem::path(right).lexically_normal().wstring());
  return normalizedLeft == normalizedRight;
}

void CenterLineInEditor(HWND scintilla, int line) {
  if (!scintilla || line <= 0) return;
  const int targetLine = line - 1;
  SendMessageW(scintilla, SCI_GOTOLINE, static_cast<WPARAM>(targetLine), 0);
  SendMessageW(scintilla, SCI_SCROLLCARET, 0, 0);
  const int targetVisibleLine = static_cast<int>(
    SendMessageW(scintilla, SCI_VISIBLEFROMDOCLINE, static_cast<WPARAM>(targetLine), 0));
  const int linesOnScreen = static_cast<int>(SendMessageW(scintilla, SCI_LINESONSCREEN, 0, 0));
  if (targetVisibleLine >= 0 && linesOnScreen > 0) {
    const int firstVisible = std::max(0, targetVisibleLine - linesOnScreen / 2);
    SendMessageW(scintilla, SCI_SETFIRSTVISIBLELINE, static_cast<WPARAM>(firstVisible), 0);
    RedrawWindow(scintilla, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
  }
}

void HandleCenterTimer(HWND panel) {
  if (g_pendingCenterLine <= 0) {
    KillTimer(panel, kCenterTimerId);
    return;
  }
  if (SameFilePath(CurrentFilePath(), g_pendingCenterFile)) {
    CenterLineInEditor(CurrentScintilla(), g_pendingCenterLine);
    g_pendingCenterFile.clear();
    g_pendingCenterLine = 0;
    g_pendingCenterAttempts = 0;
    KillTimer(panel, kCenterTimerId);
    return;
  }
  if (++g_pendingCenterAttempts >= 12) {
    g_pendingCenterFile.clear();
    g_pendingCenterLine = 0;
    g_pendingCenterAttempts = 0;
    KillTimer(panel, kCenterTimerId);
  }
}

void OpenLocation(int index) {
  if (index < 0 || static_cast<size_t>(index) >= g_locations.size()) return;
  const Location& location = g_locations[static_cast<size_t>(index)];
  if (location.file.empty() || !FileExists(location.file)) return;
  SendMessageW(g_nppData._nppHandle, NPPM_DOOPEN, 0, reinterpret_cast<LPARAM>(location.file.c_str()));
  HWND scintilla = CurrentScintilla();
  const bool sameFile = SameFilePath(CurrentFilePath(), location.file);
  if (scintilla && sameFile) CenterLineInEditor(scintilla, location.line);

  g_pendingCenterFile = location.file;
  g_pendingCenterLine = location.line;
  g_pendingCenterAttempts = 0;
  if (g_panel) {
    KillTimer(g_panel, kCenterTimerId);
    SetTimer(g_panel, kCenterTimerId, 80, nullptr);
  }
  if (scintilla && sameFile) SetFocus(scintilla);
}

void PopulateResults(const QueryMeta& meta) {
  g_meta = meta;
  g_querySignal = meta.signal;
  RebuildModuleColors();
  RebuildDisplayList({}, true);
  if (g_status) SetWindowTextW(g_status, meta.mode.c_str());
  if (g_preview && g_locations.empty()) {
    SetPreviewMessage(L"没有找到该信号的相关源码片段。");
  }
  if (g_list) InvalidateRect(g_list, nullptr, TRUE);
}

void QuerySignal(const std::wstring& signal, const std::wstring& file, int line) {
  if (g_header) SetWindowTextW(g_header, (signal + L"  ·  正在查询…").c_str());
  if (g_status) SetWindowTextW(g_status, L"正在识别工程范围并生成源码片段");
  if (g_preview) SetPreviewMessage(L"正在查询 " + signal + L" 的端口、例化、赋值和使用位置…");
  ClearResults();
  if (g_header) SetWindowTextW(g_header, (signal + L"  ·  正在查询…").c_str());
  if (g_status) SetWindowTextW(g_status, L"正在识别工程范围并生成源码片段");
  UpdateWindow(g_panel);
  g_lineCache.clear();

  if (!FileExists(g_settings.queryScript)) {
    SetPreviewMessage(L"找不到查询脚本：\r\n" + g_settings.queryScript + L"\r\n\r\n请检查 RtlSignalPeek.ini。");
    return;
  }
  const std::wstring node = ResolveNodeExe();
  std::wstring commandLine = QuoteArg(node) + L" " +
    QuoteArg(g_settings.queryScript) + L" --file " + QuoteArg(file) +
    L" --line " + std::to_wstring(line) +
    L" --signal " + QuoteArg(signal) +
    L" --netgraph " + QuoteArg(g_settings.netgraphDir) +
    L" --source-roots " + QuoteArg(JoinPathList(g_settings.sourceRoots)) +
    L" --netgraph-source-root " + QuoteArg(g_settings.netgraphSourceRoot) +
    L" --top " + QuoteArg(g_settings.topModule) +
    L" --up-levels " + std::to_wstring(g_settings.upLevels) +
    L" --down-levels " + std::to_wstring(g_settings.downLevels) +
    L" --max-files " + std::to_wstring(g_settings.maxFiles) +
    L" --max-index-ms " + std::to_wstring(g_settings.maxIndexMs) +
    L" --exclude-dirs " + QuoteArg(g_settings.excludeDirs) +
    L" --scopes-file " + QuoteArg(ScopesFilePath());

  std::string output;
  std::wstring error;
  if (!RunProcessCapture(node, commandLine, output, error)) {
    SetPreviewMessage(L"查询失败：\r\n" + error + L"\r\n\r\n命令：\r\n" + commandLine);
    if (g_status) SetWindowTextW(g_status, error.c_str());
    return;
  }

  QueryMeta meta;
  std::vector<Location> records;
  if (!ParseQueryOutput(BytesToText(output), meta, records)) {
    const std::wstring text = BytesToText(output);
    SetPreviewMessage(L"查询返回了无法解析的结果。\r\n\r\n" + (text.empty() ? error : text));
    if (g_status) SetWindowTextW(g_status, L"查询结果解析失败");
    return;
  }
  g_locations = std::move(records);
  if (g_list) {
    SendMessageW(g_list, LB_SETITEMHEIGHT, 0, kListItemHeight);
    PopulateResults(meta);
  }
}

void ShowPanel() {
  if (!g_panel) return;
  PositionPopup(g_panel);
  ShowWindow(g_panel, SW_SHOWNORMAL);
  SetWindowPos(g_panel, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  SetForegroundWindow(g_panel);
  if (g_list) SetFocus(g_list);
}

void HidePanel() {
  if (g_panel && IsWindowVisible(g_panel)) ShowWindow(g_panel, SW_HIDE);
}

void ShowSignalPeek(const std::wstring& signal, const std::wstring& file, int line) {
  if (signal.empty()) return;
  LoadSettingsIfChanged();
  if (!CreatePanel()) return;
  ShowPanel();
  QuerySignal(signal, file, line);
}

const DisplayRow* DisplayRowAt(int rowIndex) {
  if (rowIndex < 0 || static_cast<size_t>(rowIndex) >= g_listRows.size()) return nullptr;
  return &g_listRows[static_cast<size_t>(rowIndex)];
}

const DisplayRow* SelectedDisplayRow() {
  if (!g_list) return nullptr;
  return DisplayRowAt(static_cast<int>(SendMessageW(g_list, LB_GETCURSEL, 0, 0)));
}

LRESULT CALLBACK ListSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_KEYDOWN && wParam == VK_ESCAPE) {
    HidePanel();
    return 0;
  }
  if (message == WM_KEYDOWN && wParam == 'F' &&
      (GetKeyState(VK_CONTROL) & 0x8000) != 0 && g_search) {
    SetFocus(g_search);
    SendMessageW(g_search, EM_SETSEL, 0, -1);
    return 0;
  }
  if (message == WM_KEYDOWN && (wParam == VK_RETURN || wParam == VK_SPACE)) {
    const DisplayRow* row = SelectedDisplayRow();
    if (row) {
      if (row->group) {
        ToggleGroup(row->key, row->expanded);
      } else if (wParam == VK_RETURN) {
        OpenLocation(row->locationIndex);
      }
      return 0;
    }
  }
  if (message == WM_LBUTTONDBLCLK && g_groupToggleTick != 0 &&
      GetTickCount64() - g_groupToggleTick <= static_cast<ULONGLONG>(GetDoubleClickTime())) {
    g_groupToggleTick = 0;
    return 0;
  }
  if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    const LRESULT hit = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(point.x, point.y));
    const int rowIndex = HIWORD(hit) ? -1 : static_cast<int>(LOWORD(hit));
    const DisplayRow* row = DisplayRowAt(rowIndex);
    if (row && row->group) {
      SetFocus(hwnd);
      if (message == WM_LBUTTONDOWN) {
        g_groupToggleTick = GetTickCount64();
        ToggleGroup(row->key, row->expanded);
      }
      return 0;
    }
    if (message == WM_LBUTTONDOWN) g_groupToggleTick = 0;
  }
  WNDPROC original = g_oldListProc;
  const LRESULT result = original ? CallWindowProcW(original, hwnd, message, wParam, lParam) : DefWindowProcW(hwnd, message, wParam, lParam);
  if (message == WM_MOUSEMOVE) {
    if (!g_trackingListMouse) {
      TRACKMOUSEEVENT track{};
      track.cbSize = sizeof(track);
      track.dwFlags = TME_LEAVE;
      track.hwndTrack = hwnd;
      TrackMouseEvent(&track);
      g_trackingListMouse = true;
    }
    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    const LRESULT hit = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(point.x, point.y));
    const int index = HIWORD(hit) ? -1 : static_cast<int>(LOWORD(hit));
    if (index != g_hoverIndex) {
      g_hoverIndex = index;
      InvalidateRect(hwnd, nullptr, FALSE);
    }
    const DisplayRow* row = DisplayRowAt(index);
    if (row && !row->group && row->locationIndex != g_previewIndex) {
      UpdatePreview(row->locationIndex);
    }
  } else if (message == WM_MOUSELEAVE) {
    g_trackingListMouse = false;
    g_hoverIndex = -1;
    InvalidateRect(hwnd, nullptr, FALSE);
    const DisplayRow* row = SelectedDisplayRow();
    if (row && !row->group) UpdatePreview(row->locationIndex);
  }
  return result;
}

LRESULT CALLBACK SearchSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_KEYDOWN) {
    if (wParam == VK_ESCAPE) {
      HidePanel();
      return 0;
    }
    if ((wParam == VK_RETURN || wParam == VK_DOWN) && g_list) {
      if (SendMessageW(g_list, LB_GETCURSEL, 0, 0) < 0 &&
          SendMessageW(g_list, LB_GETCOUNT, 0, 0) > 0) {
        SendMessageW(g_list, LB_SETCURSEL, 0, 0);
      }
      SetFocus(g_list);
      return 0;
    }
  }
  if (g_oldSearchProc) return CallWindowProcW(g_oldSearchProc, hwnd, message, wParam, lParam);
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK PreviewSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_KEYDOWN && wParam == VK_ESCAPE) {
    HidePanel();
    return 0;
  }
  if (message == WM_KEYDOWN && wParam == 'F' &&
      (GetKeyState(VK_CONTROL) & 0x8000) != 0 && g_search) {
    SetFocus(g_search);
    SendMessageW(g_search, EM_SETSEL, 0, -1);
    return 0;
  }
  if (g_oldPreviewProc) return CallWindowProcW(g_oldPreviewProc, hwnd, message, wParam, lParam);
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK PanelProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_ACTIVATE:
      if (LOWORD(wParam) == WA_INACTIVE) {
        HidePanel();
        return 0;
      }
      break;
    case WM_CLOSE:
      HidePanel();
      return 0;
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        HidePanel();
        return 0;
      }
      break;
    case WM_TIMER:
      if (wParam == kCenterTimerId) {
        HandleCenterTimer(hwnd);
        return 0;
      }
      break;
    case WM_SIZE:
      LayoutPanel(hwnd);
      return 0;
    case WM_GETMINMAXINFO: {
      MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
      if (info) {
        info->ptMinTrackSize.x = 620;
        info->ptMinTrackSize.y = 360;
      }
      return 0;
    }
    case WM_EXITSIZEMOVE:
      if (g_previewIndex >= 0 && static_cast<size_t>(g_previewIndex) < g_locations.size()) {
        UpdatePreview(g_previewIndex, true);
      }
      return 0;
    case WM_ERASEBKGND: {
      RECT rect{};
      GetClientRect(hwnd, &rect);
      FillRect(reinterpret_cast<HDC>(wParam), &rect, g_backgroundBrush);
      return 1;
    }
    case WM_CTLCOLORSTATIC: {
      HDC hdc = reinterpret_cast<HDC>(wParam);
      SetBkMode(hdc, TRANSPARENT);
      SetTextColor(hdc, RGB(45, 55, 72));
      return reinterpret_cast<LRESULT>(g_backgroundBrush);
    }
    case WM_CTLCOLORBTN: {
      HWND button = reinterpret_cast<HWND>(lParam);
      const UINT type = static_cast<UINT>(
        GetWindowLongPtrW(button, GWL_STYLE) & BS_TYPEMASK);
      if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX ||
          type == BS_3STATE || type == BS_AUTO3STATE) {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(45, 55, 72));
        return reinterpret_cast<LRESULT>(g_backgroundBrush);
      }
      break;
    }
    case WM_DRAWITEM: {
      DRAWITEMSTRUCT* draw = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
      if (draw && draw->CtlID == kIdList) {
        DrawListItem(draw);
        return TRUE;
      }
      if (draw && ScopeIndexFromId(draw->CtlID) >= 0) {
        DrawScopeButton(draw);
        return TRUE;
      }
      break;
    }
    case WM_COMMAND: {
      const UINT id = LOWORD(wParam);
      const int notification = HIWORD(wParam);
      if (id == kIdList && g_list) {
        if (notification == LBN_SELCHANGE) {
          const DisplayRow* row = SelectedDisplayRow();
          if (row && !row->group) UpdatePreview(row->locationIndex);
        } else if (notification == LBN_DBLCLK) {
          const DisplayRow* row = SelectedDisplayRow();
          if (row) {
            if (row->group) ToggleGroup(row->key, row->expanded);
            else OpenLocation(row->locationIndex);
          }
        }
        return 0;
      }
      const int scopeIndex = ScopeIndexFromId(id);
      if (scopeIndex >= 0 && notification == BN_CLICKED) {
        const ListSelection selection = CurrentListSelection();
        g_scope = scopeIndex;
        InvalidateScopeButtons();
        RebuildDisplayList(selection, false);
        return 0;
      }
      if (id == kIdSearch && notification == EN_CHANGE) {
        if (!g_updatingFilterControls) {
          const std::wstring text = Trim(ReadControlText(g_search));
          if (text != g_searchText) {
            g_searchText = text;
            RebuildDisplayList(CurrentListSelection(), false);
          }
        }
        return 0;
      }
      if (id == kIdSameOnly && notification == BN_CLICKED) {
        g_sameOnly = SendMessageW(g_sameOnlyCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        RebuildDisplayList(CurrentListSelection(), false);
        return 0;
      }
      if (id >= kIdKindPort && id <= kIdKindInstance && notification == BN_CLICKED) {
        const int kindIndex = static_cast<int>(id - kIdKindPort);
        g_kindEnabled[kindIndex] =
          SendMessageW(g_kindChecks[kindIndex], BM_GETCHECK, 0, 0) == BST_CHECKED;
        RebuildDisplayList(CurrentListSelection(), false);
        return 0;
      }
      if ((id == kIdExpandAll || id == kIdCollapseAll) && notification == BN_CLICKED) {
        SetAllGroupsExpanded(id == kIdExpandAll);
        return 0;
      }
      return 0;
    }
    default:
      break;
  }
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

bool LoadRichEdit() {
  if (GetModuleHandleW(L"Msftedit.dll") || LoadLibraryW(L"Msftedit.dll")) {
    g_richClass = L"RICHEDIT50W";
    return true;
  }
  if (GetModuleHandleW(L"Riched20.dll") || LoadLibraryW(L"Riched20.dll")) {
    g_richClass = L"RICHEDIT20W";
    return true;
  }
  return false;
}

void CreateFonts() {
  if (!g_uiFont) {
    g_uiFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
  }
  if (!g_boldFont) {
    g_boldFont = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
  }
  if (!g_codeFont) {
    g_codeFont = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
  }
  if (!g_smallFont) {
    g_smallFont = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
  }
}

bool CreatePanel() {
  if (g_panel) return true;
  if (!LoadRichEdit()) return false;
  CreateFonts();
  if (!g_backgroundBrush) g_backgroundBrush = CreateSolidBrush(RGB(250, 251, 253));
  if (!g_hoverBrush) g_hoverBrush = CreateSolidBrush(RGB(241, 247, 254));
  if (!g_selectedBrush) g_selectedBrush = CreateSolidBrush(RGB(218, 235, 252));

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = PanelProc;
  wc.hInstance = g_instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = g_backgroundBrush;
  wc.lpszClassName = kPanelClass;
  RegisterClassExW(&wc);

  g_panel = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT, kPanelClass, kPanelTitle,
    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
    0, 0, 1200, 560, g_nppData._nppHandle, nullptr, g_instance, nullptr);
  if (!g_panel) return false;

  g_header = CreateWindowExW(0, L"STATIC", kPanelTitle,
    WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdHeader)), g_instance, nullptr);
  g_status = CreateWindowExW(0, L"STATIC", ClickHint().c_str(),
    WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdStatus)), g_instance, nullptr);
  g_list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | WS_VSCROLL,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdList)), g_instance, nullptr);
  g_preview = CreateWindowExW(WS_EX_CLIENTEDGE, g_richClass.c_str(), L"",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPreview)), g_instance, nullptr);
  g_search = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSearch)), g_instance, nullptr);
  g_sameOnlyCheck = CreateWindowExW(0, L"BUTTON", L"只看同名",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSameOnly)), g_instance, nullptr);

  const wchar_t* scopeLabels[3] = {L"当前模块", L"直接连接", L"全部层级"};
  const UINT scopeIds[3] = {kIdScopeCurrent, kIdScopeDirect, kIdScopeAll};
  for (int i = 0; i < 3; ++i) {
    g_scopeButtons[i] = CreateWindowExW(0, L"BUTTON", scopeLabels[i],
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
      0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(scopeIds[i])), g_instance, nullptr);
  }

  const wchar_t* kindLabels[4] = {L"端口", L"赋值", L"使用", L"例化"};
  const UINT kindIds[4] = {kIdKindPort, kIdKindAssign, kIdKindUse, kIdKindInstance};
  for (int i = 0; i < 4; ++i) {
    g_kindChecks[i] = CreateWindowExW(0, L"BUTTON", kindLabels[i],
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
      0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kindIds[i])), g_instance, nullptr);
  }
  g_expandAll = CreateWindowExW(0, L"BUTTON", L"展开全部",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdExpandAll)), g_instance, nullptr);
  g_collapseAll = CreateWindowExW(0, L"BUTTON", L"全部收起",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
    0, 0, 0, 0, g_panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCollapseAll)), g_instance, nullptr);

  bool controlsReady = g_header && g_status && g_list && g_preview && g_search &&
    g_sameOnlyCheck && g_expandAll && g_collapseAll;
  for (HWND button : g_scopeButtons) controlsReady = controlsReady && button;
  for (HWND check : g_kindChecks) controlsReady = controlsReady && check;
  if (!controlsReady) {
    DestroyWindow(g_panel);
    g_panel = nullptr;
    return false;
  }

  SendMessageW(g_header, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);
  SendMessageW(g_status, WM_SETFONT, reinterpret_cast<WPARAM>(g_smallFont), TRUE);
  SendMessageW(g_list, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
  SendMessageW(g_search, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
  SendMessageW(g_search, kEditSetCueBanner, TRUE,
    reinterpret_cast<LPARAM>(L"过滤：信号 / 端口 / 模块 / 文件"));
  SendMessageW(g_sameOnlyCheck, WM_SETFONT, reinterpret_cast<WPARAM>(g_smallFont), TRUE);
  for (HWND button : g_scopeButtons) {
    SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(g_uiFont), TRUE);
  }
  for (HWND check : g_kindChecks) {
    SendMessageW(check, WM_SETFONT, reinterpret_cast<WPARAM>(g_smallFont), TRUE);
  }
  SendMessageW(g_expandAll, WM_SETFONT, reinterpret_cast<WPARAM>(g_smallFont), TRUE);
  SendMessageW(g_collapseAll, WM_SETFONT, reinterpret_cast<WPARAM>(g_smallFont), TRUE);
  const PreviewTheme theme = LoadPreviewTheme();
  SendMessageW(g_preview, EM_SETBKGNDCOLOR, 0, theme.background);
  SendMessageW(g_preview, EM_SETREADONLY, TRUE, 0);
  SendMessageW(g_preview, EM_SETTARGETDEVICE, 0, 0);
  ApplyPreviewFont(theme);
  SendMessageW(g_list, LB_SETITEMHEIGHT, 0, kListItemHeight);

  g_oldListProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_list, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ListSubclassProc)));
  g_oldPreviewProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_preview, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(PreviewSubclassProc)));
  g_oldSearchProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_search, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SearchSubclassProc)));
  LayoutPanel(g_panel);

  ClearResults();
  return true;
}

bool HandleModifierClick(HWND scintilla, WPARAM wParam, LPARAM lParam) {
  if (!scintilla) return false;
  LoadSettingsIfChanged();
  const bool ctrl = (wParam & MK_CONTROL) != 0 || (GetKeyState(VK_CONTROL) & 0x8000) != 0;
  const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
  const bool ctrlConfigured = g_settings.ctrlClick && ctrl;
  const bool altConfigured = g_settings.altClick && alt;
  const bool modifierActive = g_settings.requireBothModifiers
    ? (ctrlConfigured && altConfigured)
    : (ctrlConfigured || altConfigured);
  if (!modifierActive) return false;
  const std::wstring file = CurrentFilePath();
  if (!IsRtlFile(file)) return false;
  const int x = GET_X_LPARAM(lParam);
  const int y = GET_Y_LPARAM(lParam);
  const Sci_Position position = static_cast<Sci_Position>(SendMessageW(scintilla, SCI_POSITIONFROMPOINTCLOSE, x, y));
  if (position < 0) return false;
  std::wstring word;
  if (!ReadWordAtPosition(scintilla, position, word)) return false;
  POINT anchor{x, y};
  if (ClientToScreen(scintilla, &anchor)) {
    g_popupAnchor = anchor;
    g_hasPopupAnchor = true;
  }
  const Sci_Position line = static_cast<Sci_Position>(SendMessageW(scintilla, SCI_LINEFROMPOSITION, position, 0));
  ShowSignalPeek(word, file, static_cast<int>(line) + 1);
  return true;
}

LRESULT CALLBACK ScintillaProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_LBUTTONDOWN) {
    try {
      if (HandleModifierClick(hwnd, wParam, lParam)) return 0;
    } catch (...) {
    }
    HidePanel();
  }
  auto it = g_scintillaProc.find(hwnd);
  if (it != g_scintillaProc.end()) return CallWindowProcW(it->second, hwnd, message, wParam, lParam);
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

void InstallScintillaHook() {
  const HWND handles[] = {g_nppData._scintillaMainHandle, g_nppData._scintillaSecondHandle};
  for (HWND hwnd : handles) {
    if (!hwnd || g_scintillaProc.count(hwnd)) continue;
    WNDPROC original = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ScintillaProc)));
    if (original) g_scintillaProc[hwnd] = original;
  }
}

void PeekAtCaret() {
  HWND scintilla = CurrentScintilla();
  if (!scintilla) return;
  const std::wstring file = CurrentFilePath();
  if (!IsRtlFile(file)) return;
  const Sci_Position position = static_cast<Sci_Position>(SendMessageW(scintilla, SCI_GETCURRENTPOS, 0, 0));
  std::wstring word;
  if (!ReadWordAtPosition(scintilla, position, word)) return;
  const int x = static_cast<int>(SendMessageW(scintilla, SCI_POINTXFROMPOSITION, 0, position));
  const int y = static_cast<int>(SendMessageW(scintilla, SCI_POINTYFROMPOSITION, 0, position));
  POINT anchor{x, y};
  if (ClientToScreen(scintilla, &anchor)) {
    g_popupAnchor = anchor;
    g_hasPopupAnchor = true;
  }
  const Sci_Position line = static_cast<Sci_Position>(SendMessageW(scintilla, SCI_LINEFROMPOSITION, position, 0));
  ShowSignalPeek(word, file, static_cast<int>(line) + 1);
}

void ShowPanelCommand() {
  if (!CreatePanel()) return;
  ShowPanel();
}

void PinCurrentProjectRoot() {
  const std::wstring file = CurrentFilePath();
  if (!IsRtlFile(file)) {
    MessageBoxW(g_nppData._nppHandle, L"请先打开一个 .v / .sv 文件。",
                L"RTL Signal Peek", MB_OK | MB_ICONINFORMATION);
    return;
  }
  const std::wstring directory = ParentPath(file);
  if (directory.empty()) return;
  std::vector<ScopePin> pins = ReadScopePins();
  const std::wstring lowerDirectory = Lower(directory);
  pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const ScopePin& pin) {
    return Lower(pin.first) == lowerDirectory;
  }), pins.end());
  pins.emplace_back(directory, directory);
  if (!WriteScopePins(pins)) {
    MessageBoxW(g_nppData._nppHandle,
                (L"无法写入固定工程根文件：\r\n" + ScopesFilePath()).c_str(),
                L"RTL Signal Peek", MB_OK | MB_ICONERROR);
    return;
  }
  MessageBoxW(g_nppData._nppHandle,
              (L"已固定工程根：\r\n" + directory +
               L"\r\n\r\n下次查询会以该目录为起点，按 upLevels/downLevels 搜索。").c_str(),
              L"RTL Signal Peek", MB_OK | MB_ICONINFORMATION);
}

void ClearCurrentProjectRoot() {
  const std::wstring file = CurrentFilePath();
  std::vector<ScopePin> pins = ReadScopePins();
  size_t best = static_cast<size_t>(-1);
  size_t bestLength = 0;
  for (size_t i = 0; i < pins.size(); ++i) {
    if (!IsPathWithin(file, pins[i].first)) continue;
    if (pins[i].first.size() > bestLength) {
      best = i;
      bestLength = pins[i].first.size();
    }
  }
  if (best == static_cast<size_t>(-1)) {
    MessageBoxW(g_nppData._nppHandle, L"当前文件没有固定的工程根。",
                L"RTL Signal Peek", MB_OK | MB_ICONINFORMATION);
    return;
  }
  const std::wstring removed = pins[best].first;
  pins.erase(pins.begin() + static_cast<std::ptrdiff_t>(best));
  if (!WriteScopePins(pins)) {
    MessageBoxW(g_nppData._nppHandle,
                (L"无法写入固定工程根文件：\r\n" + ScopesFilePath()).c_str(),
                L"RTL Signal Peek", MB_OK | MB_ICONERROR);
    return;
  }
  MessageBoxW(g_nppData._nppHandle,
              (L"已清除固定工程根：\r\n" + removed).c_str(),
              L"RTL Signal Peek", MB_OK | MB_ICONINFORMATION);
}

void SetSettingsControlFont(HWND control, HFONT font = nullptr) {
  if (!control) return;
  SendMessageW(control, WM_SETFONT,
               reinterpret_cast<WPARAM>(font ? font : (g_uiFont ? g_uiFont : GetStockObject(DEFAULT_GUI_FONT))),
               TRUE);
}

HWND AddSettingsLabel(HWND parent, const wchar_t* text, int x, int y, int width, int height, HFONT font = nullptr) {
  HWND control = CreateWindowExW(0, L"STATIC", text,
    WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
    x, y, width, height, parent, nullptr, g_instance, nullptr);
  SetSettingsControlFont(control, font);
  return control;
}

HWND AddSettingsEdit(HWND parent, int id, int x, int y, int width, DWORD extraStyle = 0) {
  HWND control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extraStyle,
    x, y, width, 24, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_instance, nullptr);
  SetSettingsControlFont(control);
  return control;
}

HWND AddSettingsButton(HWND parent, int id, const wchar_t* text, int x, int y, int width, bool defaultButton) {
  HWND control = CreateWindowExW(0, L"BUTTON", text,
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | (defaultButton ? BS_DEFPUSHBUTTON : 0),
    x, y, width, 28, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_instance, nullptr);
  SetSettingsControlFont(control);
  return control;
}

std::wstring SettingsControlText(HWND hwnd, int id) {
  HWND control = GetDlgItem(hwnd, id);
  if (!control) return {};
  const int length = GetWindowTextLengthW(control);
  std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1, L'\0');
  GetWindowTextW(control, buffer.data(), static_cast<int>(buffer.size()));
  return Trim(std::wstring(buffer.data()));
}

bool ReadSettingsInt(HWND hwnd, int id, const wchar_t* label, int minValue, int maxValue, int& value) {
  BOOL translated = FALSE;
  const UINT number = GetDlgItemInt(hwnd, id, &translated, FALSE);
  if (!translated || number < static_cast<UINT>(minValue) || number > static_cast<UINT>(maxValue)) {
    const std::wstring message = std::wstring(L"“") + label + L"”必须是 " +
      std::to_wstring(minValue) + L"–" + std::to_wstring(maxValue) + L" 之间的整数。";
    MessageBoxW(hwnd, message.c_str(), L"RTL Signal Peek", MB_OK | MB_ICONWARNING);
    SetFocus(GetDlgItem(hwnd, id));
    return false;
  }
  value = static_cast<int>(number);
  return true;
}

void ResetSettingsDialog(HWND hwnd) {
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsUpLevels), L"0");
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsDownLevels), L"8");
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsMaxFiles), L"2000");
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsMaxIndexMs), L"2000");
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsExcludeDirs), L"archive;backup;doc;ai_output;.Xil");
  SendMessageW(GetDlgItem(hwnd, kIdSettingsClickModifier), CB_SETCURSEL, 0, 0);
  SetFocus(GetDlgItem(hwnd, kIdSettingsUpLevels));
}

void SaveSettingsDialog(HWND hwnd) {
  int upLevels = 0;
  int downLevels = 0;
  int maxFiles = 0;
  int maxIndexMs = 0;
  if (!ReadSettingsInt(hwnd, kIdSettingsUpLevels, L"向上层数", 0, 8, upLevels) ||
      !ReadSettingsInt(hwnd, kIdSettingsDownLevels, L"向下层数", 0, 32, downLevels) ||
      !ReadSettingsInt(hwnd, kIdSettingsMaxFiles, L"最大文件数", 10, 20000, maxFiles) ||
      !ReadSettingsInt(hwnd, kIdSettingsMaxIndexMs, L"索引时间预算（毫秒）", 100, 15000, maxIndexMs)) {
    return;
  }

  const std::wstring excludeDirs = SettingsControlText(hwnd, kIdSettingsExcludeDirs);
  const int modifierIndex = static_cast<int>(SendMessageW(
    GetDlgItem(hwnd, kIdSettingsClickModifier), CB_GETCURSEL, 0, 0));
  const wchar_t* modifier = modifierIndex == 1 ? L"Alt" : (modifierIndex == 2 ? L"Ctrl+Alt" : L"Ctrl");

  const auto writeValue = [](const wchar_t* key, const std::wstring& value) {
    return WritePrivateProfileStringW(L"rtl", key, value.c_str(), IniPath().c_str()) != FALSE;
  };
  bool saved = writeValue(L"upLevels", std::to_wstring(upLevels));
  saved = writeValue(L"downLevels", std::to_wstring(downLevels)) && saved;
  saved = writeValue(L"maxFiles", std::to_wstring(maxFiles)) && saved;
  saved = writeValue(L"maxIndexMs", std::to_wstring(maxIndexMs)) && saved;
  saved = writeValue(L"excludeDirs", excludeDirs) && saved;
  saved = writeValue(L"clickModifier", modifier) && saved;
  if (!saved) {
    MessageBoxW(hwnd,
      (L"无法写入配置文件：\r\n" + IniPath() +
       L"\r\n\r\n请检查文件是否只读，或确认当前用户有写入权限。").c_str(),
      L"RTL Signal Peek", MB_OK | MB_ICONERROR);
    return;
  }

  LoadSettings();
  g_settingsLoaded = true;
  g_iniSeen = true;
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (GetFileAttributesExW(IniPath().c_str(), GetFileExInfoStandard, &data)) {
    g_iniWriteTime = data.ftLastWriteTime;
  }
  DestroyWindow(hwnd);
}

LRESULT CALLBACK SettingsProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_COMMAND: {
      const int id = LOWORD(wParam);
      if (id == IDOK) {
        SaveSettingsDialog(hwnd);
        return 0;
      }
      if (id == IDCANCEL) {
        DestroyWindow(hwnd);
        return 0;
      }
      if (id == kIdSettingsDefaults) {
        ResetSettingsDialog(hwnd);
        return 0;
      }
      break;
    }
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        DestroyWindow(hwnd);
        return 0;
      }
      if (wParam == VK_RETURN) {
        SaveSettingsDialog(hwnd);
        return 0;
      }
      break;
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      g_settingsWindow = nullptr;
      return 0;
    case WM_CTLCOLORSTATIC: {
      HDC dc = reinterpret_cast<HDC>(wParam);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, RGB(45, 55, 72));
      return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
    }
    default:
      break;
  }
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

void CreateSettingsControls(HWND hwnd) {
  AddSettingsLabel(hwnd, L"查询范围与索引参数（保存后下次查询生效）", 20, 16, 520, 20, g_boldFont);
  AddSettingsLabel(hwnd, L"向上层数", 20, 50, 140, 20);
  AddSettingsEdit(hwnd, kIdSettingsUpLevels, 180, 48, 70, ES_NUMBER);
  AddSettingsLabel(hwnd, L"0 = 只看当前目录；遇到 Desktop 等会自动停止", 270, 50, 270, 20);

  AddSettingsLabel(hwnd, L"向下层数", 20, 82, 140, 20);
  AddSettingsEdit(hwnd, kIdSettingsDownLevels, 180, 80, 70, ES_NUMBER);
  AddSettingsLabel(hwnd, L"8 层通常足够", 270, 82, 270, 20);

  AddSettingsLabel(hwnd, L"最大文件数", 20, 114, 140, 20);
  AddSettingsEdit(hwnd, kIdSettingsMaxFiles, 180, 112, 70, ES_NUMBER);
  AddSettingsLabel(hwnd, L"10–20000；超出预算时限制范围", 270, 114, 270, 20);

  AddSettingsLabel(hwnd, L"索引时间预算（ms）", 20, 146, 140, 20);
  AddSettingsEdit(hwnd, kIdSettingsMaxIndexMs, 180, 144, 70, ES_NUMBER);
  AddSettingsLabel(hwnd, L"100–15000；超时返回部分结果", 270, 146, 270, 20);

  AddSettingsLabel(hwnd, L"点击修饰键", 20, 178, 140, 20);
  HWND modifier = CreateWindowExW(0, L"COMBOBOX", nullptr,
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
    180, 176, 120, 200, hwnd,
    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSettingsClickModifier)), g_instance, nullptr);
  SetSettingsControlFont(modifier);
  SendMessageW(modifier, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Ctrl"));
  SendMessageW(modifier, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Alt"));
  SendMessageW(modifier, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Ctrl+Alt"));

  AddSettingsLabel(hwnd, L"排除目录", 20, 210, 140, 20);
  AddSettingsEdit(hwnd, kIdSettingsExcludeDirs, 180, 208, 360);
  AddSettingsLabel(hwnd, L"分号分隔；可写目录名或绝对路径", 180, 236, 360, 20);

  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsUpLevels), std::to_wstring(g_settings.upLevels).c_str());
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsDownLevels), std::to_wstring(g_settings.downLevels).c_str());
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsMaxFiles), std::to_wstring(g_settings.maxFiles).c_str());
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsMaxIndexMs), std::to_wstring(g_settings.maxIndexMs).c_str());
  SetWindowTextW(GetDlgItem(hwnd, kIdSettingsExcludeDirs), g_settings.excludeDirs.c_str());
  const int modifierIndex = (g_settings.ctrlClick && g_settings.altClick)
    ? 2
    : (g_settings.altClick ? 1 : 0);
  SendMessageW(modifier, CB_SETCURSEL, modifierIndex, 0);

  AddSettingsButton(hwnd, kIdSettingsDefaults, L"恢复默认", 20, 285, 100, false);
  AddSettingsButton(hwnd, IDOK, L"保存", 360, 285, 90, true);
  AddSettingsButton(hwnd, IDCANCEL, L"取消", 460, 285, 80, false);
}

void ShowSettingsDialog() {
  if (g_settingsWindow) {
    SetForegroundWindow(g_settingsWindow);
    return;
  }
  LoadSettingsIfChanged();
  CreateFonts();

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = SettingsProc;
  wc.hInstance = g_instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
  wc.lpszClassName = kSettingsClass;
  RegisterClassExW(&wc);

  constexpr int width = 580;
  constexpr int height = 370;
  RECT owner{};
  GetWindowRect(g_nppData._nppHandle, &owner);
  int x = owner.left + ((owner.right - owner.left) - width) / 2;
  int y = owner.top + ((owner.bottom - owner.top) - height) / 2;
  RECT work{};
  if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
    x = std::max(static_cast<int>(work.left), std::min(x, static_cast<int>(work.right) - width));
    y = std::max(static_cast<int>(work.top), std::min(y, static_cast<int>(work.bottom) - height));
  }

  HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, kSettingsClass,
    L"RTL Signal Peek 参数", WS_POPUP | WS_CAPTION | WS_SYSMENU,
    x, y, width, height, g_nppData._nppHandle, nullptr, g_instance, nullptr);
  if (!hwnd) return;
  g_settingsWindow = hwnd;
  CreateSettingsControls(hwnd);

  EnableWindow(g_nppData._nppHandle, FALSE);
  ShowWindow(hwnd, SW_SHOW);
  SetFocus(GetDlgItem(hwnd, kIdSettingsUpLevels));

  MSG msg{};
  while (g_settingsWindow && IsWindow(g_settingsWindow)) {
    const BOOL result = GetMessageW(&msg, nullptr, 0, 0);
    if (result <= 0) break;
    if (!IsDialogMessageW(hwnd, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  if (IsWindow(g_nppData._nppHandle)) EnableWindow(g_nppData._nppHandle, TRUE);
  SetForegroundWindow(g_nppData._nppHandle);
  g_settingsWindow = nullptr;
}

bool SetCommand(size_t index, const wchar_t* name, PFUNCPLUGINCMD function, ShortcutKey* shortcut = nullptr, bool checked = false) {
  if (index >= kFuncCount || !name || !function) return false;
  wcsncpy_s(g_funcItems[index]._itemName, name, _TRUNCATE);
  g_funcItems[index]._pFunc = function;
  g_funcItems[index]._pShKey = shortcut;
  g_funcItems[index]._init2Check = checked;
  return true;
}

void CommandMenuInit() {
  SetCommand(kCmdPeekAtCaret, L"RTL: 查看光标下信号", PeekAtCaret);
  SetCommand(kCmdShowPanel, L"RTL: 显示 Signal Peek 悬浮窗", ShowPanelCommand);
  SetCommand(kCmdSettings, L"RTL: 参数设置...", ShowSettingsDialog);
  SetCommand(kCmdPinProjectRoot, L"RTL: 固定当前目录为工程根", PinCurrentProjectRoot);
  SetCommand(kCmdClearProjectRoot, L"RTL: 清除当前目录的工程根", ClearCurrentProjectRoot);
}

void PluginCleanup() {
  if (g_panel) {
    DestroyWindow(g_panel);
    g_panel = nullptr;
  }
  for (const auto& entry : g_scintillaProc) {
    SetWindowLongPtrW(entry.first, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(entry.second));
  }
  g_scintillaProc.clear();
  if (g_uiFont) DeleteObject(g_uiFont);
  if (g_boldFont) DeleteObject(g_boldFont);
  if (g_codeFont) DeleteObject(g_codeFont);
  if (g_smallFont) DeleteObject(g_smallFont);
  if (g_backgroundBrush) DeleteObject(g_backgroundBrush);
  if (g_hoverBrush) DeleteObject(g_hoverBrush);
  if (g_selectedBrush) DeleteObject(g_selectedBrush);
}

}  // namespace

BOOL APIENTRY DllMain(HANDLE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_instance = static_cast<HINSTANCE>(module);
    DisableThreadLibraryCalls(g_instance);
  }
  return TRUE;
}

extern "C" __declspec(dllexport) void setInfo(NppData notepadPlusData) {
  g_nppData = notepadPlusData;
  wchar_t modulePath[MAX_PATH]{};
  GetModuleFileNameW(g_instance, modulePath, MAX_PATH);
  g_pluginDir = ParentPath(modulePath);
  LoadSettingsIfChanged();
  InstallScintillaHook();
  CommandMenuInit();
}

extern "C" __declspec(dllexport) const wchar_t* getName() {
  return kPluginName;
}

extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* count) {
  if (count) *count = kFuncCount;
  return g_funcItems;
}

extern "C" __declspec(dllexport) void beNotified(SCNotification* notification) {
  if (notification && notification->nmhdr.code == NPPN_SHUTDOWN) {
    PluginCleanup();
  }
}

extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) {
  return TRUE;
}

extern "C" __declspec(dllexport) BOOL isUnicode() {
  return TRUE;
}
