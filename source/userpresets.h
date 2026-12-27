// Свои пресеты: текстовые файлы *.drift в папке пользователя.
#pragma once
#include "presets.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <string>

#ifdef _WIN32
#include <filesystem>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace drift {

constexpr const char* kPresetExt = ".drift";

// Имя без пути и расширения.
inline std::string presetNameFromPath (const std::string& path)
{
    const size_t slash = path.find_last_of ("/\\");
    std::string name = slash == std::string::npos ? path : path.substr (slash + 1);
    const std::string ext = kPresetExt;
    if (name.size () > ext.size () && name.compare (name.size () - ext.size (), ext.size (), ext) == 0)
        name.resize (name.size () - ext.size ());
    return name;
}

inline std::string presetFolder ()
{
#ifdef _WIN32
    const wchar_t* base = _wgetenv (L"APPDATA");
    if (!base)
        return {};
    return (std::filesystem::path (base) / "oenes" / "Drift" / "Presets").u8string ();
#else
    const char* home = std::getenv ("HOME");
    if (!home)
        return {};
#ifdef __APPLE__
    return std::string (home) + "/Library/Application Support/oenes/Drift/Presets";
#else
    return std::string (home) + "/.config/oenes/Drift/Presets";
#endif
#endif
}

inline bool makePresetFolder ()
{
    const std::string dir = presetFolder ();
    if (dir.empty ())
        return false;
#ifdef _WIN32
    std::error_code error;
    std::filesystem::create_directories (std::filesystem::u8path (dir), error);
    return !error;
#else
    for (size_t i = 1; i <= dir.size (); ++i)
        if (i == dir.size () || dir[i] == '/')
            mkdir (dir.substr (0, i).c_str (), 0755);
    struct stat info {};
    return stat (dir.c_str (), &info) == 0 && S_ISDIR (info.st_mode);
#endif
}

inline FILE* openFile (const std::string& path, bool write)
{
#ifdef _WIN32
    return _wfopen (std::filesystem::u8path (path).c_str (), write ? L"wb" : L"rb");
#else
    return std::fopen (path.c_str (), write ? "wb" : "rb");
#endif
}

inline std::vector<std::string> userPresetNames ()
{
    std::vector<std::string> names;
    const std::string dir = presetFolder ();
    const std::string ext = kPresetExt;
    const auto add = [&] (const std::string& file) {
        if (file.size () > ext.size () && file.compare (file.size () - ext.size (), ext.size (), ext) == 0)
            names.push_back (presetNameFromPath (file));
    };
#ifdef _WIN32
    std::error_code error;
    for (std::filesystem::directory_iterator it (std::filesystem::u8path (dir), error), end;
         !error && it != end; it.increment (error))
        add (it->path ().filename ().u8string ());
#else
    if (DIR* d = opendir (dir.c_str ()))
    {
        while (dirent* entry = readdir (d))
            add (entry->d_name);
        closedir (d);
    }
#endif
    std::sort (names.begin (), names.end ());
    return names;
}

inline int factoryIndex (const std::string& name)
{
    for (size_t i = 0; i < presets ().size (); ++i)
        if (name == presets ()[i].name)
            return static_cast<int> (i);
    return -1;
}

// Заводские, затем свои.
inline std::vector<std::string> allPresetNames ()
{
    std::vector<std::string> names;
    for (const auto& p : presets ())
        names.push_back (p.name);
    for (const auto& n : userPresetNames ())
        if (factoryIndex (n) < 0)
            names.push_back (n);
    return names;
}

// Громкость и Freeze в пресет не входят.
inline bool inPreset (int id) { return id != kVolume && id != kFreeze; }

inline bool writePreset (const std::string& path, const double* values)
{
    std::ostringstream text;
    text.imbue (std::locale::classic ());
    text.precision (10);
    for (int id = 0; id < kNumParams; ++id)
        if (inPreset (id))
            text << kInfo[id].name << '=' << values[id] << '\n';
    const std::string data = text.str ();
    FILE* f = openFile (path, true);
    if (!f)
        return false;
    const bool ok = std::fwrite (data.data (), 1, data.size (), f) == data.size ();
    return std::fclose (f) == 0 && ok;
}

// Заполняет все значения пресета; false, если такого нет или файл не читается.
inline bool readPreset (const std::string& name, double* values)
{
    const int factory = factoryIndex (name);
    for (int id = 0; id < kNumParams; ++id)
        values[id] = factory >= 0 ? presetValue (factory, id) : kInfo[id].def;
    if (factory >= 0)
        return true;

    FILE* f = openFile (presetFolder () + "/" + name + kPresetExt, false);
    if (!f)
        return false;
    std::string data;
    char chunk[512];
    for (size_t n; data.size () < 65536 && (n = std::fread (chunk, 1, sizeof (chunk), f)) > 0;)
        data.append (chunk, n);
    std::fclose (f);

    bool found = false;
    std::istringstream lines (data);
    for (std::string line; std::getline (lines, line);)
    {
        const size_t eq = line.find ('=');
        if (eq == std::string::npos)
            continue;
        std::istringstream number (line.substr (eq + 1));
        number.imbue (std::locale::classic ());
        double v = 0;
        if (!(number >> v) || !(v >= 0.0 && v <= 1.0))
            continue;
        for (int id = 0; id < kNumParams; ++id)
            if (inPreset (id) && line.compare (0, eq, kInfo[id].name) == 0)
            {
                values[id] = v;
                found = true;
            }
    }
    return found;
}

} // namespace drift
