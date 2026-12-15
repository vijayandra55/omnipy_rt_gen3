// SPDX-License-Identifier: MIT
// Lightweight INI file reader/writer for cli_jtag.

#include "ini_file.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>

std::string CIniFile::trim(const std::string &s)
{
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string CIniFile::toLower(const std::string &s)
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool CIniFile::OpenIniFile(const char *fileName)
{
    m_lines.clear();
    if (!fileName || !*fileName) {
        return false;
    }

    std::ifstream ifs(fileName);
    if (!ifs.is_open()) {
        return false;
    }

    std::string curSection;
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::string stripped = trim(line);

        LineEntry entry;
        entry.raw = line;

        if (stripped.empty() || stripped[0] == '#' || stripped[0] == ';') {
            entry.kind = LineKind::Raw;
        } else if (stripped.front() == '[' && stripped.back() == ']') {
            entry.kind = LineKind::Section;
            curSection = trim(stripped.substr(1, stripped.size() - 2));
            entry.section = curSection;
        } else {
            size_t eq = line.find('=');
            if (eq != std::string::npos) {
                entry.kind = LineKind::KeyValue;
                entry.section = curSection;
                entry.key = trim(line.substr(0, eq));
                entry.value = trim(line.substr(eq + 1));
            } else {
                entry.kind = LineKind::Raw;
            }
        }
        m_lines.push_back(std::move(entry));
    }

    return true;
}

void CIniFile::CloseIniFile()
{
    m_lines.clear();
}

bool CIniFile::WriteIniFile(const char *fileName) const
{
    if (!fileName || !*fileName) {
        return false;
    }

    std::ofstream ofs(fileName);
    if (!ofs.is_open()) {
        return false;
    }

    for (const auto &entry : m_lines) {
        switch (entry.kind) {
            case LineKind::Raw:
                ofs << entry.raw << "\n";
                break;
            case LineKind::Section:
                ofs << "[" << entry.section << "]\n";
                break;
            case LineKind::KeyValue:
                ofs << entry.key << " = " << entry.value << "\n";
                break;
        }
    }
    return ofs.good();
}

const char *CIniFile::ReadString(const char *section, const char *key, const char *defaultVal) const
{
    const char *fallback = defaultVal ? defaultVal : "";
    if (!section || !key) {
        return fallback;
    }

    std::string secLower = toLower(trim(section));
    std::string keyLower = toLower(trim(key));

    for (const auto &entry : m_lines) {
        if (entry.kind == LineKind::KeyValue &&
            toLower(entry.section) == secLower &&
            toLower(entry.key) == keyLower) {
            return entry.value.c_str();
        }
    }
    return fallback;
}

int CIniFile::ReadInt(const char *section, const char *key, int defaultVal) const
{
    const char *val = ReadString(section, key, nullptr);
    if (!val || !*val) {
        return defaultVal;
    }
    char *end = nullptr;
    long parsed = std::strtol(val, &end, 0);
    if (end == val) {
        return defaultVal;
    }
    return static_cast<int>(parsed);
}

bool CIniFile::ReadBool(const char *section, const char *key, bool defaultVal) const
{
    const char *val = ReadString(section, key, nullptr);
    if (!val || !*val) {
        return defaultVal;
    }
    std::string lower = toLower(trim(val));
    if (lower == "1" || lower == "true" || lower == "yes" || lower == "on") {
        return true;
    }
    if (lower == "0" || lower == "false" || lower == "no" || lower == "off") {
        return false;
    }
    return defaultVal;
}

void CIniFile::WriteString(const char *section, const char *key, const char *value)
{
    if (!section || !key) {
        return;
    }

    std::string secStr = trim(section);
    std::string keyStr = trim(key);
    std::string valStr = value ? trim(value) : "";
    std::string secLower = toLower(secStr);
    std::string keyLower = toLower(keyStr);

    size_t insertPos = m_lines.size();
    bool foundSection = false;

    for (size_t i = 0; i < m_lines.size(); ++i) {
        if (m_lines[i].kind == LineKind::Section) {
            if (toLower(m_lines[i].section) == secLower) {
                foundSection = true;
                insertPos = i + 1;
            } else if (foundSection) {
                break;
            }
        } else if (foundSection && m_lines[i].kind == LineKind::KeyValue) {
            if (toLower(m_lines[i].key) == keyLower) {
                m_lines[i].value = valStr;
                m_lines[i].raw = m_lines[i].key + " = " + valStr;
                return;
            }
            insertPos = i + 1;
        }
    }

    LineEntry kv;
    kv.kind = LineKind::KeyValue;
    kv.section = secStr;
    kv.key = keyStr;
    kv.value = valStr;
    kv.raw = keyStr + " = " + valStr;

    if (foundSection) {
        m_lines.insert(m_lines.begin() + static_cast<std::ptrdiff_t>(insertPos), std::move(kv));
    } else {
        if (!m_lines.empty() && !m_lines.back().raw.empty()) {
            LineEntry blank;
            blank.kind = LineKind::Raw;
            m_lines.push_back(std::move(blank));
        }
        LineEntry sec;
        sec.kind = LineKind::Section;
        sec.section = secStr;
        sec.raw = "[" + secStr + "]";
        m_lines.push_back(std::move(sec));
        m_lines.push_back(std::move(kv));
    }
}

void CIniFile::WriteInt(const char *section, const char *key, int value)
{
    WriteString(section, key, std::to_string(value).c_str());
}

void CIniFile::WriteBool(const char *section, const char *key, bool value)
{
    WriteString(section, key, value ? "1" : "0");
}
