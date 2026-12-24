#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#include <string>
#include <vector>
#include <map>
#include <sstream>
#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace EduLab {

enum class PacketType : uint8_t {
    Hello = 1,
    HelloAck = 2,
    ScreenFrame = 3,
    SetQuality = 4,
    LockInput = 5,
    UnlockInput = 6,
    SendFile = 7,
    CollectFilesReq = 8,
    StudentFileUpload = 9,
    Ping = 10,
    Pong = 11,
    RemoteMouse = 12,
    RemoteKey = 13,
    ShutdownPC = 14,
    RestartPC = 15,
    BroadcastFrame = 16,
    StopBroadcast = 17,
    WebFilterPolicy = 18,
    TeacherMessage = 19,
    RenameMachine = 20,
    ExamTimerSync = 21
};

constexpr int UDP_DISCOVERY_PORT = 45678;
constexpr int DEFAULT_TCP_PORT = 45679;
constexpr const char* DISCOVERY_MAGIC = "EDULAB_V1";

inline std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &out[0], len, nullptr, nullptr);
    return out;
}

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], len);
    return out;
}

inline std::wstring TrimW(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) a++;
    size_t b = s.size();
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) b--;
    return s.substr(a, b - a);
}

inline bool EqualsIgnoreCaseW(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

inline std::wstring GetMachineNameW() {
    wchar_t buf[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD sz = MAX_COMPUTERNAME_LENGTH + 1;
    if (GetComputerNameW(buf, &sz)) return std::wstring(buf);
    return L"PC";
}

inline std::wstring GetDesktopPathW() {
    wchar_t path[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, path))) {
        return std::wstring(path);
    }
    return L"C:\\";
}

inline std::wstring GetAppDataEduLabDirW() {
    wchar_t path[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, path))) {
        std::wstring dir = std::wstring(path) + L"\\EduLab";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir;
    }
    return L".";
}

inline void EnsureDirRecursiveW(const std::wstring& dir) {
    if (dir.empty()) return;
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
}

inline std::wstring SanitizeFileNameW(const std::wstring& name) {
    std::wstring out = name.empty() ? L"Unknown" : name;
    for (size_t i = 0; i < out.size(); ++i) {
        wchar_t c = out[i];
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' || c == L'|') {
            out[i] = L'_';
        }
    }
    return out;
}

inline std::wstring NowTimeStrW() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[32];
    swprintf(buf, 32, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    return std::wstring(buf);
}

inline std::wstring NowDateTimeStrW() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[64];
    swprintf(buf, 64, L"%02d:%02d:%02d %02d/%02d/%04d", st.wHour, st.wMinute, st.wSecond, st.wDay, st.wMonth, st.wYear);
    return std::wstring(buf);
}

inline std::wstring NowFileStampW() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[64];
    swprintf(buf, 64, L"%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return std::wstring(buf);
}

inline std::wstring TodayFolderW() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[32];
    swprintf(buf, 32, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
    return std::wstring(buf);
}

// Socket helpers
inline bool SendExact(SOCKET sock, const uint8_t* data, int len) {
    int sent = 0;
    while (sent < len) {
        int r = send(sock, reinterpret_cast<const char*>(data + sent), len - sent, 0);
        if (r <= 0) return false;
        sent += r;
    }
    return true;
}

inline bool RecvExact(SOCKET sock, uint8_t* data, int len) {
    int recvd = 0;
    while (recvd < len) {
        int r = recv(sock, reinterpret_cast<char*>(data + recvd), len - recvd, 0);
        if (r <= 0) return false;
        recvd += r;
    }
    return true;
}

inline bool WritePacket(SOCKET sock, PacketType type, const std::vector<uint8_t>& payload) {
    uint8_t header[5];
    header[0] = static_cast<uint8_t>(type);
    uint32_t len = static_cast<uint32_t>(payload.size());
    memcpy(header + 1, &len, 4);
    if (!SendExact(sock, header, 5)) return false;
    if (len > 0 && !SendExact(sock, payload.data(), static_cast<int>(len))) return false;
    return true;
}

inline bool ReadPacket(SOCKET sock, PacketType& outType, std::vector<uint8_t>& outPayload) {
    uint8_t header[5];
    if (!RecvExact(sock, header, 5)) return false;
    outType = static_cast<PacketType>(header[0]);
    uint32_t len = 0;
    memcpy(&len, header + 1, 4);
    if (len > 100 * 1024 * 1024) return false;
    outPayload.resize(len);
    if (len > 0 && !RecvExact(sock, outPayload.data(), static_cast<int>(len))) return false;
    return true;
}

