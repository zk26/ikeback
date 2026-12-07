/*
 * ClassroomAiClient.h - minimal OpenAI-compatible HTTP chat client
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

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QList>
#include <QString>
#include <QVariantList>

class QNetworkAccessManager;
class QNetworkReply;

class ClassroomAiClient : public QObject
{
	Q_OBJECT
public:
	struct Settings
	{
		bool enabled = true;
		QString endpoint;
		QString apiKey;
		QString model;
		QString systemPrompt;
		int timeout = 300;

		static Settings fromJson( const QJsonObject& object, const Settings& fallback );
		QJsonObject toJson() const;
	};

	explicit ClassroomAiClient( QObject* parent = nullptr );
	~ClassroomAiClient() override;

	void setSettings( const Settings& settings );
	const Settings& settings() const { return m_settings; }
	//! Per-request student identity forwarded to the provider as raw headers.
	void setStudentIdentity( const QString& className, const QString& seat, const QString& student );

	//! Student machines run in proxy mode: no endpoint, no API key, no outbound
	//! model traffic. They emit promptRequested and wait for deliverReply().
	void setProxyMode( bool enabled ) { m_proxyMode = enabled; }
	bool proxyMode() const { return m_proxyMode; }

	//! Process-local gate for teacher-side proxied chat requests. Disabling it
	//! rejects future requests and aborts every in-flight provider request.
	static void setTeacherRequestsEnabled( bool enabled );
	static bool teacherRequestsEnabled() { return m_teacherRequestsEnabled; }

	void deliverReply( bool success, const QString& reply, const QString& phase );
	void deliverReply( bool success, const QString& reply );

	void chat( const QVariantList& history, const QString& prompt );
	//! Tests the configured provider with GET /health, without sending a chat
	//! completion or parsing a chat response. Uses the configured auth/timeout.
	void testConnection();
	void abort();

	//! Removes CR/LF and caps identity values before they become raw headers.
	static QString sanitizeHeaderValue( const QString& value );

Q_SIGNALS:
	void finished( bool success, const QString& reply );
	//! Nonterminal proxy updates are separate from finished so existing chat
	//! history and Send-button handling remain terminal-only.
	void phaseChanged( const QString& phase, const QString& message );
	void promptRequested( const QString& prompt, const QVariantList& history );

private:
	static bool m_teacherRequestsEnabled;
	static QList<QPointer<ClassroomAiClient>> m_activeTeacherRequests;

	Settings m_settings;
	QNetworkAccessManager* m_network = nullptr;
	QPointer<QNetworkReply> m_reply;
	QString m_className;
	QString m_seat;
	QString m_student;
	bool m_proxyMode = false;
	bool m_testing = false;
};
