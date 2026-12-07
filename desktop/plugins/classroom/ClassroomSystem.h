/*
 * ClassroomSystem.h - UWF, audio, InternetGuard and software deployment helpers
 *
 * Uses only signed Windows built-in executables and public user-mode APIs so
 * that Windows Defender does not flag the plugin.
 *
 * This file is part of the Ikeback classroom modification.
 * Copyright (c) 2026 zk26
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 */

#pragma once

#include <QString>

class ClassroomSystem
{
public:
	struct UwfState
	{
		bool supported = false;
		bool currentEnabled = false;
		bool nextEnabled = false;
		bool pendingReboot = false;
		QString raw;
	};

	static UwfState uwfState();
	static bool setUwfFilter( bool enabled );
	static bool restartSystem();

	static bool setMute( bool muted );
	static bool setInternetBlock( bool blocked, const QString& teacherIp );
	static QString softwareInstallCommand( const QString& packagePath );
	static bool createDesktopShortcut( const QString& name, const QString& target,
									   const QString& arguments, const QString& workingDirectory );

	static QString lastError();
};
