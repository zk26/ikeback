/*
 * ClassroomProtocol.h - feature UIDs, commands and arguments shared by all components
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

#include <QAbstractSocket>
#include <QHostAddress>
#include <QString>
#include <QStringList>
#include <QUuid>

#include "Feature.h"
#include "FeatureMessage.h"

namespace Classroom
{

// Visible product name. Internal identifiers (config keys, service names, data
// directories, wire protocol) intentionally stay lowercase "ikeback".
inline QString productName()
{
	return QStringLiteral("ikee课堂");
}

inline QString productNameEn()
{
	return QStringLiteral("iKeback");
}

/** UDP announcement shared with the ikeback mobile app. The lesson key is NEVER included. */
inline QString announcementPrefix()
{
	return QStringLiteral("IKEBACK:");
}

inline QString discoveryMagic()
{
	return QStringLiteral("IKEBACK_DISCOVER");
}

//! UDP beacon emitted by every student machine so the teacher console can
//! discover installed clients automatically. Payload:
//! "IKEBACK_STUDENT:<hostName>:<ip>" on port studentBeaconPort().
inline QString studentBeaconMagic()
{
	return QStringLiteral("IKEBACK_STUDENT");
}

inline quint16 studentBeaconPort()
{
	return 11883;
}

//! Default TCP/UDP port of the mobile bridge (protocol constant, shared with
//! the Android app and the installers).
inline int defaultBridgePort()
{
	return 11880;
}

//! Validate anything that ends up in "remoteip=" (netsh) or in a listen()
//! call. CIDR ranges, wildcards, loopback, multicast and broadcast are
//! rejected. Returns a null QHostAddress for invalid input.
inline QHostAddress unicastAddress( const QString& value )
{
	QHostAddress address;
	const auto text = value.trimmed();
	if( text.isEmpty() || address.setAddress( text ) == false ||
		address.protocol() != QAbstractSocket::IPv4Protocol )
	{
		return {};
	}
	const auto ipv4 = address.toIPv4Address();
	if( ipv4 == 0 || ipv4 == 0xffffffffu || address.isLoopback() || address.isMulticast() ||
		address == QHostAddress( QHostAddress::Any ) )
	{
		return {};
	}
	return address;
}

inline QString sanitizeUnicastIp( const QString& value )
{
	const auto address = unicastAddress( value );
	return address.isNull() ? QString{} : address.toString();
}

inline QStringList internetBlockRanges( const QString& teacherIp )
{
	const auto address = unicastAddress( teacherIp );
	if( address.isNull() ) { return {}; }
	const auto teacher = address.toIPv4Address();
	QStringList ranges;
	if( teacher > 0 )
	{
		ranges.append( QStringLiteral("0.0.0.0-%1").arg( QHostAddress( teacher - 1 ).toString() ) );
	}
	if( teacher < 0xffffffffu )
	{
		ranges.append( QStringLiteral("%1-255.255.255.255").arg( QHostAddress( teacher + 1 ).toString() ) );
	}
	return ranges;
}

// netsh rejects the CIDR form "::/0" on supported Windows builds. The full
// endpoint range is accepted and blocks every IPv6 destination as intended.
inline QString internetBlockRangeV6()
{
	return QStringLiteral("::-ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff");
}

inline Feature::Uid pluginUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000000") };
}

inline Feature::Uid consoleFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000001") };
}

inline Feature::Uid clientFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000002") };
}

//! 5.2.0: ikeback's own name+seat sign-in replaces Ikeback's username/password
//! logon in the Master tool bar. These are Action|Master features; the messages
//! they send still travel over clientFeatureUid() so the wire format is unchanged.
inline Feature::Uid signInFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000003") };
}

inline Feature::Uid signOutFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000004") };
}

//! 5.2.0: quick tools live on the Ikeback Master tool bar (drop-down menu) and
//! attendance check-in gets its own button. These are Action|Master features:
//! they only open UI, so they never start another session worker.
inline Feature::Uid quickToolsFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000005") };
}

inline Feature::Uid checkInFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000006") };
}

//! 5.2.2: "操作记录" tool-bar button - a compact view of teacher operations
//! and their per-machine results (protection/UWF/mute/install ...).
inline Feature::Uid operationLogFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000007") };
}

inline Feature::Uid endLessonFeatureUid()
{
	return Feature::Uid{ QStringLiteral("d3f1c0de-7a41-4b8e-9c12-000000000008") };
}

// winbase.h (pulled in transitively on Windows) defines `ReportEvent` as a
// macro for the Win32 event-log API (ReportEventW). Neutralize it so the
// enum member keeps its documented, macro-proof name regardless of whether
// windows.h was included before or after this header.
#ifdef ReportEvent
#undef ReportEvent
#endif

