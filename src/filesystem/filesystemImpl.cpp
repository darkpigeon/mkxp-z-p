//
//  filesystemImpl.cpp
//  Player
//
//  Created by ゾロアーク on 11/21/20.
//

#include <SDL_filesystem.h>

#include "filesystemImpl.h"
#include "util/exception.h"
#include "util/debugwriter.h"

#ifdef __PSP__
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include <fstream>
#include <cstring>

static bool pspIsAbsolute(const std::string &p) {
    if (p.empty()) return false;
    if (p[0] == '/') return true;
    /* PSP device paths like ms0:/..., host0:/..., ef0:/... */
    size_t colon = p.find(':');
    return colon != std::string::npos && colon > 0 && colon < 8;
}

bool filesystemImpl::fileExists(const char *path) {
    if (!path || !*path) return false;
    struct stat st;
    if (stat(path, &st) != 0) return false;
    return !S_ISDIR(st.st_mode);
}

std::string filesystemImpl::contentsOfFileAsString(const char *path) {
    std::string ret;
    try {
        std::ifstream ifs(path, std::ios::binary);
        ret = std::string((std::istreambuf_iterator<char>(ifs)),
                          (std::istreambuf_iterator<char>()));
    } catch (...) {
        throw Exception(Exception::NoFileError, "Failed to read file at %s", path);
    }
    return ret;
}

bool filesystemImpl::setCurrentDirectory(const char *path) {
    if (!path || !*path) return false;
    return chdir(path) == 0;
}

std::string filesystemImpl::getCurrentDirectory() {
    char buf[1024];
    if (getcwd(buf, sizeof(buf)))
        return std::string(buf);
    return std::string(".");
}

std::string filesystemImpl::normalizePath(const char *path, bool, bool absolute) {
    std::string raw(path ? path : "");
    for (size_t i = 0; i < raw.size(); ++i)
        if (raw[i] == '\\') raw[i] = '/';

    if (absolute && !pspIsAbsolute(raw)) {
        std::string cwd = getCurrentDirectory();
        if (!cwd.empty() && cwd.back() != '/') cwd += '/';
        raw = cwd + raw;
    }

    /* Extract optional PSP device prefix like "ms0:/" */
    std::string prefix;
    size_t start = 0;
    size_t colon = raw.find(':');
    if (colon != std::string::npos && colon > 0 && colon < 8) {
        start = colon + 1;
        while (start < raw.size() && raw[start] == '/') start++;
        prefix = raw.substr(0, colon + 1) + "/";
    } else if (!raw.empty() && raw[0] == '/') {
        prefix = "/";
        while (start < raw.size() && raw[start] == '/') start++;
    }

    std::vector<std::string> parts;
    size_t i = start;
    while (i < raw.size()) {
        size_t next = raw.find('/', i);
        std::string seg = (next == std::string::npos) ? raw.substr(i) : raw.substr(i, next - i);
        if (!seg.empty() && seg != ".") {
            if (seg == "..") {
                if (!parts.empty() && parts.back() != "..")
                    parts.pop_back();
                else if (prefix.empty())
                    parts.push_back("..");
            } else {
                parts.push_back(seg);
            }
        }
        if (next == std::string::npos) break;
        i = next + 1;
    }

    std::string ret = prefix;
    for (size_t k = 0; k < parts.size(); ++k) {
        if (k > 0) ret += '/';
        ret += parts[k];
    }
    if (ret.empty()) ret = ".";
    return ret;
}

std::string filesystemImpl::getDefaultGameRoot() {
    char *p = SDL_GetBasePath();
    if (!p) return getCurrentDirectory();
    std::string ret(p);
    SDL_free(p);
    return ret;
}
#else
#ifdef MKXPZ_EXP_FS
#include <experimental/filesystem>
namespace fs = std::experimental::filesystem;
#else
#include "ghc/filesystem.hpp"
namespace fs = ghc::filesystem;
#endif

#include <fstream>

// https://stackoverflow.com/questions/12774207/fastest-way-to-check-if-a-file-exist-using-standard-c-c11-c
bool filesystemImpl::fileExists(const char *path) {
    fs::path stdPath(path);
    return (fs::exists(stdPath) && !fs::is_directory(stdPath));
}


// https://stackoverflow.com/questions/2912520/read-file-contents-into-a-string-in-c
std::string filesystemImpl::contentsOfFileAsString(const char *path) {
    std::string ret;
    try {
        std::ifstream ifs(path);
        ret = std::string ( (std::istreambuf_iterator<char>(ifs) ),
                       (std::istreambuf_iterator<char>()    ) );
    } catch (...) {
        throw Exception(Exception::NoFileError, "Failed to read file at %s", path);
    }

    return ret;
}

// chdir and getcwd do not support unicode on Windows
bool filesystemImpl::setCurrentDirectory(const char *path) {
    fs::path stdPath(path);
    fs::current_path(stdPath);
    bool ret;

    try {
        ret = fs::equivalent(fs::current_path(), stdPath);
    } catch (...) {
        Debug() << "Failed to check current path." << path;
        ret = false;
    }
    return ret;
}

std::string filesystemImpl::getCurrentDirectory() {
    std::string ret;
    try {
        ret = std::string(fs::current_path().string());
    } catch (...) {
        throw Exception(Exception::MKXPError, "Failed to retrieve current path");
    }
    return ret;
}


std::string filesystemImpl::normalizePath(const char *path, bool preferred, bool absolute) {
    fs::path stdPath(path);
    
    if (!stdPath.is_absolute() && absolute)
        stdPath = fs::current_path() / stdPath;

    stdPath = stdPath.lexically_normal();
    std::string ret(stdPath);
    for (size_t i = 0; i < ret.length(); i++) {
        char sep;
        char sep_alt;
#ifdef __WIN32__
        if (preferred) {
            sep = '\\';
            sep_alt = '/';
        }
        else
#endif
        {
            sep = '/';
            sep_alt = '\\';
        }
        
        if (ret[i] == sep_alt)
            ret[i] = sep;
    }
    return ret;
}

std::string filesystemImpl::getDefaultGameRoot() {
    char *p = SDL_GetBasePath();
    if (!p)
        return std::string("./");
    std::string ret(p);
    SDL_free(p);
    return ret;
}
#endif /* __PSP__ */