// BinaryWriter / BinaryReader compatible with C# .NET BinaryWriter 7-bit string length
inline void Write7BitEncodedInt(std::vector<uint8_t>& buf, uint32_t v) {
    while (v >= 0x80) {
        buf.push_back(static_cast<uint8_t>(v | 0x80));
        v >>= 7;
    }
    buf.push_back(static_cast<uint8_t>(v));
}

inline bool Read7BitEncodedInt(const uint8_t* data, size_t size, size_t& offset, uint32_t& outVal) {
    outVal = 0;
    int shift = 0;
    while (offset < size && shift < 35) {
        uint8_t b = data[offset++];
        outVal |= static_cast<uint32_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) return true;
        shift += 7;
    }
    return false;
}

inline void WriteDotNetString(std::vector<uint8_t>& buf, const std::wstring& w) {
    std::string utf8 = WideToUtf8(w);
    Write7BitEncodedInt(buf, static_cast<uint32_t>(utf8.size()));
    buf.insert(buf.end(), utf8.begin(), utf8.end());
}

inline bool ReadDotNetString(const uint8_t* data, size_t size, size_t& offset, std::wstring& outW) {
    uint32_t len = 0;
    if (!Read7BitEncodedInt(data, size, offset, len)) return false;
    if (offset + len > size) return false;
    std::string utf8(reinterpret_cast<const char*>(data + offset), len);
    offset += len;
    outW = Utf8ToWide(utf8);
    return true;
}

inline std::vector<uint8_t> PackStrings(const std::vector<std::wstring>& items) {
    std::vector<uint8_t> buf;
    int32_t count = static_cast<int32_t>(items.size());
    buf.insert(buf.end(), reinterpret_cast<uint8_t*>(&count), reinterpret_cast<uint8_t*>(&count) + 4);
    for (const auto& s : items) WriteDotNetString(buf, s);
    return buf;
}

inline std::vector<std::wstring> UnpackStrings(const std::vector<uint8_t>& data) {
    std::vector<std::wstring> res;
    if (data.size() < 4) return res;
    int32_t count = 0;
    memcpy(&count, data.data(), 4);
    size_t offset = 4;
    if (count < 0 || count > 1000) return res;
    for (int i = 0; i < count; ++i) {
        std::wstring s;
        if (!ReadDotNetString(data.data(), data.size(), offset, s)) break;
        res.push_back(s);
    }
    return res;
}

inline std::vector<uint8_t> PackFile(const std::wstring& fileName, const std::vector<uint8_t>& fileData) {
    std::vector<uint8_t> buf;
    WriteDotNetString(buf, fileName.empty() ? L"file.dat" : fileName);
    int32_t len = static_cast<int32_t>(fileData.size());
    buf.insert(buf.end(), reinterpret_cast<uint8_t*>(&len), reinterpret_cast<uint8_t*>(&len) + 4);
    buf.insert(buf.end(), fileData.begin(), fileData.end());
    return buf;
}

inline bool UnpackFile(const std::vector<uint8_t>& data, std::wstring& outName, std::vector<uint8_t>& outFile) {
    size_t offset = 0;
    if (!ReadDotNetString(data.data(), data.size(), offset, outName)) return false;
    if (offset + 4 > data.size()) return false;
    int32_t len = 0;
    memcpy(&len, data.data() + offset, 4);
    offset += 4;
    if (len < 0 || offset + static_cast<size_t>(len) > data.size()) return false;
    outFile.assign(data.begin() + offset, data.begin() + offset + len);
    return true;
}