enum class Command
{
	StartClient = 1,
	StopClient,
	SetSettings,
	SetRoster,
	SetSessionKey,
	SetIdentity,
	ClearIdentity,
	ForceLogout,
	SwitchStudent,
	LockClient,
	UnlockClient,
	ToggleAi,
	ReportEvent,
	ReportIdentity,
	RequestQuit,
	Ping,

	// scoring
	SetScoreRules,
	QueryScore,
	ScoreReply,

	// classroom interaction
	CallTeacher,
	DismissCall,
	ShowSilencePage,
	HideSilencePage,

	// device and network control
	SetMute,
	SetInternetBlock,
	SetUsbInputBlock,
	StartRemoteControl,
	StartGroupDemo,
	StartMultiDemo,

	// UWF and software deployment
	UwfQuery,
	UwfSetFilter,
	UwfRestart,
	UwfInstall,
	UwfStatusReport,

	// teacher machine <-> mobile bridge
	SyncRequest,
	SyncReply,

	// attendance check-in (appended last: numeric values are the wire protocol)
	StartCheckIn,
	CheckInReply,

	// student uninstall protection (ALWAYS append: values are the wire protocol)
	// Argument::Enabled carries on/off.
	SetUninstallProtection,

	// 5.2.0 teacher quick tools. ALWAYS append: numeric values are the wire
	// protocol and must stay compatible with already deployed 1.x workers.
	// "Protection" and "UWF" are TWO INDEPENDENT switches:
	//   SetExitProtection = client process protection (student cannot quit the
	//                       ikeback worker / floating card).
	//   UwfSetFilter      = OS-level write filter / restore-on-reboot, used to
	//                       survive reboots and to install software.
	SetExitProtection,
	OpenSoftware,
	OpenWebsite,
	SetAppBlockRules,
	SetWebBlockRules,
	ProtectionStateReport,

	// 5.2.0 worker consolidation. ALWAYS append (numeric values are the wire
	// protocol). One ApplySession message replaces the old SetSettings +
	// SetRoster + SetSessionKey burst, which used to re-arm the session worker
	// restart logic three times every time the teacher opened the console.
	ApplySession,

	// 5.2.0: students no longer hold the AI API key. They submit a prompt and
	// the teacher machine calls the model provider on their behalf.
	AiPrompt,
	AiReply,

	// 5.2.2 remote software deployment: chunked transfer of the installer to
	// the student machine, then UwfInstall runs it locally. ALWAYS append:
	// numeric values are the wire protocol.
	DeployFileBegin,
	DeployFileChunk,

	// student -> teacher: real installer exit result (ALWAYS append)
	InstallResult,

	// 5.3.0 class shop and auction (ALWAYS append: numeric values are the
	// wire protocol). The teacher machine owns the shop book and validates
	// every request against the student's real score; student machines only
	// render the catalog. Identities travel in the usual ClassName / Seat /
	// Student / Host / Ip arguments.
	//   ShopState  teacher -> student: Argument::ShopJson = whole catalog of
	//              the student's class without pictures; Argument::TotalScore
	//              = that student's current balance, or -1 when unknown.
	//   ShopQuery  student -> teacher: ask for ShopState (sent when the shop
	//              window opens and on "refresh").
	//   ShopRedeem student -> teacher: Argument::ProductId.
	//   ShopBid    student -> teacher: Argument::AuctionId + Argument::Amount.
	//   ShopReply  teacher -> student: Argument::ShopAction ("query"/"redeem"/
	//              "bid"), Argument::Result ("ok"/"failed"), Argument::Message
	//              and, when the catalog changed, a fresh ShopJson+TotalScore.
	//   ShopImageQuery student -> teacher: Argument::ProductId + ShopImageId.
	//   ShopImageReply teacher -> student: Argument::ShopImageData (PNG bytes).
	ShopState,
	ShopQuery,
	ShopRedeem,
	ShopBid,
	ShopReply,
	ShopImageQuery,
	ShopImageReply,

	// Portable folder deployment (append only). Files land in C:\IkebackApps.
	DeployPackageBegin,
	DeployPackageChunk,
	DeployPackageCommit,
	DeployPackageResult,

	// SYSTEM server -> teacher: actual Windows Firewall result. Enabled carries
	// the requested state, Result is "ok"/"failed", Reason carries diagnostics,
	// and OperationId correlates the reply with the teacher's pending request.
	InternetBlockResult,

