/*
 * Supermodel PS5 port: file system layout.
 *
 * Everything lives under /data/supermodel (override with SUPERMODEL_ROOT):
 *   Config/ Supermodel.ini, Games.xml, Music.xml
 *   ROMs/   your own ROM sets (e.g. scud.zip)
 *   NVRAM/ Saves/ Screenshots/ Log/ Assets/ Analysis/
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
        case Analysis:    name = "Analysis"; break;
        case Config:      name = "Config"; break;
        case Log:         name = "Log"; break;
        case NVRAM:       name = "NVRAM"; break;
        case Saves:       name = "Saves"; break;
        case Screenshots: name = "Screenshots"; break;
        case ROMs:        name = "ROMs"; break;
        case Assets:      name = "Assets"; break;
        }
        std::string root = Root();
        MakeDir(root);
        std::string path = root + "/" + name;
        MakeDir(path);
        return path + "/";
    }
}
