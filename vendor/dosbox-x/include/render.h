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

#ifndef DOSBOX_RENDER_H
#define DOSBOX_RENDER_H

#include "video.h"

#define RENDER_USE_ADVANCED_SCALERS 0

struct Render_t {
    struct {
        unsigned int count = 0;
        unsigned int max = 1;
    } frameskip;
    bool updating = false;
};

extern Render_t render;
void RENDER_SetSize(Bitu width, Bitu height);
bool RENDER_StartUpdate();
void RENDER_DrawLine(const uint16_t *src);
void RENDER_EndUpdate(bool abort);

#endif