	// Settings revision sync (append only). Students request the current
	// teacher-filtered snapshot on connect and acknowledge applied revisions.
	SettingsRequest,
	SettingsAck,

	// 5.3.10 remote software uninstall (ALWAYS append: numeric values are the
	// wire protocol). The teacher never sends a command line: it sends the
	// registry entry id reported by the student and the student rebuilds the
	// uninstaller command from its own registry.
	//   QuerySoftware     teacher -> student: rescan and report.
	//   SoftwareList      student -> teacher: SoftwareJson chunk + ChunkIndex/
	//                     ChunkCount + OperationId.
	//   UninstallSoftware teacher -> student: one SoftwareId + OperationId.
	//   UninstallResult   student -> teacher: Result + Detail + SoftwareId.
	QuerySoftware,
	SoftwareList,
	UninstallSoftware,
	UninstallResult
};

enum class Argument
{
	SettingsJson,
	RosterJson,
	SessionKey,
	ClassName,
	Seat,
	Student,
	SessionId,
	Host,
	Ip,
	EventType,
	Category,
	Detail,
	App,
	Timestamp,
	Enabled,
	Reason,
	NewSeat,
	NewStudent,

	// scoring
	ScoreJson,
	RulesJson,
	LessonId,
	LessonTopic,
	LessonDate,
	Delta,
	Label,
	RichText,
	ImageRefs,
	Author,
	BaseScore,
	Published,
	TotalScore,
	EntryId,

	// interaction
	CallId,
	Message,
	GroupId,
	Mode,
	TargetIps,

	// UWF / deployment
	SoftwarePath,
	SoftwareArgs,
	InstallerType,
	UwfStateJson,
	Progress,
	Result,

	// bridge / sync
	Revision,
	SyncDataJson,
	TeacherId,
	BridgePort,
	DeviceClass,
	BlockMinutes,

	// attendance check-in
	CheckInName,

	// 5.2.0: student machines receive only this boolean, never the key itself.
	// SetSessionKey / StartClient / ApplySession use it in place of SessionKey.
	KeyConfigured,

	// teacher-machine AI proxy (prompt JSON, reply)
	AiPayload,
	AiSuccess,
	AiAnswer,

	// 5.2.2 remote software deployment (installer chunk transfer)
	FileName,
	FileData,
	FileSize,

	// 5.3.0 class shop and auction (ALWAYS append: numeric values are the
	// wire protocol). ShopJson carries the catalog of one class without pictures
	// as compact UTF-8 JSON bytes (QVariant strings are limited to 64 KiB).
	ShopJson,
	ProductId,
	AuctionId,
	Amount,
	ShopAction,
	ShopImageId,
	ShopImageData,

	// Portable folder deployment (append only).
	DeploymentId,
	ManifestJson,
	RelativePath,
	FileSha256,
	FileOffset,
	ShortcutName,
	ShortcutTarget,
	DeployPhase,

	// Stable identifier for retried shop mutations (append only).
	OperationId,

	// AI reply lifecycle: queued / running / done / failed (append only).
	AiPhase,

	// Selected-class generation. A change invalidates every previous identity.
	IdentityEpoch,

	// Cooperative worker exit proof, verified by the SYSTEM-side server.
	ExitProof,

	// 5.3.10 remote software uninstall (append only).
	//   SoftwareJson  compact JSON array of installed programs, one message per
	//                 chunk so a long list never exceeds one message.
	//   SoftwareId    "<registry root>|<subkey>" of one installed program.
	//   ChunkIndex / ChunkCount  position of this SoftwareJson part.
	SoftwareJson,
	SoftwareId,
	ChunkIndex,
	ChunkCount
};

inline FeatureMessage message( Command command )
{
	return FeatureMessage{ clientFeatureUid(), command };
}

