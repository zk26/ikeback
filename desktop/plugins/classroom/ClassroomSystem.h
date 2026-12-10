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
#include <QStringList>
#include <QVector>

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

	//! One entry of the Windows "Apps & features" list, read from the registry.
	struct InstalledSoftware
	{
		//! "<registry root>|<subkey>"; the only handle the teacher may send back.
		QString id;
		QString name;
		QString version;
		QString publisher;
		QString installLocation;
		//! True when the entry can be removed without any confirmation dialog.
		bool silent = false;
	};

	static UwfState uwfState();
	static bool setUwfFilter( bool enabled );
	static bool restartSystem();

	static bool setMute( bool muted );
	static bool setInternetBlock( bool blocked, const QString& teacherIp );
	static bool createDesktopShortcut( const QString& name, const QString& target,
									   const QString& arguments, const QString& workingDirectory );

	//! Enumerates the installed programs of this machine. Never includes the
	//! classroom client itself: removing it would drop the machine off the
	//! teacher's console in the middle of the operation.
	static QVector<InstalledSoftware> installedSoftware();
	//! Rebuilds the uninstaller command line of `id` from this machine's own
	//! registry, so a teacher message can never carry an arbitrary command.
	static bool softwareUninstallCommand( const QString& id, QString* program, QStringList* arguments,
										  QString* displayName, QString* error );

	static QString lastError();
};
