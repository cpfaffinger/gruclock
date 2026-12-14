// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GeekMagic Open Firmware
 * Copyright (C) 2026 Times-Z
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef API_H
#define API_H

#include <ArduinoJson.h>
#include "web/Webserver.h"

void setCorsHeaders(Webserver* webserver);
void registerApiEndpoints(Webserver* webserver);

// GruClock
auto requireBearerToken(Webserver* webserver) -> bool;  // 401 + false if protection is on and token is wrong
auto bearerTokenMatches(Webserver* webserver) -> bool;  // token header matches (ignores the on/off switch)
void registerGruClockApi(Webserver* webserver);
// Validate and apply a partial clock configuration (the fields of POST /api/v1/clock/config) and save it. Nothing is
// applied when a field is invalid. Returns 200, 400 (invalid, message in error) or 500 (saving failed). A remoteRev
// other than 0 is stored with it (revision of a change sent by the call-home portal, see CallHome.h).
auto applyClockConfig(JsonVariantConst in, String& error, uint32_t remoteRev = 0) -> int;
void handleOtaUpload(Webserver* webserver, int mode);
void handleOtaFinished(Webserver* webserver);
void handleReboot(Webserver* webserver);
void handleOtaStatus(Webserver* webserver);
void handleOtaCancel(Webserver* webserver);

void handleGifUpload(Webserver* webserver);
void handleListGifs(Webserver* webserver);
void handlePlayGif(Webserver* webserver);
void handleStopGif(Webserver* webserver);

void handleWifiScan(Webserver* webserver);
void handleWifiConnect(Webserver* webserver);
void handleWifiStatus(Webserver* webserver);

void handleNtpSync(Webserver* webserver);
void handleNtpStatus(Webserver* webserver);
void handleNtpConfigGet(Webserver* webserver);
void handleNtpConfigSet(Webserver* webserver);
void handleDisplayRotationGet(Webserver* webserver);
void handleDisplayRotationSet(Webserver* webserver);

void handleTokenCheck(Webserver* webserver);
void handleTokenSave(Webserver* webserver);

void handleLogsGet(Webserver* webserver);
void handleLogsDownload(Webserver* webserver);
void handleLogsClear(Webserver* webserver);

#endif  // API_H