// Crypto via Windows CNG (BCrypt) - 100% compatible with C# SHA256 & AES-256-CBC .bmh format
class SecurityHelper {
public:
    static std::vector<uint8_t> Sha256Bytes(const std::string& input) {
        std::vector<uint8_t> hash(32, 0);
        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_HASH_HANDLE hHash = nullptr;
        if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
            if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) == 0) {
                if (!input.empty()) {
                    BCryptHashData(hHash, reinterpret_cast<PUCHAR>(const_cast<char*>(input.data())), (ULONG)input.size(), 0);
                }
                BCryptFinishHash(hHash, hash.data(), 32, 0);
                BCryptDestroyHash(hHash);
            }
            BCryptCloseAlgorithmProvider(hAlg, 0);
        }
        return hash;
    }

    static std::wstring HashPassword(const std::wstring& plain) {
        std::vector<uint8_t> h = Sha256Bytes(WideToUtf8(plain));
        wchar_t hex[65] = {};
        for (int i = 0; i < 32; ++i) swprintf(hex + i * 2, 3, L"%02x", h[i]);
        return std::wstring(hex);
    }

    static std::vector<uint8_t> GetAesKey() {
        return Sha256Bytes("EduLab_2026_Classroom_AES_Key_V1");
    }

    static bool ExportClassConfig(const std::wstring& filePath, const std::wstring& className, const std::wstring& classSecret, const std::wstring& passwordHash) {
        std::string plain = "EDULAB_CFG_V1\n" + WideToUtf8(className) + "\n" + WideToUtf8(classSecret) + "\n" + WideToUtf8(passwordHash);
        std::vector<uint8_t> key = GetAesKey();
        uint8_t iv[16] = {};
        BCryptGenRandom(nullptr, iv, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG);

        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_KEY_HANDLE hKey = nullptr;
        if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
        BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC, sizeof(BCRYPT_CHAIN_MODE_CBC), 0);
        if (BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0, key.data(), (ULONG)key.size(), 0) != 0) {
            BCryptCloseAlgorithmProvider(hAlg, 0);
            return false;
        }

        uint8_t ivCopy[16];
        memcpy(ivCopy, iv, 16);
        ULONG cbCipher = 0;
        BCryptEncrypt(hKey, (PUCHAR)plain.data(), (ULONG)plain.size(), nullptr, ivCopy, 16, nullptr, 0, &cbCipher, BCRYPT_BLOCK_PADDING);
        std::vector<uint8_t> cipher(cbCipher);
        memcpy(ivCopy, iv, 16);
        bool ok = (BCryptEncrypt(hKey, (PUCHAR)plain.data(), (ULONG)plain.size(), nullptr, ivCopy, 16, cipher.data(), cbCipher, &cbCipher, BCRYPT_BLOCK_PADDING) == 0);
        BCryptDestroyKey(hKey);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        if (!ok) return false;

        HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        WriteFile(hFile, iv, 16, &written, nullptr);
        WriteFile(hFile, cipher.data(), cbCipher, &written, nullptr);
        CloseHandle(hFile);
        return true;
    }

    static bool ImportClassConfig(const std::wstring& filePath, std::wstring& outClass, std::wstring& outSecret, std::wstring& outPwdHash) {
        HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) return false;
        DWORD sz = GetFileSize(hFile, nullptr);
        if (sz == INVALID_FILE_SIZE || sz < 17 || sz > 1024 * 1024) { CloseHandle(hFile); return false; }
        std::vector<uint8_t> all(sz);
        DWORD read = 0;
        ReadFile(hFile, all.data(), sz, &read, nullptr);
        CloseHandle(hFile);

        uint8_t iv[16];
        memcpy(iv, all.data(), 16);
        std::vector<uint8_t> key = GetAesKey();

        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_KEY_HANDLE hKey = nullptr;
        if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
        BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC, sizeof(BCRYPT_CHAIN_MODE_CBC), 0);
        if (BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0, key.data(), (ULONG)key.size(), 0) != 0) {
            BCryptCloseAlgorithmProvider(hAlg, 0);
            return false;
        }

        ULONG cbPlain = 0;
        uint8_t ivCopy[16];
        memcpy(ivCopy, iv, 16);
        BCryptDecrypt(hKey, all.data() + 16, sz - 16, nullptr, ivCopy, 16, nullptr, 0, &cbPlain, BCRYPT_BLOCK_PADDING);
        std::vector<uint8_t> plain(cbPlain + 1, 0);
        memcpy(ivCopy, iv, 16);
        bool ok = (BCryptDecrypt(hKey, all.data() + 16, sz - 16, nullptr, ivCopy, 16, plain.data(), cbPlain, &cbPlain, BCRYPT_BLOCK_PADDING) == 0);
        BCryptDestroyKey(hKey);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        if (!ok) return false;

        std::string text(reinterpret_cast<char*>(plain.data()), cbPlain);
        std::stringstream ss(text);
        std::string l0, l1, l2, l3;
        if (!std::getline(ss, l0) || !std::getline(ss, l1) || !std::getline(ss, l2) || !std::getline(ss, l3)) return false;
        auto trimCR = [](std::string& s) { if (!s.empty() && s.back() == '\r') s.pop_back(); };
        trimCR(l0); trimCR(l1); trimCR(l2); trimCR(l3);
        if (l0 != "EDULAB_CFG_V1") return false;
        outClass = TrimW(Utf8ToWide(l1));
        outSecret = TrimW(Utf8ToWide(l2));
        outPwdHash = TrimW(Utf8ToWide(l3));
        return !outClass.empty() && !outPwdHash.empty();
    }

    static std::wstring RandomToken12() {
        uint8_t buf[6];
        BCryptGenRandom(nullptr, buf, 6, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        wchar_t hex[13] = {};
        for (int i = 0; i < 6; ++i) swprintf(hex + i * 2, 3, L"%02x", buf[i]);
        return std::wstring(hex);
    }
};

