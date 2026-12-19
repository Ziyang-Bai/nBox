/* Modified for nBOX-X on 2026-12-18. */

/*
 *  Copyright (C) 2002-2021  The DOSBox Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#include "dosbox.h"
#include <cstdarg>

static std::map<std::string, std::string> messages;

void MSG_Add(const char *name, const char *value) {
    messages.try_emplace(name, value);
}

void MSG_Replace(const char *name, const char *value) {
    messages[name] = value;
}

const char *MSG_Get(const char *name) {
    const auto found = messages.find(name);
    return found == messages.end() ? name : found->second.c_str();
}

std::string formatString(const char *format, ...) {
    va_list args;
    va_start(args, format);
    const int length = vsnprintf(nullptr, 0, format, args);
    va_end(args);
    if (length < 0) return {};
    std::string text(length, '\0');
    va_start(args, format);
    vsnprintf(text.data(), text.size() + 1, format, args);
    va_end(args);
    return text;
}
