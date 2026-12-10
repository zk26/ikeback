/*
 * IkebackCore.cpp - implementation of Ikeback Core
 *
 * Copyright (c) 2006-2026 Tobias Junghans <tobydox@veyon.io>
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

#include <ikebackconfig.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QGroupBox>
#include <QJsonDocument>
#include <QLabel>
#include <QLibraryInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStyleFactory>
#include <QStyleHints>
#include <QSysInfo>
#include <QToolTip>

#include "BuiltinFeatures.h"
#include "FeatureManager.h"
#include "Filesystem.h"
#include "HostAddress.h"
#include "Logger.h"
#include "NetworkObjectDirectoryManager.h"
#include "PasswordDialog.h"
#include "PlatformPluginManager.h"
#include "PlatformCoreFunctions.h"
#include "PlatformSessionFunctions.h"
#include "PluginManager.h"
#include "TranslationLoader.h"
#include "UserGroupsBackendManager.h"
#include "IkebackConfiguration.h"
#include "VncConnection.h"


IkebackCore* IkebackCore::s_instance = nullptr;


IkebackCore::IkebackCore( QCoreApplication* application, Component component, const QString& appComponentName ) :
	QObject( application ),
	m_filesystem( new Filesystem ),
	m_config( nullptr ),
	m_logger( nullptr ),
	m_authenticationCredentials( nullptr ),
	m_cryptoCore( nullptr ),
	m_pluginManager( nullptr ),
	m_platformPluginManager( nullptr ),
	m_platformPlugin( nullptr ),
	m_builtinFeatures( nullptr ),
	m_userGroupsBackendManager( nullptr ),
	m_networkObjectDirectoryManager( nullptr ),
	m_component( component ),
	m_debugging( false )
{
	Q_ASSERT( application != nullptr );

	s_instance = this;

	initPlatformPlugin();

	initConfiguration();

	initSession();

	initLogging( appComponentName );

	initLocaleAndTranslation();

	initUi();

	initCryptoCore();

	initAuthenticationCredentials();

	initPlugins();

	initManagers();

	initFeatures();

	initSystemInfo();

	Q_EMIT initialized(); // clazy:exclude=incorrect-emit
}



IkebackCore::~IkebackCore()
{
	vDebug();

	delete m_featureManager;
	m_featureManager = nullptr;

	delete m_builtinFeatures;
	m_builtinFeatures = nullptr;

	delete m_userGroupsBackendManager;
	m_userGroupsBackendManager = nullptr;

	delete m_authenticationCredentials;
	m_authenticationCredentials = nullptr;

	delete m_logger;
	m_logger = nullptr;

	delete m_platformPluginManager;
	m_platformPluginManager = nullptr;

	delete m_pluginManager;
	m_pluginManager = nullptr;

	delete m_config;
	m_config = nullptr;

	delete m_filesystem;
	m_filesystem = nullptr;

	delete m_cryptoCore;
	m_cryptoCore = nullptr;

	s_instance = nullptr;
}



IkebackCore* IkebackCore::instance()
{
	return s_instance;
}



QString IkebackCore::versionString()
{
	return QStringLiteral( IKEBACK_VERSION );
}



QString IkebackCore::pluginDir()
{
	return QStringLiteral( IKEBACK_PLUGIN_DIR );
}



QString IkebackCore::translationsDirectory()
{
	return QCoreApplication::applicationDirPath() + QDir::separator() + QStringLiteral(IKEBACK_TRANSLATIONS_DIR);
}



QString IkebackCore::qtTranslationsDirectory()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	const auto path = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#else
	const auto path = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#endif
	if( QDir{path}.exists() )
	{
		return path;
	}

	return translationsDirectory();
}



QString IkebackCore::executableSuffix()
{
	return QStringLiteral( IKEBACK_EXECUTABLE_SUFFIX ); // clazy:exclude=empty-qstringliteral
}



QString IkebackCore::sharedLibrarySuffix()
{
	return QStringLiteral( IKEBACK_SHARED_LIBRARY_SUFFIX );
}



QString IkebackCore::applicationsDirectory()
{
	return QStringLiteral(CMAKE_INSTALL_PREFIX "/share/applications");

}



QString IkebackCore::sessionIdEnvironmentVariable()
{
	return QStringLiteral("IKEBACK_SESSION_ID");
}



void IkebackCore::setupApplicationParameters()
{
	// ikeback 2.0: all user-visible application identifiers are English and
	// ikeback-branded. The on-disk data directories in
	// WindowsFilesystemFunctions intentionally keep their legacy `Ikeback` name so
	// existing authentication keys and classroom data survive the 2.0 upgrade.
	QCoreApplication::setOrganizationName( QStringLiteral( "ikeback" ) );
	QCoreApplication::setOrganizationDomain( QStringLiteral( "github.com/zk26/ikeback" ) );
	QCoreApplication::setApplicationName( QStringLiteral( "ikeback" ) );

	QCoreApplication::setAttribute( Qt::AA_ShareOpenGLContexts );

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	QApplication::setAttribute( Qt::AA_UseHighDpiPixmaps );
#endif
}



bool IkebackCore::initAuthentication()
{
	switch( config().authenticationMethod() )
	{
	case AuthenticationMethod::LogonAuthentication: return initLogonAuthentication();
	case AuthenticationMethod::KeyFileAuthentication: return initKeyFileAuthentication();
	}

	return false;
}



bool IkebackCore::useDarkMode()
{
	const auto colorScheme = config().uiColorScheme();

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
	if (colorScheme == UiColorScheme::System &&
		QGuiApplication::styleHints() &&
		QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark)
	{
		return true;
	}
#endif

	if (colorScheme == UiColorScheme::Dark)
	{
		return true;
	}

	return false;
}



bool IkebackCore::isDebugging()
{
	return s_instance && s_instance->m_debugging;
}



QByteArray IkebackCore::shortenFuncinfo( const QByteArray& info )
{
	const auto funcinfo = cleanupFuncinfo( info );

	if( isDebugging() )
	{
		return funcinfo + QByteArrayLiteral( "():" );
	}

	return funcinfo.split( ':' ).first() + QByteArrayLiteral(":");
}



// taken from qtbase/src/corelib/global/qlogging.cpp

QByteArray IkebackCore::cleanupFuncinfo( QByteArray info )
{
	// Strip the function info down to the base function name
	// note that this throws away the template definitions,
	// the parameter types (overloads) and any const/volatile qualifiers.

	if (info.isEmpty())
		return info;

	int pos;

	// Skip trailing [with XXX] for templates (gcc), but make
	// sure to not affect Objective-C message names.
	pos = info.size() - 1;
	if (info.endsWith(']') && !(info.startsWith('+') || info.startsWith('-'))) {
		while (--pos) {
			if (info.at(pos) == '[')
				info.truncate(pos);
		}
	}

	// operator names with '(', ')', '<', '>' in it
	static const char operator_call[] = "operator()";
	static const char operator_lessThan[] = "operator<";
	static const char operator_greaterThan[] = "operator>";
	static const char operator_lessThanEqual[] = "operator<=";
	static const char operator_greaterThanEqual[] = "operator>=";

	// canonize operator names
	info.replace("operator ", "operator");

	// remove argument list
	Q_FOREVER {
		int parencount = 0;
		pos = info.lastIndexOf(')');
		if (pos == -1) {
			// Don't know how to parse this function name
			return info;
		}

		// find the beginning of the argument list
		--pos;
		++parencount;
		while (pos && parencount) {
			if (info.at(pos) == ')')
				++parencount;
			else if (info.at(pos) == '(')
				--parencount;
			--pos;
		}
		if (parencount != 0)
			return info;

		info.truncate(++pos);

		if (info.at(pos - 1) == ')') {
			if (info.indexOf(operator_call) == pos - (int)strlen(operator_call))
				break;

			// this function returns a pointer to a function
			// and we matched the arguments of the return type's parameter list
			// try again
			info.remove(0, info.indexOf('('));
			info.chop(1);
			continue;
		} else {
			break;
		}
	}

	// find the beginning of the function name
	int parencount = 0;
	int templatecount = 0;
	--pos;

	// make sure special characters in operator names are kept
	if (pos > -1) {
		switch (info.at(pos)) {
		case ')':
			if (info.indexOf(operator_call) == pos - (int)strlen(operator_call) + 1)
				pos -= 2;
			break;
		case '<':
			if (info.indexOf(operator_lessThan) == pos - (int)strlen(operator_lessThan) + 1)
				--pos;
			break;
		case '>':
			if (info.indexOf(operator_greaterThan) == pos - (int)strlen(operator_greaterThan) + 1)
				--pos;
			break;
		case '=': {
			int operatorLength = (int)strlen(operator_lessThanEqual);
			if (info.indexOf(operator_lessThanEqual) == pos - operatorLength + 1)
				pos -= 2;
			else if (info.indexOf(operator_greaterThanEqual) == pos - operatorLength + 1)
				pos -= 2;
			break;
		}
		default:
			break;
		}
	}

	while (pos > -1) {
		if (parencount < 0 || templatecount < 0)
			return info;

		char c = info.at(pos);
		if (c == ')')
			++parencount;
		else if (c == '(')
			--parencount;
		else if (c == '>')
			++templatecount;
		else if (c == '<')
			--templatecount;
		else if (c == ' ' && templatecount == 0 && parencount == 0)
			break;

		--pos;
	}
	info = info.mid(pos + 1);

	// remove trailing '*', '&' that are part of the return argument
	while ((info.at(0) == '*')
		   || (info.at(0) == '&'))
		info = info.mid(1);

	// we have the full function name now.
	// clean up the templates
	while ((pos = info.lastIndexOf('>')) != -1) {
		if (!info.contains('<'))
			break;

		// find the matching close
		int end = pos;
		templatecount = 1;
		--pos;
		while (pos && templatecount) {
			char c = info.at(pos);
			if (c == '>')
				++templatecount;
			else if (c == '<')
				--templatecount;
			--pos;
		}
		++pos;
		info.remove(pos, end - pos + 1);
	}

	return info;
}



QString IkebackCore::stripDomain( const QString& username )
{
	// remove the domain part of username (e.g. "EXAMPLE.COM\Teacher" -> "Teacher")
	int domainSeparator = username.indexOf( QLatin1Char('\\') );
	if( domainSeparator >= 0 )
	{
		return username.mid( domainSeparator + 1 );
	}

	return username;
}



QString IkebackCore::stringify( const QVariantMap& map )
{
	return QString::fromUtf8( QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact) );
}



static std::function<QString( const QString&, const QString& )>& computerNameResolver()
{
	static std::function<QString( const QString&, const QString& )> resolver;
	return resolver;
}

void IkebackCore::setComputerNameResolver( std::function<QString( const QString&, const QString& )> resolver )
{
	computerNameResolver() = std::move( resolver );
}

QString IkebackCore::resolveComputerName( const QString& hostName, const QString& hostAddress )
{
	const auto& resolver = computerNameResolver();
	if( resolver ) { return resolver( hostName, hostAddress ); }
	return {};
}



QString IkebackCore::screenName(const QScreen& screen, int index)
{
	auto screenName = tr("Screen %1").arg(index);

	const auto displayDeviceName = platform().coreFunctions().queryDisplayDeviceName(screen);
	if(displayDeviceName.isEmpty() == false)
	{
		screenName.append(QStringLiteral(" – %1").arg(displayDeviceName));
	}

	return screenName;
}



bool IkebackCore::isAuthenticationKeyNameValid( const QString& authKeyName )
{
	static const QRegularExpression keyNameRX{QStringLiteral("^[\\w-]+$")};
	return keyNameRX.match( authKeyName ).hasMatch();
}



int IkebackCore::exec()
{
	Q_EMIT applicationLoaded();

	vDebug() << "Running";

	const auto result = QCoreApplication::instance()->exec();

	vDebug() << "Exit";

	Q_EMIT exited();

	return result;
}



void IkebackCore::initPlatformPlugin()
{
	// initialize plugin manager and load platform plugins first
	m_pluginManager = new PluginManager( this );
	m_pluginManager->loadPlatformPlugins();

	// initialize platform plugin manager and initialize used platform plugin
	m_platformPluginManager = new PlatformPluginManager( *m_pluginManager );
	m_platformPlugin = m_platformPluginManager->platformPlugin();
}



void IkebackCore::initSession()
{
	if( component() != Component::Service && config().multiSessionModeEnabled() )
	{
		const auto systemEnv = QProcessEnvironment::systemEnvironment();
		if( systemEnv.contains( sessionIdEnvironmentVariable() ) )
		{
			m_sessionId = systemEnv.value( sessionIdEnvironmentVariable() ).toInt();
		}
		else
		{
			const auto sessionId = platform().sessionFunctions().currentSessionId();
			if( sessionId != PlatformSessionFunctions::InvalidSessionId )
			{
				m_sessionId = sessionId;
			}
		}
	}
	else
	{
		m_sessionId = PlatformSessionFunctions::DefaultSessionId;
	}
}


void IkebackCore::initConfiguration()
{
	m_config = new IkebackConfiguration();
	m_config->upgrade();

	if( QUuid( config().installationID() ).isNull() )
	{
		config().setInstallationID(QUuid::createUuid().toString(QUuid::WithoutBraces));
	}
}



void IkebackCore::initLogging( const QString& appComponentName )
{
	const auto currentSessionId = sessionId();

	if( currentSessionId != PlatformSessionFunctions::DefaultSessionId )
	{
		m_logger = new Logger( QStringLiteral("%1-%2").arg( appComponentName ).arg( currentSessionId ) );
	}
	else
	{
		m_logger = new Logger( appComponentName );
	}

	m_debugging = ( m_logger->logLevel() >= Logger::LogLevel::Debug );

	VncConnection::initLogging( isDebugging() );
}



void IkebackCore::initLocaleAndTranslation()
{
	if( TranslationLoader::load( QStringLiteral("qtbase") ) == false )
	{
		TranslationLoader::load( QStringLiteral("qt") );
	}

	TranslationLoader::load( QStringLiteral("ikeback") );

	const auto app = qobject_cast<QGuiApplication *>( QCoreApplication::instance() );
	if( app )
	{
		QGuiApplication::setLayoutDirection( QLocale{}.textDirection() );
	}
}



void IkebackCore::initUi()
{
	auto app = qobject_cast<QApplication *>(QCoreApplication::instance());
	if (app)
	{
		if (m_config->uiStyle() == UiStyle::Fusion)
		{
			app->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
		}

		app->setStyleSheet( QStringLiteral( R"(
			QToolButton:checked { background-color: #88ddff; }
			QToolTip { padding: 5px; border: 0; }

			QScrollBar:vertical { width: 10px; }
			QScrollBar:horizontal { height: 10px; }
			QScrollBar { background: transparent; border: 0; margin: 0; }
			QScrollBar::handle {
				background: palette(mid);
				border: 2px solid transparent;
				background-clip: padding;
				border-radius: 5px;
			}
			QScrollBar::handle:vertical { min-height: 28px; }
			QScrollBar::handle:horizontal { min-width: 28px; }
			QScrollBar::handle:hover { background-color: palette(dark); }
			QScrollBar::handle:pressed { background-color: palette(highlight); }
			QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: 0; }
			QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
			QAbstractScrollArea::corner { background: transparent; }

			QSlider::groove:horizontal, QSlider::groove:vertical {
				background: palette(midlight);
				border-radius: 3px;
			}
			QSlider::groove:horizontal { height: 6px; }
			QSlider::groove:vertical { width: 6px; }
			QSlider::sub-page:horizontal, QSlider::add-page:vertical {
				background: palette(highlight);
				border-radius: 3px;
			}
			QSlider::handle {
				background: palette(base);
				border: 2px solid palette(highlight);
				border-radius: 8px;
			}
			QSlider::handle:horizontal { width: 12px; margin: -5px 0; }
			QSlider::handle:vertical { height: 12px; margin: 0 -5px; }
			QSlider::handle:hover, QSlider::handle:pressed { background-color: palette(highlight); }
			QSlider::handle:focus { border-color: palette(text); }
			QSlider::sub-page:horizontal:disabled, QSlider::add-page:vertical:disabled { background: palette(mid); }
			QSlider::handle:disabled { border-color: palette(mid); }

			QSpinBox, QDoubleSpinBox {
				background: palette(base);
				color: palette(text);
				border: 1px solid palette(mid);
				border-radius: 6px;
				padding: 3px 5px;
				min-height: 24px;
			}
			QSpinBox:focus, QDoubleSpinBox:focus { border-color: palette(highlight); }
			QSpinBox::up-button, QDoubleSpinBox::up-button {
				subcontrol-origin: border;
				subcontrol-position: top right;
				width: 22px;
				border: 0;
				border-top-right-radius: 5px;
				background: transparent;
			}
			QSpinBox::down-button, QDoubleSpinBox::down-button {
				subcontrol-origin: border;
				subcontrol-position: bottom right;
				width: 22px;
				border: 0;
				border-bottom-right-radius: 5px;
				background: transparent;
			}
			QSpinBox::up-button:hover, QSpinBox::down-button:hover,
			QDoubleSpinBox::up-button:hover, QDoubleSpinBox::down-button:hover { background: palette(midlight); }
			QSpinBox::up-button:pressed, QSpinBox::down-button:pressed,
			QDoubleSpinBox::up-button:pressed, QDoubleSpinBox::down-button:pressed { background: palette(alternate-base); }
			QSpinBox::up-arrow, QDoubleSpinBox::up-arrow,
			QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {
				image: none;
				width: 0;
				height: 0;
				border-left: 4px solid transparent;
				border-right: 4px solid transparent;
			}
			QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { border-bottom: 4px solid palette(text); }
			QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { border-top: 4px solid palette(text); }
			QSpinBox::up-arrow:off, QSpinBox::up-arrow:disabled,
			QDoubleSpinBox::up-arrow:off, QDoubleSpinBox::up-arrow:disabled { border-bottom-color: palette(mid); }
			QSpinBox::down-arrow:off, QSpinBox::down-arrow:disabled,
			QDoubleSpinBox::down-arrow:off, QDoubleSpinBox::down-arrow:disabled { border-top-color: palette(mid); }
		)" ) );

		auto toolTipPalette = QToolTip::palette();
		static const char* toolTipBackgroundColor = "#198cb3";
		toolTipPalette.setColor(QPalette::Window, toolTipBackgroundColor);
		toolTipPalette.setColor(QPalette::ToolTipBase, toolTipBackgroundColor);
		toolTipPalette.setColor(QPalette::ToolTipText, Qt::white);
		QToolTip::setPalette(toolTipPalette);

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
		switch (config().uiColorScheme())
		{
		case UiColorScheme::Dark:
			QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
			break;
		case UiColorScheme::Light:
			QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
			break;
		default:
			break;
		}
#endif
	}
}



void IkebackCore::initCryptoCore()
{
	m_cryptoCore = new CryptoCore;
}



void IkebackCore::initAuthenticationCredentials()
{
	if( m_authenticationCredentials )
	{
		delete m_authenticationCredentials;
		m_authenticationCredentials = nullptr;
	}

	m_authenticationCredentials = new AuthenticationCredentials;
}



void IkebackCore::initPlugins()
{
	// load all other (non-platform) plugins
	m_pluginManager->loadPlugins();
	m_pluginManager->upgradePlugins();
}



void IkebackCore::initManagers()
{
	m_userGroupsBackendManager = new UserGroupsBackendManager( this );
	m_networkObjectDirectoryManager = new NetworkObjectDirectoryManager( this );
}



void IkebackCore::initFeatures()
{
	m_builtinFeatures = new BuiltinFeatures();
	m_featureManager = new FeatureManager(this);
}



bool IkebackCore::initLogonAuthentication()
{
	if( qobject_cast<QApplication *>( QCoreApplication::instance() ) )
	{
		PasswordDialog dlg( QApplication::activeWindow() );
		if( dlg.exec() &&
			dlg.credentials().hasCredentials( AuthenticationCredentials::Type::UserLogon ) )
		{
			m_authenticationCredentials->setLogonUsername( dlg.username() );
			m_authenticationCredentials->setLogonPassword( dlg.password() );

			return true;
		}
	}

	return false;
}



bool IkebackCore::initKeyFileAuthentication()
{
	auto authKeyName = QProcessEnvironment::systemEnvironment().value( QStringLiteral("IKEBACK_AUTH_KEY_NAME") );

	if( authKeyName.isEmpty() == false )
	{
		if( isAuthenticationKeyNameValid( authKeyName ) &&
				m_authenticationCredentials->loadPrivateKey( IkebackCore::filesystem().privateKeyPath( authKeyName ) ) )
		{
			m_authenticationCredentials->setAuthenticationKeyName( authKeyName );
			return true;
		}
	}
	else
	{
		// try to auto-detect private key file by searching for readable file
		const auto privateKeyBaseDir = IkebackCore::filesystem().expandPath( IkebackCore::config().privateKeyBaseDir() );
		const auto privateKeyDirs = QDir( privateKeyBaseDir ).entryList( QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name );

		for( const auto& privateKeyDir : privateKeyDirs )
		{
			if( m_authenticationCredentials->loadPrivateKey( IkebackCore::filesystem().privateKeyPath( privateKeyDir ) ) )
			{
				m_authenticationCredentials->setAuthenticationKeyName( privateKeyDir );
				return true;
			}
		}
	}

	return false;
}



void IkebackCore::initSystemInfo()
{
	vDebug() << versionString() << HostAddress::localFQDN()
			 << QSysInfo::kernelType() << QSysInfo::kernelVersion()
			 << QSysInfo::prettyProductName() << QSysInfo::productType() << QSysInfo::productVersion();
}
