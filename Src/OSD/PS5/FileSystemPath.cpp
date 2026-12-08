/*
 * Supermodel PS5 port: file system layout.
 *
 * Everything lives under /data/supermodel (override with SUPERMODEL_ROOT):
 *   config/ Supermodel.ini, Games.xml, Music.xml
 *   roms/   your own ROM sets (e.g. scud.zip)
 *   nvram/ saves/ screenshots/ log/ assets/ analysis/
 * (all lowercase: PS5Main.cpp moves an older build's Config, ROMs... there)
 */
#include "FileSystemPath.h"
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>

namespace FileSystemPath
{
    static std::string Root()
    {
        const char *root = std::getenv("SUPERMODEL_ROOT");
        return (root && *root) ? std::string(root) : std::string("/data/supermodel");
    }

    bool PathExists(std::string fileSystemPath)
    {
        struct stat pathInfo;
        return stat(fileSystemPath.c_str(), &pathInfo) == 0 && S_ISDIR(pathInfo.st_mode);
    }

    int MakeDir(std::string dir)
    {
        if (!PathExists(dir))
            return mkdir(dir.c_str(), 0777);
        return 0;
    }

    std::string GetPath(PathType pathType)
    {
        const char *name = "";
        switch (pathType)
        {
        case Analysis:    name = "analysis"; break;
        case Config:      name = "config"; break;
        case Log:         name = "log"; break;
        case NVRAM:       name = "nvram"; break;
        case Saves:       name = "saves"; break;
        case Screenshots: name = "screenshots"; break;
        case ROMs:        name = "roms"; break;
        case Assets:      name = "assets"; break;
        }
        std::string root = Root();
        MakeDir(root);
        std::string path = root + "/" + name;
        MakeDir(path);
        return path + "/";
    }
}
