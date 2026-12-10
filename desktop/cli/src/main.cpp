/*
 * main.cpp - main file for Ikeback CLI
 *
 * Copyright (c) 2017-2026 Tobias Junghans <tobydox@veyon.io>
 *
 * This file is part of Ikeback - https://github.com/zk26/ikeback
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 59 Temple Place - Suite 330,
 * Boston, MA 02111-1307, USA.
 *
 */

#include <QApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QRegularExpression>
#include <QSettings>

#include <openssl/crypto.h>

#include "ConfigCommands.h"
#include "FeatureCommands.h"
#include "Logger.h"
#include "PluginCommands.h"
#include "PluginManager.h"
#include "ServiceControlCommands.h"
#include "ShellCommands.h"


static bool configuredAdminHash( const QByteArray& hash )
{
	static const QRegularExpression validHash( QStringLiteral("^[0-9a-f]{64}$") );
	return hash != QByteArrayLiteral("e86f78a8a3caf0b60d8e74e5942aa6d86dc150cd3c03338aef25b7d2d7e3acc7") &&
			validHash.match( QString::fromLatin1( hash ) ).hasMatch();
}


int main( int argc, char **argv )
{
	IkebackCore::setupApplicationParameters();

	std::unique_ptr<QCoreApplication> app{};

#ifdef Q_OS_LINUX
	// do not create graphical application if DISPLAY is not available
	if( qEnvironmentVariableIsSet( "DISPLAY" ) == false )
	{
		app = std::make_unique<QCoreApplication>(argc, argv);
	}
	else
	{
		app = std::make_unique<QApplication>(argc, argv);
	}
#else
	app = std::make_unique<QApplication>(argc, argv);
#endif

	const auto arguments = QCoreApplication::arguments();

#ifdef Q_OS_WIN
	QSettings machine( QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\ikeback\\Student"),
					   QSettings::Registry64Format );
	const auto expected = machine.value( QStringLiteral("AdminKeyHash") ).toString().trimmed().toLatin1();
	if( arguments.count() == 2 && arguments.at( 1 ) == QLatin1String("--admin-key-hash-configured") )
	{
		return configuredAdminHash( expected ) ? 0 : 1;
	}
	if( arguments.count() == 3 && arguments.at( 1 ) == QLatin1String("--verify-exit-password") )
	{
		// Exit codes are part of the uninstaller contract: 1 = wrong password,
		// 2 = cannot read the password file, 3 = no admin password configured.
		if( configuredAdminHash( expected ) == false ) { return 3; }
		QFile passwordFile( arguments.at( 2 ) );
		if( passwordFile.open( QIODevice::ReadOnly ) == false ) { return 2; }
		const auto bytes = passwordFile.readAll();
		if( bytes.size() % 2 != 0 ) { return 2; }
		const auto password = QString::fromUtf16(
			reinterpret_cast<const char16_t*>( bytes.constData() ), bytes.size() / 2 );
		const auto actual = QCryptographicHash::hash( password.toUtf8(), QCryptographicHash::Sha256 ).toHex();
		if( actual.size() != expected.size() ) { return 1; }
		unsigned char difference = 0;
		for( int index = 0; index < actual.size(); ++index )
		{
			difference = static_cast<unsigned char>( difference | ( actual.at( index ) ^ expected.at( index ) ) );
		}
		return difference == 0 ? 0 : 1;
	}
#endif

	if( arguments.count() == 2 )
	{
		if( arguments.last() == QLatin1String("-v") || arguments.last() == QLatin1String("--version") )
		{
			CommandLineIO::print( IkebackCore::versionString() );
			return 0;
		}
		if( arguments.last() == QLatin1String("about") )
		{
			CommandLineIO::print( QStringLiteral("ikeback: %1 (%2)").arg( IkebackCore::versionString() ).arg( QLatin1String(__DATE__) ) );
			CommandLineIO::print( QStringLiteral("Qt: %1 (built against %2/%3)").
								  arg( QLatin1String(qVersion() ) ).
								  arg( QLatin1String(QT_VERSION_STR) ).
								  arg( QSysInfo::buildAbi() ) );
			CommandLineIO::print( QStringLiteral("OpenSSL: %1").arg( QLatin1String(SSLeay_version(SSLEAY_VERSION)) ) );
			return 0;
		}
	}

	// disable logging at all in order to avoid clobbering
	if( qEnvironmentVariableIsEmpty( Logger::logLevelEnvironmentVariable() ) )
	{
		qputenv( Logger::logLevelEnvironmentVariable(), QByteArray::number( static_cast<int>(Logger::LogLevel::Nothing) ) );
	}

	const auto core = std::make_unique<IkebackCore>(app.get(), IkebackCore::Component::CLI, QStringLiteral("CLI"));
	IkebackCore::pluginManager().registerExtraPluginInterface(new ConfigCommands(core.get()));
	IkebackCore::pluginManager().registerExtraPluginInterface(new FeatureCommands(core.get()));
	IkebackCore::pluginManager().registerExtraPluginInterface(new PluginCommands(core.get()));
	IkebackCore::pluginManager().registerExtraPluginInterface(new ServiceControlCommands(core.get()));
	IkebackCore::pluginManager().registerExtraPluginInterface(new ShellCommands(core.get()));

	QHash<CommandLinePluginInterface *, QObject *> commandLinePluginInterfaces;
	const auto pluginObjects = IkebackCore::pluginManager().pluginObjects();
	for( auto pluginObject : pluginObjects )
	{
		auto commandLinePluginInterface = qobject_cast<CommandLinePluginInterface *>( pluginObject );
		if( commandLinePluginInterface )
		{
			commandLinePluginInterfaces[commandLinePluginInterface] = pluginObject;
		}
	}

	const auto module = arguments.value( 1 );

	for( auto it = commandLinePluginInterfaces.constBegin(), end = commandLinePluginInterfaces.constEnd(); it != end; ++it )
	{
		if( it.key()->commandLineModuleName() == module )
		{
			auto runResult = CommandLinePluginInterface::Unknown;

			if( arguments.count() > 2 )
			{
				const auto handler = QStringLiteral( "handle_%1(QStringList)" ).arg( arguments[2] );
				if( it.value()->metaObject()->indexOfMethod( handler.toUtf8().constData() ) >= 0 )
				{
					QMetaObject::invokeMethod( it.value(),
											   QStringLiteral( "handle_%1" ).arg( arguments[2] ).toUtf8().constData(),
							Qt::DirectConnection,
							Q_RETURN_ARG(CommandLinePluginInterface::RunResult, runResult),
							Q_ARG( QStringList, arguments.mid( 3 ) ) );
				}
				else if( arguments[2] != QLatin1String("help") )
				{
					runResult = CommandLinePluginInterface::InvalidCommand;
				}
			}
			else if( it.value()->metaObject()->indexOfMethod("handle_main()") >= 0 )
			{
				QMetaObject::invokeMethod( it.value(),
										   "handle_main",
										   Qt::DirectConnection,
										   Q_RETURN_ARG(CommandLinePluginInterface::RunResult, runResult) );
			}
			else
			{
				runResult = CommandLinePluginInterface::EmptyCommand;
			}

			const auto printCommands = [=]() {
				auto commands = it.key()->commands();
				std::sort( commands.begin(), commands.end() );

				CommandLineIO::print( IkebackCore::tr( "Available commands:" ) );
				for (const auto& command : std::as_const(commands))
				{
					CommandLineIO::print( QStringLiteral("    %1 - %2").arg( command, it.key()->commandHelp( command ) ) );
				}
			};

			switch( runResult )
			{
			case CommandLinePluginInterface::NoResult:
				return 0;
			case CommandLinePluginInterface::Successful:
				CommandLineIO::print( IkebackCore::tr( "[OK]" ) );
				return 0;
			case CommandLinePluginInterface::Failed:
				CommandLineIO::print( IkebackCore::tr( "[FAIL]" ) );
				return -1;
			case CommandLinePluginInterface::InvalidArguments:
				CommandLineIO::error( IkebackCore::tr( "Invalid arguments given" ) );
				return -1;
			case CommandLinePluginInterface::NotEnoughArguments:
				CommandLineIO::error( IkebackCore::tr( "Not enough arguments given - "
													 "use \"%1 help\" for more information" ).arg( module ) );
				return -1;
			case CommandLinePluginInterface::EmptyCommand:
				CommandLineIO::error(IkebackCore::tr("No command given"));
				printCommands();
				return -1;
			case CommandLinePluginInterface::InvalidCommand:
				CommandLineIO::error(IkebackCore::tr("Invalid command given" ) );
				printCommands();
				return -1;
			case CommandLinePluginInterface::NotLicensed:
				CommandLineIO::error( IkebackCore::tr( "Plugin not licensed" ) );
				return -1;
			case CommandLinePluginInterface::Unknown:
			default:
				CommandLineIO::error(IkebackCore::tr("Unknown command result"));
				return -1;
			}
		}
	}

	int rc = -1;

	if( module == QLatin1String("help") )
	{
		CommandLineIO::print( IkebackCore::tr( "Available modules:" ) );
		rc = 0;
	}
	else
	{
		CommandLineIO::error( IkebackCore::tr( "No module specified or module not found - available modules are:" ) );
	}

	QStringList modulesHelpStrings;
	for( auto it = commandLinePluginInterfaces.constBegin(), end = commandLinePluginInterfaces.constEnd(); it != end; ++it )
	{
		modulesHelpStrings.append( QStringLiteral( "%1 - %2" ).arg( it.key()->commandLineModuleName(),
																	it.key()->commandLineModuleHelp() ) );
	}

	std::sort( modulesHelpStrings.begin(), modulesHelpStrings.end() );
	std::for_each( modulesHelpStrings.begin(), modulesHelpStrings.end(), [](const QString& s) {
		CommandLineIO::print( QStringLiteral( "    " ) + s ); } );

	return rc;
}
