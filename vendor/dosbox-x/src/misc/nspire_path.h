/* Modified for nBOX-X on 2026-12-23. */
#pragma once

#include <string>
#include <strings.h>

inline std::string NspireDocumentPath(std::string path) {
    if (!path.empty() && (path.size() < 4 || strcasecmp(path.c_str() + path.size() - 4, ".tns")))
        path += ".tns";
    return path;
}
