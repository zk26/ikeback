/*
 * ClassroomScore.h - lesson based scoring with rich text details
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

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

struct ClassroomScoreLesson
{
	QString id;
	QDate date;
	QString topic;
	QDateTime startedAt;
	QDateTime finishedAt;
	QString subject;
	QStringList activeTools;

	QJsonObject toJson() const;
	static ClassroomScoreLesson fromJson( const QJsonObject& object );
};

struct ClassroomScoreEntry
{
	QString id;
	QDateTime timestamp;
	QString lessonId;
	QString className;
	QString seat;
	QString student;
	int delta = 0;
	QString label;
	QString richText;
	QString author;

	QJsonObject toJson() const;
	static ClassroomScoreEntry fromJson( const QJsonObject& object );
};

struct ClassroomAttendance
{
	enum Status
	{
		Present = 0,
		Absent = 1,
		Late = 2,
		Leave = 3,
		Custom = 4
	};

	QString lessonId;
	QString className;
	QString seat;
	QString student;
	int status = Absent;
	QString reason;
	QString author;
	QDateTime checkInTime;
	QDateTime updated;

	QJsonObject toJson() const;
	static ClassroomAttendance fromJson( const QJsonObject& object );
};

struct ClassroomScoreRules
{
	bool published = false;
	int baseScore = 100;
	QString html;
	QDateTime updated;
	QVector<QPair<QString, int>> quickActions;
	QString levelSchemeName = QStringLiteral("默认课堂等级");
	QVector<QPair<int, QString>> levels;

	QJsonObject toJson() const;
	static ClassroomScoreRules fromJson( const QJsonObject& object );
};

class ClassroomScoreBook
{
public:
	explicit ClassroomScoreBook( const QString& dataDirectory );

	QString filePath( const QString& className ) const;
	void migrateLegacyFile( const QString& className ) const;
	bool load( const QString& className );
	bool save() const;

	const QString& className() const { return m_className; }
	const QVector<ClassroomScoreLesson>& lessons() const { return m_lessons; }
	const QVector<ClassroomScoreEntry>& entries() const { return m_entries; }
	const QVector<ClassroomAttendance>& attendance() const { return m_attendance; }
	const ClassroomScoreRules& rules() const { return m_rules; }

	QVector<ClassroomScoreLesson> activeLessons() const;
	bool finishLesson( const QString& lessonId );
	bool setActiveTools( const QString& lessonId, const QStringList& ids );

	bool setRules( const ClassroomScoreRules& rules );
	QString ensureLesson( const QDate& date, const QString& topic );
	bool addEntry( const ClassroomScoreEntry& entry );
	bool removeEntry( const QString& entryId );
	bool setAttendance( const ClassroomAttendance& attendance );
	ClassroomAttendance attendanceFor( const QString& lessonId, const QString& seat ) const;
	QString attendanceText( const QString& lessonId, const QString& seat ) const;
	QString levelName( int score ) const;
	static QVector<QPair<int, QString>> defaultLevels();

	int total( const QString& seat, const QString& upToLessonId = QString{} ) const;
	QVector<ClassroomScoreEntry> entriesForCell( const QString& lessonId, const QString& seat ) const;
	QVector<ClassroomScoreEntry> entriesForStudent( const QString& seat ) const;

	QString studentHtml( const QString& seat, const QString& student ) const;
	QJsonObject syncSnapshot() const;
	//! Teacher-side full replace. Never call this with a phone-supplied body.
	bool applySnapshot( const QJsonObject& snapshot );
	//! Phone-side append: only new, well-formed entries are accepted; rules,
	//! lessons and existing entries are never modified or removed.
	bool appendSnapshot( const QJsonObject& snapshot );

	static QString inlineImages( const QString& html, const QString& dataDirectory );
	static QString xmlEscape( const QString& text );

private:
	QString m_basePath;
	QString m_className;
	QVector<ClassroomScoreLesson> m_lessons;
	QVector<ClassroomScoreEntry> m_entries;
	QVector<ClassroomAttendance> m_attendance;
	ClassroomScoreRules m_rules;
	mutable bool m_persisted{false};
};
