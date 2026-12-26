#pragma once

#include <string>

class fatDrive;

const char *MountedImageError(const std::string &path);
bool ImportFolder(fatDrive &disk, const std::string &folder, std::string &error);
bool ExportFolder(fatDrive &disk, const std::string &folder, std::string &error);
