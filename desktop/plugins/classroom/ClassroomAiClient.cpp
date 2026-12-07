/*
 * ClassroomAiClient.cpp - minimal OpenAI-compatible HTTP chat client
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

#include <algorithm>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QUrl>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include "ClassroomAiClient.h"
#include "ClassroomProtocol.h"


ClassroomAiClient::Settings ClassroomAiClient::Settings::fromJson( const QJsonObject& object, const Settings& fallback )
{
	Settings settings = fallback;
	const auto readString = [&object]( const QString& key, const QString& defaultValue ) {
		return object.contains( key ) ? object.value( key ).toString() : defaultValue;
	};

	settings.enabled = object.contains( Classroom::SettingKey::aiEnabled() ) ?
						   object.value( Classroom::SettingKey::aiEnabled() ).toBool() : fallback.enabled;
	settings.endpoint = readString( Classroom::SettingKey::aiEndpoint(), fallback.endpoint );
	settings.apiKey = readString( Classroom::SettingKey::aiApiKey(), fallback.apiKey );
	settings.model = readString( Classroom::SettingKey::aiModel(), fallback.model );
	settings.systemPrompt = readString( Classroom::SettingKey::aiSystemPrompt(), fallback.systemPrompt );
	settings.timeout = object.contains( Classroom::SettingKey::aiTimeout() ) ?
						   object.value( Classroom::SettingKey::aiTimeout() ).toInt() : fallback.timeout;
	return settings;
}


QJsonObject ClassroomAiClient::Settings::toJson() const
{
	return { { Classroom::SettingKey::aiEnabled(), enabled },
			 { Classroom::SettingKey::aiEndpoint(), endpoint },
			 { Classroom::SettingKey::aiApiKey(), apiKey },
			 { Classroom::SettingKey::aiModel(), model },
			 { Classroom::SettingKey::aiSystemPrompt(), systemPrompt },
			 { Classroom::SettingKey::aiTimeout(), timeout } };
}


bool ClassroomAiClient::m_teacherRequestsEnabled = true;
QList<QPointer<ClassroomAiClient>> ClassroomAiClient::m_activeTeacherRequests;


ClassroomAiClient::ClassroomAiClient( QObject* parent ) :
	QObject( parent ),
	m_network( new QNetworkAccessManager( this ) )
{
}


ClassroomAiClient::~ClassroomAiClient()
{
	m_activeTeacherRequests.removeAll( this );
}


void ClassroomAiClient::setTeacherRequestsEnabled( bool enabled )
{
	m_teacherRequestsEnabled = enabled;
	if( enabled ) { return; }
	const auto active = m_activeTeacherRequests;
	for( const auto& client : active )
	{
		if( client ) { client->abort(); }
	}
	m_activeTeacherRequests.clear();
}


void ClassroomAiClient::setSettings( const Settings& settings )
{
	m_settings = settings;
}


void ClassroomAiClient::setStudentIdentity( const QString& className, const QString& seat, const QString& student )
{
	m_className = sanitizeHeaderValue( className );
	m_seat = sanitizeHeaderValue( seat );
	m_student = sanitizeHeaderValue( student );
}


QString ClassroomAiClient::sanitizeHeaderValue( const QString& value )
{
	auto sanitized = value;
	sanitized.remove( QChar( QLatin1Char('\r') ) );
	sanitized.remove( QChar( QLatin1Char('\n') ) );
	return sanitized.left( 128 );
}


void ClassroomAiClient::deliverReply( bool success, const QString& reply, const QString& phase )
{
	using namespace Classroom;
	const auto normalizedPhase = phase.isEmpty() ? ( success ? AiPhase::done() : AiPhase::failed() ) : phase;
	if( normalizedPhase == AiPhase::queued() || normalizedPhase == AiPhase::running() )
	{
		Q_EMIT phaseChanged( normalizedPhase, reply );
		return;
	}
	// Missing (old peers) and unknown phases retain the legacy terminal behavior.
	Q_EMIT finished( success, reply );
}


void ClassroomAiClient::deliverReply( bool success, const QString& reply )
{
	deliverReply( success, reply, {} );
}


void ClassroomAiClient::abort()
{
	const auto operation = m_reply ? ( m_testing ? 1 : 2 ) : 0;
	auto* reply = m_reply.data();
	m_reply.clear();
	m_testing = false;
	m_activeTeacherRequests.removeAll( this );
	if( reply )
	{
		// Clear m_reply first: abort() can emit finished() synchronously, and the
		// connected lambda must not emit a second terminal result.
		reply->abort();
		reply->deleteLater();
	}
	if( operation == 1 )
	{
		Q_EMIT finished( false, tr( "连接测试已取消。" ) );
	}
	else if( operation == 2 )
	{
		Q_EMIT finished( false, tr( "请求已取消。" ) );
	}
}


void ClassroomAiClient::testConnection()
{
	if( m_proxyMode )
	{
		Q_EMIT finished( false, tr( "代理模式下无法进行连接测试。" ) );
		return;
	}

	const auto endpoint = QUrl( m_settings.endpoint );
	if( endpoint.isEmpty() || endpoint.host().isEmpty() ||
		( endpoint.scheme() != QStringLiteral("http") && endpoint.scheme() != QStringLiteral("https") ) )
	{
		Q_EMIT finished( false, tr( "AI 未配置或地址无效。" ) );
		return;
	}

	abort();
	// Absolute resolution replaces either /chat/completions or
	// /v1/chat/completions with the provider's /health endpoint.
	auto healthUrl = endpoint.resolved( QUrl( QStringLiteral("/health") ) );
	healthUrl.setQuery( QString() );
	healthUrl.setFragment( QString() );

	QNetworkRequest request( healthUrl );
	if( m_settings.apiKey.isEmpty() == false )
	{
		auto authorization = QStringLiteral("Bearer %1" ).arg( m_settings.apiKey );
		authorization.remove( QChar( QLatin1Char('\r') ) );
		authorization.remove( QChar( QLatin1Char('\n') ) );
		request.setRawHeader( QByteArrayLiteral("Authorization"), authorization.toUtf8() );
	}

	m_testing = true;
	m_reply = m_network->get( request );
	if( m_reply == nullptr )
	{
		m_testing = false;
		Q_EMIT finished( false, tr( "无法发送请求。" ) );
		return;
	}

	QTimer::singleShot( std::max( 5, m_settings.timeout ) * 1000, m_reply.data(), [this]() {
		if( m_reply && m_reply->isFinished() == false ) { m_reply->abort(); }
	} );

	connect( m_reply.data(), &QNetworkReply::finished, this, [this]() {
		auto* reply = m_reply.data();
		if( reply == nullptr ) { return; }
		const auto error = reply->error();
		const auto status = reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
		reply->deleteLater();
		m_reply.clear();
		m_testing = false;

		if( error != QNetworkReply::NoError )
		{
			Q_EMIT finished( false, tr( "AI 健康检查失败：%1" ).arg( reply->errorString() ) );
			return;
		}
		if( status < 200 || status >= 300 )
		{
			Q_EMIT finished( false, tr( "AI 健康检查失败：HTTP %1。" ).arg( status ) );
			return;
		}
		Q_EMIT finished( true, tr( "HTTP %1" ).arg( status ) );
	} );
}


void ClassroomAiClient::chat( const QVariantList& history, const QString& prompt )
{
	if( m_proxyMode )
	{
		// The teacher machine owns the API key. Forward only the prompt and
		// the short chat history over Ikeback's existing feature channel.
		if( m_settings.enabled == false || prompt.trimmed().isEmpty() )
		{
			Q_EMIT finished( false, tr( "AI 未启用或消息为空。" ) );
			return;
		}
		Q_EMIT promptRequested( prompt.left( 4000 ), history );
		return;
	}

	if( m_teacherRequestsEnabled == false || m_settings.enabled == false ||
		m_settings.endpoint.isEmpty() || prompt.trimmed().isEmpty() )
	{
		Q_EMIT finished( false, tr( "AI 未启用、未配置或消息为空。" ) );
		return;
	}

	abort();

	QJsonArray messages;
	if( m_settings.systemPrompt.trimmed().isEmpty() == false )
	{
		messages.append( QJsonObject{ { QStringLiteral("role"), QStringLiteral("system") },
									  { QStringLiteral("content"), m_settings.systemPrompt } } );
	}
	for( const auto& item : history )
	{
		const auto entry = item.toMap();
		const auto role = entry.value( QStringLiteral("role") ).toString();
		const auto content = entry.value( QStringLiteral("content") ).toString();
		if( ( role == QStringLiteral("user") || role == QStringLiteral("assistant") ) && content.isEmpty() == false )
		{
			messages.append( QJsonObject{ { QStringLiteral("role"), role }, { QStringLiteral("content"), content } } );
		}
	}
	messages.append( QJsonObject{ { QStringLiteral("role"), QStringLiteral("user") },
								  { QStringLiteral("content"), prompt } } );

	QJsonObject payload{ { QStringLiteral("model"), m_settings.model },
						 { QStringLiteral("messages"), messages },
						 { QStringLiteral("stream"), false } };

	QNetworkRequest request{ QUrl( m_settings.endpoint ) };
	request.setHeader( QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json") );
	if( m_settings.apiKey.isEmpty() == false )
	{
		auto authorization = QStringLiteral("Bearer %1" ).arg( m_settings.apiKey );
		authorization.remove( QChar( QLatin1Char('\r') ) );
		authorization.remove( QChar( QLatin1Char('\n') ) );
		request.setRawHeader( QByteArrayLiteral("Authorization"), authorization.toUtf8() );
	}
	request.setRawHeader( QByteArrayLiteral("X-Ikeback-Class"), m_className.toUtf8() );
	request.setRawHeader( QByteArrayLiteral("X-Ikeback-Seat"), m_seat.toUtf8() );
	request.setRawHeader( QByteArrayLiteral("X-Ikeback-Student"), m_student.toUtf8() );

	m_activeTeacherRequests.append( this );
	m_reply = m_network->post( request, QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
	if( m_reply == nullptr )
	{
		m_activeTeacherRequests.removeAll( this );
		Q_EMIT finished( false, tr( "无法发送请求。" ) );
		return;
	}

	QTimer::singleShot( std::max( 5, m_settings.timeout ) * 1000, m_reply.data(), [this]() {
		if( m_reply && m_reply->isFinished() == false )
		{
			m_reply->abort();
		}
	} );

	connect( m_reply.data(), &QNetworkReply::finished, this, [this]() {
		auto* reply = m_reply.data();
		if( reply == nullptr ) { return; }

		const auto data = reply->readAll();
		const auto error = reply->error();
		reply->deleteLater();
		m_reply.clear();
		m_activeTeacherRequests.removeAll( this );

		if( error != QNetworkReply::NoError )
		{
			Q_EMIT finished( false, tr( "AI 请求失败：%1" ).arg( reply->errorString() ) );
			return;
		}

		const auto document = QJsonDocument::fromJson( data );
		const auto object = document.object();
		QString answer;
		const auto choices = object.value( QStringLiteral("choices") ).toArray();
		if( choices.isEmpty() == false )
		{
			answer = choices.first().toObject().value( QStringLiteral("message") ).toObject().
					 value( QStringLiteral("content") ).toString();
			if( answer.isEmpty() )
			{
				answer = choices.first().toObject().value( QStringLiteral("text") ).toString();
			}
		}
		if( answer.isEmpty() ) { answer = object.value( QStringLiteral("message") ).toObject().value( QStringLiteral("content") ).toString(); }
		if( answer.isEmpty() ) { answer = object.value( QStringLiteral("response") ).toString(); }
		if( answer.isEmpty() ) { answer = object.value( QStringLiteral("content") ).toString(); }

		if( answer.isEmpty() )
		{
			Q_EMIT finished( false, tr( "AI 服务返回了意外的响应。" ) );
			return;
		}

		Q_EMIT finished( true, answer.trimmed() );
	} );
}
