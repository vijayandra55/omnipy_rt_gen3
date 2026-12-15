// SPDX-License-Identifier: MIT
// Lightweight INI file reader/writer for cli_jtag.

#ifndef INIFILE_H
#define INIFILE_H

#include <string>
#include <vector>

class CIniFile {
public:
    CIniFile() = default;
    ~CIniFile() = default;

    bool OpenIniFile(const char *fileName);
    void CloseIniFile();
    bool WriteIniFile(const char *fileName) const;

    const char *ReadString(const char *section, const char *key, const char *defaultVal) const;
    int ReadInt(const char *section, const char *key, int defaultVal) const;
    bool ReadBool(const char *section, const char *key, bool defaultVal) const;

    void WriteString(const char *section, const char *key, const char *value);
    void WriteInt(const char *section, const char *key, int value);
    void WriteBool(const char *section, const char *key, bool value);

private:
    enum class LineKind {
        Raw,
        Section,
        KeyValue
    };

    struct LineEntry {
        LineKind kind = LineKind::Raw;
        std::string raw;
        std::string section;
        std::string key;
        std::string value;
    };

    static std::string trim(const std::string &s);
    static std::string toLower(const std::string &s);

    std::vector<LineEntry> m_lines;
};

#endif // INIFILE_H
