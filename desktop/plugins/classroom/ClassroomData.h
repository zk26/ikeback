/*
 * ClassroomData.h - roster, per-machine event logs and interest analysis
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

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

class ClassroomConfiguration;

class ClassroomSettings
{
public:
	ClassroomSettings( const QString& dataDirectory, const ClassroomConfiguration& configuration );

	static QJsonObject fromConfiguration( const ClassroomConfiguration& configuration );

	//! Settings that may be sent to a student machine. NEVER contains the bridge
	//! key, the AI API key, or any other teacher-side credential; instead it
	//! carries a boolean telling the worker whether a lesson has been started.
	static QJsonObject forStudents( const QJsonObject& object );

	//! Rewrite a pre-2.3 settings.json (enc:) to the user-bound DPAPI format.
	bool migrateSecrets();

	QString filePath() const { return m_filePath; }
	const QJsonObject& object() const { return m_object; }
	void setObject( const QJsonObject& object ) { m_object = object; }

	bool load();
	bool save() const;

private:
	QString m_filePath;
	QJsonObject m_object;
};

//! One machine's in-flight chunked software list. Chunks from two scans
//! must never be mixed, so every part is tagged with the scan's operationId.
struct ClassroomSoftwareChunkBuffer
{
	QString operationId;
	QMap<int, QString> chunks;
	int chunkCount = 0;
	qint64 updatedAtMs = 0;
};

//! Pure helpers for chunked software-list reassembly. Kept outside the master
//! dialog so they can be unit-tested without widget dependencies.
//! Adds one chunk to `buffers[ip]`. Returns true when a complete set from a
//! single operationId is ready; `completeChunks` then holds index -> json.
//! A new operationId (or chunk 0 of a new scan) drops the previous buffer.
bool classroomAddSoftwareChunk( QMap<QString, ClassroomSoftwareChunkBuffer>& buffers,
							   const QString& ip, const QString& operationId,
							   int chunkIndex, int chunkCount, const QString& json,
							   qint64 nowMs, qint64 timeoutMs,
							   QMap<int, QString>* completeChunks );
//! Drops buffers whose last update is older than `timeoutMs`.
void classroomExpireSoftwareChunks( QMap<QString, ClassroomSoftwareChunkBuffer>& buffers,
									qint64 nowMs, qint64 timeoutMs );


class ClassroomStudent
{
public:
	QString seat;
	QString name;
	QString ip;

	QJsonObject toJson() const;
	static ClassroomStudent fromJson( const QJsonObject& object );
};

class ClassroomClass
{
public:
	QString name;
	QVector<ClassroomStudent> students;

	QJsonObject toJson() const;
	static ClassroomClass fromJson( const QJsonObject& object );
};

//! Outcome of a multi-class table import, so the UI can report what happened
//! instead of silently swallowing rows it could not understand.
struct ClassroomImportReport
{
	int classes = 0;
	int students = 0;
	//! Rows whose seat number already existed in the same class (last one wins).
	int overwritten = 0;
	//! Rows ignored because the same class already had that IP on another seat.
	int ipConflicts = 0;
	QStringList problems;

	void note( const QString& message )
	{
		if( problems.size() < 20 ) { problems.append( message ); }
	}
};

class ClassroomRoster
{
public:
	explicit ClassroomRoster( const QString& dataDirectory );

	QString filePath() const;
	bool load();
	bool save() const;
	void clear();

	const QVector<ClassroomClass>& classes() const { return m_classes; }
	QVector<ClassroomClass>& classes() { return m_classes; }
	QStringList classNames() const;
	ClassroomClass* findClass( const QString& name );
	const ClassroomClass* findClass( const QString& name ) const;
	ClassroomStudent* findStudent( const QString& className, const QString& seat );
	ClassroomStudent* findStudentByIp( const QString& className, const QString& ip );

	QString toJson() const;
	QJsonArray toJsonArray() const;
	//! Parse a complete roster document into temporary state. Invalid JSON or
	//! an unexpected shape returns false and leaves the current classes intact.
	bool fromJson( const QString& json );

	bool importCsv( const QString& fileName, const QString& className, QString* error = nullptr );
	bool exportCsv( const QString& fileName, const QString& className, QString* error = nullptr ) const;

	//! Bulk import from a spreadsheet. A "class" column is optional: without it
	//! every row lands in defaultClassName. Accepts comma/semicolon/tab
	//! separated text, quoted fields, a UTF-8 BOM and GBK-encoded files, so a
	//! plain "save as CSV" from Excel works without any manual conversion.
	bool importTable( const QString& text, const QString& defaultClassName,
					  ClassroomImportReport* report, QString* error = nullptr );
	bool importTableFile( const QString& fileName, const QString& defaultClassName,
						  ClassroomImportReport* report, QString* error = nullptr );

	//! Semicolon separated sample the teacher can open in Excel, fill in and
	//! import again (UTF-8 with BOM so Excel keeps Chinese characters).
	static QByteArray importTemplate();

private:
	QString m_filePath;
	QVector<ClassroomClass> m_classes;
};

class ClassroomEvent
{
public:
	QDateTime timestamp;
	QString sessionId;
	QString className;
	QString seat;
	QString student;
	QString host;
	QString ip;
	QString type;
	QString app;
	QString detail;
	QString category;

	QJsonObject toJson() const;
	static ClassroomEvent fromJson( const QJsonObject& object );
};

class ClassroomLogStore
{
public:
	explicit ClassroomLogStore( const QString& baseDirectory, const QString& scope = QStringLiteral("teacher") );

	QString basePath() const;
	QString eventsPath() const;
	QString machinesPath() const;
	QString studentsPath() const;

	bool append( const ClassroomEvent& event );
	QVector<ClassroomEvent> load( const QDate& from, const QDate& to, const QString& machine = QString{} ) const;
	QStringList machines() const;
	int purgeExpired( int days );

	static bool exportCsv( const QString& fileName, const QVector<ClassroomEvent>& events, QString* error = nullptr );
	static bool exportProfilesCsv( const QString& fileName, const QStringList& header,
								   const QVector<QStringList>& rows, QString* error = nullptr );

	static QString sanitize( const QString& name );
	//! Injective storage key: lossy rewrites of the name get a short hash appended.
	static QString storageKey( const QString& name );

	//! Moves a book file from its pre-5.3.1 lossy key to the injective one.
	static bool migrateStorageKey( const QString& directory, const QString& legacyName,
								   const QString& newName );

	//! In-memory identity/last-activity index so the UI does not reparse every log file on each refresh.
	QMap<QString, QString> identityStates( const QString& className ) const;
	QMap<QString, QDateTime> lastActivities() const;

private:
	static QVector<ClassroomEvent> readDayFile( const QString& fileName );
	static bool writeLine( const QString& fileName, const QByteArray& line );
	void ensureIndex() const;
	void indexEvent( const ClassroomEvent& event ) const;

	QString m_basePath;
	mutable QMutex m_mutex;
	mutable QMap<QString, QString> m_identityStates;
	mutable QMap<QString, QDateTime> m_lastActivities;
	mutable bool m_indexLoaded = false;
	mutable QSet<QString> m_knownDirectories;
};

struct ClassroomInterestCategory
{
	QString name;
	QStringList keywords;
	QString layer;
};

struct ClassroomInterestProfile
{
	QString key;
	QString className;
	QString seat;
	QString student;
	int sessions = 0;
	int events = 0;
	QMap<QString, double> scores;
	QString topCategory;
	QString suggestion;
	double trend = 0.0;
};

class ClassroomInterestAnalyzer
{
public:
	static QString defaultCategoriesJson();
	static QVector<ClassroomInterestCategory> categoriesFromJson( const QString& json );
	static QString categoriesToJson( const QVector<ClassroomInterestCategory>& categories );
	static QString categorize( const QString& text, const QVector<ClassroomInterestCategory>& categories );

	static QVector<ClassroomInterestProfile> analyze( const QVector<ClassroomEvent>& events,
													  const QVector<ClassroomInterestCategory>& categories,
													  int halfLifeDays = 30 );
};
