/*
 * ClassroomSeatOrder.h - persistent custom seat ordering shared by the teacher
 *                        console, the seat grid and the mobile bridge.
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

#include <QtGlobal>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>

namespace Classroom
{

/** One file per class, next to the rest of the ikeback data. */
inline QString seatOrderPath( const QString& className )
{
	const auto base = QStandardPaths::writableLocation( QStandardPaths::AppLocalDataLocation )
					  + QStringLiteral("/ikeback");
	QDir().mkpath( base );
	// Class names come from a CSV; keep only filesystem-safe characters.
	QString safe = className;
	safe.replace( QLatin1Char('/'), QLatin1Char('_') );
	safe.replace( QLatin1Char('\\'), QLatin1Char('_') );
	safe.replace( QLatin1Char(':'), QLatin1Char('_') );
	return base + QStringLiteral("/seat-order-") + safe + QStringLiteral(".json");
}


inline QStringList loadSeatOrder( const QString& className )
{
	if( className.isEmpty() ) { return {}; }

	QFile file( seatOrderPath( className ) );
	if( file.open( QFile::ReadOnly ) == false ) { return {}; }

	const auto document = QJsonDocument::fromJson( file.readAll() );
	if( document.isObject() == false ) { return {}; }

	QStringList order;
	const auto seats = document.object().value( QStringLiteral("seats") ).toArray();
	for( const auto& value : seats )
	{
		const auto seat = value.toString();
		if( seat.isEmpty() == false ) { order.append( seat ); }
	}
	return order;
}


inline void saveSeatOrder( const QString& className, const QStringList& order )
{
	if( className.isEmpty() ) { return; }

	QJsonArray seats;
	for( const auto& seat : order ) { seats.append( seat ); }

	QJsonObject root;
	root.insert( QStringLiteral("className"), className );
	root.insert( QStringLiteral("seats"), seats );

	QSaveFile file( seatOrderPath( className ) );
	if( file.open( QFile::WriteOnly | QFile::Truncate ) )
	{
		const auto data = QJsonDocument( root ).toJson( QJsonDocument::Indented );
		if( file.write( data ) != data.size() || file.commit() == false )
		{
			// A silently lost seat order reappears as "everyone back at the
			// default seat" on the next start - never fail silently here.
			qWarning( "ikeback: could not persist seat order for %s", qPrintable( className ) );
		}
	}
}

} // namespace Classroom