namespace EventType
{
inline QString login()        { return QStringLiteral("login"); }
inline QString logout()       { return QStringLiteral("logout"); }
inline QString switchUser()   { return QStringLiteral("switch"); }
inline QString assign()       { return QStringLiteral("assign"); }
inline QString app()          { return QStringLiteral("app"); }
inline QString window()       { return QStringLiteral("window"); }
inline QString web()          { return QStringLiteral("web"); }
inline QString ai()           { return QStringLiteral("ai"); }
inline QString lock()         { return QStringLiteral("lock"); }
inline QString unlock()       { return QStringLiteral("unlock"); }
inline QString keyFailed()    { return QStringLiteral("key-failed"); }
inline QString quitAttempt()  { return QStringLiteral("quit-attempt"); }
inline QString quitAllowed()  { return QStringLiteral("quit-allowed"); }
inline QString connection()   { return QStringLiteral("connection"); }
inline QString score()        { return QStringLiteral("score"); }
inline QString call()         { return QStringLiteral("call"); }
inline QString silence()      { return QStringLiteral("silence"); }
inline QString mute()         { return QStringLiteral("mute"); }
inline QString internet()     { return QStringLiteral("internet"); }
inline QString usb()          { return QStringLiteral("usb"); }
inline QString uwf()          { return QStringLiteral("uwf"); }
inline QString install()      { return QStringLiteral("install"); }
inline QString uninstall()    { return QStringLiteral("uninstall"); }
inline QString sync()         { return QStringLiteral("sync"); }
inline QString remote()       { return QStringLiteral("remote"); }
inline QString demo()         { return QStringLiteral("demo"); }
inline QString checkIn()      { return QStringLiteral("check-in"); }
inline QString quickScore()   { return QStringLiteral("quick-score"); }
inline QString protection()   { return QStringLiteral("protection"); }
inline QString appBlock()     { return QStringLiteral("app-block"); }
inline QString webBlock()     { return QStringLiteral("web-block"); }
inline QString software()     { return QStringLiteral("software"); }
inline QString website()      { return QStringLiteral("website"); }
inline QString shop()         { return QStringLiteral("shop"); }
inline QString auction()      { return QStringLiteral("auction"); }
}

//! Subcommands carried in Argument::ShopAction, and the two Argument::Result
//! values of a ShopReply. Plain strings: they are new in 5.3.0, so no deployed
//! worker can misread them.
namespace ShopAction
{
inline QString query()   { return QStringLiteral("query"); }
inline QString redeem()  { return QStringLiteral("redeem"); }
inline QString bid()     { return QStringLiteral("bid"); }
inline QString ok()      { return QStringLiteral("ok"); }
inline QString failed()  { return QStringLiteral("failed"); }
}

namespace AiPhase
{
inline QString queued()  { return QStringLiteral("queued"); }
inline QString running() { return QStringLiteral("running"); }
inline QString done()    { return QStringLiteral("done"); }
inline QString failed()  { return QStringLiteral("failed"); }

inline bool isTerminal( const QString& phase )
{
	return phase == done() || phase == failed();
}
}

namespace SettingKey
{
inline QString enabled()           { return QStringLiteral("enabled"); }
inline QString aiEnabled()         { return QStringLiteral("aiEnabled"); }
inline QString aiEndpoint()        { return QStringLiteral("aiEndpoint"); }
inline QString aiApiKey()          { return QStringLiteral("aiApiKey"); }
inline QString aiModel()           { return QStringLiteral("aiModel"); }
inline QString aiSystemPrompt()    { return QStringLiteral("aiSystemPrompt"); }
inline QString aiTimeout()         { return QStringLiteral("aiTimeout"); }
inline QString monitoringEnabled() { return QStringLiteral("monitoringEnabled"); }
inline QString captureInterval()   { return QStringLiteral("captureInterval"); }
inline QString captureWindowTitle(){ return QStringLiteral("captureWindowTitle"); }
inline QString captureProcess()    { return QStringLiteral("captureProcess"); }
inline QString exitProtection()    { return QStringLiteral("exitProtection"); }
inline QString exitAdminUsername() { return QStringLiteral("exitAdminUsername"); }
inline QString allowSelfLogin()    { return QStringLiteral("allowSelfLogin"); }
inline QString dataDirectory()     { return QStringLiteral("dataDirectory"); }
inline QString bridgePort()         { return QStringLiteral("bridgePort"); }
inline QString bridgeEnabled()      { return QStringLiteral("bridgeEnabled"); }
//! Boolean only: tells a student worker that the teacher has started a lesson.
inline QString keyConfigured()      { return QStringLiteral("keyConfigured"); }
inline QString syncEnabled()        { return QStringLiteral("syncEnabled"); }
inline QString silencePageText()    { return QStringLiteral("silencePageText"); }
inline QString wordCloudStopWords() { return QStringLiteral("wordCloudStopWords"); }
//! Fuzzy (case-insensitive substring) rules persisted on the teacher machine.
inline QString blockedApps()        { return QStringLiteral("blockedApps"); }
inline QString blockedWebsites()    { return QStringLiteral("blockedWebsites"); }
//! "超级管理员密钥": gates protected exit on student cards and opening the
//! configurator on student machines. The PLAIN key is a teacher-side secret;
//! students receive only its SHA-256 hex digest via forStudents().
inline QString adminKey()          { return QStringLiteral("adminKey"); }
inline QString adminKeyHash()      { return QStringLiteral("adminKeyHash"); }
}

}