// Simple UTF-8 INI config
class AppConfig {
    std::wstring _filePath;
    std::map<std::wstring, std::wstring> _values;
public:
    explicit AppConfig(const std::wstring& appName) {
        _filePath = GetAppDataEduLabDirW() + L"\\" + appName + L".ini";
        Load();
    }

    void Load() {
        _values.clear();
        HANDLE h = CreateFileW(_filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        DWORD sz = GetFileSize(h, nullptr);
        if (sz > 0 && sz < 4 * 1024 * 1024) {
            std::string raw(sz, '\0');
            DWORD read = 0;
            ReadFile(h, &raw[0], sz, &read, nullptr);
            if (raw.size() >= 3 && (uint8_t)raw[0] == 0xEF && (uint8_t)raw[1] == 0xBB && (uint8_t)raw[2] == 0xBF) {
                raw = raw.substr(3);
            }
            std::stringstream ss(raw);
            std::string line;
            while (std::getline(ss, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                std::wstring wl = TrimW(Utf8ToWide(line));
                if (wl.empty() || wl[0] == L'#') continue;
                size_t eq = wl.find(L'=');
                if (eq != std::wstring::npos && eq > 0) {
                    _values[TrimW(wl.substr(0, eq))] = TrimW(wl.substr(eq + 1));
                }
            }
        }
        CloseHandle(h);
    }

    void Save() const {
        std::string out;
        for (const auto& kv : _values) {
            out += WideToUtf8(kv.first) + "=" + WideToUtf8(kv.second) + "\r\n";
        }
        HANDLE h = CreateFileW(_filePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD w = 0;
            WriteFile(h, out.data(), (DWORD)out.size(), &w, nullptr);
            CloseHandle(h);
        }
    }

    std::wstring Get(const std::wstring& key, const std::wstring& defVal) const {
        auto it = _values.find(key);
        return (it != _values.end()) ? it->second : defVal;
    }

    void Set(const std::wstring& key, const std::wstring& val) {
        _values[key] = val;
    }
};

class StartupHelper {
    static constexpr const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
public:
    static bool IsEnabled(const std::wstring& appName) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
        wchar_t buf[MAX_PATH * 2] = {};
        DWORD sz = sizeof(buf);
        LONG res = RegQueryValueExW(hKey, appName.c_str(), nullptr, nullptr, reinterpret_cast<LPBYTE>(buf), &sz);
        RegCloseKey(hKey);
        return (res == ERROR_SUCCESS && wcslen(buf) > 0);
    }

    static void SetEnabled(const std::wstring& appName, const std::wstring& exePath, bool enable) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) return;
        if (enable) {
            std::wstring val = L"\"" + exePath + L"\"";
            RegSetValueExW(hKey, appName.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()), (DWORD)((val.size() + 1) * sizeof(wchar_t)));
        } else {
            RegDeleteValueW(hKey, appName.c_str());
        }
        RegCloseKey(hKey);
    }
};

inline std::vector<uint32_t> GetAllBroadcastIPv4s() {
    std::vector<uint32_t> result;
    ULONG sz = 0;
    GetIpAddrTable(nullptr, &sz, FALSE);
    if (sz > 0) {
        std::vector<uint8_t> buf(sz);
        PMIB_IPADDRTABLE table = reinterpret_cast<PMIB_IPADDRTABLE>(buf.data());
        if (GetIpAddrTable(table, &sz, FALSE) == NO_ERROR) {
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const MIB_IPADDRROW& row = table->table[i];
                if (row.dwAddr == 0 || row.dwMask == 0) continue;
                if (row.dwAddr == htonl(INADDR_LOOPBACK)) continue;
                uint32_t bcast = row.dwAddr | (~row.dwMask);
                if (std::find(result.begin(), result.end(), bcast) == result.end()) {
                    result.push_back(bcast);
                }
            }
        }
    }
    uint32_t globalBcast = INADDR_BROADCAST;
    if (std::find(result.begin(), result.end(), globalBcast) == result.end()) {
        result.push_back(globalBcast);
    }
    return result;
}

inline std::wstring GetExePathW() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::wstring(buf);
}

inline std::string Base64Encode(const std::string& in) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (uint8_t c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(tbl[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(tbl[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

inline std::string Base64Decode(const std::string& in) {
    std::vector<int> T(256, -1);
    const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; i++) T[(uint8_t)tbl[i]] = i;
    std::string out;
    int val = 0, valb = -8;
    for (uint8_t c : in) {
        if (T[c] == -1) break;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back(char((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

} // namespace EduLab
