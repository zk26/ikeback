/*
 * ClassroomSystem.cpp - UWF, audio, InternetGuard and software deployment helpers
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

#include <QtGlobal>

#include <algorithm>

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QLibrary>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QVariant>

#include "ClassroomProtocol.h"
#include "ClassroomSystem.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#endif


static QString s_lastError;


[[maybe_unused]] static bool runProgram( const QString& program, const QStringList& arguments,
										QByteArray* output = nullptr )
{
	QProcess process;
	QByteArray captured;
	process.start( program, arguments );
	if( process.waitForFinished( 15000 ) == false )
	{
		captured = process.readAllStandardOutput() + process.readAllStandardError();
		if( output ) { *output = captured; }
		s_lastError = captured.isEmpty() ? process.errorString() :
			QString::fromLocal8Bit( captured ).trimmed().left( 4000 );
		return false;
	}
	captured = process.readAllStandardOutput() + process.readAllStandardError();
	if( output ) { *output = captured; }
	if( process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 )
	{
		const auto detail = QString::fromLocal8Bit( captured ).trimmed();
		s_lastError = detail.isEmpty()
			? QStringLiteral("%1 exited with code %2").arg( program ).arg( process.exitCode() )
			: detail.left( 4000 );
		return false;
	}
	return true;
}


bool ClassroomSystem::createDesktopShortcut( const QString& name, const QString& target,
											  const QString& arguments, const QString& workingDirectory )
{
#ifdef Q_OS_WIN
	const auto shortcutName = QFileInfo( name ).fileName();
	if( shortcutName.isEmpty() || shortcutName.contains( QLatin1Char(':') ) ||
		target.isEmpty() || QFileInfo( target ).isFile() == false )
	{
		s_lastError = QStringLiteral("无效的快捷方式名称或目标");
		return false;
	}
	using CoInitializeExFn = HRESULT ( WINAPI* )( LPVOID, DWORD );
	using CoUninitializeFn = void ( WINAPI* )();
	using CoCreateInstanceFn = HRESULT ( WINAPI* )( REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID* );
	QLibrary ole32( QStringLiteral("ole32.dll") );
	if( ole32.load() == false ) { s_lastError = ole32.errorString(); return false; }
	const auto coInit = reinterpret_cast<CoInitializeExFn>( ole32.resolve( "CoInitializeEx" ) );
	const auto coUninit = reinterpret_cast<CoUninitializeFn>( ole32.resolve( "CoUninitialize" ) );
	const auto coCreate = reinterpret_cast<CoCreateInstanceFn>( ole32.resolve( "CoCreateInstance" ) );
	if( coInit == nullptr || coUninit == nullptr || coCreate == nullptr )
	{
		s_lastError = QStringLiteral("COM functions are unavailable");
		return false;
	}
	const auto initResult = coInit( nullptr, COINIT_APARTMENTTHREADED );
	if( FAILED( initResult ) && initResult != S_FALSE )
	{
		s_lastError = QStringLiteral("CoInitializeEx failed: %1" ).arg( initResult );
		return false;
	}
	static const GUID clsidShellLink = { 0x00021401, 0x0000, 0x0000,
		{ 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
	static const GUID iidPersistFile = { 0x0000010b, 0x0000, 0x0000,
		{ 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
	IShellLinkW* link = nullptr;
	IPersistFile* persist = nullptr;
	bool ok = false;
	if( SUCCEEDED( coCreate( clsidShellLink, nullptr, CLSCTX_INPROC_SERVER,
							 iidPersistFile, reinterpret_cast<void**>( &persist ) ) ) && persist )
	{
		if( SUCCEEDED( persist->QueryInterface( __uuidof( IShellLinkW ),
											   reinterpret_cast<void**>( &link ) ) ) && link )
		{
			const auto targetPath = QDir::toNativeSeparators( QFileInfo( target ).absoluteFilePath() ).toStdWString();
			const auto argumentText = arguments.toStdWString();
			const auto workPath = QDir::toNativeSeparators( workingDirectory ).toStdWString();
			link->SetPath( targetPath.c_str() );
			link->SetArguments( argumentText.c_str() );
			link->SetWorkingDirectory( workPath.c_str() );
			link->SetDescription( name.toStdWString().c_str() );
			const auto desktop = QStandardPaths::writableLocation( QStandardPaths::DesktopLocation );
			const auto shortcutPath = QDir::toNativeSeparators(
				QDir( desktop ).filePath( shortcutName.endsWith( QStringLiteral(".lnk"), Qt::CaseInsensitive ) ?
					shortcutName : shortcutName + QStringLiteral(".lnk") ) ).toStdWString();
			ok = SUCCEEDED( persist->Save( shortcutPath.c_str(), TRUE ) );
			if( ok == false ) { s_lastError = QStringLiteral("无法保存桌面快捷方式"); }
		}
	}
	if( link ) { link->Release(); }
	if( persist ) { persist->Release(); }
	coUninit();
	return ok;
#else
	Q_UNUSED(name)
	Q_UNUSED(target)
	Q_UNUSED(arguments)
	Q_UNUSED(workingDirectory)
	s_lastError = QStringLiteral("桌面快捷方式仅在 Windows 上可用");
	return false;
#endif
}


QString ClassroomSystem::lastError()
{
	return s_lastError;
}


ClassroomSystem::UwfState ClassroomSystem::uwfState()
{
	UwfState state;
#ifdef Q_OS_WIN
	QByteArray output;
	if( runProgram( QStringLiteral("uwfmgr.exe"), { QStringLiteral("get-config") }, &output ) == false )
	{
		state.raw = s_lastError;
		return state;
	}
	const QString text = QString::fromLocal8Bit( output ).toLower();
	state.raw = QString::fromLocal8Bit( output );
	state.supported = text.contains( QStringLiteral("filter") ) || text.contains( QStringLiteral("\u7b5b\u9009") );
	if( state.supported == false ) { return state; }

	const int filterIndex = qMax( text.indexOf( QStringLiteral("filter") ), text.indexOf( QStringLiteral("\u7b5b\u9009") ) );
	const QString filterSection = text.mid( filterIndex, 260 );
	const bool disabled = filterSection.contains( QStringLiteral("disabled") ) ||
						  filterSection.contains( QStringLiteral("\u7981\u7528") );
	const bool enabled = filterSection.contains( QStringLiteral("enabled") ) ||
						 filterSection.contains( QStringLiteral("\u542f\u7528") );
	state.currentEnabled = enabled && disabled == false;
	state.nextEnabled = filterSection.contains( QStringLiteral("next") ) && enabled;
	state.pendingReboot = state.currentEnabled != state.nextEnabled;
#else
	state.raw = QStringLiteral("UWF is only available on Windows Enterprise/Education/IoT");
#endif
	return state;
}


bool ClassroomSystem::setUwfFilter( bool enabled )
{
#ifdef Q_OS_WIN
	return runProgram( QStringLiteral("uwfmgr.exe"),
					   { QStringLiteral("filter"), enabled ? QStringLiteral("enable") : QStringLiteral("disable") } );
#else
	Q_UNUSED(enabled)
	return false;
#endif
}


bool ClassroomSystem::restartSystem()
{
#ifdef Q_OS_WIN
	return runProgram( QStringLiteral("shutdown.exe"),
					   { QStringLiteral("/r"), QStringLiteral("/t"), QStringLiteral("5"), QStringLiteral("/f") } );
#else
	return false;
#endif
}


bool ClassroomSystem::setMute( bool muted )
{
#ifdef Q_OS_WIN
	using CoInitializeExFn = HRESULT (WINAPI*)(LPVOID, DWORD);
	using CoUninitializeFn = void (WINAPI*)();
	using CoCreateInstanceFn = HRESULT (WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);

	QLibrary ole32( QStringLiteral("ole32.dll") );
	if( ole32.load() == false ) { s_lastError = ole32.errorString(); return false; }
	const auto coInit = reinterpret_cast<CoInitializeExFn>( ole32.resolve( "CoInitializeEx" ) );
	const auto coUninit = reinterpret_cast<CoUninitializeFn>( ole32.resolve( "CoUninitialize" ) );
	const auto coCreate = reinterpret_cast<CoCreateInstanceFn>( ole32.resolve( "CoCreateInstance" ) );
	if( coInit == nullptr || coUninit == nullptr || coCreate == nullptr ) { return false; }

	const HRESULT initResult = coInit( nullptr, COINIT_APARTMENTTHREADED );
	if( FAILED( initResult ) && initResult != S_FALSE ) { return false; }

	static const GUID clsidEnumerator = { 0xbcde0395, 0xe52f, 0x467c,
										  { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e } };
	static const GUID iidEnumerator = { 0xa95664d2, 0x9614, 0x4f35,
										{ 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 } };
	static const GUID iidEndpointVolume = { 0x5cdf2c82, 0x841e, 0x4546,
											{ 0x97, 0x22, 0x0c, 0xf7, 0x40, 0x78, 0x22, 0x9 } };

	IMMDeviceEnumerator* enumerator = nullptr;
	IMMDevice* device = nullptr;
	IAudioEndpointVolume* volume = nullptr;
	bool ok = false;

	if( SUCCEEDED( coCreate( clsidEnumerator, nullptr, CLSCTX_ALL, iidEnumerator,
							 reinterpret_cast<void**>( &enumerator ) ) ) && enumerator &&
		SUCCEEDED( enumerator->GetDefaultAudioEndpoint( eRender, eMultimedia, &device ) ) && device &&
		SUCCEEDED( device->Activate( iidEndpointVolume, CLSCTX_ALL, nullptr,
									 reinterpret_cast<void**>( &volume ) ) ) && volume )
	{
		ok = SUCCEEDED( volume->SetMute( muted ? TRUE : FALSE, nullptr ) );
	}
	else
	{
		s_lastError = QStringLiteral("无法打开默认音频端点");
	}

	if( volume ) { volume->Release(); }
	if( device ) { device->Release(); }
	if( enumerator ) { enumerator->Release(); }
	if( SUCCEEDED( initResult ) || initResult == S_FALSE ) { coUninit(); }
	return ok;
#else
	Q_UNUSED(muted)
	return false;
#endif
}


#ifdef Q_OS_WIN
static bool configureFirewallRule( const QString& name, const QStringList& properties )
{
	QByteArray existing;
	const auto prefix = QStringList{ QStringLiteral("advfirewall"), QStringLiteral("firewall") };
	if( runProgram( QStringLiteral("netsh.exe"), prefix +
					QStringList{ QStringLiteral("show"), QStringLiteral("rule"),
								 QStringLiteral("name=%1").arg( name ) }, &existing ) &&
		QString::fromLocal8Bit( existing ).contains( name, Qt::CaseInsensitive ) )
	{
		auto arguments = prefix;
		arguments << QStringLiteral("set") << QStringLiteral("rule")
				  << QStringLiteral("name=%1").arg( name ) << QStringLiteral("new");
		arguments.append( properties );
		return runProgram( QStringLiteral("netsh.exe"), arguments );
	}

	auto arguments = prefix;
	arguments << QStringLiteral("add") << QStringLiteral("rule")
			  << QStringLiteral("name=%1").arg( name );
	arguments.append( properties );
	return runProgram( QStringLiteral("netsh.exe"), arguments );
}

static bool removeFirewallRule( const QString& name )
{
	QByteArray output;
	const auto prefix = QStringList{ QStringLiteral("advfirewall"), QStringLiteral("firewall") };
	if( runProgram( QStringLiteral("netsh.exe"), prefix +
					QStringList{ QStringLiteral("delete"), QStringLiteral("rule"),
								 QStringLiteral("name=%1").arg( name ) }, &output ) )
	{
		return true;
	}

	const auto deleteError = s_lastError;
	QByteArray existing;
	const auto queried = runProgram( QStringLiteral("netsh.exe"), prefix +
				QStringList{ QStringLiteral("show"), QStringLiteral("rule"),
							 QStringLiteral("name=%1").arg( name ) }, &existing );
	const auto detail = QString::fromLocal8Bit( existing );
	const auto queryFailed = ( queried == false && detail.trimmed().isEmpty() ) ||
		detail.contains( QStringLiteral("access is denied"), Qt::CaseInsensitive ) ||
		detail.contains( QStringLiteral("requires elevation"), Qt::CaseInsensitive ) ||
		detail.contains( QStringLiteral("失败"), Qt::CaseInsensitive ) ||
		detail.contains( QStringLiteral("拒绝"), Qt::CaseInsensitive ) ||
		detail.contains( QStringLiteral("权限"), Qt::CaseInsensitive ) ||
		detail.contains( QStringLiteral("提升"), Qt::CaseInsensitive ) ||
		detail.contains( QStringLiteral("错误"), Qt::CaseInsensitive );
	if( queryFailed == false && detail.contains( name, Qt::CaseInsensitive ) == false )
	{
		return true;
	}
	s_lastError = deleteError;
	return false;
}

bool ClassroomSystem::setInternetBlock( bool blocked, const QString& teacherIp )
{
	const auto safeIp = Classroom::sanitizeUnicastIp( teacherIp );
	if( blocked && safeIp.isEmpty() )
	{
		s_lastError = QStringLiteral("阻断上网前需要有效的教师机 IP");
		return false;
	}

	if( blocked == false )
	{
		if( removeFirewallRule( QStringLiteral("ClassroomInternetGuard") ) == false ) { return false; }
		if( removeFirewallRule( QStringLiteral("ClassroomInternetGuardV6") ) == false ) { return false; }
		return removeFirewallRule( QStringLiteral("ClassroomInternetGuardAllow") );
	}

	const auto blockedRanges = Classroom::internetBlockRanges( safeIp );

	// Windows block rules take precedence over allow rules. Exclude the teacher
	// with non-overlapping ranges instead of relying on an ineffective exception.
	if( configureFirewallRule( QStringLiteral("ClassroomInternetGuard"),
			{ QStringLiteral("dir=out"), QStringLiteral("action=block"),
			  QStringLiteral("protocol=any"), QStringLiteral("profile=any"),
			  QStringLiteral("enable=yes"), QStringLiteral("interfacetype=any"),
			  QStringLiteral("remoteip=%1").arg( blockedRanges.join( QLatin1Char(',') ) ) } ) == false )
	{
		return false;
	}
	if( configureFirewallRule( QStringLiteral("ClassroomInternetGuardV6"),
			{ QStringLiteral("dir=out"), QStringLiteral("action=block"),
			  QStringLiteral("protocol=any"), QStringLiteral("profile=any"),
			  QStringLiteral("enable=yes"), QStringLiteral("interfacetype=any"),
			  QStringLiteral("remoteip=%1").arg( Classroom::internetBlockRangeV6() ) } ) == false )
	{
		const auto ipv6Error = s_lastError;
		if( removeFirewallRule( QStringLiteral("ClassroomInternetGuard") ) == false )
		{
			const auto rollbackError = s_lastError;
			s_lastError = ipv6Error + QStringLiteral("\nRollback failed: ") + rollbackError;
		}
		else
		{
			s_lastError = ipv6Error;
		}
		return false;
	}
	removeFirewallRule( QStringLiteral("ClassroomInternetGuardAllow") );
	return true;
}
#else
bool ClassroomSystem::setInternetBlock( bool blocked, const QString& teacherIp )
{
	Q_UNUSED(blocked)
	Q_UNUSED(teacherIp)
	s_lastError = QStringLiteral("上网阻断仅在 Windows 上可用");
	return false;
}
#endif


namespace
{

//! The three places Windows keeps the "Apps & features" entries.
const char* const softwareRoots[] = {
	"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
	"HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
	"HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
};

bool isKnownSoftwareRoot( const QString& root )
{
	for( const auto* candidate : softwareRoots )
	{
		if( root == QLatin1String( candidate ) ) { return true; }
	}
	return false;
}

//! Removing the classroom client would drop the machine off the teacher's
//! console in the middle of the operation, so it is never offered or accepted.
//! The installed DisplayName is "ikee课堂 Student/Teacher"; the binaries and
//! service still carry the older "ikeback" / upstream "veyon" names.
bool isProtectedSoftware( const QString& name )
{
	const auto lower = name.toLower();
	return lower.contains( QStringLiteral("ikeback") ) ||
		   lower.contains( QStringLiteral("veyon") ) ||
		   lower.contains( QStringLiteral("ikee") ) ||
		   name.contains( QStringLiteral("课堂") );
}

QString msiProductCode( const QString& command )
{
	static const QRegularExpression pattern( QStringLiteral(
		"\\{[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\}") );
	const auto match = pattern.match( command );
	return match.hasMatch() ? match.captured( 0 ) : QString{};
}

bool isMsiUninstall( const QString& command )
{
	return command.contains( QStringLiteral("msiexec"), Qt::CaseInsensitive ) &&
		msiProductCode( command ).isEmpty() == false;
}

bool isSystemComponent( const QVariant& value )
{
	return value.toString().trimmed() == QStringLiteral("1") || value.toInt() == 1;
}

}


QVector<ClassroomSystem::InstalledSoftware> ClassroomSystem::installedSoftware()
{
	QVector<InstalledSoftware> result;
#ifdef Q_OS_WIN
	for( const auto* root : softwareRoots )
	{
		QSettings settings( QLatin1String( root ), QSettings::Registry64Format );
		const auto groups = settings.childGroups();
		for( const auto& group : groups )
		{
			if( group.isEmpty() || group.contains( QLatin1Char('\\') ) || group.contains( QLatin1Char('/') ) )
			{
				continue;
			}
			settings.beginGroup( group );
			const auto name = settings.value( QStringLiteral("DisplayName") ).toString().trimmed();
			const auto uninstall = settings.value( QStringLiteral("UninstallString") ).toString().trimmed();
			const auto quiet = settings.value( QStringLiteral("QuietUninstallString") ).toString().trimmed();
			const auto systemComponent = settings.value( QStringLiteral("SystemComponent") );
			const auto parentKey = settings.value( QStringLiteral("ParentKeyName") ).toString().trimmed();
			const auto version = settings.value( QStringLiteral("DisplayVersion") ).toString().trimmed();
			const auto publisher = settings.value( QStringLiteral("Publisher") ).toString().trimmed();
			const auto location = settings.value( QStringLiteral("InstallLocation") ).toString().trimmed();
			settings.endGroup();

			if( name.isEmpty() || uninstall.isEmpty() ) { continue; }
			// Updates and Windows components have no uninstaller of their own.
			if( isSystemComponent( systemComponent ) || parentKey.isEmpty() == false ) { continue; }
			if( isProtectedSoftware( name ) ) { continue; }

			InstalledSoftware entry;
			entry.id = QString::fromLatin1( root ) + QLatin1Char('|') + group;
			entry.name = name;
			entry.version = version;
			entry.publisher = publisher;
			entry.installLocation = location;
			entry.silent = quiet.isEmpty() == false || isMsiUninstall( uninstall );
			result.append( entry );
		}
	}
	std::sort( result.begin(), result.end(), []( const InstalledSoftware& left, const InstalledSoftware& right ) {
		const auto byName = left.name.compare( right.name, Qt::CaseInsensitive );
		return byName != 0 ? byName < 0 : left.id < right.id;
	} );
#else
	s_lastError = QStringLiteral("软件列表仅在 Windows 上可用");
#endif
	return result;
}


bool ClassroomSystem::softwareUninstallCommand( const QString& id, QString* program, QStringList* arguments,
												QString* displayName, QString* error )
{
	const auto fail = [error]( const QString& message ) {
		s_lastError = message;
		if( error ) { *error = message; }
		return false;
	};

	const auto separator = id.indexOf( QLatin1Char('|') );
	if( separator <= 0 ) { return fail( QStringLiteral("无效的软件标识") ); }
	const auto root = id.left( separator );
	const auto subkey = id.mid( separator + 1 );
	// The id is rebuilt from this machine's own registry below, so a tampered
	// message can at worst point at another uninstall entry - never at a
	// command line of the sender's choosing.
	if( isKnownSoftwareRoot( root ) == false || subkey.isEmpty() ||
		subkey.contains( QLatin1Char('\\') ) || subkey.contains( QLatin1Char('/') ) )
	{
		return fail( QStringLiteral("无效的软件标识") );
	}

#ifdef Q_OS_WIN
	QSettings settings( root, QSettings::Registry64Format );
	settings.beginGroup( subkey );
	const auto name = settings.value( QStringLiteral("DisplayName") ).toString().trimmed();
	const auto uninstall = settings.value( QStringLiteral("UninstallString") ).toString().trimmed();
	const auto quiet = settings.value( QStringLiteral("QuietUninstallString") ).toString().trimmed();
	settings.endGroup();

	if( name.isEmpty() || uninstall.isEmpty() ) { return fail( QStringLiteral("学生机上已找不到该软件") ); }
	if( isProtectedSoftware( name ) ) { return fail( QStringLiteral("为保证课堂连接，禁止远程卸载 %1").arg( name ) ); }
	if( displayName ) { *displayName = name; }

	const auto command = quiet.isEmpty() ? uninstall : quiet;
	if( isMsiUninstall( command ) )
	{
		if( program ) { *program = QStringLiteral("msiexec.exe"); }
		if( arguments )
		{
			*arguments = QStringList{ QStringLiteral("/x"), msiProductCode( command ),
									  QStringLiteral("/quiet"), QStringLiteral("/norestart") };
		}
		return true;
	}

	const auto parts = QProcess::splitCommand( command );
	if( parts.isEmpty() || parts.first().isEmpty() ) { return fail( QStringLiteral("无法解析卸载命令") ); }
	const auto executable = parts.first();
	if( QFileInfo( executable ).isAbsolute() && QFileInfo::exists( executable ) == false )
	{
		return fail( QStringLiteral("卸载程序不存在：%1").arg( executable ) );
	}
	if( program ) { *program = executable; }
	if( arguments ) { *arguments = parts.mid( 1 ); }
	if( quiet.isEmpty() && arguments )
	{
		// The entry publishes no silent switch. Append the flags Inno Setup and
		// NSIS accept; other uninstallers ignore them and show their own window.
		arguments->append( QStringList{ QStringLiteral("/VERYSILENT"), QStringLiteral("/SUPPRESSMSGBOXES"),
										QStringLiteral("/NORESTART"), QStringLiteral("/S") } );
	}
	return true;
#else
	Q_UNUSED(program)
	Q_UNUSED(arguments)
	Q_UNUSED(displayName)
	return fail( QStringLiteral("远程卸载仅在 Windows 上可用") );
#endif
}
