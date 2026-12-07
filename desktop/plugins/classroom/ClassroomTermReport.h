/*
 * ClassroomTermReport.h - end of term class report matching the teacher's spreadsheet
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

#include <QByteArray>
#include <QDate>
#include <QString>

class ClassroomRoster;
class ClassroomScoreBook;

class ClassroomTermReport
{
public:
	struct Options
	{
		QString className;
		QString term;
		QDate from;
		QDate to;
		bool includeRules = false;
		bool attendanceColumn = true;
		//! Append a per-entry detail worksheet to the .xls export.
		bool includeDetails = true;
	};

	static QByteArray toSpreadsheetMl( const ClassroomRoster& roster,
									   const ClassroomScoreBook& book,
									   const Options& options );
	static QByteArray toCsv( const ClassroomRoster& roster,
							 const ClassroomScoreBook& book,
							 const Options& options );
	//! Every single +/- entry with time, lesson, seat, name, delta, reason and author.
	static QByteArray toDetailsCsv( const ClassroomScoreBook& book, const Options& options );

	static bool exportXls( const QString& fileName, const ClassroomRoster& roster,
						   const ClassroomScoreBook& book, const Options& options,
						   QString* error = nullptr );
};
