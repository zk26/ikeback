/*
 * ClassroomMasterDialog.cpp - teacher console for classes, logs, analysis and AI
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
#include <functional>
#include <memory>

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSocket>
#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateEdit>
#include <QDateTime>
#include <QDebug>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QFrame>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QIcon>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QNetworkInterface>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLockFile>
#include <QMainWindow>
#include <QMessageBox>
#include <QPair>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QRegularExpression>
#include <QPushButton>
#include <QTcpSocket>
#include <QSaveFile>
#include <QScrollBar>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QScopedValueRollback>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVariantMap>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent>

#include "ClassroomAiClient.h"
#include "ClassroomBridge.h"
#include "ClassroomConfiguration.h"
#include "ClassroomData.h"
#include "ClassroomMasterDialog.h"
#include "ClassroomProtocol.h"
#include "ClassroomScore.h"
#include "ClassroomScorePanel.h"
#include "ClassroomSeatGrid.h"
#include "ClassroomShop.h"
#include "ClassroomShopPanel.h"
#include "ClassroomSecrets.h"
#include "ClassroomSystem.h"
#include "ClassroomTheme.h"
#include "ComputerControlInterface.h"
#include "FeatureManager.h"
#include "FeatureProviderInterface.h"
#include "Filesystem.h"
#include "NetworkObject.h"
#include "NetworkObjectDirectory.h"
#include "NetworkObjectDirectoryManager.h"
#include "IkebackConfiguration.h"
#include "IkebackCore.h"
#include "IkebackMasterInterface.h"

using namespace Classroom;

namespace {

// A crashed teacher console leaves a stale lock behind; QLockFile refuses to
// take it over unless the recorded process is gone, so remove it once.
bool lockScoreBook( QLockFile& lock )
{
	if( lock.tryLock( 1000 ) ) { return true; }
	return lock.removeStaleLockFile() && lock.tryLock( 1000 );
}

} // namespace


ClassroomMasterDialog::ClassroomMasterDialog( IkebackMasterInterface& master,
											 ClassroomConfiguration& configuration,
											 ClassroomRoster& roster,
											 ClassroomLogStore& store,
											 ClassroomSettings& settings,
											 QWidget* parent ) :
	QWidget( parent ),
	m_master( master ),
	m_configuration( configuration ),
	m_roster( roster ),
	m_store( store ),
	m_settings( settings ),
	m_testAiClient( new ClassroomAiClient( this ) ),
	m_refreshTimer( new QTimer( this ) )
{
	setWindowTitle( Classroom::productName() );
	setObjectName( QStringLiteral("classroomConsole") );
	setWindowIcon( QIcon( QStringLiteral(":/master/app-icon.png") ) );
	resize( 1024, 768 );
	Classroom::Theme::apply( this );

	m_navigation = new QListWidget( this );
	m_navigation->setObjectName( QStringLiteral("classroomNavigation") );
	m_navigation->setMinimumWidth( 148 );
	m_navigation->setMaximumWidth( 176 );
	m_navigation->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Ignored );
	m_navigation->setEditTriggers( QAbstractItemView::NoEditTriggers );
	m_navigation->setSelectionBehavior( QAbstractItemView::SelectRows );
	m_navigation->setFrameShape( QFrame::NoFrame );
	m_tabs = new QStackedWidget( this );
	m_tabs->setObjectName( QStringLiteral("classroomPages") );
	// QStackedWidget otherwise takes the largest minimum-size hint from every
	// page, even when that page is hidden. Let the embedded console shrink and
	// let each page's QScrollArea handle its own overflow instead.
	m_tabs->setMinimumSize( 0, 0 );
	m_tabs->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Ignored );
	setupClassroomStatusBar();
	setupClassTab();
	setupLogTab();
	setupAnalysisTab();
	setupAiTab();
	setupMonitorTab();
	setupSystemTab();

	m_scorePanel = new ClassroomScorePanel( dataDirectory(), m_roster, m_store, settingsJson(), m_tabs );
	addPage( m_scorePanel, tr( "积分与报表" ), -1, QStringLiteral("score") );

	setupSeatTab();
	setupTimetableTab();
	setupShopTab();
	// Created last so it can reuse widgets from the other tabs, but inserted as
	// the FIRST tab: these are the actions a teacher uses every lesson.
	setupToolsTab();
	m_tabs->setCurrentIndex( 0 );

	auto* layout = new QHBoxLayout( this );
	layout->setContentsMargins( 8, 8, 8, 8 );
	layout->setSpacing( 8 );
	layout->addWidget( m_navigation );
	auto* contentLayout = new QVBoxLayout;
	contentLayout->setContentsMargins( 0, 0, 0, 0 );
	contentLayout->addWidget( m_classroomStatusBar );
	contentLayout->addWidget( m_tabs, 1 );
	layout->addLayout( contentLayout, 1 );

	for( auto* widget : m_tabs->findChildren<QWidget*>() )
	{
		widget->installEventFilter( this );
	}

	connect( m_navigation, &QListWidget::currentRowChanged, this, [this]( int row ) {
		if( row >= 0 && row < m_tabs->count() ) { m_tabs->setCurrentIndex( row ); }
	} );
	connect( m_tabs, &QStackedWidget::currentChanged, this, [this]( int index ) {
		m_pageScroller = qobject_cast<QScrollArea*>( m_tabs->widget( index ) );
		if( index >= 0 && index < m_navigation->count() )
		{
			QSignalBlocker blocker( m_navigation );
			m_navigation->setCurrentRow( index );
		}
	} );
	m_navigation->setCurrentRow( 0 );
	m_pageScroller = qobject_cast<QScrollArea*>( m_tabs->currentWidget() );

	// Run in the teacher's interactive account: DPAPI blobs are bound to this
	// user, so the one-time enc: -> dpapi: migration must happen here.
	if( m_settings.migrateSecrets() == false )
	{
		qWarning( "ikeback: could not migrate legacy settings.json secrets" );
	}
	currentSessionId();
	// 控制台晚于学生签到打开时，从事件日志回放最近一周的身份状态。
	replayIdentityEvents();
	refreshRosterTable();
	m_scorePanel->setClassName( currentClassName() );
	if( m_shopPanel ) { m_shopPanel->setClassName( currentClassName() ); }
	if( m_bridge ) { m_bridge->setClassName( currentClassName() ); }
	if( m_seatGrid ) { m_seatGrid->setClassName( currentClassName() ); }
	refreshSeatGrid();
	refreshCheckIn();
	refreshMachines();
	refreshLogs();
	refreshAnalysis();
	refreshSettingsWidgets();
	restoreClassroomState();
	updateClassroomStatus();

	connect( m_refreshTimer, &QTimer::timeout, this, [this]() {
		refreshStatus();
		synchronizeSettings();
		// pushKey carries the roster heartbeat that restarted student workers
		// need for sign-in validation; skip it when no lesson is running and
		// the key has not been configured, so idle classrooms stop broadcasting.
		if( ++m_refreshTicks % 6 == 0 && ( lessonActive() || sessionKey().isEmpty() == false ) ) { pushKey(); }
	} );
	m_refreshTimer->start( 5000 );

	connect( m_testAiClient, &ClassroomAiClient::finished, this, [this]( bool success, const QString& reply ) {
		m_aiTestResult->setText( success ? tr( "连接成功：%1" ).arg( reply.left( 160 ) )
										: tr( "连接失败：%1" ).arg( reply ) );
	} );
}


ClassroomMasterDialog::~ClassroomMasterDialog()
{
	for( auto it = m_directInterfaces.begin(); it != m_directInterfaces.end(); ++it )
	{
		m_master.removeSupplementalComputerControlInterface( it.value() );
	}
	m_directInterfaces.clear();
}


bool ClassroomMasterDialog::eventFilter( QObject* watched, QEvent* event )
{
	if( watched == m_seatPage && event->type() == QEvent::Resize )
	{
		updateSeatToolbarLayout();
		return false;
	}
	if( event->type() != QEvent::Wheel ) { return QWidget::eventFilter( watched, event ); }
	auto* wheel = static_cast<QWheelEvent*>( event );
	auto* viewport = qobject_cast<QWidget*>( watched );
	auto* area = viewport ? qobject_cast<QAbstractScrollArea*>( viewport->parentWidget() ) : nullptr;
	if( area == nullptr || area == m_pageScroller ||
		( wheel->pixelDelta().isNull() && wheel->angleDelta().isNull() ) )
	{
		return QWidget::eventFilter( watched, event );
	}

	const auto delta = wheel->pixelDelta().y() != 0 ? wheel->pixelDelta().y() : wheel->angleDelta().y() / 8;
	const auto horizontalDelta = wheel->pixelDelta().x() != 0 ? wheel->pixelDelta().x() : wheel->angleDelta().x() / 8;
	auto* vertical = area->verticalScrollBar();
	auto* horizontal = area->horizontalScrollBar();
	const bool canScrollVertical = vertical && vertical->maximum() > vertical->minimum() &&
		( ( delta < 0 && vertical->value() > vertical->minimum() ) ||
		  ( delta > 0 && vertical->value() < vertical->maximum() ) );
	const bool canScrollHorizontal = horizontal && horizontal->maximum() > horizontal->minimum() &&
		( ( horizontalDelta < 0 && horizontal->value() > horizontal->minimum() ) ||
		  ( horizontalDelta > 0 && horizontal->value() < horizontal->maximum() ) );

	if( canScrollVertical == false && canScrollHorizontal == false && m_pageScroller )
	{
		QWheelEvent forwarded( wheel->position(), wheel->globalPosition(), wheel->pixelDelta(),
							   wheel->angleDelta(), wheel->buttons(), wheel->modifiers(), wheel->phase(),
							   wheel->inverted() );
		QCoreApplication::sendEvent( m_pageScroller->viewport(), &forwarded );
	}
	else
	{
		return false;
	}
	return true;
}


QString ClassroomMasterDialog::dataDirectory() const
{
	return IkebackCore::filesystem().expandPath( m_configuration.dataDirectory() );
}


QJsonObject ClassroomMasterDialog::settingsJson() const
{
	return m_settings.object();
}


QJsonObject ClassroomMasterDialog::settingsForStudents() const
{
	return ClassroomSettings::forStudents( settingsJson() );
}


QString ClassroomMasterDialog::sessionKey() const
{
	return m_settings.object().value( QStringLiteral("sessionKey") ).toString();
}


QString ClassroomMasterDialog::currentClassName() const
{
	if( m_classCombo == nullptr || m_classCombo->currentIndex() <= 0 ) { return {}; }
	return m_classCombo->currentText();
}


QString ClassroomMasterDialog::currentSessionId()
{
	if( m_sessionId.isEmpty() )
	{
		m_sessionId = QDateTime::currentDateTime().toString( QStringLiteral("yyyyMMdd-HHmmss") );
	}
	if( m_sessionLabel )
	{
		m_sessionLabel->setText( tr( "会话：%1" ).arg( m_sessionId ) );
	}
	return m_sessionId;
}


QString ClassroomMasterDialog::ipOfInterface( const ComputerControlInterface* controlInterface )
{
	if( controlInterface == nullptr ) { return {}; }
	const auto address = controlInterface->computer().hostAddress().toString();
	if( address.isEmpty() == false && address != QLatin1String("0.0.0.0") &&
		address != QLatin1String("::") )
	{
		return address;
	}
	const auto host = controlInterface->computer().hostName();
	if( host.isEmpty() == false ) { return host; }
	return address;
}


ComputerControlInterfaceList ClassroomMasterDialog::controlInterfaces() const
{
	ComputerControlInterfaceList interfaces;
	QSet<QString> knownAddresses;
	const auto appendInterface = [&interfaces, &knownAddresses]( const ComputerControlInterface::Pointer& controlInterface ) {
		if( controlInterface.isNull() ) { return; }
		const auto address = ipOfInterface( controlInterface.data() ).trimmed();
		const auto key = address.toCaseFolded();
		if( key.isEmpty() || knownAddresses.contains( key ) ) { return; }
		knownAddresses.insert( key );
		interfaces.append( controlInterface );
	};

	for( const auto& controlInterface : m_master.allComputerControlInterfaces() )
	{
		appendInterface( controlInterface );
	}
	for( const auto& controlInterface : m_directInterfaces )
	{
		appendInterface( controlInterface );
	}
	return interfaces;
}



ComputerControlInterface::Pointer ClassroomMasterDialog::ensureDirectInterface(
	const QString& ip, const QString& hostName )
{
	const auto address = ip.trimmed();
	const auto key = address.toCaseFolded();
	if( key.isEmpty() ) { return {}; }
	for( const auto& controlInterface : m_master.allComputerControlInterfaces() )
	{
		if( m_directInterfaces.values().contains( controlInterface ) ) { continue; }
		if( ipOfInterface( controlInterface.data() ).compare( address, Qt::CaseInsensitive ) == 0 )
		{
			auto obsolete = m_directInterfaces.take( key );
			if( obsolete )
			{
				m_master.removeSupplementalComputerControlInterface( obsolete );
			}
			return controlInterface;
		}
	}
	if( m_directInterfaces.contains( key ) ) { return m_directInterfaces.value( key ); }

	Computer customComputer;
	customComputer.setHostAddress( address );
	customComputer.setDisplayName( hostName.trimmed().isEmpty() ? address : hostName.trimmed() );
	auto direct = ComputerControlInterface::Pointer::create( customComputer );
	// Classroom thumbnails need framebuffer updates even when the host is absent from the Master directory.
	// A null scaled size makes VncConnection discard the framebuffer.
	direct->start( QSize( 320, 180 ), ComputerControlInterface::UpdateMode::Monitoring );
	if( m_master.addSupplementalComputerControlInterface( direct ) == false )
	{
		for( const auto& controlInterface : m_master.allComputerControlInterfaces() )
		{
			if( m_directInterfaces.values().contains( controlInterface ) ) { continue; }
			if( ipOfInterface( controlInterface.data() ).compare( address, Qt::CaseInsensitive ) == 0 )
			{
				direct->stop();
				return controlInterface;
			}
		}
		direct->stop();
		return {};
	}
	m_directInterfaces.insert( key, direct );
	return direct;
}



ComputerControlInterfaceList ClassroomMasterDialog::interfacesForIps( const QStringList& ips )
{
	ComputerControlInterfaceList interfaces;
	for( const auto& ip : ips )
	{
		const auto address = ip.trimmed();
		if( address.isEmpty() ) { continue; }
		bool found = false;
		for( const auto& controlInterface : controlInterfaces() )
		{
			if( ipOfInterface( controlInterface.data() ).compare( address, Qt::CaseInsensitive ) == 0 )
			{
				interfaces.append( controlInterface );
				found = true;
				break;
			}
		}
		if( found == false )
		{
			if( const auto direct = ensureDirectInterface( address ); direct.isNull() == false )
			{
				interfaces.append( direct );
			}
		}
	}
	return interfaces;
}



QStringList ClassroomMasterDialog::onlineIps() const
{
	QStringList ips;
	for( const auto& controlInterface : controlInterfaces() )
	{
		if( controlInterface->state() != ComputerControlInterface::State::Connected ) { continue; }
		const auto ip = ipOfInterface( controlInterface.data() );
		if( ip.isEmpty() == false ) { ips.append( ip ); }
	}
	return ips;
}


QStringList ClassroomMasterDialog::selectedIps() const
{
	QStringList ips;
	// 没选学生时返回空列表，绝不能悄悄退回“全班”，否则批量操作会误伤。
	const auto selected = m_rosterTable->selectionModel()->selectedRows();
	for( const auto& index : selected )
	{
		const auto* item = m_rosterTable->item( index.row(), 2 );
		if( item && item->text().trimmed().isEmpty() == false ) { ips.append( item->text().trimmed() ); }
	}
	return ips;
}


void ClassroomMasterDialog::sendToAll( const FeatureMessage& message )
{
	for( const auto& controlInterface : controlInterfaces() )
	{
		controlInterface->sendFeatureMessage( message );
	}
}


void ClassroomMasterDialog::sendToIp( const QString& ip, const FeatureMessage& message )
{
	if( ip.trimmed().isEmpty() ) { return; }
	const auto address = ip.trimmed();

	bool found = false;
	for( const auto& controlInterface : m_master.allComputerControlInterfaces() )
	{
		if( m_directInterfaces.values().contains( controlInterface ) ) { continue; }
		if( ipOfInterface( controlInterface.data() ).compare( address, Qt::CaseInsensitive ) == 0 )
		{
			controlInterface->sendFeatureMessage( message );
			found = true;
		}
	}
	if( found )
	{
		// The computer has appeared in the master's directory; drop the temporary connection.
		auto obsolete = m_directInterfaces.take( address.toCaseFolded() );
		if( obsolete )
		{
			m_master.removeSupplementalComputerControlInterface( obsolete );
		}
		return;
	}

	if( ensureDirectInterface( address ).isNull() == false )
	{
		queueDirectMessage( address, message, 20 );
	}
}


void ClassroomMasterDialog::queueDirectMessage( const QString& ip, const FeatureMessage& message, int retries )
{
	const auto direct = m_directInterfaces.value( ip.toCaseFolded() );
	if( direct.isNull() ) { return; }

	if( direct->connection() && direct->connection()->isConnected() )
	{
		direct->sendFeatureMessage( message );
		return;
	}
	if( retries <= 0 ) { return; }

	const auto pending = QSharedPointer<FeatureMessage>::create( message );
	QTimer::singleShot( 500, this, [this, ip, pending, retries]() {
		queueDirectMessage( ip, *pending, retries - 1 );
	} );
}


void ClassroomMasterDialog::appendTeacherEvent( const QString& type, const QString& detail,
												const QString& ip, const QString& seat, const QString& student )
{
	ClassroomEvent event;
	event.timestamp = QDateTime::currentDateTime();
	event.sessionId = currentSessionId();
	event.className = currentClassName();
	event.seat = seat;
	event.student = student;
	event.host = tr( "teacher" );
	event.ip = ip;
	event.type = type;
	event.detail = detail;
	m_store.append( event );

	if( ip.isEmpty() == false )
	{
		if( type == EventType::login() || type == EventType::assign() || type == EventType::switchUser() )
		{
			m_status[ip] = tr( "已签到：%1（%2）" ).arg( student, seat );
		}
		else if( type == EventType::logout() )
		{
			m_status.remove( ip );
		}
	}
}


void ClassroomMasterDialog::addPage( QWidget* page, const QString& label, int index, const QString& key )
{
	if( key.isEmpty() == false ) { page->setProperty( "ikebackPageKey", key ); }

	QWidget* container = page;
	{
		auto* scroller = new QScrollArea( m_tabs );
		scroller->setObjectName( QStringLiteral("classroomPageScroll") );
		scroller->setFrameShape( QFrame::NoFrame );
		scroller->setWidgetResizable( true );
		scroller->setSizeAdjustPolicy( QAbstractScrollArea::AdjustIgnored );
		scroller->setHorizontalScrollBarPolicy( Qt::ScrollBarAsNeeded );
		scroller->setVerticalScrollBarPolicy( Qt::ScrollBarAsNeeded );
		scroller->setAlignment( Qt::AlignTop | Qt::AlignLeft );
		page->setMinimumWidth( 0 );
		page->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
		for( auto* combo : page->findChildren<QComboBox*>() )
		{
			// Long class names, machine names and translated choices must not
			// become the minimum width of the whole embedded console.
			combo->setSizeAdjustPolicy( QComboBox::AdjustToMinimumContentsLengthWithIcon );
			combo->setMinimumContentsLength( qMax( combo->minimumContentsLength(), 12 ) );
			combo->setMinimumWidth( 0 );
		}
		scroller->setWidget( page );
		container = scroller;
	}
	if( key.isEmpty() == false ) { container->setProperty( "ikebackPageKey", key ); }

	if( index < 0 || index > m_tabs->count() )
	{
		m_tabs->addWidget( container );
		m_navigation->addItem( label );
		return;
	}
	m_tabs->insertWidget( index, container );
	m_navigation->insertItem( index, label );
}


void ClassroomMasterDialog::setupClassroomStatusBar()
{
	m_classroomStatusBar = new QFrame( this );
	m_classroomStatusBar->setObjectName( QStringLiteral("classroomStatusBar") );
	m_classroomStatusBar->setFixedHeight( 60 );
	auto* layout = new QHBoxLayout( m_classroomStatusBar );
	layout->setContentsMargins( 10, 6, 10, 6 );
	layout->setSpacing( 12 );

	m_classroomStateLabel = new QLabel( tr( "未上课" ), m_classroomStatusBar );
	m_classroomStateLabel->setObjectName( QStringLiteral("classroomStateBadge") );
	m_classroomStateLabel->setAlignment( Qt::AlignCenter );
	m_classroomStateLabel->setTextFormat( Qt::PlainText );
	m_classroomStateLabel->setMinimumWidth( 132 );
	m_classroomStateLabel->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
	m_classroomStateLabel->setAccessibleName( tr( "课堂状态" ) );

	auto* summaryLayout = new QVBoxLayout;
	summaryLayout->setContentsMargins( 0, 0, 0, 0 );
	summaryLayout->setSpacing( 2 );
	m_classroomClassLabel = new QLabel( m_classroomStatusBar );
	m_classroomClassLabel->setObjectName( QStringLiteral("classroomClassLabel") );
	m_classroomClassLabel->setTextFormat( Qt::PlainText );
	m_classroomClassLabel->setMinimumWidth( 0 );
	m_classroomClassLabel->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
	m_classroomTopicLabel = new QLabel( m_classroomStatusBar );
	m_classroomTopicLabel->setProperty( "role", QStringLiteral("hint") );
	m_classroomTopicLabel->setTextFormat( Qt::PlainText );
	m_classroomTopicLabel->setMinimumWidth( 0 );
	m_classroomTopicLabel->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
	m_classroomTopicLabel->setVisible( false );
	summaryLayout->addWidget( m_classroomClassLabel );
	summaryLayout->addWidget( m_classroomTopicLabel );

	m_classroomToolsLabel = new QLabel( m_classroomStatusBar );
	m_classroomToolsLabel->setProperty( "role", QStringLiteral("hint") );
	m_classroomToolsLabel->setTextFormat( Qt::PlainText );
	m_classroomToolsLabel->setAlignment( Qt::AlignRight | Qt::AlignVCenter );
	m_classroomToolsLabel->setMinimumWidth( 0 );
	m_classroomToolsLabel->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
	layout->addWidget( m_classroomStateLabel );
	layout->addLayout( summaryLayout, 1 );
	layout->addWidget( m_classroomToolsLabel, 2 );

	m_lessonButton = new QPushButton( tr( "开始上课" ), m_classroomStatusBar );
	m_lessonButton->setObjectName( QStringLiteral("classroomLessonButton") );
	m_lessonButton->setMinimumHeight( 38 );
	m_lessonButton->setMinimumWidth( 112 );
	layout->addWidget( m_lessonButton );
	connect( m_lessonButton, &QPushButton::clicked, this, [this]() {
		if( lessonActive() ) { endLesson(); }
		else { beginLesson(); }
	} );
}


void ClassroomMasterDialog::setupClassTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );
	layout->setContentsMargins( 0, 0, 0, 0 );
	layout->setSpacing( 6 );

	m_classCombo = new QComboBox( page );
	m_classCombo->setObjectName( QStringLiteral("classroomClassSelector") );
	m_classComboPlaceholder = tr( "请选择班级" );
	m_classCombo->setMinimumWidth( 160 );
	m_classCombo->setSizeAdjustPolicy( QComboBox::AdjustToMinimumContentsLengthWithIcon );
	m_classCombo->setMinimumContentsLength( 18 );
	m_classCombo->addItem( m_classComboPlaceholder );
	auto* classRow = new QHBoxLayout;
	classRow->setSpacing( 6 );
	classRow->addWidget( new QLabel( tr( "当前班级" ), page ) );
	classRow->addWidget( m_classCombo, 1 );
	layout->addLayout( classRow );

	// Keep roster management out of the class selector row. A compact grid
	// prevents six buttons from setting the stacked widget's minimum width.
	auto* rosterTools = new QGridLayout;
	rosterTools->setContentsMargins( 0, 0, 0, 0 );
	rosterTools->setHorizontalSpacing( 6 );
	rosterTools->setVerticalSpacing( 6 );
	auto* addClassButton = new QPushButton( tr( "新建班级" ), page );
	auto* importButton = new QPushButton( tr( "批量导入" ), page );
	importButton->setToolTip( tr( "导入 CSV 或 Excel 表格，可包含班级、座位号、姓名和 IP，支持一次导入多个班级。" ) );
	auto* pasteButton = new QPushButton( tr( "从 Excel 粘贴" ), page );
	pasteButton->setToolTip( tr( "从 Excel/WPS 复制多行后粘贴，可包含班级、座位号、姓名和 IP。" ) );
	auto* templateButton = new QPushButton( tr( "导入模板" ), page );
	auto* exportButton = new QPushButton( tr( "导出名单" ), page );
	auto* saveRosterButton = new QPushButton( tr( "保存修改" ), page );
	const QList<QPushButton*> rosterButtons{ addClassButton, importButton, pasteButton,
		templateButton, exportButton, saveRosterButton };
	for( int index = 0; index < rosterButtons.size(); ++index )
	{
		auto* button = rosterButtons.at( index );
		button->setProperty( "secondary", button != saveRosterButton );
		button->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
		rosterTools->addWidget( button, 0, index );
		rosterTools->setColumnStretch( index, 1 );
	}
	layout->addLayout( rosterTools );

	connect( m_classCombo, &QComboBox::currentTextChanged, this, [this]( const QString& className ) {
		if( m_updatingClassCombos == false ) { switchClass( className ); }
	} );
	connect( addClassButton, &QPushButton::clicked, this, [this]() { addClass(); } );
	connect( importButton, &QPushButton::clicked, this, [this]() { importRoster(); } );
	connect( pasteButton, &QPushButton::clicked, this, [this]() { importRosterPaste(); } );
	connect( templateButton, &QPushButton::clicked, this, [this]() { saveImportTemplate(); } );
	connect( exportButton, &QPushButton::clicked, this, [this]() { exportRoster(); } );
	connect( saveRosterButton, &QPushButton::clicked, this, [this]() { saveRoster(); } );

	auto* onlineRow = new QHBoxLayout;
	onlineRow->setSpacing( 6 );
	m_onlineIpLabel = new QLabel( tr( "正在检测在线设备…" ), page );
	m_onlineIpLabel->setMinimumWidth( 0 );
	m_onlineIpLabel->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
	m_onlineIpLabel->setProperty( "role", QStringLiteral("hint") );
	onlineRow->addWidget( m_onlineIpLabel, 1 );
	auto* detectButton = new QPushButton( tr( "重新检测在线 IP" ), page );
	auto* autoAssignButton = new QPushButton( tr( "自动匹配在线 IP" ), page );
	detectButton->setProperty( "secondary", true );
	onlineRow->addWidget( detectButton );
	onlineRow->addWidget( autoAssignButton );
	layout->addLayout( onlineRow );

	auto* sessionRow = new QHBoxLayout;
	sessionRow->setSpacing( 6 );
	auto* generateKeyButton = new QPushButton( tr( "生成连接密钥" ), page );
	auto* pushKeyButton = new QPushButton( tr( "下发密钥" ), page );
	auto* pushRosterButton = new QPushButton( tr( "下发名单" ), page );
	auto* pushSettingsButton = new QPushButton( tr( "同步设置" ), page );
	auto* syncButton = new QPushButton( tr( "同步到设备目录" ), page );
	for( auto* button : { generateKeyButton, pushKeyButton, pushRosterButton, pushSettingsButton, syncButton } )
	{
		button->setProperty( "secondary", true );
		button->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
		sessionRow->addWidget( button );
	}
	layout->addLayout( sessionRow );

	// The generated key and session id are long enough to widen the entire
	// console when placed beside the action buttons. Keep them on a quiet line.
	m_keyLabel = new QLabel( page );
	m_sessionLabel = new QLabel( page );
	for( auto* label : { m_keyLabel, m_sessionLabel } )
	{
		label->setMinimumWidth( 0 );
		label->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
		label->setProperty( "role", QStringLiteral("hint") );
	}
	auto* sessionInfoRow = new QHBoxLayout;
	sessionInfoRow->setSpacing( 6 );
	sessionInfoRow->addWidget( m_keyLabel, 1 );
	sessionInfoRow->addWidget( m_sessionLabel );
	layout->addLayout( sessionInfoRow );

	connect( detectButton, &QPushButton::clicked, this, [this]() { refreshStatus(); refreshMachines(); } );
	connect( autoAssignButton, &QPushButton::clicked, this, [this]() { assignByIp(); } );
	connect( generateKeyButton, &QPushButton::clicked, this, [this]() { generateKey(); } );
	connect( pushKeyButton, &QPushButton::clicked, this, [this]() { pushKey(); } );
	connect( pushRosterButton, &QPushButton::clicked, this, [this]() { pushRoster(); } );
	connect( pushSettingsButton, &QPushButton::clicked, this, [this]() { pushSettings(); } );
	connect( syncButton, &QPushButton::clicked, this, [this]() {
		saveRoster();
		refreshStatus();
	} );

	m_rosterTable = new QTableWidget( 0, 5, page );
	m_rosterTable->setHorizontalHeaderLabels( { tr( "座位" ), tr( "姓名" ), tr( "IP 地址" ),
												tr( "状态" ), tr( "最近活动" ) } );
	m_rosterTable->horizontalHeader()->setSectionResizeMode( QHeaderView::Stretch );
	m_rosterTable->setSelectionBehavior( QAbstractItemView::SelectRows );
	m_rosterTable->setSelectionMode( QAbstractItemView::ExtendedSelection );
	m_rosterTable->setAlternatingRowColors( true );
	m_rosterTable->setMinimumHeight( 180 );
	layout->addWidget( m_rosterTable, 1 );

	auto* actionGrid = new QGridLayout;
	actionGrid->setHorizontalSpacing( 6 );
	actionGrid->setVerticalSpacing( 6 );
	auto* assignButton = new QPushButton( tr( "按 IP 签到" ), page );
	auto* batchLoginButton = new QPushButton( tr( "批量签到" ), page );
	auto* batchLogoutButton = new QPushButton( tr( "批量签退" ), page );
	auto* forceLogoutButton = new QPushButton( tr( "强制签退" ), page );
	auto* switchButton = new QPushButton( tr( "更换学生" ), page );
	auto* lockButton = new QPushButton( tr( "全部锁屏" ), page );
	auto* unlockButton = new QPushButton( tr( "全部解锁" ), page );
	auto* aiOnButton = new QPushButton( tr( "开启全班 AI" ), page );
	auto* aiOffButton = new QPushButton( tr( "关闭全班 AI" ), page );
	auto* refreshButton = new QPushButton( tr( "刷新状态" ), page );
	auto* onlineLoginButton = new QPushButton( tr( "一键登录在线学生" ), page );
	const QList<QPushButton*> actionButtons{ assignButton, batchLoginButton, batchLogoutButton, forceLogoutButton,
		switchButton, lockButton, unlockButton, aiOnButton, aiOffButton, refreshButton, onlineLoginButton };
	for( int column = 0; column < 5; ++column ) { actionGrid->setColumnStretch( column, 1 ); }
	for( int index = 0; index < actionButtons.size(); ++index )
	{
		auto* button = actionButtons.at( index );
		button->setProperty( "secondary", true );
		button->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
		actionGrid->addWidget( button, index / 5, index % 5 );
	}
	layout->addLayout( actionGrid );

	connect( assignButton, &QPushButton::clicked, this, [this]() { assignByIp(); } );
	connect( batchLoginButton, &QPushButton::clicked, this, [this]() { batchLogin(); } );
	connect( batchLogoutButton, &QPushButton::clicked, this, [this]() { batchLogout(); } );
	connect( forceLogoutButton, &QPushButton::clicked, this, [this]() { forceLogout(); } );
	connect( switchButton, &QPushButton::clicked, this, [this]() { switchStudent(); } );
	connect( lockButton, &QPushButton::clicked, this, [this]() { runQuickTool( QStringLiteral("other.lock"), controlInterfaces() ); } );
	connect( unlockButton, &QPushButton::clicked, this, [this]() { runQuickTool( QStringLiteral("other.unlock"), controlInterfaces() ); } );
	connect( aiOnButton, &QPushButton::clicked, this, [this]() { toggleAi( true ); } );
	connect( aiOffButton, &QPushButton::clicked, this, [this]() { toggleAi( false ); } );
	connect( refreshButton, &QPushButton::clicked, this, [this]() { refreshStatus(); refreshMachines(); } );
	connect( onlineLoginButton, &QPushButton::clicked, this, [this]() { batchLogin(); } );

	auto* quickRow = new QHBoxLayout;
	quickRow->setSpacing( 6 );
	m_quickIp = new QLineEdit( page );
	m_quickIp->setPlaceholderText( tr( "IP 地址" ) );
	m_quickSeat = new QLineEdit( page );
	m_quickSeat->setPlaceholderText( tr( "座位号" ) );
	m_quickName = new QLineEdit( page );
	m_quickName->setPlaceholderText( tr( "学生姓名" ) );
	for( auto* edit : { m_quickIp, m_quickSeat, m_quickName } )
	{
		edit->setMinimumWidth( 0 );
		edit->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
	}
	auto* quickButton = new QPushButton( tr( "按 IP 快速签到" ), page );
	quickButton->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
	quickRow->addWidget( new QLabel( tr( "快速签到" ), page ) );
	quickRow->addWidget( m_quickIp, 2 );
	quickRow->addWidget( m_quickSeat, 1 );
	quickRow->addWidget( m_quickName, 1 );
	quickRow->addWidget( quickButton );
	layout->addLayout( quickRow );
	connect( quickButton, &QPushButton::clicked, this, [this]() { quickLoginByIp(); } );

	addPage( page, tr( "班级与签到" ), -1, QStringLiteral("class") );
}


void ClassroomMasterDialog::refreshRosterTable()
{
	const QSignalBlocker blocker( m_classCombo );
	m_updatingClassCombos = true;
	const auto previous = m_selectedClassName;
	m_classCombo->clear();
	m_classCombo->addItem( m_classComboPlaceholder );
	m_classCombo->addItems( m_roster.classNames() );
	if( previous.isEmpty() == false )
	{
		m_classCombo->setCurrentText( previous );
	}
	if( m_seatClassCombo )
	{
		const QSignalBlocker seatBlocker( m_seatClassCombo );
		m_seatClassCombo->clear();
		m_seatClassCombo->addItem( m_classComboPlaceholder );
		m_seatClassCombo->addItems( m_roster.classNames() );
		m_seatClassCombo->setCurrentIndex( m_classCombo->currentIndex() );
	}
	m_updatingClassCombos = false;
	m_selectedClassName = m_classCombo->currentIndex() > 0 ? m_classCombo->currentText() : QString{};

	const auto* item = m_roster.findClass( currentClassName() );
	const QSignalBlocker tableBlocker( m_rosterTable );
	m_rosterTable->setRowCount( item ? item->students.size() : 0 );
	if( item == nullptr ) { return; }

	for( int row = 0; row < item->students.size(); ++row )
	{
		const auto& student = item->students.at( row );
		auto* seatItem = new QTableWidgetItem( student.seat );
		auto* nameItem = new QTableWidgetItem( student.name );
		auto* ipItem = new QTableWidgetItem( student.ip );
		auto* statusItem = new QTableWidgetItem( m_status.value( student.ip, tr( "未签到" ) ) );
		auto* activityItem = new QTableWidgetItem( {} );
		statusItem->setFlags( statusItem->flags() & ~Qt::ItemIsEditable );
		activityItem->setFlags( activityItem->flags() & ~Qt::ItemIsEditable );
		m_rosterTable->setItem( row, 0, seatItem );
		m_rosterTable->setItem( row, 1, nameItem );
		m_rosterTable->setItem( row, 2, ipItem );
		m_rosterTable->setItem( row, 3, statusItem );
		m_rosterTable->setItem( row, 4, activityItem );
	}
	refreshStatus();
}


bool ClassroomMasterDialog::switchClass( const QString& className )
{
	if( m_updatingClassCombos ) { return true; }
	const auto selected = className == m_classComboPlaceholder ? QString{} : className.trimmed();
	const auto previous = m_selectedClassName;
	if( selected == previous ) { return true; }
	if( selected.isEmpty() == false && m_roster.findClass( selected ) == nullptr ) { return false; }
	if( lessonActive() )
	{
		QMessageBox::information( this, windowTitle(), tr( "当前正在上课，请先结束上课再切换班级。" ) );
		QSignalBlocker classBlocker( m_classCombo );
		QSignalBlocker seatBlocker( m_seatClassCombo );
		m_classCombo->setCurrentText( previous.isEmpty() ? m_classComboPlaceholder : previous );
		if( m_seatClassCombo ) { m_seatClassCombo->setCurrentText( previous.isEmpty() ? m_classComboPlaceholder : previous ); }
		return false;
	}
	const auto answer = QMessageBox::question( this, windowTitle(),
		selected.isEmpty() ? tr( "取消当前班级后，所有学生端登录都会失效。是否继续？" ) :
			tr( "选择或切换班级会下线所有学生端登录。IP 与座位绑定保持不变，学生可重新签到，教师也可一键登录在线学生。\n\n是否切换到%1？" ).arg( selected ),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
	if( answer == QMessageBox::No )
	{
		QSignalBlocker classBlocker( m_classCombo );
		QSignalBlocker seatBlocker( m_seatClassCombo );
		m_classCombo->setCurrentText( previous.isEmpty() ? m_classComboPlaceholder : previous );
		if( m_seatClassCombo ) { m_seatClassCombo->setCurrentText( previous.isEmpty() ? m_classComboPlaceholder : previous ); }
		return false;
	}

	if( previous.isEmpty() == false )
	{
		const auto previousStates = m_store.identityStates( previous );
		for( auto it = previousStates.constBegin(); it != previousStates.constEnd(); ++it )
		{
			ClassroomEvent event;
			event.timestamp = QDateTime::currentDateTime();
			event.sessionId = currentSessionId();
			event.className = previous;
			event.host = tr( "教师端" );
			event.ip = it.key();
			event.type = EventType::logout();
			event.detail = tr( "切换班级，学生端登录已失效" );
			m_store.append( event );
		}
	}
	m_classIdentityEpoch = selected.isEmpty() ? QString{} :
		QUuid::createUuid().toString( QUuid::WithoutBraces );
	m_selectedClassName = selected;
	const QSignalBlocker classBlocker( m_classCombo );
	const QSignalBlocker seatBlocker( m_seatClassCombo );
	m_classCombo->setCurrentText( selected.isEmpty() ? m_classComboPlaceholder : selected );
	if( m_seatClassCombo ) { m_seatClassCombo->setCurrentText( selected.isEmpty() ? m_classComboPlaceholder : selected ); }
	if( m_scorePanel ) { m_scorePanel->setClassName( selected ); }
	if( m_shopPanel ) { m_shopPanel->setClassName( selected ); }
	if( m_bridge ) { m_bridge->setClassName( selected ); }
	if( m_seatGrid ) { m_seatGrid->setClassName( selected ); }
	m_checkInNames.clear();
	m_checkInTimes.clear();
	m_checkInStarted = {};
	m_status.clear();
	pushRoster();
	refreshRosterTable();
	refreshCheckIn();
	refreshSeatGrid();
	updateClassroomStatus();
	setToolStatus( selected.isEmpty() ? tr( "尚未选择班级。" ) :
		tr( "已切换到%1，所有学生端登录已失效；可点击“一键登录在线学生”。" ).arg( selected ) );
	return true;
}


void ClassroomMasterDialog::refreshStatus()
{
	refreshSeatGrid();
	const auto states = m_store.identityStates( currentClassName() );
	m_status.clear();
	for( auto it = states.constBegin(); it != states.constEnd(); ++it )
	{
		m_status.insert( it.key(), tr( "已签到：%1" ).arg( it.value() ) );
	}
	const auto lastActivity = m_store.lastActivities();

	const QSignalBlocker blocker( m_rosterTable );
	for( int row = 0; row < m_rosterTable->rowCount(); ++row )
	{
		auto* ipItem = m_rosterTable->item( row, 2 );
		if( ipItem == nullptr ) { continue; }
		const auto ip = ipItem->text().trimmed();
		if( auto* statusItem = m_rosterTable->item( row, 3 ) )
		{
			statusItem->setText( m_status.value( ip, tr( "未签到" ) ) );
		}
		if( auto* activityItem = m_rosterTable->item( row, 4 ) )
		{
			activityItem->setText( lastActivity.contains( ip ) ?
									   lastActivity.value( ip ).toString( QStringLiteral("HH:mm:ss") ) : QString{} );
		}
	}

	if( m_onlineIpLabel )
	{
		const auto ips = onlineIps();
		const auto text = ips.isEmpty() ? tr( "暂未发现在线学生机。" )
			: tr( "在线 %1 台：%2" ).arg( ips.size() ).arg( ips.join( QStringLiteral("、") ) );
		m_onlineIpLabel->setText( text );
		m_onlineIpLabel->setToolTip( text );
	}
	if( m_keyLabel )
	{
		const auto key = sessionKey();
		const auto text = tr( "密钥：%1" ).arg( key.isEmpty() ? tr( "未生成" ) : key );
		m_keyLabel->setText( text );
		m_keyLabel->setToolTip( text );
	}
	updateClassroomStatus();
}


void ClassroomMasterDialog::setCurrentLesson( const QString& lessonId )
{
	m_currentLessonId = lessonId;
	if( m_scorePanel )
	{
		if( lessonId.isEmpty() == false ) { m_scorePanel->setCurrentLessonId( lessonId ); }
		else { m_scorePanel->setClassName( currentClassName() ); }
	}
	persistClassroomState();
	updateClassroomStatus();
	lessonChanged();
}


void ClassroomMasterDialog::persistClassroomState()
{
	m_configuration.setCurrentLessonId( m_currentLessonId );
	m_configuration.setLastActiveTools( m_activeTools );
	m_configuration.flushStore();
}


void ClassroomMasterDialog::updateClassroomStatus()
{
	if( m_classroomStateLabel == nullptr ) { return; }
	const auto topic = m_lessonTopic ? m_lessonTopic->text().trimmed() : QString{};
	if( lessonActive() )
	{
		m_classroomStateLabel->setText( tr( "上课中" ) );
		m_classroomStateLabel->setProperty( "state", QStringLiteral("success") );
	}
	else
	{
		// Not in a lesson is never "success": keep both branches in the warning
		// colour so 保留工具 no longer reads as 课堂进行中.
		m_classroomStateLabel->setText( m_activeTools.isEmpty() ? tr( "未上课" ) : tr( "未上课 · 工具保留" ) );
		m_classroomStateLabel->setProperty( "state", QStringLiteral("warning") );
	}
	m_classroomStateLabel->style()->unpolish( m_classroomStateLabel );
	m_classroomStateLabel->style()->polish( m_classroomStateLabel );
	m_classroomStateLabel->setAccessibleDescription( m_classroomStateLabel->text() );

	const auto classText = tr( "班级：%1" ).arg( currentClassName().isEmpty() ? tr( "未选择" ) : currentClassName() );
	m_classroomClassLabel->setText( classText );
	m_classroomClassLabel->setToolTip( classText );
	if( m_classroomTopicLabel )
	{
		const auto topicText = topic.isEmpty() ? QString{} : tr( "课题：%1" ).arg( topic );
		m_classroomTopicLabel->setText( topicText );
		m_classroomTopicLabel->setToolTip( topicText );
		m_classroomTopicLabel->setVisible( topic.isEmpty() == false );
	}

	QStringList toolNames;
	for( const auto& tool : m_activeTools ) { toolNames.append( activeToolName( tool ) ); }
	const auto fullToolsText = tr( "当前工具：%1" ).arg( toolNames.isEmpty() ? tr( "无" ) : toolNames.join( QStringLiteral("、") ) );
	auto toolsText = fullToolsText;
	if( toolNames.size() > 2 )
	{
		toolsText = tr( "课堂工具：%1、%2 等 %3 项" )
			.arg( toolNames.at( 0 ), toolNames.at( 1 ) ).arg( toolNames.size() );
	}
	else if( toolNames.isEmpty() == false )
	{
		toolsText = tr( "课堂工具：%1" ).arg( toolNames.join( QStringLiteral("、") ) );
	}
	m_classroomToolsLabel->setText( toolsText );
	m_classroomToolsLabel->setToolTip( fullToolsText );
	if( m_lessonButton )
	{
		m_lessonButton->setText( lessonActive() ? tr( "结束上课…" ) : tr( "开始上课" ) );
		m_lessonButton->setToolTip( lessonActive() ?
			tr( "保存本节课数据并退出课堂模式；课堂工具会保留。" ) :
			tr( "创建课次、下发课堂设置并发起全班签到。" ) );
		m_lessonButton->setProperty( "danger", lessonActive() );
		m_lessonButton->style()->unpolish( m_lessonButton );
		m_lessonButton->style()->polish( m_lessonButton );
	}
}


QString ClassroomMasterDialog::activeToolName( const QString& id )
{
	if( id == QStringLiteral("broadcast.all") ) { return tr( "屏幕广播" ); }
	if( id == QStringLiteral("protection.on") ) { return tr( "学生保护" ); }
	if( id == QStringLiteral("uwf.on") ) { return tr( "UWF 写保护" ); }
	if( id == QStringLiteral("gateway.disable") ) { return tr( "禁止上网" ); }
	if( id == QStringLiteral("silence.show") ) { return tr( "肃静页" ); }
	if( id == QStringLiteral("appblock.apply") ) { return tr( "应用拦截" ); }
	if( id == QStringLiteral("webblock.apply") ) { return tr( "网址拦截" ); }
	if( id == QStringLiteral("other.mute") ) { return tr( "静音" ); }
	if( id == QStringLiteral("other.lock") ) { return tr( "锁屏" ); }
	return id;
}


void ClassroomMasterDialog::updateActiveTools()
{
	m_protectionOn = m_activeTools.contains( QStringLiteral("protection.on") );
	m_uwfOn = m_activeTools.contains( QStringLiteral("uwf.on") );
	m_gatewayBlocked = m_activeTools.contains( QStringLiteral("gateway.disable") );
	m_silenceShown = m_activeTools.contains( QStringLiteral("silence.show") );
	m_appBlockOn = m_activeTools.contains( QStringLiteral("appblock.apply") );
	m_webBlockOn = m_activeTools.contains( QStringLiteral("webblock.apply") );
	m_muted = m_activeTools.contains( QStringLiteral("other.mute") );
	refreshQuickToggles();
	updateClassroomStatus();
	activeToolsChanged();
}


void ClassroomMasterDialog::persistActiveTools()
{
	m_configuration.setLastActiveTools( m_activeTools );
	if( lessonActive() )
	{
		ClassroomScoreBook book( dataDirectory() );
		QLockFile lock( book.filePath( currentClassName() ) + QStringLiteral(".lock") );
		if( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) && lockScoreBook( lock ) &&
			book.load( currentClassName() ) )
		{
			book.setActiveTools( m_currentLessonId, m_activeTools );
		}
	}
	m_configuration.flushStore();
}


void ClassroomMasterDialog::closeActiveTools()
{
	const auto tools = m_activeTools;
	const auto close = [this]( const QString& id ) { runQuickTool( id, controlInterfaces() ); };
	if( tools.contains( QStringLiteral("broadcast.all") ) ) { close( QStringLiteral("broadcast.stop") ); }
	if( tools.contains( QStringLiteral("protection.on") ) ) { close( QStringLiteral("protection.off") ); }
	if( tools.contains( QStringLiteral("uwf.on") ) ) { close( QStringLiteral("uwf.off") ); }
	if( tools.contains( QStringLiteral("gateway.disable") ) ) { close( QStringLiteral("gateway.enable") ); }
	if( tools.contains( QStringLiteral("silence.show") ) ) { close( QStringLiteral("silence.hide") ); }
	if( tools.contains( QStringLiteral("appblock.apply") ) ) { close( QStringLiteral("appblock.clear") ); }
	if( tools.contains( QStringLiteral("webblock.apply") ) ) { close( QStringLiteral("webblock.clear") ); }
	if( tools.contains( QStringLiteral("other.mute") ) ) { close( QStringLiteral("other.unmute") ); }
	if( tools.contains( QStringLiteral("other.lock") ) ) { close( QStringLiteral("other.unlock") ); }
}


void ClassroomMasterDialog::restoreActiveTools()
{
	// runQuickTool() rewrites m_activeTools, so iterate over a copy.
	const auto tools = m_activeTools;
	for( const auto& tool : tools )
	{
		runQuickTool( tool, controlInterfaces() );
	}
}


void ClassroomMasterDialog::restoreClassroomState()
{
	m_activeTools = m_configuration.lastActiveTools();
	const auto lessonId = m_configuration.currentLessonId();
	if( lessonId.isEmpty() == false )
	{
		for( const auto& className : m_roster.classNames() )
		{
			ClassroomScoreBook book( dataDirectory() );
			if( book.load( className ) == false ) { continue; }
			for( const auto& lesson : book.activeLessons() )
			{
				if( lesson.id != lessonId ) { continue; }
				const QSignalBlocker classBlocker( m_classCombo );
				const QSignalBlocker seatBlocker( m_seatClassCombo );
				m_selectedClassName = className;
				m_classIdentityEpoch = QUuid::createUuid().toString( QUuid::WithoutBraces );
				m_classCombo->setCurrentText( className );
				if( m_seatClassCombo ) { m_seatClassCombo->setCurrentText( className ); }
				if( m_scorePanel ) { m_scorePanel->setClassName( className ); }
				if( m_shopPanel ) { m_shopPanel->setClassName( className ); }
				if( m_bridge ) { m_bridge->setClassName( className ); }
				if( m_seatGrid ) { m_seatGrid->setClassName( className ); }
				if( m_lessonTopic ) { m_lessonTopic->setText( lesson.topic ); }
				m_currentLessonId = lesson.id;
				m_activeTools = lesson.activeTools.isEmpty() ? m_activeTools : lesson.activeTools;
				break;
			}
			if( lessonActive() ) { break; }
		}
		if( lessonActive() == false )
		{
			m_configuration.setCurrentLessonId( {} );
			m_configuration.flushStore();
		}
	}
	if( m_scorePanel && lessonActive() ) { m_scorePanel->setCurrentLessonId( m_currentLessonId ); }
	updateActiveTools();
	if( lessonActive() )
	{
		m_master.setClassroomMode( true );
		QTimer::singleShot( 0, this, [this]() { restoreActiveTools(); } );
	}
}


bool ClassroomMasterDialog::persistSettings()
{
	if( m_settings.save() == false )
	{
		QMessageBox::warning( this, windowTitle(), tr( "无法保存 %1" ).arg( m_settings.filePath() ) );
		return false;
	}
	++m_settingsRevision;
	synchronizeSettings();
	return true;
}


bool ClassroomMasterDialog::persistRoster()
{
	if( m_roster.save() ) { return true; }
	QMessageBox::warning( this, windowTitle(), tr( "无法将名单保存到 %1" ).arg( m_roster.filePath() ) );
	return false;
}


void ClassroomMasterDialog::addClass()
{
	bool ok = false;
	const auto name = QInputDialog::getText( this, windowTitle(), tr( "新班级名称：" ), QLineEdit::Normal, {}, &ok );
	if( ok == false || name.trimmed().isEmpty() ) { return; }
	if( m_roster.findClass( name.trimmed() ) != nullptr ) { return; }
	ClassroomClass newClass;
	newClass.name = name.trimmed();
	m_roster.classes().append( newClass );
	persistRoster();
	refreshRosterTable();
}


void ClassroomMasterDialog::saveRoster()
{
	auto* item = m_roster.findClass( currentClassName() );
	if( item == nullptr ) { return; }
	QVector<ClassroomStudent> students;
	QMap<QString, QString> seatByIp;
	QSet<QString> seats;
	for( int row = 0; row < m_rosterTable->rowCount(); ++row )
	{
		ClassroomStudent student;
		student.seat = m_rosterTable->item( row, 0 ) ? m_rosterTable->item( row, 0 )->text().trimmed() : QString{};
		student.name = m_rosterTable->item( row, 1 ) ? m_rosterTable->item( row, 1 )->text().trimmed() : QString{};
		student.ip = m_rosterTable->item( row, 2 ) ? m_rosterTable->item( row, 2 )->text().trimmed() : QString{};
		if( student.seat.isEmpty() && student.name.isEmpty() ) { continue; }

		// Two seats on one machine is a data error: any identity push to that IP
		// would overwrite the other student. Refuse instead of guessing.
		if( student.ip.isEmpty() == false )
		{
			if( seatByIp.contains( student.ip ) )
			{
				QMessageBox::warning( this, windowTitle(),
									  tr( "IP %1 已被座位 %2 和座位 %3 在班级 %4 中占用。 "
										  "Each student needs a different machine." )
										  .arg( student.ip, seatByIp.value( student.ip ), student.seat,
												currentClassName() ) );
				return;
			}
			seatByIp.insert( student.ip, student.seat );
		}
		if( student.seat.isEmpty() == false )
		{
			if( seats.contains( student.seat ) )
			{
				QMessageBox::warning( this, windowTitle(),
									  tr( "座位 %1 在班级 %2 中出现两次。" )
										  .arg( student.seat, currentClassName() ) );
				return;
			}
			seats.insert( student.seat );
		}
		students.append( student );
	}
	item->students = students;
	if( m_roster.save() == false )
	{
		QMessageBox::warning( this, windowTitle(), tr( "无法将名单保存到 %1" ).arg( m_roster.filePath() ) );
		return;
	}
	pushRoster();
	registerComputers( item->students );
}


void ClassroomMasterDialog::registerComputers( const QVector<ClassroomStudent>& students )
{
	const auto className = currentClassName();
	if( className.isEmpty() ) { return; }

	auto& configuration = IkebackCore::config();
	if( configuration.isStoreWritable() == false )
	{
		QMessageBox::information( this, windowTitle(),
								  tr( "ikeback 教师端无法写入全局计算机目录。"
									  "请以管理员身份运行，或使用 ikeback 配置程序。"
									  "IP 地址仍可直接访问。" ) );
		return;
	}
	auto objects = configuration.value( QStringLiteral("NetworkObjects"), QStringLiteral("BuiltinDirectory"),
										QJsonArray() ).toJsonArray();

	QUuid locationUid;
	for( const auto& value : objects )
	{
		const auto object = value.toObject();
		if( object.value( QStringLiteral("Type") ).toInt() == static_cast<int>( NetworkObject::Type::Location ) &&
			object.value( QStringLiteral("Name") ).toString() == className )
		{
			locationUid = QUuid( object.value( QStringLiteral("Uid") ).toString() );
		}
	}

	if( locationUid.isNull() )
	{
		locationUid = QUuid::createUuid();
		objects.append( NetworkObject( NetworkObject::Type::Location, className, {}, {}, {},
									   locationUid, QUuid() ).toJson() );
	}

	// Replace this class' hosts instead of accumulating stale IPs from previous lessons.
	QJsonArray otherObjects;
	for( const auto& value : objects )
	{
		const auto object = value.toObject();
		const auto parentUid = QUuid( object.value( QStringLiteral("ParentUid") ).toString() );
		if( parentUid == locationUid &&
			object.value( QStringLiteral("Type") ).toInt() == static_cast<int>( NetworkObject::Type::Host ) )
		{
			continue;
		}
		otherObjects.append( value );
	}

	QSet<QString> writtenAddresses;
	QMap<QString, QUuid> existingUids;
	for( const auto& value : objects )
	{
		const auto object = value.toObject();
		if( QUuid( object.value( QStringLiteral("ParentUid") ).toString() ) == locationUid &&
			object.value( QStringLiteral("Type") ).toInt() == static_cast<int>( NetworkObject::Type::Host ) )
		{
			const auto address = object.value( QStringLiteral("HostAddress") ).toString();
			if( address.isEmpty() == false )
			{
				existingUids.insert( address.toLower(), QUuid( object.value( QStringLiteral("Uid") ).toString() ) );
			}
		}
	}
	QJsonArray newObjects = otherObjects;
	for( const auto& student : students )
	{
		if( student.ip.isEmpty() || writtenAddresses.contains( student.ip.toLower() ) ) { continue; }
		const auto displayName = QStringLiteral("%1 %2").arg( student.seat, student.name ).trimmed();
		const auto uid = existingUids.value( student.ip.toLower(), QUuid::createUuid() );
		newObjects.append( NetworkObject( NetworkObject::Type::Host, displayName, student.ip, {}, {},
										  uid, locationUid ).toJson() );
		writtenAddresses.insert( student.ip.toLower() );
	}

	if( newObjects == objects ) { return; }
	configuration.setValue( QStringLiteral("NetworkObjects"), newObjects, QStringLiteral("BuiltinDirectory") );
	configuration.flushStore();
	if( auto* directory = IkebackCore::networkObjectDirectoryManager().configuredDirectory() )
	{
		directory->update();
	}
}


void ClassroomMasterDialog::importRoster()
{
	const auto fileName = QFileDialog::getOpenFileName(
		this, tr( "导入班级表" ), {},
		tr( "Tables (*.csv *.txt *.tsv);;CSV files (*.csv);;All files (*)" ) );
	if( fileName.isEmpty() ) { return; }

	QString error;
	ClassroomImportReport report;
	if( m_roster.importTableFile( fileName, currentClassName(), &report, &error ) == false )
	{
		QMessageBox::warning( this, windowTitle(),
							  error.isEmpty() ? tr( "该文件没有可导入的内容。" ) : error );
		return;
	}
	if( persistRoster() == false ) { return; }
	refreshRosterTable();
	pushRoster();
	if( const auto* imported = m_roster.findClass( currentClassName() ) )
	{
		registerComputers( imported->students );
	}
	reportImport( report );
}


void ClassroomMasterDialog::importRosterPaste()
{
	QDialog dialog( this );
	dialog.setWindowTitle( tr( "从 Excel 粘贴学生名单" ) );
	auto* layout = new QVBoxLayout( &dialog );
	auto* hint = new QLabel( tr( "在 Excel/WPS 中选中学生行并复制（Ctrl+C），然后粘贴到这里。\n"
								 "列顺序：班级、座位号、学生姓名、IP 地址。"
								 "班级列可省略，省略时使用当前班级。" ),
							 &dialog );
	hint->setWordWrap( true );
	layout->addWidget( hint );

	auto* editor = new QPlainTextEdit( &dialog );
	editor->setPlaceholderText( tr( "3年级1班\t1\t张三\t192.168.1.101" ) );
	editor->setMinimumSize( 520, 260 );
	layout->addWidget( editor, 1 );

	auto* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
	layout->addWidget( buttons );
	connect( buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
	connect( editor, &QPlainTextEdit::textChanged, &dialog, [&dialog, editor, buttons]() {
		buttons->button( QDialogButtonBox::Ok )->setEnabled( editor->toPlainText().trimmed().isEmpty() == false );
	} );
	buttons->button( QDialogButtonBox::Ok )->setEnabled( false );

	if( dialog.exec() != QDialog::Accepted ) { return; }
	const auto text = editor->toPlainText();
	if( text.trimmed().isEmpty() ) { return; }

	ClassroomImportReport report;
	if( m_roster.importTable( text, currentClassName(), &report ) == false )
	{
		QMessageBox::warning( this, windowTitle(), tr( "粘贴的文本中没有可导入的内容。" ) );
		return;
	}
	if( persistRoster() == false ) { return; }
	refreshRosterTable();
	pushRoster();
	if( const auto* imported = m_roster.findClass( currentClassName() ) )
	{
		registerComputers( imported->students );
	}
	reportImport( report );
}


void ClassroomMasterDialog::saveImportTemplate()
{
	const auto fileName = QFileDialog::getSaveFileName(
		this, tr( "保存导入模板" ),
		QDir( dataDirectory() ).filePath( QStringLiteral("ikeback-students-template.csv") ),
		tr( "CSV files (*.csv)" ) );
	if( fileName.isEmpty() ) { return; }

	QFile file( fileName );
	if( file.open( QFile::WriteOnly | QFile::Truncate ) == false )
	{
		QMessageBox::warning( this, windowTitle(), tr( "无法写入 %1" ).arg( fileName ) );
		return;
	}
	const auto templ = ClassroomRoster::importTemplate();
	if( file.write( templ ) != templ.size() )
	{
		file.close();
		QMessageBox::warning( this, windowTitle(), tr( "无法写入 %1" ).arg( fileName ) );
		return;
	}
	file.close();
	QMessageBox::information( this, windowTitle(),
							  tr( "模板已保存到 %1。请用 Excel/WPS 填写后，使用 "
								  "\"Import table\" or \"Paste from Excel\"." ).arg( fileName ) );
}


void ClassroomMasterDialog::reportImport( const ClassroomImportReport& report )
{
	QString text = tr( "已导入 %1 名学生，共 %2 个班级。" )
					   .arg( report.students ).arg( qMax( 1, report.classes ) );
	if( report.overwritten > 0 )
	{
		text += QLatin1Char('\n') + tr( "%1 existing seats were updated." ).arg( report.overwritten );
	}
	if( report.ipConflicts > 0 )
	{
		text += QLatin1Char('\n') + tr( "%1 rows were skipped: that IP is already used by another seat "
										"in the same class." ).arg( report.ipConflicts );
	}
	if( report.problems.isEmpty() == false )
	{
		text += QLatin1Char('\n') + QLatin1Char('\n') + report.problems.join( QLatin1Char('\n') );
		QMessageBox::warning( this, windowTitle(), text );
	}
	else
	{
		QMessageBox::information( this, windowTitle(), text );
	}
}


bool ClassroomMasterDialog::upsertStudent( const QString& className, const QString& seat,
										   const QString& name, const QString& ip )
{
	if( className.isEmpty() || name.isEmpty() ) { return false; }

	auto* item = m_roster.findClass( className );
	if( item == nullptr )
	{
		ClassroomClass newClass;
		newClass.name = className;
		m_roster.classes().append( newClass );
		item = m_roster.findClass( className );
	}
	if( item == nullptr ) { return false; }

	// The same machine (IP) must not host two students of the same class: the
	// teacher would otherwise push two conflicting identities to one worker.
	if( ip.isEmpty() == false )
	{
		for( const auto& existing : item->students )
		{
			if( existing.ip == ip && existing.seat != seat )
			{
				QMessageBox::warning( this, windowTitle(),
									  tr( "IP %1 已被班级 %4 中座位 %2（%3）占用。" )
										  .arg( ip, existing.seat, existing.name, className ) );
				return false;
			}
		}
	}

	for( auto& existing : item->students )
	{
		if( existing.seat == seat && seat.isEmpty() == false )
		{
			existing.name = name;
			existing.ip = ip;
			return true;
		}
	}
	ClassroomStudent student;
	student.seat = seat;
	student.name = name;
	student.ip = ip;
	item->students.append( student );
	return true;
}


void ClassroomMasterDialog::exportRoster()
{
	const auto fileName = QFileDialog::getSaveFileName( this, tr( "导出班级名单" ),
													   QDir( dataDirectory() ).filePath( currentClassName() + QStringLiteral(".csv") ),
													   tr( "CSV files (*.csv)" ) );
	if( fileName.isEmpty() ) { return; }
	QString error;
	if( m_roster.exportCsv( fileName, currentClassName(), &error ) == false )
	{
		QMessageBox::warning( this, windowTitle(), error );
	}
}


void ClassroomMasterDialog::showPage( const QString& pageName )
{
	if( pageName == QStringLiteral("levels") && m_scorePanel )
	{
		// The panel itself is wrapped in a scroll area, so the tab has to be
		// selected by its page key instead of by the panel pointer.
		showPage( QStringLiteral("score") );
		QMetaObject::invokeMethod( m_scorePanel, "showRules" );
		return;
	}
	for( int index = 0; index < m_tabs->count(); ++index )
	{
		auto* page = m_tabs->widget( index );
		if( page && page->property( "ikebackPageKey" ).toString() == pageName )
		{
			m_tabs->setCurrentWidget( page );
			return;
		}
	}
}


bool ClassroomMasterDialog::beginLesson()
{
	if( currentClassName().isEmpty() )
	{
		QMessageBox::warning( this, windowTitle(), tr( "请先创建或选择一个班级。" ) );
		return false;
	}
	if( lessonActive() )
	{
		m_master.setClassroomMode( true );
		show();
		raise();
		showPage( QStringLiteral("seats") );
		return true;
	}
	if( m_activeTools.isEmpty() == false )
	{
		const auto answer = QMessageBox::question( this, windowTitle(),
			tr( "上次课堂保留了 %1 个工具。是否继续用于本节课？" ).arg( m_activeTools.size() ),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes );
		if( answer == QMessageBox::No )
		{
			closeActiveTools();
			m_activeTools.clear();
			updateActiveTools();
			persistClassroomState();
		}
	}

	m_sessionId.clear();
	currentSessionId();
	generateKey();
	const auto topic = m_lessonTopic && m_lessonTopic->text().trimmed().isEmpty() == false ?
						   m_lessonTopic->text().trimmed() : QStringLiteral("开始上课");
	QString lessonId;
	{
		ClassroomScoreBook book( dataDirectory() );
		QLockFile lock( book.filePath( currentClassName() ) + QStringLiteral( ".lock" ) );
		if( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) == false ||
			lockScoreBook( lock ) == false )
		{
			QMessageBox::warning( this, windowTitle(),
				tr( "无法锁定“%1”的积分账本，可能另一个教师端窗口正在使用它。请关闭其他窗口后重试。" )
					.arg( currentClassName() ) );
			setToolStatus( tr( "开始上课失败：积分账本正被其他窗口占用。" ) );
			return false;
		}
		if( book.load( currentClassName() ) == false )
		{
			QMessageBox::warning( this, windowTitle(),
				tr( "无法加载“%1”的积分账本（文件：%2）。请检查数据目录权限后重试。" )
					.arg( currentClassName(), book.filePath( currentClassName() ) ) );
			setToolStatus( tr( "开始上课失败：无法加载积分账本。" ) );
			return false;
		}
		lessonId = book.ensureLesson( QDate::currentDate(), topic );
		if( lessonId.isEmpty() == false && book.setActiveTools( lessonId, m_activeTools ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法保存本节课的课堂工具状态。" ) );
			setToolStatus( tr( "开始上课失败：无法保存课堂工具状态。" ) );
			return false;
		}
	}
	if( lessonId.isEmpty() )
	{
		QMessageBox::warning( this, windowTitle(), tr( "无法将课次保存到积分账本。" ) );
		setToolStatus( tr( "开始上课失败：无法创建课次。" ) );
		return false;
	}
	setCurrentLesson( lessonId );
	pushSettings();
	pushRoster();
	pushKey();
	startCheckIn();
	m_master.setClassroomMode( true );
	show();
	raise();
	showPage( QStringLiteral("seats") );
	appendTeacherEvent( EventType::connection(), tr( "课堂已开始：%1" ).arg( currentClassName() ) );
	return true;
}


bool ClassroomMasterDialog::endLesson()
{
	if( lessonActive() == false ) { return false; }
	const auto answer = QMessageBox::question( this, windowTitle(),
		tr( "确认结束“%1”本节课吗？\n\n系统会保存本节课数据并退出课堂模式，已启用的课堂工具将保留。" )
			.arg( currentClassName().isEmpty() ? tr( "当前班级" ) : currentClassName() ),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
	if( answer != QMessageBox::Yes ) { return false; }
	{
		ClassroomScoreBook book( dataDirectory() );
		QLockFile lock( book.filePath( currentClassName() ) + QStringLiteral( ".lock" ) );
		if( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) == false ||
			lockScoreBook( lock ) == false ||
			book.load( currentClassName() ) == false ||
			book.setActiveTools( m_currentLessonId, m_activeTools ) == false ||
			book.finishLesson( m_currentLessonId ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法保存本节课的结束状态，课堂仍保持进行中。" ) );
			return false;
		}
	}
	setCurrentLesson( {} );
	m_master.setClassroomMode( false );
	pushKey();
	appendTeacherEvent( EventType::connection(), tr( "课堂已结束：%1" ).arg( currentClassName() ) );
	setToolStatus( tr( "当前课堂已结束，已保留课堂工具，可返回监控模式。" ) );
	return true;
}


void ClassroomMasterDialog::startCheckInFromToolBar()
{
	if( lessonActive() )
	{
		m_master.setClassroomMode( true );
		showPage( QStringLiteral("seats") );
	}
	startCheckIn();
	if( lessonActive() == false )
	{
		if( auto* mainWindow = qobject_cast<QMainWindow*>( m_master.mainWindow() ) )
		{
			mainWindow->statusBar()->showMessage( tr( "已发起临时签到，不进入课堂模式。" ), 8000 );
		}
	}
}


void ClassroomMasterDialog::generateKey()
{
	auto object = m_settings.object();
	// 128 bit from the system CSP, hex encoded. This key authorises the mobile
	// bridge only; it is NEVER sent to a student machine.
	object.insert( QStringLiteral("sessionKey"), ClassroomSecrets::generateBridgeKey() );
	m_settings.setObject( object );
	persistSettings();
	if( m_bridge ) { m_bridge->setSettings( settingsJson() ); }
	refreshStatus();
	pushKey();
	appendTeacherEvent( EventType::lock(), tr( "已生成新的手机桥密钥" ) );
}


void ClassroomMasterDialog::pushSettings()
{
	synchronizeSettings( true );
}


void ClassroomMasterDialog::synchronizeSettings( bool force )
{
	auto message = Classroom::message( Command::SetSettings );
	message.addArgument( Argument::SettingsJson,
						 QString::fromUtf8( QJsonDocument( settingsForStudents() ).toJson( QJsonDocument::Compact ) ) );
	message.addArgument( Argument::Revision, m_settingsRevision );
	message.addArgument( Argument::Enabled, lessonActive() );
	for( const auto& controlInterface : controlInterfaces() )
	{
		if( controlInterface.isNull() || controlInterface->state() != ComputerControlInterface::State::Connected )
		{
			continue;
		}
		const auto ip = ipOfInterface( controlInterface.data() );
		if( force || m_settingsAcks.value( ip, -1 ) != m_settingsRevision )
		{
			controlInterface->sendFeatureMessage( message );
		}
	}
}


void ClassroomMasterDialog::pushRoster()
{
	auto message = Classroom::message( Command::SetRoster );
	message.addArgument( Argument::RosterJson, m_roster.toJson() )
		 .addArgument( Argument::ClassName, currentClassName() )
		 .addArgument( Argument::IdentityEpoch, m_classIdentityEpoch )
		 .addArgument( Argument::SessionId, currentSessionId() );
	sendToAll( message );
}


void ClassroomMasterDialog::pushKey()
{
	// Kept as a heartbeat: lesson state plus the roster needed for sign-in
	// validation. A student machine must never see the actual session key.
	auto message = Classroom::message( Command::SetSessionKey );
	message.addArgument( Argument::KeyConfigured, sessionKey().isEmpty() == false )
		 .addArgument( Argument::Enabled, lessonActive() )
		 .addArgument( Argument::SessionId, currentSessionId() );
	// A restarted student worker boots without the roster; piggyback it on the
	// heartbeat so sign-in validation works again within one tick.
	message.addArgument( Argument::RosterJson, m_roster.toJson() )
		 .addArgument( Argument::ClassName, currentClassName() )
		 .addArgument( Argument::IdentityEpoch, m_classIdentityEpoch );
	sendToAll( message );
}


void ClassroomMasterDialog::pushIdentity( const QString& ip, const QString& seat, const QString& name )
{
	auto message = Classroom::message( Command::SetIdentity );
	message.addArgument( Argument::ClassName, currentClassName() );
	message.addArgument( Argument::Seat, seat );
	message.addArgument( Argument::Student, name );
	message.addArgument( Argument::SessionId, currentSessionId() )
		 .addArgument( Argument::IdentityEpoch, m_classIdentityEpoch );
	sendToIp( ip, message );
	appendTeacherEvent( EventType::assign(), tr( "教师为学生 %1 签到（%2）" ).arg( name, ip ), ip, seat, name );
}


void ClassroomMasterDialog::pushLogout( const QString& ip )
{
	auto message = Classroom::message( Command::ForceLogout );
	message.addArgument( Argument::Reason, tr( "已被教师签退" ) );
	sendToIp( ip, message );
	appendTeacherEvent( EventType::logout(), tr( "教师签退了学生" ), ip );
}


void ClassroomMasterDialog::assignByIp()
{
	auto* item = m_roster.findClass( currentClassName() );
	if( item == nullptr ) { return; }
	pushSettings();
	pushKey();

	QSet<QString> usedIps;
	for( const auto& student : item->students )
	{
		if( student.ip.isEmpty() == false ) { usedIps.insert( student.ip.toLower() ); }
	}
	QStringList available;
	for( const auto& ip : onlineIps() )
	{
		if( usedIps.contains( ip.toLower() ) == false ) { available.append( ip ); }
	}
	std::sort( available.begin(), available.end(), []( const QString& a, const QString& b ) {
		return QHostAddress( a ).toIPv4Address() < QHostAddress( b ).toIPv4Address();
	} );

	int automaticIndex = 0;
	for( auto& student : item->students )
	{
		if( student.ip.isEmpty() && automaticIndex < available.size() )
		{
			student.ip = available.at( automaticIndex++ );
		}
	}
	if( persistRoster() == false ) { return; }
	refreshRosterTable();
	pushRoster();
	registerComputers( item->students );
	for( const auto& student : item->students )
	{
		if( student.ip.isEmpty() == false ) { pushIdentity( student.ip, student.seat, student.name ); }
	}
	refreshStatus();

	QStringList unmatched;
	for( int index = automaticIndex; index < available.size(); ++index ) { unmatched.append( available.at( index ) ); }
	if( unmatched.isEmpty() && automaticIndex > 0 )
	{
		QMessageBox::information( this, windowTitle(), tr( "已为 %1 名学生自动匹配在线 IP。").arg( automaticIndex ) );
	}
	else if( unmatched.isEmpty() == false )
	{
		QMessageBox::information( this, windowTitle(),
			tr( "已自动匹配 %1 名学生。以下在线 IP 尚未分配座位，请用“按 IP 快速签到”添加：\n%2")
				.arg( automaticIndex ).arg( unmatched.join( QStringLiteral("、") ) ) );
	}
	else
	{
		QMessageBox::information( this, windowTitle(), tr( "没有可自动匹配的在线 IP，请先让学生机上线。" ) );
	}
}


void ClassroomMasterDialog::quickLoginByIp()
{
	const auto ip = m_quickIp->text().trimmed();
	const auto seat = m_quickSeat->text().trimmed();
	const auto name = m_quickName->text().trimmed();
	if( ip.isEmpty() || seat.isEmpty() || name.isEmpty() )
	{
		QMessageBox::warning( this, windowTitle(), tr( "请填写 IP 地址、座位号和学生姓名。" ) );
		return;
	}

	// The typed student must end up in the roster table, otherwise the teacher
	// signs someone in and the class list still looks empty.
	if( upsertStudent( currentClassName(), seat, name, ip ) == false ) { return; }
	if( persistRoster() == false ) { return; }
	refreshRosterTable();

	ClassroomStudent student;
	student.seat = seat;
	student.name = name;
	student.ip = ip;
	registerComputers( { student } );
	pushSettings();
	pushKey();
	pushIdentity( ip, seat, name );
	refreshStatus();

	m_quickName->clear();
	setToolStatus( tr( "%1 (seat %2) added to %3 and signed in on %4." )
					   .arg( name, seat, currentClassName(), ip ) );
	QMessageBox::information( this, windowTitle(),
							  tr( "%1 (seat %2) was added to %3 and signed in on %4." )
								  .arg( name, seat, currentClassName(), ip ) );
}


void ClassroomMasterDialog::batchLogin()
{
	pushSettings();
	pushRoster();
	pushKey();
	QVector<ClassroomStudent> students;
	const auto online = onlineIps();
	QSet<QString> onlineSet;
	for( const auto& ip : online ) { onlineSet.insert( ip.toCaseFolded() ); }
	for( int row = 0; row < m_rosterTable->rowCount(); ++row )
	{
		ClassroomStudent student;
		student.seat = m_rosterTable->item( row, 0 ) ? m_rosterTable->item( row, 0 )->text().trimmed() : QString{};
		student.name = m_rosterTable->item( row, 1 ) ? m_rosterTable->item( row, 1 )->text().trimmed() : QString{};
		student.ip = m_rosterTable->item( row, 2 ) ? m_rosterTable->item( row, 2 )->text().trimmed() : QString{};
		if( student.ip.isEmpty() || onlineSet.contains( student.ip.toCaseFolded() ) == false ) { continue; }
		students.append( student );
	}
	registerComputers( students );
	for( const auto& student : students )
	{
		pushIdentity( student.ip, student.seat, student.name );
	}
	refreshStatus();
	QMessageBox::information( this, windowTitle(), tr( "已按当前班级的 IP 与座位映射登录 %1 台在线学生机。" ).arg( students.size() ) );
}


void ClassroomMasterDialog::batchLogout()
{
	for( const auto& ip : selectedIps() ) { pushLogout( ip ); }
	refreshStatus();
}


void ClassroomMasterDialog::forceLogout()
{
	const auto ips = selectedIps();
	if( ips.isEmpty() )
	{
		QMessageBox::information( this, windowTitle(), tr( "请先选择一名学生。" ) );
		return;
	}
	pushLogout( ips.first() );
	refreshStatus();
}


void ClassroomMasterDialog::switchStudent()
{
	const auto ips = selectedIps();
	if( ips.isEmpty() )
	{
		QMessageBox::information( this, windowTitle(), tr( "请先选择一名学生。" ) );
		return;
	}
	const auto* item = m_roster.findClass( currentClassName() );
	if( item == nullptr ) { return; }

	QStringList choices;
	for( const auto& student : item->students )
	{
		choices.append( QStringLiteral("%1 %2").arg( student.seat, student.name ) );
	}
	bool ok = false;
	const auto choice = QInputDialog::getItem( this, windowTitle(), tr( "新学生：" ), choices, 0, false, &ok );
	if( ok == false ) { return; }
	const auto parts = choice.split( QLatin1Char(' '), Qt::SkipEmptyParts );
	if( parts.size() < 2 ) { return; }

	auto message = Classroom::message( Command::SwitchStudent );
	message.addArgument( Argument::ClassName, currentClassName() );
	message.addArgument( Argument::NewSeat, parts.value( 0 ) );
	message.addArgument( Argument::NewStudent, parts.value( 1 ) );
	message.addArgument( Argument::SessionId, currentSessionId() );
	sendToIp( ips.first(), message );
	appendTeacherEvent( EventType::switchUser(), tr( "教师将学生切换为 %1" ).arg( choice ),
						ips.first(), parts.value( 0 ), parts.value( 1 ) );
	refreshStatus();
}


void ClassroomMasterDialog::lockAll( bool locked )
{
	auto message = Classroom::message( locked ? Command::LockClient : Command::UnlockClient );
	message.addArgument( Argument::Enabled, locked );
	sendToAll( message );
	appendTeacherEvent( locked ? EventType::lock() : EventType::unlock(),
						locked ? tr( "已锁定全部学生" ) : tr( "已解锁全部学生" ) );
	// Keep the seat toolbar's 锁屏/解锁 label in sync with the actual state,
	// mirroring the bookkeeping runQuickTool() does for its own tools.
	const auto previousTools = m_activeTools;
	if( locked && m_activeTools.contains( QStringLiteral("other.lock") ) == false )
	{
		m_activeTools.append( QStringLiteral("other.lock") );
	}
	else if( locked == false )
	{
		m_activeTools.removeAll( QStringLiteral("other.lock") );
	}
	if( previousTools != m_activeTools )
	{
		updateActiveTools();
		persistActiveTools();
	}
}


void ClassroomMasterDialog::toggleAi( bool enabled )
{
	ClassroomAiClient::setTeacherRequestsEnabled( enabled );
	auto object = m_settings.object();
	object.insert( SettingKey::aiEnabled(), enabled );
	m_settings.setObject( object );
	if( persistSettings() )
	{
		if( m_aiEnabled )
		{
			const QSignalBlocker blocker( m_aiEnabled );
			m_aiEnabled->setChecked( enabled );
		}
	}
	auto message = Classroom::message( Command::ToggleAi );
	message.addArgument( Argument::Enabled, enabled );
	sendToAll( message );
	appendTeacherEvent( EventType::connection(), enabled ? tr( "已为全部学生启用 AI" )
														: tr( "已为全部学生停用 AI" ) );
}


void ClassroomMasterDialog::setupLogTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );

	auto* filterRow = new QHBoxLayout;
	m_logFrom = new QDateEdit( page );
	m_logFrom->setCalendarPopup( true );
	m_logFrom->setDate( QDate::currentDate().addDays( -30 ) );
	m_logTo = new QDateEdit( page );
	m_logTo->setCalendarPopup( true );
	m_logTo->setDate( QDate::currentDate() );
	m_logScope = new QComboBox( page );
	m_logScope->addItems( { QStringLiteral("teacher"), QStringLiteral("client") } );
	m_logMachine = new QComboBox( page );
	m_logMachine->addItem( tr( "全部电脑" ) );
	m_logType = new QComboBox( page );
	m_logType->addItems( { tr( "全部" ), QStringLiteral("login"), QStringLiteral("logout"), QStringLiteral("switch"),
							   QStringLiteral("app"), QStringLiteral("window"), QStringLiteral("web"), QStringLiteral("ai"),
							   QStringLiteral("shop"), QStringLiteral("auction"), QStringLiteral("key-failed"),
							   QStringLiteral("quit-attempt"), QStringLiteral("lock") } );
	m_logKeyword = new QLineEdit( page );
	m_logKeyword->setPlaceholderText( tr( "关键词" ) );
	filterRow->addWidget( new QLabel( tr( "从：" ), page ) );
	filterRow->addWidget( m_logFrom );
	filterRow->addWidget( new QLabel( tr( "到：" ), page ) );
	filterRow->addWidget( m_logTo );
	filterRow->addWidget( new QLabel( tr( "来源：" ), page ) );
	filterRow->addWidget( m_logScope );
	filterRow->addWidget( m_logMachine, 1 );
	filterRow->addWidget( m_logType );
	filterRow->addWidget( m_logKeyword, 1 );
	layout->addLayout( filterRow );

	auto* buttonRow = new QHBoxLayout;
	auto* refreshButton = new QPushButton( tr( "刷新" ), page );
	auto* openButton = new QPushButton( tr( "打开分机日志" ), page );
	auto* exportButton = new QPushButton( tr( "导出 CSV" ), page );
	auto* purgeButton = new QPushButton( tr( "清理过期" ), page );
	buttonRow->addWidget( refreshButton );
	buttonRow->addWidget( openButton );
	buttonRow->addWidget( exportButton );
	buttonRow->addWidget( purgeButton );
	buttonRow->addStretch( 1 );
	layout->addLayout( buttonRow );

	connect( refreshButton, &QPushButton::clicked, this, [this]() { refreshMachines(); refreshLogs(); } );
	connect( openButton, &QPushButton::clicked, this, [this]() { openLogFolder(); } );
	connect( exportButton, &QPushButton::clicked, this, [this]() { exportLogs(); } );
	connect( purgeButton, &QPushButton::clicked, this, [this]() { purgeLogs(); } );
	connect( m_logScope, &QComboBox::currentTextChanged, this, [this]() { refreshMachines(); refreshLogs(); } );
	connect( m_logKeyword, &QLineEdit::returnPressed, this, [this]() { refreshLogs(); } );

	m_logTable = new QTableWidget( 0, 10, page );
	m_logTable->setHorizontalHeaderLabels( { tr( "时间" ), tr( "班级" ), tr( "座位" ), tr( "学生" ),
											 tr( "主机" ), tr( "IP" ), tr( "类型" ), tr( "兴趣" ),
											 tr( "应用" ), tr( "详情" ) } );
	m_logTable->horizontalHeader()->setSectionResizeMode( QHeaderView::ResizeToContents );
	m_logTable->horizontalHeader()->setStretchLastSection( true );
	m_logTable->setSelectionBehavior( QAbstractItemView::SelectRows );
	m_logTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
	layout->addWidget( m_logTable, 1 );

	addPage( page, tr( "活动日志" ) );
}


void ClassroomMasterDialog::refreshMachines()
{
	if( m_logMachine == nullptr ) { return; }
	const QSignalBlocker blocker( m_logMachine );
	const auto previous = m_logMachine->currentText();
	m_logMachine->clear();
	m_logMachine->addItem( tr( "全部电脑" ) );
	ClassroomLogStore store( dataDirectory(), m_logScope->currentText() );
	m_logMachine->addItems( store.machines() );
	if( previous.isEmpty() == false ) { m_logMachine->setCurrentText( previous ); }
}


QVector<ClassroomEvent> ClassroomMasterDialog::filteredEvents() const
{
	const auto scope = m_logScope ? m_logScope->currentText() : QStringLiteral("teacher");
	const auto machine = ( m_logMachine && m_logMachine->currentIndex() > 0 ) ? m_logMachine->currentText() : QString{};
	ClassroomLogStore store( dataDirectory(), scope );
	auto events = store.load( m_logFrom->date(), m_logTo->date(), machine );

	const auto categories = ClassroomInterestAnalyzer::categoriesFromJson(
		settingsJson().value( QStringLiteral("interestCategories") ).toString() );
	for( auto& event : events )
	{
		event.category = ClassroomInterestAnalyzer::categorize( event.detail + QLatin1Char(' ') + event.app, categories );
	}

	QVector<ClassroomEvent> result;
	const auto typeFilter = m_logType->currentText();
	const auto keyword = m_logKeyword->text().trimmed().toLower();
	for( const auto& event : events )
	{
		if( m_logType->currentIndex() > 0 && event.type != typeFilter ) { continue; }
		if( keyword.isEmpty() == false )
		{
			const QString searchable = event.detail + QLatin1Char(' ') + event.app +
									   QLatin1Char(' ') + event.student;
			if( searchable.toLower().contains( keyword ) == false ) { continue; }
		}
		result.append( event );
	}
	std::sort( result.begin(), result.end(), []( const ClassroomEvent& a, const ClassroomEvent& b ) {
		return a.timestamp > b.timestamp;
	} );
	return result;
}


void ClassroomMasterDialog::refreshLogs()
{
	m_logEvents = filteredEvents();
	const QSignalBlocker blocker( m_logTable );
	m_logTable->setRowCount( m_logEvents.size() );
	for( int row = 0; row < m_logEvents.size(); ++row )
	{
		const auto& event = m_logEvents.at( row );
		const QStringList values{ event.timestamp.toString( QStringLiteral("yyyy-MM-dd HH:mm:ss") ),
								 event.className, event.seat, event.student, event.host, event.ip,
								 event.type, event.category, event.app, event.detail };
		for( int column = 0; column < values.size(); ++column )
		{
			m_logTable->setItem( row, column, new QTableWidgetItem( values.at( column ) ) );
		}
	}
}


void ClassroomMasterDialog::openLogFolder()
{
	ClassroomLogStore store( dataDirectory(), m_logScope->currentText() );
	QDir().mkpath( store.machinesPath() );
	QDesktopServices::openUrl( QUrl::fromLocalFile( store.machinesPath() ) );
}


void ClassroomMasterDialog::exportLogs()
{
	const auto fileName = QFileDialog::getSaveFileName( this, tr( "导出活动日志" ),
													   QDir( dataDirectory() ).filePath( QStringLiteral("activity.csv") ),
													   tr( "CSV files (*.csv)" ) );
	if( fileName.isEmpty() ) { return; }
	QString error;
	if( ClassroomLogStore::exportCsv( fileName, m_logEvents, &error ) == false )
	{
		QMessageBox::warning( this, windowTitle(), error );
	}
}


void ClassroomMasterDialog::purgeLogs()
{
	ClassroomLogStore store( dataDirectory(), m_logScope->currentText() );
	const auto removed = store.purgeExpired( settingsJson().value( QStringLiteral("retentionDays") ).toInt( 180 ) );
	QMessageBox::information( this, windowTitle(), tr( "%1 expired log files have been removed." ).arg( removed ) );
	refreshLogs();
}


void ClassroomMasterDialog::setupAnalysisTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );

	m_analysisHint = new QLabel( tr( "画像依据所选日期范围内的全部课次计算。"
									 "越近的行为权重越高，因此建议层次会随多节课动态变化。" ), page );
	m_analysisHint->setProperty( "role", QStringLiteral("hint") );
	m_analysisHint->setWordWrap( true );
	layout->addWidget( m_analysisHint );

	auto* controls = new QHBoxLayout;
	m_halfLife = new QSpinBox( page );
	m_halfLife->setRange( 1, 365 );
	m_halfLife->setValue( 30 );
	m_halfLife->setSuffix( tr( " 天" ) );
	auto* refreshButton = new QPushButton( tr( "刷新分析" ), page );
	auto* editButton = new QPushButton( tr( "编辑兴趣关键词" ), page );
	auto* exportButton = new QPushButton( tr( "导出 CSV" ), page );
	controls->addWidget( new QLabel( tr( "半衰期：" ), page ) );
	controls->addWidget( m_halfLife );
	controls->addWidget( refreshButton );
	controls->addWidget( editButton );
	controls->addWidget( exportButton );
	controls->addStretch( 1 );
	layout->addLayout( controls );

	connect( refreshButton, &QPushButton::clicked, this, [this]() { refreshAnalysis(); } );
	connect( editButton, &QPushButton::clicked, this, [this]() { editCategories(); } );
	connect( exportButton, &QPushButton::clicked, this, [this]() { exportAnalysis(); } );

	m_analysisTable = new QTableWidget( 0, 9, page );
	m_analysisTable->setHorizontalHeaderLabels( { tr( "班级" ), tr( "座位" ), tr( "学生" ), tr( "课次" ),
												 tr( "事件" ), tr( "主要兴趣" ), tr( "兴趣构成" ),
												 tr( "建议层次" ), tr( "趋势" ) } );
	m_analysisTable->horizontalHeader()->setSectionResizeMode( QHeaderView::ResizeToContents );
	m_analysisTable->horizontalHeader()->setStretchLastSection( true );
	m_analysisTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
	layout->addWidget( m_analysisTable, 1 );

	addPage( page, tr( "兴趣分析" ) );
}


void ClassroomMasterDialog::refreshAnalysis()
{
	const auto categories = ClassroomInterestAnalyzer::categoriesFromJson(
		settingsJson().value( QStringLiteral("interestCategories") ).toString() );
	ClassroomLogStore store( dataDirectory(), QStringLiteral("teacher") );
	const auto events = store.load( m_logFrom->date(), m_logTo->date() );
	m_profiles = ClassroomInterestAnalyzer::analyze( events, categories, m_halfLife->value() );

	const QSignalBlocker blocker( m_analysisTable );
	m_analysisTable->setRowCount( m_profiles.size() );
	for( int row = 0; row < m_profiles.size(); ++row )
	{
		const auto& profile = m_profiles.at( row );
		QVector<QPair<QString, double>> distribution;
		double total = 0.0;
		for( auto it = profile.scores.constBegin(); it != profile.scores.constEnd(); ++it )
		{
			distribution.append( { it.key(), it.value() } );
			total += it.value();
		}
		std::sort( distribution.begin(), distribution.end(),
				   []( const QPair<QString, double>& a, const QPair<QString, double>& b ) { return a.second > b.second; } );
		QStringList mix;
		for( int index = 0; index < qMin( 3, static_cast<int>( distribution.size() ) ); ++index )
		{
			const auto percent = total > 0.0 ? ( distribution.at( index ).second / total ) * 100.0 : 0.0;
			mix.append( QStringLiteral("%1 %2%").arg( distribution.at( index ).first ).arg( percent, 0, 'f', 0 ) );
		}

		const QStringList values{ profile.className, profile.seat, profile.student,
								  QString::number( profile.sessions ), QString::number( profile.events ),
								  profile.topCategory.isEmpty() ? tr( "数据不足" ) : profile.topCategory,
								  mix.join( QStringLiteral(", ") ), profile.suggestion,
								  QStringLiteral("%1%").arg( profile.trend, 0, 'f', 0 ) };
		for( int column = 0; column < values.size(); ++column )
		{
			m_analysisTable->setItem( row, column, new QTableWidgetItem( values.at( column ) ) );
		}
	}
}


void ClassroomMasterDialog::editCategories()
{
	QDialog dialog( this );
	dialog.setWindowTitle( tr( "兴趣关键词" ) );
	dialog.resize( 640, 480 );
	auto* editor = new QPlainTextEdit( &dialog );
	const auto current = settingsJson().value( QStringLiteral("interestCategories") ).toString();
	editor->setPlainText( current.isEmpty() ? ClassroomInterestAnalyzer::defaultCategoriesJson() : current );
	auto* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
	auto* layout = new QVBoxLayout( &dialog );
	layout->addWidget( editor, 1 );
	layout->addWidget( buttons );
	connect( buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );

	if( dialog.exec() != QDialog::Accepted ) { return; }
	const auto text = editor->toPlainText();
	if( QJsonDocument::fromJson( text.toUtf8() ).isArray() == false )
	{
		QMessageBox::warning( this, windowTitle(), tr( "关键词配置必须是合法的 JSON 数组。" ) );
		return;
	}
	auto object = m_settings.object();
	object.insert( QStringLiteral("interestCategories"), text );
	m_settings.setObject( object );
	persistSettings();
	refreshAnalysis();
	refreshLogs();
}


void ClassroomMasterDialog::exportAnalysis()
{
	const auto fileName = QFileDialog::getSaveFileName( this, tr( "导出兴趣画像" ),
													   QDir( dataDirectory() ).filePath( QStringLiteral("profiles.csv") ),
													   tr( "CSV files (*.csv)" ) );
	if( fileName.isEmpty() ) { return; }
	QVector<QStringList> rows;
	for( const auto& profile : m_profiles )
	{
		QStringList mix;
		for( auto it = profile.scores.constBegin(); it != profile.scores.constEnd(); ++it )
		{
			mix.append( QStringLiteral("%1=%2").arg( it.key() ).arg( it.value(), 0, 'f', 2 ) );
		}
		rows.append( { profile.className, profile.seat, profile.student, QString::number( profile.sessions ),
					   QString::number( profile.events ), profile.topCategory, mix.join( QStringLiteral("; ") ),
					   profile.suggestion, QString::number( profile.trend, 'f', 1 ) } );
	}
	QString error;
	if( ClassroomLogStore::exportProfilesCsv( fileName,
			{ tr( "班级" ), tr( "座位" ), tr( "学生" ), tr( "课次" ), tr( "事件" ),
			  tr( "主要兴趣" ), tr( "兴趣构成" ), tr( "建议层次" ), tr( "趋势" ) },
			rows, &error ) == false )
	{
		QMessageBox::warning( this, windowTitle(), error );
	}
}


void ClassroomMasterDialog::setupAiTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );
	auto* form = new QFormLayout;
	m_aiEnabled = new QCheckBox( tr( "在学生电脑上启用 AI 助手" ), page );
	m_aiEndpoint = new QLineEdit( page );
	m_aiEndpoint->setPlaceholderText( tr( "http://127.0.0.1:11434/v1/chat/completions" ) );
	m_aiApiKey = new QLineEdit( page );
	m_aiApiKey->setEchoMode( QLineEdit::Password );
	m_aiModel = new QLineEdit( page );
	m_aiSystemPrompt = new QPlainTextEdit( page );
	m_aiSystemPrompt->setMaximumHeight( 120 );
	m_aiTimeout = new QSpinBox( page );
	m_aiTimeout->setRange( 5, 600 );
	m_aiTimeout->setSuffix( tr( " s" ) );
	form->addRow( m_aiEnabled );
	form->addRow( tr( "本地或网络 API 地址：" ), m_aiEndpoint );
	form->addRow( tr( "API 密钥（可选）：" ), m_aiApiKey );
	form->addRow( tr( "模型：" ), m_aiModel );
	form->addRow( tr( "系统提示词：" ), m_aiSystemPrompt );
	form->addRow( tr( "请求超时：" ), m_aiTimeout );
	layout->addLayout( form );

	auto* buttons = new QHBoxLayout;
	auto* saveButton = new QPushButton( tr( "保存并下发到学生机" ), page );
	auto* testButton = new QPushButton( tr( "测试连接" ), page );
	buttons->addWidget( saveButton );
	buttons->addWidget( testButton );
	buttons->addStretch( 1 );
	layout->addLayout( buttons );

	m_aiTestResult = new QLabel( tr( "尚未测试。" ), page );
	m_aiTestResult->setWordWrap( true );
	layout->addWidget( m_aiTestResult );
	layout->addStretch( 1 );

	connect( saveButton, &QPushButton::clicked, this, [this]() { saveSettingsFromWidgets(); } );
	connect( testButton, &QPushButton::clicked, this, [this]() { testAiConnection(); } );

	addPage( page, tr( "AI 设置" ) );
}


void ClassroomMasterDialog::setupMonitorTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );
	auto* form = new QFormLayout;
	m_monitoringEnabled = new QCheckBox( tr( "记录应用、窗口标题与浏览行为" ), page );
	m_captureWindowTitle = new QCheckBox( tr( "记录活动窗口标题" ), page );
	m_captureProcess = new QCheckBox( tr( "记录活动进程名" ), page );
	m_exitProtection = new QCheckBox( tr( "禁止学生退出客户端" ), page );
	m_allowSelfLogin = new QCheckBox( tr( "允许学生自助签到（座位 + 姓名）" ), page );
	m_exitAdminUsername = new QLineEdit( page );
	m_adminKey = new QLineEdit( page );
	m_adminKey->setEchoMode( QLineEdit::Password );
	m_adminKey->setPlaceholderText( tr( "设置后学生机退出 / 打开配置器必须输入此密钥" ) );
	m_captureInterval = new QSpinBox( page );
	m_captureInterval->setRange( 1, 300 );
	m_captureInterval->setSuffix( tr( " s" ) );
	m_retentionDays = new QSpinBox( page );
	m_retentionDays->setRange( 1, 3650 );
	m_retentionDays->setSuffix( tr( " days" ) );
	form->addRow( m_monitoringEnabled );
	form->addRow( m_captureWindowTitle );
	form->addRow( m_captureProcess );
	form->addRow( tr( "采样间隔：" ), m_captureInterval );
	form->addRow( m_exitProtection );
	form->addRow( tr( "管理员账号：" ), m_exitAdminUsername );
	form->addRow( tr( "超级管理员密钥:" ), m_adminKey );
	form->addRow( m_allowSelfLogin );
	form->addRow( tr( "日志保留：" ), m_retentionDays );
	layout->addLayout( form );

	auto* buttons = new QHBoxLayout;
	auto* saveButton = new QPushButton( tr( "保存并下发到学生机" ), page );
	auto* keyButton = new QPushButton( tr( "生成新的手机桥密钥" ), page );
	auto* rosterButton = new QPushButton( tr( "推送名单" ), page );
	auto* openButton = new QPushButton( tr( "打开数据目录" ), page );
	buttons->addWidget( saveButton );
	buttons->addWidget( keyButton );
	buttons->addWidget( rosterButton );
	buttons->addWidget( openButton );
	buttons->addStretch( 1 );
	layout->addLayout( buttons );
	layout->addStretch( 1 );

	connect( saveButton, &QPushButton::clicked, this, [this]() { saveSettingsFromWidgets(); } );
	connect( keyButton, &QPushButton::clicked, this, [this]() { generateKey(); } );
	connect( rosterButton, &QPushButton::clicked, this, [this]() { pushRoster(); } );
	connect( openButton, &QPushButton::clicked, this, [this]() {
		QDir().mkpath( dataDirectory() );
		QDesktopServices::openUrl( QUrl::fromLocalFile( dataDirectory() ) );
	} );

	addPage( page, tr( "监控与保护" ) );
}


void ClassroomMasterDialog::refreshSettingsWidgets()
{
	const auto object = settingsJson();
	m_aiEnabled->setChecked( object.value( SettingKey::aiEnabled() ).toBool( true ) );
	m_aiEndpoint->setText( object.value( SettingKey::aiEndpoint() ).toString() );
	m_aiApiKey->setText( object.value( SettingKey::aiApiKey() ).toString() );
	m_aiModel->setText( object.value( SettingKey::aiModel() ).toString() );
	m_aiSystemPrompt->setPlainText( object.value( SettingKey::aiSystemPrompt() ).toString() );
	m_aiTimeout->setValue( object.value( SettingKey::aiTimeout() ).toInt( 300 ) );

	m_monitoringEnabled->setChecked( object.value( SettingKey::monitoringEnabled() ).toBool( true ) );
	m_captureWindowTitle->setChecked( object.value( SettingKey::captureWindowTitle() ).toBool( true ) );
	m_captureProcess->setChecked( object.value( SettingKey::captureProcess() ).toBool( true ) );
	m_exitProtection->setChecked( object.value( SettingKey::exitProtection() ).toBool( false ) );
	m_protectionOn = m_exitProtection->isChecked();
	m_allowSelfLogin->setChecked( object.value( SettingKey::allowSelfLogin() ).toBool( true ) );
	m_exitAdminUsername->setText( object.value( SettingKey::exitAdminUsername() ).toString() );
	const auto adminKey = object.value( SettingKey::adminKey() ).toString();
	m_adminKey->setText( adminKey.isEmpty() ? ClassroomSecrets::defaultAdminKey() : adminKey );
	m_captureInterval->setValue( object.value( SettingKey::captureInterval() ).toInt( 5 ) );
	m_retentionDays->setValue( object.value( QStringLiteral("retentionDays") ).toInt( 180 ) );
	refreshQuickToggles();
}


void ClassroomMasterDialog::saveSettingsFromWidgets()
{
	auto object = m_settings.object();
	object.insert( SettingKey::aiEnabled(), m_aiEnabled->isChecked() );
	object.insert( SettingKey::aiEndpoint(), m_aiEndpoint->text().trimmed() );
	object.insert( SettingKey::aiApiKey(), m_aiApiKey->text() );
	object.insert( SettingKey::aiModel(), m_aiModel->text().trimmed() );
	object.insert( SettingKey::aiSystemPrompt(), m_aiSystemPrompt->toPlainText() );
	object.insert( SettingKey::aiTimeout(), m_aiTimeout->value() );

	object.insert( SettingKey::monitoringEnabled(), m_monitoringEnabled->isChecked() );
	object.insert( SettingKey::captureWindowTitle(), m_captureWindowTitle->isChecked() );
	object.insert( SettingKey::captureProcess(), m_captureProcess->isChecked() );
	object.insert( SettingKey::exitProtection(), m_exitProtection->isChecked() );
	object.insert( SettingKey::allowSelfLogin(), m_allowSelfLogin->isChecked() );
	object.insert( SettingKey::exitAdminUsername(), m_exitAdminUsername->text().trimmed() );
	const auto adminKey = m_adminKey->text().isEmpty() ? ClassroomSecrets::defaultAdminKey() : m_adminKey->text();
	object.insert( SettingKey::adminKey(), adminKey );
	object.insert( SettingKey::captureInterval(), m_captureInterval->value() );
	object.insert( QStringLiteral("retentionDays"), m_retentionDays->value() );
	object.insert( SettingKey::bridgeEnabled(), m_bridgeEnabled->isChecked() );
	object.insert( SettingKey::bridgePort(), m_bridgePort->value() );
	object.insert( SettingKey::silencePageText(), m_silenceText->text() );
	m_settings.setObject( object );
	if( m_bridge ) { m_bridge->setSettings( settingsJson() ); }
	if( persistSettings() == false ) { return; }
	ClassroomAiClient::setTeacherRequestsEnabled( object.value( SettingKey::aiEnabled() ).toBool() );
	if( m_bridge ) { m_bridge->setSettings( settingsJson() ); }
	syncNow();
}


void ClassroomMasterDialog::testAiConnection()
{
	ClassroomAiClient::Settings settings;
	settings.enabled = true;
	settings.endpoint = m_aiEndpoint->text().trimmed();
	settings.apiKey = m_aiApiKey->text();
	settings.model = m_aiModel->text().trimmed();
	settings.systemPrompt = m_aiSystemPrompt->toPlainText();
	settings.timeout = m_aiTimeout->value();
	m_testAiClient->setSettings( settings );
	m_aiTestResult->setText( tr( "正在测试…" ) );
	m_testAiClient->testConnection();
}


void ClassroomMasterDialog::showCall( const QString& ip, const QString& seat, const QString& student )
{
	if( m_scorePanel )
	{
		m_tabs->setCurrentWidget( m_scorePanel );
		m_scorePanel->showCall( ip, seat, student );
	}
	if( m_systemStatus )
	{
		m_systemStatus->setText( tr( "来自 %1 的呼叫（%2，座位 %3）" ).arg( student, ip, seat ) );
	}
}


void ClassroomMasterDialog::recordSettingsAck( const QString& ip, int revision )
{
	if( ip.trimmed().isEmpty() == false && revision >= 0 && revision <= m_settingsRevision )
	{
		m_settingsAcks.insert( ip.trimmed(), revision );
	}
}


void ClassroomMasterDialog::studentDiscovered( const QString& hostName, const QString& ip )
{
	ensureDirectInterface( ip, hostName );
	refreshStatus();
}



void ClassroomMasterDialog::recordStudentIdentity( const QString& className, const QString& seat,
												   const QString& student, bool loggedIn )
{
	if( className.trimmed() != currentClassName() ) { return; }
	if( loggedIn == false )
	{
		m_checkInNames.remove( seat );
		m_checkInTimes.remove( seat );
	}
	else
	{
		m_checkInNames.insert( seat, student );
		m_checkInTimes.insert( seat, QDateTime::currentDateTime() );
	}
	refreshCheckIn();
	refreshSeatGrid();
	if( m_systemStatus )
	{
		m_systemStatus->setText( loggedIn ?
			tr( "%1 已在座位 %2 签到" ).arg( student, seat ) :
			tr( "座位 %1 的学生已退出登录" ).arg( seat ) );
	}
}


void ClassroomMasterDialog::recordProtectionState( const QString& ip, bool enabled )
{
	if( ip.trimmed().isEmpty() ) { return; }
	m_protectionStatus.insert( ip.trimmed(), enabled );
	refreshSeatGrid();
}


void ClassroomMasterDialog::restoreProtectionStates( const QMap<QString, bool>& states )
{
	m_protectionStatus = states;
	refreshSeatGrid();
}


void ClassroomMasterDialog::replayIdentityEvents()
{
	const auto events = m_store.load( QDate::currentDate().addDays( -7 ), QDate::currentDate() );
	for( const auto& event : events )
	{
		if( event.className.trimmed() != currentClassName() ) { continue; }
		if( event.seat.isEmpty() ) { continue; }
		if( event.type == EventType::assign() )
		{
			m_checkInNames.insert( event.seat, event.student );
			m_checkInTimes.insert( event.seat, event.timestamp );
		}
		else if( event.type == EventType::logout() )
		{
			m_checkInNames.remove( event.seat );
			m_checkInTimes.remove( event.seat );
		}
	}
}


void ClassroomMasterDialog::reloadRoster()
{
	m_roster.load();
	refreshRosterTable();
	refreshStatus();
	if( m_scorePanel ) { m_scorePanel->setClassName( currentClassName() ); }
	if( m_shopPanel ) { m_shopPanel->setClassName( currentClassName() ); }
	if( m_bridge ) { m_bridge->setClassName( currentClassName() ); }
	if( m_seatGrid ) { m_seatGrid->setClassName( currentClassName() ); }
	refreshCheckIn();
	refreshSeatGrid();
	pushRoster();
	setToolStatus( tr( "名册已更新，已同步到全部学生机。" ) );
}


void ClassroomMasterDialog::runConnectivityCheck()
{
	if( m_connectivityLabel == nullptr ) { return; }

	if( m_bridgeEnabled && m_bridge && m_bridge->isRunning() == false )
	{
		syncNow();
	}

	const auto serverPort = IkebackCore::config().ikebackServerPort() + int( IkebackCore::sessionId() );
	m_connectivityLabel->setText( tr( "正在检测 127.0.0.1:%1…" ).arg( serverPort ) );

	const auto report = [this, serverPort]( bool serverReachable )
	{
		QStringList lines;
		if( serverReachable )
		{
			lines << tr( "本机：127.0.0.1:%1 上的 ikeback 服务可达——红色图标应"
						 "在几秒内变为绿色。" ).arg( serverPort );
		}
		else
		{
			lines << tr( "本机：127.0.0.1:%1 上没有任何程序在监听。ikeback 服务未"
						 "运行，这正是本机显示红色图标且无法被控制的原因。请点击“重启 ikeback 服务”；"
						 "若仍失败，请查看 ikeback 安装目录下的 install.log。" ).arg( serverPort );
		}

		if( m_bridge != nullptr )
		{
			lines << m_bridge->status();
			if( m_bridge->isRunning() )
			{
				lines << tr( "手机端：输入 IP %1、端口 %2（同一 Wi-Fi/局域网，无客户端隔离）。" )
						 .arg( m_teacherIp != nullptr ? m_teacherIp->text().trimmed() : QString{},
							   QString::number( m_bridgePort != nullptr ? m_bridgePort->value() : defaultBridgePort() ) );
			}
			else
			{
				lines << tr( "手机桥未运行：勾选“启动手机桥”并点击“立即同步”。" );
			}
		}

		lines << tr( "如果其它电脑连不上：请在 Windows 防火墙的专用网络中放行 ikeback，"
					 "并确保教师机与学生机在同一网段。" );

		m_connectivityLabel->setText( lines.join( QLatin1Char('\n') ) );
	};

	// Non-blocking probe: the old waitForConnected() froze the whole console
	// for up to 1.5 s on every check. Signals + a timeout timer keep the UI
	// responsive; the socket is parented to this dialog so a pending probe
	// cannot outlive it.
	auto* socket = new QTcpSocket( this );
	auto* timeout = new QTimer( socket );
	timeout->setSingleShot( true );
	auto done = std::make_shared<bool>( false );
	const auto finish = [report, done, socket]( bool serverReachable ) {
		if( *done ) { return; }
		*done = true;
		socket->abort();
		socket->deleteLater();
		report( serverReachable );
	};
	connect( socket, &QTcpSocket::connected, this, [finish]() { finish( true ); } );
	connect( socket, &QAbstractSocket::errorOccurred, this, [finish]() { finish( false ); } );
	connect( timeout, &QTimer::timeout, this, [finish]() { finish( false ); } );
	timeout->start( 1500 );
	socket->connectToHost( QHostAddress::LocalHost, static_cast<quint16>( serverPort ) );
}


void ClassroomMasterDialog::restartService()
{
	const auto cli = QDir( QCoreApplication::applicationDirPath() )
						 .filePath( QStringLiteral("ikeback-wcli.exe") );
	if( QFileInfo::exists( cli ) == false )
	{
		QMessageBox::warning( this, windowTitle(),
							  tr( "未找到 ikeback-wcli.exe（应在教师端程序旁）。"
								  "请重新安装 ikeback。" ) );
		return;
	}

	if( QProcess::startDetached( cli, { QStringLiteral("service"), QStringLiteral("restart") } ) == false )
	{
		QMessageBox::warning( this, windowTitle(),
							  tr( "服务无法重启。请以管理员身份运行 ikeback 教师端，"
								  "或重启电脑。" ) );
		return;
	}

	QMessageBox::information( this, windowTitle(),
							  tr( "已请求重启。请稍候几秒，再点击“检测连接”。" ) );
}


void ClassroomMasterDialog::deployInstaller()
{
	if( m_deployPhase != DeployPhase::Idle )
	{
		QMessageBox::information( this, windowTitle(), tr( "已有一次远程部署正在进行，请等待其完成。" ) );
		return;
	}
	if( m_toolScope && m_toolScope->currentIndex() == 1 && selectedIps().isEmpty() && m_actionTargetsActive == false )
	{
		QMessageBox::information( this, windowTitle(), tr( "请先选择要部署的学生机。" ) );
		return;
	}

	const auto folder = QFileDialog::getExistingDirectory( this, tr( "选择绿色软件文件夹" ), QString{},
		QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks );
	if( folder.isEmpty() ) { return; }
	const auto folderName = QFileInfo( folder ).fileName();
	if( folderName.isEmpty() || folderName == QStringLiteral("." ) || folderName == QStringLiteral(".." ) ||
		folderName.contains( QRegularExpression( QStringLiteral("[<>:\"/\\|?*]") ) ) )
	{
		QMessageBox::warning( this, windowTitle(), tr( "文件夹名称含有非法字符，请重命名后再试。" ) );
		return;
	}

	QJsonArray files;
	QStringList executables;
	qint64 totalBytes = 0;
	QDirIterator iterator( folder, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories );
	while( iterator.hasNext() )
	{
		const auto path = iterator.next();
		const auto info = QFileInfo( path );
		if( info.isSymLink() )
		{
			QMessageBox::warning( this, windowTitle(), tr( "为安全起见，文件夹中不能包含符号链接：%1" ).arg( path ) );
			return;
		}
		if( files.size() >= 5000 || info.size() > 512LL * 1024 * 1024 || totalBytes + info.size() > 2LL * 1024 * 1024 * 1024 )
		{
			QMessageBox::warning( this, windowTitle(), tr( "文件夹超过部署限制：最多 5000 个文件、总大小 2 GiB、单文件 512 MiB。" ) );
			return;
		}
		QFile file( path );
		if( file.open( QIODevice::ReadOnly ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法读取文件：%1" ).arg( path ) );
			return;
		}
		QCryptographicHash hash( QCryptographicHash::Sha256 );
		while( file.atEnd() == false )
		{
			const auto chunk = file.read( 1024 * 1024 );
			if( chunk.isEmpty() && file.error() != QFileDevice::NoError )
			{
				QMessageBox::warning( this, windowTitle(), tr( "无法读取文件：%1" ).arg( path ) );
				return;
			}
			hash.addData( chunk );
		}
		const auto relative = QDir::fromNativeSeparators( QDir( folder ).relativeFilePath( path ) );
		files.append( QJsonObject{ { QStringLiteral("path"), relative },
			{ QStringLiteral("size"), info.size() }, { QStringLiteral("sha256"), QString::fromLatin1( hash.result().toHex() ) } } );
		if( info.suffix().compare( QStringLiteral("exe"), Qt::CaseInsensitive ) == 0 ) { executables.append( relative ); }
		totalBytes += info.size();
	}
	if( executables.isEmpty() )
	{
		QMessageBox::warning( this, windowTitle(), tr( "文件夹中没有可启动的 .exe，请检查后再试。" ) );
		return;
	}

	QDialog dialog( this );
	dialog.setWindowTitle( tr( "部署绿色软件文件夹" ) );
	auto* form = new QFormLayout( &dialog );
	form->addRow( tr( "文件夹：" ), new QLabel( folderName, &dialog ) );
	form->addRow( tr( "文件数量/大小：" ), new QLabel( tr( "%1 个 / %2 MiB" ).arg( files.size() ).arg( totalBytes / 1024.0 / 1024.0, 0, 'f', 1 ), &dialog ) );
	auto* entryCombo = new QComboBox( &dialog );
	entryCombo->addItems( executables );
	form->addRow( tr( "启动程序：" ), entryCombo );
	auto* argsEdit = new QLineEdit( &dialog );
	argsEdit->setPlaceholderText( tr( "可选：程序启动参数" ) );
	form->addRow( tr( "启动参数：" ), argsEdit );
	auto* shortcutEdit = new QLineEdit( folderName, &dialog );
	form->addRow( tr( "桌面快捷方式名称：" ), shortcutEdit );
	auto* scope = new QComboBox( &dialog );
	scope->addItem( tr( "所有学生机" ) );
	scope->addItem( tr( "仅选中的学生机" ) );
	if( m_toolScope ) { scope->setCurrentIndex( m_toolScope->currentIndex() ); }
	if( m_actionTargetsActive ) { scope->setCurrentIndex( 1 ); scope->setEnabled( false ); }
	form->addRow( tr( "范围：" ), scope );
	form->addRow( {}, new QLabel( tr( "文件将部署到 C:\\IkebackApps\\%1。流程会关闭 UWF、重启、复制并核验、创建桌面快捷方式、恢复 UWF，然后再次重启并核验。" ).arg( folderName ), &dialog ) );
	auto* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
	form->addRow( buttons );
	connect( buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
	if( dialog.exec() != QDialog::Accepted ) { return; }
	if( QFileInfo( shortcutEdit->text() ).fileName() != shortcutEdit->text().trimmed() || shortcutEdit->text().trimmed().isEmpty() )
	{
		QMessageBox::warning( this, windowTitle(), tr( "快捷方式名称不能包含路径分隔符。" ) );
		return;
	}
	if( m_toolScope ) { m_toolScope->setCurrentIndex( scope->currentIndex() ); }
	m_deployTargets = m_actionTargetsActive ? m_actionTargets : ComputerControlInterfaceList{};
	if( m_deployTargets.isEmpty() )
	{
		for( const auto& controlInterface : controlInterfaces() )
		{
			const auto ip = ipOfInterface( controlInterface.data() );
			if( toolTargets().contains( ip ) ) { m_deployTargets.append( controlInterface ); }
		}
	}
	m_deployExpected = m_deployTargets.size();
	if( m_deployExpected == 0 )
	{
		QMessageBox::warning( this, windowTitle(), tr( "没有可部署的学生机。" ) );
		return;
	}
	m_deployId = QUuid::createUuid().toString( QUuid::WithoutBraces );
	m_deployFolder = folderName;
	m_deploySourceFolder = folder;
	m_deployFiles = files;
	m_deployArgs = argsEdit->text().trimmed();
	m_deployManifest = QJsonObject{
		{ QStringLiteral("id"), m_deployId }, { QStringLiteral("folder"), folderName },
		{ QStringLiteral("files"), files },
		{ QStringLiteral("shortcut"), QJsonObject{ { QStringLiteral("name"), shortcutEdit->text().trimmed() },
			{ QStringLiteral("target"), entryCombo->currentText() }, { QStringLiteral("arguments"), m_deployArgs } } } };
	m_deployFileIndex = 0;
	m_deployFileOffset = 0;
	m_deployTotalBytes = totalBytes;
	m_deploySentBytes = 0;
	m_deploySuccess = 0;
	m_deployFailure = 0;
	m_deployReported.clear();
	m_deployVerified.clear();
	m_deployVerifySuccess = 0;
	m_deployVerifyFailure = 0;
	m_deployInstallSummary.clear();
	m_deployWaitTicks = 0;

	m_deployProgressDialog = new QDialog( this );
	m_deployProgressDialog->setWindowTitle( tr( "远程部署进度" ) );
	m_deployProgressDialog->setWindowModality( Qt::ApplicationModal );
	m_deployProgressDialog->setWindowFlags( m_deployProgressDialog->windowFlags() & ~Qt::WindowCloseButtonHint );
	m_deployProgressDialog->setMinimumWidth( 500 );
	auto* progressLayout = new QVBoxLayout( m_deployProgressDialog );
	m_deployProgressLabel = new QLabel( tr( "准备部署..." ), m_deployProgressDialog );
	m_deployProgressLabel->setWordWrap( true );
	m_deployProgressBar = new QProgressBar( m_deployProgressDialog );
	m_deployProgressBar->setRange( 0, 100 );
	auto* progressHint = new QLabel( tr( "部署期间请勿关闭教师端；学生会自动重启两次。" ), m_deployProgressDialog );
	progressHint->setWordWrap( true );
	progressHint->setProperty( "state", QStringLiteral("error") );
	progressLayout->addWidget( m_deployProgressLabel );
	progressLayout->addWidget( m_deployProgressBar );
	progressLayout->addWidget( progressHint );
	m_deployProgressDialog->show();
	m_deployProgressDialog->raise();
	connect( m_deployProgressDialog, &QObject::destroyed, this, [this]() {
		m_deployProgressDialog = nullptr;
		m_deployProgressLabel = nullptr;
		m_deployProgressBar = nullptr;
	} );

	m_deployUwfFlow = true;
	m_deployPhase = DeployPhase::DisableUwf;
	appendTeacherEvent( EventType::install(), tr( "部署文件夹开始：%1（%2 个文件，%3 台）" )
		.arg( folder ).arg( files.size() ).arg( m_deployExpected ) );
	setToolStatus( tr( "远程部署已开始：%1" ).arg( folderName ) );
	if( m_deployTimer == nullptr )
	{
		m_deployTimer = new QTimer( this );
		connect( m_deployTimer, &QTimer::timeout, this, &ClassroomMasterDialog::advanceDeploy );
	}
	m_deployTimer->setInterval( 2000 );
	m_deployTimer->start();
}


void ClassroomMasterDialog::advanceDeploy()
{
	switch( m_deployPhase )
	{
	case DeployPhase::DisableUwf:
		setUwfFilter( false );
		setToolStatus( tr( "远程部署 [1/8]：正在关闭 UWF，随后自动重启..." ) );
		m_deployPhase = DeployPhase::RebootAfterDisable;
		m_deployWaitTicks = 0;
		break;

	case DeployPhase::RebootAfterDisable:
		if( ++m_deployWaitTicks < 3 ) { break; }
		sendToTargets( Classroom::message( Command::UwfRestart ) );
		appendTeacherEvent( EventType::uwf(), tr( "远程部署：第一次重启（关闭 UWF 后）" ) );
		setToolStatus( tr( "远程部署 [2/8]：学生机第一次重启，等待上线..." ) );
		m_deployPhase = DeployPhase::WaitOnline;
		m_deployWaitTicks = 0;
		break;

	case DeployPhase::WaitOnline:
	{
		const auto online = deployOnlineCount();
		setToolStatus( tr( "远程部署 [3/8]：等待学生机上线（%1/%2）..." ).arg( online ).arg( m_deployExpected ) );
		++m_deployWaitTicks;
		if( ( online > 0 && m_deployWaitTicks >= 10 ) || m_deployWaitTicks >= 75 )
		{
			const auto onlineSet = onlineIps();
			ComputerControlInterfaceList ready;
			for( const auto& controlInterface : m_deployTargets )
			{
				if( onlineSet.contains( ipOfInterface( controlInterface.data() ) ) ) { ready.append( controlInterface ); }
			}
			m_deployTargets = ready;
			m_deployExpected = ready.size();
			if( ready.isEmpty() )
			{
				finishDeploy( tr( "远程部署失败：重启后超时仍没有目标学生机上线。" ) );
				break;
			}
			auto begin = Classroom::message( Command::DeployPackageBegin );
			begin.addArgument( Argument::DeploymentId, m_deployId )
				 .addArgument( Argument::ManifestJson,
					QJsonDocument( m_deployManifest ).toJson( QJsonDocument::Compact ) );
			sendToTargets( begin );
			m_deployPhase = DeployPhase::Transfer;
			m_deployTimer->setInterval( 100 );
			setToolStatus( tr( "远程部署 [4/8]：正在向 %1 台在线学生机发送文件夹..." ).arg( m_deployExpected ) );
		}
		break;
	}

	case DeployPhase::Transfer:
	{
		if( m_deployFileIndex >= m_deployFiles.size() )
		{
			auto commit = Classroom::message( Command::DeployPackageCommit );
			commit.addArgument( Argument::DeploymentId, m_deployId );
			sendToTargets( commit );
			setToolStatus( tr( "远程部署 [5/8]：文件发送完成，等待学生机校验并创建快捷方式..." ) );
			m_deployPhase = DeployPhase::WaitInstall;
			m_deployWaitTicks = 0;
			m_deployTimer->setInterval( 2000 );
			break;
		}
		const auto entry = m_deployFiles.at( m_deployFileIndex ).toObject();
		const auto relative = entry.value( QStringLiteral("path") ).toString();
		if( m_deploySource == nullptr )
		{
			m_deploySource = new QFile( QDir( m_deploySourceFolder ).filePath( relative ), this );
			if( m_deploySource->open( QIODevice::ReadOnly ) == false )
			{
				finishDeploy( tr( "远程部署失败：无法读取 %1。" ).arg( relative ) );
				break;
			}
		}
		const auto chunk = m_deploySource->read( 256 * 1024 );
		if( chunk.isEmpty() && m_deploySource->error() != QFileDevice::NoError )
		{
			finishDeploy( tr( "远程部署失败：读取 %1 时发生错误。" ).arg( relative ) );
			break;
		}
		if( chunk.isEmpty() == false )
		{
			auto message = Classroom::message( Command::DeployPackageChunk );
			message.addArgument( Argument::DeploymentId, m_deployId )
				 .addArgument( Argument::RelativePath, relative )
				 .addArgument( Argument::FileOffset, m_deployFileOffset )
				 .addArgument( Argument::FileData, chunk );
			sendToTargets( message );
			m_deployFileOffset += chunk.size();
			m_deploySentBytes += chunk.size();
		}
		else
		{
			const auto expectedSize = entry.value( QStringLiteral("size") ).toVariant().toLongLong();
			if( m_deployFileOffset != expectedSize )
			{
				finishDeploy( tr( "远程部署失败：%1 的大小与清单不一致。" ).arg( relative ) );
				break;
			}
			m_deploySource->close();
			delete m_deploySource;
			m_deploySource = nullptr;
			++m_deployFileIndex;
			m_deployFileOffset = 0;
		}
		const auto percent = m_deployTotalBytes > 0 ? int( m_deploySentBytes * 100 / m_deployTotalBytes ) : 100;
		setDeployProgress( tr( "正在发送文件夹 %1%%（%2/%3 个文件）" ).arg( percent ).arg( m_deployFileIndex + 1 ).arg( m_deployFiles.size() ), 35 + percent / 2 );
		break;
	}

	case DeployPhase::WaitInstall:
		// Receipts normally drive this phase (see recordPackageResult); the timer
		// is only a backstop. It must not fire while a machine is still
		// installing, because re-enabling UWF and rebooting would discard the
		// files we just deployed. Give slow machines the same budget as
		// WaitVerify, and on expiry continue only with the machines that
		// actually confirmed so an in-flight install is never wiped.
		if( ++m_deployWaitTicks < 75 ) { break; }
		{
			m_deployInstallSummary = installSummaryText();
			ComputerControlInterfaceList confirmed;
			for( const auto& controlInterface : m_deployTargets )
			{
				if( m_deployReported.contains( ipOfInterface( controlInterface.data() ) ) )
				{
					confirmed.append( controlInterface );
				}
			}
			const auto unconfirmed = m_deployTargets.size() - confirmed.size();
			if( confirmed.isEmpty() )
			{
				finishDeploy( tr( "远程部署中止：超时仍没有学生机确认安装。为避免丢弃正在进行的安装，未恢复 UWF，请手动检查后重新开启。" ) );
				break;
			}
			if( unconfirmed > 0 )
			{
				appendTeacherEvent( EventType::install(),
					tr( "部署超时：%1 台未确认安装，已排除在 UWF 恢复与第二次重启之外。" ).arg( unconfirmed ) );
			}
			m_deployTargets = confirmed;
			m_deployExpected = confirmed.size();
			m_deployPhase = DeployPhase::EnableUwf;
			m_deployWaitTicks = 0;
		}
		break;

	case DeployPhase::EnableUwf:
		setUwfFilter( true );
		setToolStatus( tr( "远程部署 [6/8]：正在恢复 UWF 写保护..." ) );
		m_deployPhase = DeployPhase::RebootAfterEnable;
		m_deployWaitTicks = 0;
		break;

	case DeployPhase::RebootAfterEnable:
		if( ++m_deployWaitTicks < 3 ) { break; }
		sendToTargets( Classroom::message( Command::UwfRestart ) );
		appendTeacherEvent( EventType::uwf(), tr( "远程部署：第二次重启（恢复 UWF 后）" ) );
		setToolStatus( tr( "远程部署 [7/8]：学生机第二次重启，等待最终核验..." ) );
		m_deployPhase = DeployPhase::WaitVerify;
		m_deployWaitTicks = 0;
		break;

	case DeployPhase::WaitVerify:
	{
		++m_deployWaitTicks;
		if( m_deployVerified.size() >= m_deployExpected )
		{
			finishDeploy( m_deployInstallSummary + tr( "；重启后核验：%1 台通过，%2 台失败。" )
				.arg( m_deployVerifySuccess ).arg( m_deployVerifyFailure ) );
		}
		else if( m_deployWaitTicks >= 75 )
		{
			finishDeploy( m_deployInstallSummary + tr( "；重启后核验超时：%1/%2 台已确认，请检查操作记录。" )
				.arg( m_deployVerified.size() ).arg( m_deployExpected ) );
		}
		else
		{
			setToolStatus( tr( "远程部署 [8/8]：等待重启后核验（%1/%2）..." )
				.arg( m_deployVerified.size() ).arg( m_deployExpected ) );
		}
		break;
	}

	case DeployPhase::Idle:
		break;
	}
}


int ClassroomMasterDialog::deployOnlineCount() const
{
	const auto online = onlineIps();
	int count = 0;
	for( const auto& controlInterface : m_deployTargets )
	{
		if( online.contains( ipOfInterface( controlInterface.data() ) ) ) { ++count; }
	}
	return count;
}


QString ClassroomMasterDialog::installSummaryText() const
{
	const int received = m_deployReported.size();
	if( m_deployExpected == 0 || received == 0 )
	{
		return tr( "远程安装未能确认：未收到任何学生机安装回执，请检查操作记录。" );
	}
	QString text = tr( "安装回执：%1/%2 台，成功 %3 台，失败 %4 台" )
					   .arg( received ).arg( m_deployExpected )
					   .arg( m_deploySuccess ).arg( m_deployFailure );
	const int missing = qMax( 0, m_deployExpected - received );
	if( missing > 0 ) { text += tr( "；%1 台未确认，请检查操作记录。" ).arg( missing ); }
	else if( m_deployFailure > 0 ) { text += tr( "；存在失败机器，请检查操作记录。" ); }
	else { text += tr( "；全部学生机确认安装成功。" ); }
	return text;
}


void ClassroomMasterDialog::recordInstallResult( const QString& ip, bool success, const QString& detail )
{
	if( m_deployPhase == DeployPhase::Idle ) { return; }
	if( ip.isEmpty() == false && m_deployReported.contains( ip ) == false )
	{
		m_deployReported.insert( ip );
		if( success ) { ++m_deploySuccess; }
		else { ++m_deployFailure; }
	}
	appendTeacherEvent( EventType::install(),
						tr( "安装回执 %1：%2（%3）" )
							.arg( ip.isEmpty() ? tr( "未知机器" ) : ip,
								  success ? tr( "成功" ) : tr( "失败" ), detail ) );
	setToolStatus( tr( "正在收集安装回执 %1/%2：成功 %3，失败 %4" )
				   .arg( m_deployReported.size() ).arg( m_deployExpected )
				   .arg( m_deploySuccess ).arg( m_deployFailure ) );
	if( m_deployExpected > 0 && m_deployReported.size() >= m_deployExpected )
	{
		m_deployInstallSummary = installSummaryText();
		if( m_deployUwfFlow ) { m_deployPhase = DeployPhase::EnableUwf; }
		else { finishDeploy( m_deployInstallSummary ); }
	}
}


void ClassroomMasterDialog::recordSoftwareList( const QString& ip, const QString& host, const QString& json,
												int chunkIndex, int chunkCount, const QString& operationId,
												const QString& aliasIp )
{
	if( ip.isEmpty() ) { return; }
	m_softwareHostByIp.insert( ip, host );

	QMap<int, QString> completeChunks;
	const auto nowMs = QDateTime::currentMSecsSinceEpoch();
	// A machine that drops one part must not keep the teacher waiting forever.
	constexpr qint64 AssembleTimeoutMs = 30 * 1000;
	classroomExpireSoftwareChunks( m_softwareChunks, nowMs, AssembleTimeoutMs );
	if( classroomAddSoftwareChunk( m_softwareChunks, ip, operationId, chunkIndex, chunkCount, json,
								   nowMs, AssembleTimeoutMs, &completeChunks ) == false )
	{
		return;
	}

	const auto total = qMax( 1, chunkCount );
	QVector<SoftwareEntry> entries;
	for( int index = 0; index < total; ++index )
	{
		const auto document = QJsonDocument::fromJson( completeChunks.value( index ).toUtf8() );
		for( const auto& value : document.array() )
		{
			const auto object = value.toObject();
			SoftwareEntry entry;
			entry.id = object.value( QStringLiteral("id") ).toString();
			entry.name = object.value( QStringLiteral("name") ).toString();
			entry.version = object.value( QStringLiteral("version") ).toString();
			entry.publisher = object.value( QStringLiteral("publisher") ).toString();
			entry.silent = object.value( QStringLiteral("silent") ).toBool();
			if( entry.id.isEmpty() || entry.name.isEmpty() ) { continue; }
			entries.append( entry );
		}
	}
	// The teacher queries by the connection address; a multi-homed student may
	// report a different IP, so both keys must resolve to the same list.
	m_softwareByIp.insert( ip, entries );
	if( aliasIp.isEmpty() == false && aliasIp != ip )
	{
		m_softwareByIp.insert( aliasIp, entries );
		m_softwareHostByIp.insert( aliasIp, host );
	}
	if( host.isEmpty() == false && host != ip )
	{
		m_softwareByIp.insert( host, entries );
	}
	++m_softwareRevision;
}


void ClassroomMasterDialog::recordUninstallResult( const QString& ip, const QString& host,
												   const QString& softwareId, const QString& name,
												   bool success, const QString& detail,
												   const QString& operationId )
{
	const auto machine = host.isEmpty() ? ip : host;
	// A rejected uninstall may never learn the DisplayName; fall back to the
	// registry subkey so the teacher can still tell which entry it was.
	auto displayName = name.trimmed();
	if( displayName.isEmpty() )
	{
		const auto separator = softwareId.indexOf( QLatin1Char('|') );
		displayName = separator >= 0 ? softwareId.mid( separator + 1 ) : softwareId;
	}
	if( displayName.isEmpty() ) { displayName = tr( "未知软件" ); }
	m_softwareResults.append( tr( "%1：%2 %3%4" )
		.arg( machine, displayName,
			  success ? tr( "已卸载" ) : tr( "卸载失败" ),
			  detail.isEmpty() ? QString{} : tr( "（%1）" ).arg( detail ) ) );
	while( m_softwareResults.size() > 50 ) { m_softwareResults.removeFirst(); }
	++m_softwareRevision;
	auto eventDetail = tr( "%1 卸载 %2：%3" ).arg( machine, displayName, success ? tr( "成功" ) : tr( "失败" ) );
	if( operationId.isEmpty() == false ) { eventDetail += tr( " [%1]" ).arg( operationId ); }
	appendTeacherEvent( EventType::uninstall(), eventDetail, ip );
}


void ClassroomMasterDialog::openUninstallDialog()
{
	const auto targets = toolTargets();
	if( targets.isEmpty() )
	{
		QMessageBox::information( this, windowTitle(), tr( "没有在线学生机，请先确认学生端已连接。" ) );
		return;
	}

	QDialog dialog( this );
	dialog.setWindowTitle( tr( "远程卸软件" ) );
	dialog.resize( 920, 580 );
	auto* layout = new QVBoxLayout( &dialog );
	layout->setContentsMargins( 14, 12, 14, 12 );
	layout->setSpacing( 10 );

	auto* search = new QLineEdit( &dialog );
	search->setPlaceholderText( tr( "输入名称或发布者过滤，例如：游戏、腾讯" ) );
	search->setClearButtonEnabled( true );
	layout->addWidget( search );

	auto* table = new QTableWidget( &dialog );
	table->setColumnCount( 5 );
	table->setHorizontalHeaderLabels( { tr( "软件" ), tr( "版本" ), tr( "发布者" ),
										tr( "安装台数" ), tr( "静默卸载" ) } );
	table->setSelectionBehavior( QAbstractItemView::SelectRows );
	table->setSelectionMode( QAbstractItemView::ExtendedSelection );
	table->setEditTriggers( QAbstractItemView::NoEditTriggers );
	table->verticalHeader()->setVisible( false );
	table->horizontalHeader()->setSectionResizeMode( 0, QHeaderView::Stretch );
	for( int column = 1; column < 5; ++column )
	{
		table->horizontalHeader()->setSectionResizeMode( column, QHeaderView::ResizeToContents );
	}
	layout->addWidget( table, 1 );

	auto* hint = new QLabel(
		tr( "学生机启动时会自动上报已装软件。若目标机开启了 UWF 写保护，卸载结果会在重启后被还原，"
			"建议先关闭 UWF 并重启后再卸载。" ), &dialog );
	hint->setWordWrap( true );
	hint->setProperty( "role", QStringLiteral("hint") );
	layout->addWidget( hint );

	auto* status = new QLabel( &dialog );
	status->setWordWrap( true );
	layout->addWidget( status );

	auto* buttons = new QDialogButtonBox( &dialog );
	auto* rescan = buttons->addButton( tr( "重新扫描" ), QDialogButtonBox::ActionRole );
	auto* uninstall = buttons->addButton( tr( "卸载所选" ), QDialogButtonBox::AcceptRole );
	buttons->addButton( QDialogButtonBox::Close );
	layout->addWidget( buttons );

	// The same program has a different registry entry on every machine, so the
	// teacher picks one row and each machine receives its own id.
	QMap<QString, QMap<QString, QString>> idByIpByKey;
	int shownRevision = -1;
	QString shownFilter;

	const auto rebuild = [this, table, search, status, targets, &idByIpByKey, &shownRevision, &shownFilter]() {
		const auto filter = search->text().trimmed();
		if( shownRevision == m_softwareRevision && shownFilter == filter ) { return; }
		shownRevision = m_softwareRevision;
		shownFilter = filter;

		QStringList selected;
		for( const auto& index : table->selectionModel()->selectedRows() )
		{
			if( const auto* item = table->item( index.row(), 0 ) )
			{
				selected.append( item->data( Qt::UserRole ).toString() );
			}
		}

		struct Aggregate
		{
			QString name;
			QString version;
			QString publisher;
			bool silent = true;
			QMap<QString, QString> idByIp;
		};
		QMap<QString, Aggregate> aggregates;
		int machineCount = 0;
		for( const auto& ip : targets )
		{
			const auto entries = m_softwareByIp.value( ip );
			if( entries.isEmpty() ) { continue; }
			++machineCount;
			for( const auto& entry : entries )
			{
				if( filter.isEmpty() == false &&
					entry.name.contains( filter, Qt::CaseInsensitive ) == false &&
					entry.publisher.contains( filter, Qt::CaseInsensitive ) == false )
				{
					continue;
				}
				const auto key = entry.name.toCaseFolded() + QLatin1Char('\n') + entry.publisher.toCaseFolded();
				auto& aggregate = aggregates[key];
				aggregate.name = entry.name;
				aggregate.version = entry.version;
				aggregate.publisher = entry.publisher;
				aggregate.silent = aggregate.silent && entry.silent;
				aggregate.idByIp.insert( ip, entry.id );
			}
		}

		idByIpByKey.clear();
		table->setRowCount( aggregates.size() );
		int row = 0;
		for( auto it = aggregates.begin(); it != aggregates.end(); ++it, ++row )
		{
			idByIpByKey.insert( it.key(), it.value().idByIp );
			auto* nameItem = new QTableWidgetItem( it.value().name );
			nameItem->setData( Qt::UserRole, it.key() );
			table->setItem( row, 0, nameItem );
			table->setItem( row, 1, new QTableWidgetItem( it.value().version ) );
			table->setItem( row, 2, new QTableWidgetItem( it.value().publisher ) );
			table->setItem( row, 3, new QTableWidgetItem( QString::number( it.value().idByIp.size() ) ) );
			table->setItem( row, 4, new QTableWidgetItem( it.value().silent ? tr( "是" ) : tr( "可能弹窗" ) ) );
			if( selected.contains( it.key() ) ) { table->selectRow( row ); }
		}

		QString text = tr( "已收到 %1/%2 台学生机的软件列表，共 %3 项。" )
			.arg( machineCount ).arg( targets.size() ).arg( aggregates.size() );
		if( m_softwareResults.isEmpty() == false )
		{
			text += QLatin1Char('\n') + m_softwareResults.mid( m_softwareResults.size() - 3 ).join( QLatin1Char('\n') );
		}
		status->setText( text );
	};

	auto refreshTimer = new QTimer( &dialog );
	refreshTimer->setInterval( 500 );
	connect( refreshTimer, &QTimer::timeout, &dialog, rebuild );
	refreshTimer->start();
	connect( search, &QLineEdit::textChanged, &dialog, rebuild );

	connect( rescan, &QPushButton::clicked, &dialog, [this, status, targets]() {
		for( const auto& ip : targets )
		{
			sendToIp( ip, Classroom::message( Command::QuerySoftware ) );
		}
		status->setText( tr( "已请求 %1 台学生机重新扫描，请稍候…" ).arg( targets.size() ) );
	} );

	connect( uninstall, &QPushButton::clicked, &dialog, [this, table, status, &dialog, &idByIpByKey]() {
		QStringList keys;
		for( const auto& index : table->selectionModel()->selectedRows() )
		{
			if( const auto* item = table->item( index.row(), 0 ) )
			{
				keys.append( item->data( Qt::UserRole ).toString() );
			}
		}
		if( keys.isEmpty() )
		{
			QMessageBox::information( &dialog, dialog.windowTitle(), tr( "请先选择要卸载的软件。" ) );
			return;
		}
		int machineCount = 0;
		for( const auto& key : keys )
		{
			machineCount = qMax( machineCount, idByIpByKey.value( key ).size() );
		}
		const auto answer = QMessageBox::question( &dialog, dialog.windowTitle(),
			tr( "将在最多 %1 台学生机上卸载所选的 %2 项软件，且无法撤销。确定继续吗？" )
				.arg( machineCount ).arg( keys.size() ),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
		if( answer != QMessageBox::Yes ) { return; }

		const auto operationId = QUuid::createUuid().toString( QUuid::WithoutBraces );
		int sent = 0;
		for( const auto& key : keys )
		{
			const auto idByIp = idByIpByKey.value( key );
			for( auto it = idByIp.begin(); it != idByIp.end(); ++it )
			{
				auto message = Classroom::message( Command::UninstallSoftware );
				message.addArgument( Argument::SoftwareId, it.value() )
					   .addArgument( Argument::OperationId, operationId );
				sendToIp( it.key(), message );
				++sent;
			}
		}
		appendTeacherEvent( EventType::uninstall(), tr( "远程卸载已下发：%1 项软件，%2 条指令" )
			.arg( keys.size() ).arg( sent ) );
		status->setText( tr( "已下发 %1 条卸载指令，等待学生机回执…" ).arg( sent ) );
	} );

	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );

	for( const auto& ip : targets )
	{
		sendToIp( ip, Classroom::message( Command::QuerySoftware ) );
	}
	rebuild();
	dialog.exec();
}


void ClassroomMasterDialog::recordPackageResult( const QString& ip, const QString& phase,
												 bool success, const QString& detail,
												 const QString& deploymentId )
{
	if( m_deployPhase == DeployPhase::Idle || ip.isEmpty() || toolTargets().contains( ip ) == false ) { return; }
	// A late receipt from a previous deployment must not advance this one, so
	// every worker reply is bound to the id sent with DeployPackageBegin.
	if( deploymentId.isEmpty() || deploymentId != m_deployId )
	{
		appendTeacherEvent( EventType::install(),
			tr( "忽略过期部署回执 %1（部署编号不匹配）" ).arg( ip ) );
		return;
	}
	if( phase == QStringLiteral("transfer") )
	{
		appendTeacherEvent( EventType::install(), tr( "部署传输失败 %1：%2" ).arg( ip, detail ) );
		if( success == false ) { ++m_deployFailure; }
		return;
	}
	const auto verifying = phase == QStringLiteral("verify" );
	auto& reported = verifying ? m_deployVerified : m_deployReported;
	if( reported.contains( ip ) ) { return; }
	reported.insert( ip );
	if( verifying )
	{
		if( success ) { ++m_deployVerifySuccess; } else { ++m_deployVerifyFailure; }
	}
	else
	{
		if( success ) { ++m_deploySuccess; } else { ++m_deployFailure; }
		m_deployInstallSummary = installSummaryText();
	}
	appendTeacherEvent( EventType::install(),
		tr( "部署%1回执 %2：%3（%4）" ).arg( verifying ? tr( "重启核验" ) : tr( "提交" ), ip,
			success ? tr( "成功" ) : tr( "失败" ), detail ) );
	if( verifying && m_deployPhase == DeployPhase::WaitVerify && m_deployVerified.size() >= m_deployExpected )
	{
		finishDeploy( m_deployInstallSummary + tr( "；重启后核验：%1 台通过，%2 台失败。" )
			.arg( m_deployVerifySuccess ).arg( m_deployVerifyFailure ) );
	}
	else if( verifying == false && m_deployPhase == DeployPhase::WaitInstall &&
			 m_deployReported.size() >= m_deployExpected )
	{
		m_deployPhase = DeployPhase::EnableUwf;
		m_deployWaitTicks = 0;
	}
}


void ClassroomMasterDialog::finishDeploy( const QString& result )
{
	if( m_deployTimer ) { m_deployTimer->stop(); }
	if( m_deploySource )
	{
		m_deploySource->close();
		m_deploySource->deleteLater();
		m_deploySource = nullptr;
	}
	if( m_deployProgressDialog )
	{
		setDeployProgress( tr( "安装流程已结束" ), 100 );
		m_deployProgressDialog->deleteLater();
		m_deployProgressDialog = nullptr;
		m_deployProgressLabel = nullptr;
		m_deployProgressBar = nullptr;
	}
	m_deployPhase = DeployPhase::Idle;
	m_deployTargets.clear();
	setToolStatus( result );
	appendTeacherEvent( EventType::install(), result );
	QMessageBox::information( this, windowTitle(), result );
}


void ClassroomMasterDialog::showQuickToolsTab()
{
	if( m_toolsPage ) { m_tabs->setCurrentWidget( m_toolsPage ); }
}


void ClassroomMasterDialog::openOperationLog()
{
	auto* dialog = new QDialog( this );
	dialog->setAttribute( Qt::WA_DeleteOnClose );
	dialog->setWindowTitle( tr( "操作记录" ) );
	dialog->resize( 860, 480 );

	auto* layout = new QVBoxLayout( dialog );
	layout->addWidget( new QLabel(
		tr( "教师操作的执行结果（保护 / UWF / 静音 / 断网 / 远程安装 / 退出认证等）。"
			"「FAILED」表示命令已发出但学生机回报执行失败。" ), dialog ) );

	auto* table = new QTableWidget( 0, 4, dialog );
	table->setHorizontalHeaderLabels( QStringList{ tr( "时间" ), tr( "机器" ), tr( "操作" ), tr( "结果" ) } );
	table->horizontalHeader()->setSectionResizeMode( QHeaderView::Stretch );
	table->setEditTriggers( QAbstractItemView::NoEditTriggers );
	layout->addWidget( table, 1 );

	auto* buttons = new QHBoxLayout;
	auto* refreshButton = new QPushButton( tr( "刷新" ), dialog );
	auto* closeButton = new QPushButton( tr( "关闭" ), dialog );
	buttons->addWidget( refreshButton );
	buttons->addStretch( 1 );
	buttons->addWidget( closeButton );
	layout->addLayout( buttons );
	connect( closeButton, &QPushButton::clicked, dialog, &QWidget::hide );

	// Only operation-type events - window titles and browsing noise stay in
	// the full behaviour log.
	static const QSet<QString> operationTypes{
		EventType::protection(), EventType::uwf(), EventType::mute(), EventType::internet(),
		EventType::usb(), EventType::install(), EventType::software(), EventType::quitAttempt(),
		EventType::quitAllowed(), EventType::appBlock(), EventType::webBlock(), EventType::keyFailed()
	};

	const auto refresh = [this, table]() {
		const auto events = m_store.load( QDate::currentDate().addDays( -7 ), QDate::currentDate() );
		QVector<ClassroomEvent> operations;
		for( const auto& event : events )
		{
			if( operationTypes.contains( event.type ) ) { operations.append( event ); }
		}
		table->setRowCount( operations.size() );
		for( int row = 0; row < operations.size(); ++row )
		{
			const auto& event = operations.at( operations.size() - 1 - row );
			table->setItem( row, 0, new QTableWidgetItem(
				event.timestamp.toString( QStringLiteral("MM-dd HH:mm:ss") ) ) );
			table->setItem( row, 1, new QTableWidgetItem(
				event.host.isEmpty() ? event.ip : QStringLiteral("%1 (%2)").arg( event.host, event.ip ) ) );
			table->setItem( row, 2, new QTableWidgetItem( event.type ) );
			auto* detail = new QTableWidgetItem( event.detail );
			if( event.detail.contains( QStringLiteral("FAILED"), Qt::CaseInsensitive ) ||
				event.detail.contains( QStringLiteral("failed"), Qt::CaseInsensitive ) )
			{
				detail->setForeground( QBrush( Classroom::Theme::color( Classroom::Theme::ColorRole::Danger ) ) );
			}
			table->setItem( row, 3, detail );
		}
	};
	refresh();
	connect( refreshButton, &QPushButton::clicked, dialog, refresh );
	dialog->show();
	dialog->raise();
}


void ClassroomMasterDialog::syncNow()
{
	if( m_bridge == nullptr ) { return; }

	if( m_bridgeEnabled != nullptr && m_bridgeEnabled->isChecked() == false )
	{
		if( m_bridge->isRunning() ) { m_bridge->stop(); }
		if( m_systemStatus != nullptr )
		{
			m_systemStatus->setText( tr( "手机桥已关闭。勾选“启动手机桥”"
										 "以允许手机连接。" ) );
		}
		return;
	}

	m_bridge->setSettings( settingsJson() );
	m_bridge->setClassName( currentClassName() );

	const auto address = QHostAddress( m_teacherIp ? m_teacherIp->text().trimmed() : QString{} );
	const auto port = m_bridgePort ? m_bridgePort->value() : defaultBridgePort();
	// Switching the adapter or the port in the UI must actually rebind, instead
	// of leaving the bridge on the old address where no phone can reach it.
	if( m_bridge->isRunning() &&
		( m_bridge->port() != port ||
		  ( address.isNull() == false && m_bridge->bindAddress() != address ) ) )
	{
		m_bridge->stop();
	}
	if( m_bridge->isRunning() == false )
	{
		if( m_bridge->start( port, address ) == false )
		{
			QMessageBox::warning( this, windowTitle(),
								  tr( "手机桥无法在 %1:%2 上启动。请选择其他"
									  "网卡或端口，并在防火墙中放行 ikeback。" )
									  .arg( address.isNull() ? tr( "本机" ) : address.toString() )
									  .arg( port ) );
		}
	}
	m_bridge->syncNow();
	if( m_systemStatus ) { m_systemStatus->setText( m_bridge->status() ); }
}


QStringList ClassroomMasterDialog::toolTargets() const
{
	if( m_deployPhase != DeployPhase::Idle && m_deployTargets.isEmpty() == false )
	{
		QStringList ips;
		for( const auto& controlInterface : m_deployTargets )
		{
			const auto ip = ipOfInterface( controlInterface.data() );
			if( ip.isEmpty() == false && ips.contains( ip ) == false ) { ips.append( ip ); }
		}
		return ips;
	}
	if( m_actionTargetsActive )
	{
		QStringList ips;
		for( const auto& controlInterface : m_actionTargets )
		{
			const auto ip = ipOfInterface( controlInterface.data() );
			if( ip.isEmpty() == false && ips.contains( ip ) == false ) { ips.append( ip ); }
		}
		return ips;
	}
	if( m_toolScope && m_toolScope->currentIndex() == 1 ) { return selectedIps(); }
	return onlineIps();
}


void ClassroomMasterDialog::sendToTargets( const FeatureMessage& message )
{
	if( m_deployPhase != DeployPhase::Idle && m_deployTargets.isEmpty() == false )
	{
		for( const auto& controlInterface : m_deployTargets )
		{
			controlInterface->sendFeatureMessage( message );
		}
		return;
	}
	if( m_actionTargetsActive )
	{
		for( const auto& controlInterface : m_actionTargets )
		{
			controlInterface->sendFeatureMessage( message );
		}
		return;
	}
	if( m_toolScope && m_toolScope->currentIndex() == 1 )
	{
		const auto ips = selectedIps();
		if( ips.isEmpty() )
		{
			setToolStatus( tr( "请先在名单中选择学生机，未发送任何操作。" ) );
			return;
		}
		for( const auto& ip : ips ) { sendToIp( ip, message ); }
	}
	else
	{
		sendToAll( message );
	}
}


void ClassroomMasterDialog::setToolStatus( const QString& text )
{
	if( m_toolsStatus ) { m_toolsStatus->setText( text ); }
	if( m_systemStatus ) { m_systemStatus->setText( text ); }
	if( m_deployProgressDialog && m_deployPhase != DeployPhase::Idle )
	{
		int percent = 10;
		switch( m_deployPhase )
		{
		case DeployPhase::DisableUwf: percent = 10; break;
		case DeployPhase::RebootAfterDisable: percent = 20; break;
		case DeployPhase::WaitOnline: percent = 35; break;
		case DeployPhase::Transfer: percent = 55; break;
		case DeployPhase::WaitInstall: percent = 80; break;
		case DeployPhase::EnableUwf: percent = 90; break;
		case DeployPhase::RebootAfterEnable: percent = 96; break;
		case DeployPhase::WaitVerify: percent = 98; break;
		case DeployPhase::Idle: break;
		}
		setDeployProgress( text, percent );
	}
	// Quick action buttons run with the console hidden, so show the result on
	// the Master's status bar - otherwise "nothing seems to happen" (Q3).
	if( auto* mainWindow = qobject_cast<QMainWindow*>( m_master.mainWindow() ) )
	{
		mainWindow->statusBar()->showMessage( text, 8000 );
	}
}


void ClassroomMasterDialog::refreshQuickToggles()
{
	if( m_protectionQuickButton )
	{
		m_protectionQuickButton->setText( m_protectionOn ? tr( "解除保护" ) : tr( "保护" ) );
		m_protectionQuickButton->setEnabled( m_protectionRequestId.isEmpty() );
	}
	if( m_gatewayQuickButton )
	{
		m_gatewayQuickButton->setText( m_gatewayBlocked ? tr( "允许上网" ) : tr( "禁止上网" ) );
		m_gatewayQuickButton->setEnabled( m_internetBlockRequestId.isEmpty() );
	}
	// The seat buttons must mirror m_activeTools, otherwise a label set only in
	// its own click handler keeps showing the pre-lesson state and a click on
	// "锁屏" would actually unlock the class.
	if( m_broadcastQuickButton )
	{
		m_broadcastQuickButton->setText( m_activeTools.contains( QStringLiteral("broadcast.all") ) ?
											 tr( "停止广播" ) : tr( "屏幕广播" ) );
	}
	if( m_lockQuickButton )
	{
		m_lockQuickButton->setText( m_activeTools.contains( QStringLiteral("other.lock") ) ?
										tr( "解锁" ) : tr( "锁屏" ) );
	}
	if( m_silenceQuickButton )
	{
		m_silenceQuickButton->setText( m_silenceShown ? tr( "关闭肃静" ) : tr( "肃静页" ) );
	}
	if( m_muteQuickButton )
	{
		m_muteQuickButton->setText( m_muted ? tr( "取消静音" ) : tr( "静音" ) );
	}
}


void ClassroomMasterDialog::setClientProtection( bool enabled )
{
	if( m_protectionRequestId.isEmpty() == false )
	{
		setToolStatus( tr( "正在等待上一批保护操作的学生机回执，请稍候。" ) );
		return;
	}
	const auto targets = toolTargets();
	if( targets.isEmpty() )
	{
		setToolStatus( tr( "没有目标学生机，请检查选择范围或等待学生上线。" ) );
		return;
	}
	if( enabled )
	{
		const auto studentSettings = settingsForStudents();
		const auto hash = studentSettings.value( SettingKey::adminKeyHash() ).toString();
		if( ClassroomSecrets::adminKeyHashConfigured( hash ) == false )
		{
			setToolStatus( tr( "请先在设置页配置并保存超级管理员密码，再开启保护。" ) );
			return;
		}
	}

	const auto operationId = QUuid::createUuid().toString( QUuid::WithoutBraces );
	m_protectionRequestId = operationId;
	m_protectionRequested = enabled;
	m_protectionPending.clear();
	for( const auto& ip : targets )
	{
		m_protectionPending.append( ip + QStringLiteral(":exit") );
		m_protectionPending.append( ip + QStringLiteral(":uninstall") );
	}
	m_protectionSucceeded.clear();
	m_protectionFailed.clear();
	m_protectionErrors.clear();
	refreshQuickToggles();

	auto exitMessage = Classroom::message( Command::SetExitProtection );
	exitMessage.addArgument( Argument::Enabled, enabled )
			  .addArgument( Argument::OperationId, operationId );
	auto uninstallMessage = Classroom::message( Command::SetUninstallProtection );
	uninstallMessage.addArgument( Argument::Enabled, enabled )
					.addArgument( Argument::OperationId, operationId );
	sendToTargets( exitMessage );
	sendToTargets( uninstallMessage );

	// The persisted setting and the checkbox are updated in
	// finishProtectionRequest() once receipts arrive, so a request that fails
	// on every machine cannot leave the console claiming protection is on.
	setToolStatus( enabled
		? tr( "正在为 %1 台学生机开启退出与卸载保护，等待执行回执…" ).arg( targets.size() )
		: tr( "正在为 %1 台学生机解除退出与卸载保护，等待执行回执…" ).arg( targets.size() ) );
	appendTeacherEvent( EventType::protection(),
		enabled ? tr( "已请求为 %1 名学生开启保护" ).arg( targets.size() )
			   : tr( "已请求为 %1 名学生解除保护" ).arg( targets.size() ) );
	QTimer::singleShot( 20000, this, [this, operationId]() {
		finishProtectionRequest( operationId, true );
	} );
}


void ClassroomMasterDialog::recordProtectionResult( const QString& address, const QString& host,
													 const QString& operationId, const QString& mode,
													 bool enabled, bool success, const QString& detail )
{
	if( operationId.isEmpty() )
	{
		const auto key = address.trimmed().isEmpty() ? host.trimmed() : address.trimmed();
		if( key.isEmpty() == false && mode != QStringLiteral("uninstall") )
		{
			m_protectionStatus.insert( key, enabled );
			refreshSeatGrid();
		}
		return;
	}
	if( operationId != m_protectionRequestId ) { return; }
	const auto kind = mode == QStringLiteral("uninstall") ? QStringLiteral("uninstall") : QStringLiteral("exit");
	const auto machine = address.trimmed().isEmpty() ? host.trimmed() : address.trimmed();
	const auto key = machine + QStringLiteral(":") + kind;
	if( machine.isEmpty() || m_protectionPending.contains( key ) == false ) { return; }
	m_protectionPending.removeAll( key );
	if( success )
	{
		m_protectionSucceeded.append( key );
	}
	else
	{
		m_protectionFailed.append( key );
		m_protectionErrors.insert( key, detail.trimmed() );
	}
	if( m_protectionPending.isEmpty() ) { finishProtectionRequest( operationId, false ); }
}


void ClassroomMasterDialog::finishProtectionRequest( const QString& operationId, bool timedOut )
{
	if( operationId != m_protectionRequestId ) { return; }
	const auto enabled = m_protectionRequested;
	const auto succeeded = m_protectionSucceeded.size();
	const auto failed = m_protectionFailed.size();
	const auto missing = m_protectionPending.size();
	auto text = enabled
		? tr( "开启保护：成功 %1，失败 %2，未回执 %3。" ).arg( succeeded ).arg( failed ).arg( missing )
		: tr( "解除保护：成功 %1，失败 %2，未回执 %3。" ).arg( succeeded ).arg( failed ).arg( missing );
	for( const auto& key : m_protectionFailed.mid( 0, 3 ) )
	{
		const auto reason = m_protectionErrors.value( key );
		text += tr( "\n%1：%2" ).arg( key, reason.isEmpty() ? tr( "保护状态写入失败" ) : reason.left( 240 ) );
	}
	if( timedOut && missing > 0 )
	{
		text += tr( "\n未回执学生机可能离线，或 Worker 尚未启动。" );
	}
	setToolStatus( text );
	// Derive the runtime flag from what actually happened on the student side:
	// a single confirmed machine already means protection is live, so the toggle
	// must not stay inverted just because one machine timed out.
	if( succeeded > 0 )
	{
		m_protectionOn = enabled;
		auto object = settingsJson();
		object.insert( SettingKey::exitProtection(), enabled );
		m_settings.setObject( object );
		persistSettings();
		if( m_exitProtection ) { m_exitProtection->setChecked( enabled ); }
	}
	m_protectionRequestId.clear();
	m_protectionPending.clear();
	m_protectionSucceeded.clear();
	m_protectionFailed.clear();
	m_protectionErrors.clear();
	refreshQuickToggles();
}


void ClassroomMasterDialog::setUwfFilter( bool enabled )
{
	m_uwfOn = enabled;
	// UWF restore: OS-level write filter. Disabling it is what you do BEFORE
	// installing software; enabling it makes the machine revert on reboot and
	// protects against a student machine "dropping out" after changes.
	// Deliberately does NOT reboot: the teacher may need to install right now.
	auto message = Classroom::message( Command::UwfSetFilter );
	message.addArgument( Argument::Enabled, enabled );
	sendToTargets( message );

	setToolStatus( enabled ?
		tr( "已向 %1 台学生机下发启用 UWF，重启后生效。" ).arg( toolTargets().size() ) :
		tr( "已向 %1 台学生机下发禁用 UWF，可以安装软件。" ).arg( toolTargets().size() ) );
	appendTeacherEvent( EventType::uwf(),
						enabled ? tr( "UWF 恢复已启用" ) : tr( "UWF 恢复已停用" ) );
}


void ClassroomMasterDialog::setInternetBlock( bool blocked )
{
	if( m_internetBlockRequestId.isEmpty() == false )
	{
		setToolStatus( tr( "正在等待上一批网关操作的学生机回执，请稍候。" ) );
		return;
	}
	const auto targets = toolTargets();
	if( targets.isEmpty() )
	{
		setToolStatus( tr( "没有目标学生机，请检查选择范围或等待学生上线。" ) );
		return;
	}
	const auto teacherIp = Classroom::sanitizeUnicastIp( m_teacherIp ? m_teacherIp->text() : QString{} );
	if( blocked && teacherIp.isEmpty() )
	{
		setToolStatus( tr( "请先在系统页选择学生机可访问的教师网卡地址，再禁用网关。" ) );
		return;
	}

	const auto operationId = QUuid::createUuid().toString( QUuid::WithoutBraces );
	m_internetBlockRequestId = operationId;
	m_internetBlockRequested = blocked;
	m_internetBlockPending = targets;
	m_internetBlockSucceeded.clear();
	m_internetBlockFailed.clear();
	m_internetBlockErrors.clear();
	refreshQuickToggles();

	auto message = Classroom::message( Command::SetInternetBlock );
	message.addArgument( Argument::Enabled, blocked )
		 .addArgument( Argument::Ip, teacherIp )
		 .addArgument( Argument::OperationId, operationId );
	sendToTargets( message );
	setToolStatus( blocked
		? tr( "正在禁用 %1 台学生机的外网，等待防火墙执行回执…" ).arg( targets.size() )
		: tr( "正在恢复 %1 台学生机的外网，等待防火墙执行回执…" ).arg( targets.size() ) );
	appendTeacherEvent( EventType::internet(),
		blocked ? tr( "已请求阻断 %1 名学生的上网" ).arg( targets.size() )
			   : tr( "已请求恢复 %1 名学生的上网" ).arg( targets.size() ) );
	QTimer::singleShot( 100000, this, [this, operationId]() {
		finishInternetBlockRequest( operationId, true );
	} );
}


void ClassroomMasterDialog::recordInternetBlockResult( const QString& address, const QString& host,
														const QString& operationId, bool requested,
														bool success, const QString& detail )
{
	if( operationId != m_internetBlockRequestId || requested != m_internetBlockRequested ) { return; }
	const auto key = address.trimmed().isEmpty() ? host.trimmed() : address.trimmed();
	if( key.isEmpty() || m_internetBlockPending.contains( key ) == false ) { return; }
	m_internetBlockPending.removeAll( key );
	if( success )
	{
		m_internetBlockSucceeded.append( key );
	}
	else
	{
		m_internetBlockFailed.append( key );
		m_internetBlockErrors.insert( key, detail.trimmed() );
	}
	if( m_internetBlockPending.isEmpty() )
	{
		finishInternetBlockRequest( operationId, false );
	}
}


void ClassroomMasterDialog::finishInternetBlockRequest( const QString& operationId, bool timedOut )
{
	if( operationId != m_internetBlockRequestId ) { return; }
	const auto blocked = m_internetBlockRequested;
	const auto succeeded = m_internetBlockSucceeded.size();
	const auto failed = m_internetBlockFailed.size();
	const auto missing = m_internetBlockPending.size();
	auto text = blocked
		? tr( "禁用网关：成功 %1，失败 %2，未回执 %3。" ).arg( succeeded ).arg( failed ).arg( missing )
		: tr( "启用网关：成功 %1，失败 %2，未回执 %3。" ).arg( succeeded ).arg( failed ).arg( missing );
	for( const auto& address : m_internetBlockFailed.mid( 0, 3 ) )
	{
		const auto reason = m_internetBlockErrors.value( address );
		text += tr( "\n%1：%2" ).arg( address, reason.isEmpty() ? tr( "防火墙执行失败" ) : reason.left( 240 ) );
	}
	if( timedOut && missing > 0 )
	{
		text += tr( "\n未回执学生机可能离线，或防火墙命令仍在执行。" );
	}
	setToolStatus( text );
	if( failed == 0 && missing == 0 ) { m_gatewayBlocked = blocked; }
	m_internetBlockRequestId.clear();
	m_internetBlockPending.clear();
	m_internetBlockSucceeded.clear();
	m_internetBlockFailed.clear();
	m_internetBlockErrors.clear();
	refreshQuickToggles();
}


void ClassroomMasterDialog::applyFuzzyRules( const QString& key, const QString& text )
{
	QStringList rules;
	for( const auto& line : text.split( QLatin1Char('\n') ) )
	{
		for( const auto& part : line.split( QLatin1Char(',') ) )
		{
			const auto rule = part.trimmed();
			if( rule.isEmpty() == false ) { rules.append( rule ); }
		}
	}

	QJsonArray array;
	for( const auto& rule : rules ) { array.append( rule ); }
	if( key == SettingKey::blockedApps() ) { m_appBlockOn = rules.isEmpty() == false; }
	else if( key == SettingKey::blockedWebsites() ) { m_webBlockOn = rules.isEmpty() == false; }

	auto object = settingsJson();
	object.insert( key, array );
	m_settings.setObject( object );
	persistSettings();

	auto message = Classroom::message( key == SettingKey::blockedApps() ?
									   Command::SetAppBlockRules : Command::SetWebBlockRules );
	message.addArgument( Argument::RulesJson,
						 QString::fromUtf8( QJsonDocument( array ).toJson( QJsonDocument::Compact ) ) );
	sendToTargets( message );

	setToolStatus( tr( "已应用 %1 条规则：%2" )
				   .arg( rules.size() ).arg( rules.isEmpty() ? tr( "（无，拦截已解除）" ) : rules.join( QStringLiteral(", ") ) ) );
}


void ClassroomMasterDialog::openOnTargets( bool website, const QString& target )
{
	const auto value = target.trimmed();
	if( value.isEmpty() )
	{
		setToolStatus( website ? tr( "请先输入网址。" ) : tr( "请先输入程序路径。" ) );
		return;
	}
	if( toolTargets().isEmpty() )
	{
		setToolStatus( tr( "没有目标学生机，请检查选择范围或等待学生上线。" ) );
		return;
	}

	auto message = Classroom::message( website ? Command::OpenWebsite : Command::OpenSoftware );
	if( website )
	{
		message.addArgument( Argument::Message, value );
	}
	else
	{
		message.addArgument( Argument::SoftwarePath, value );
		message.addArgument( Argument::SoftwareArgs, QString{} );
	}
	sendToTargets( message );
	setToolStatus( tr( "已下发到 %1 台学生机：%2" ).arg( toolTargets().size() ).arg( value ) );
}


void ClassroomMasterDialog::scoreWholeClass( int delta, const QString& reason )
{
	const auto* item = m_roster.findClass( currentClassName() );
	if( item == nullptr || m_scorePanel == nullptr ) { return; }
	if( m_scorePanel->classReady() == false )
	{
		QMessageBox::warning( this, windowTitle(),
			tr( "积分账本暂不可用（可能未成功加载或正被其他窗口占用）。请打开“积分与报表”页面确认账本正常后重试。" ) );
		return;
	}

	const auto deltaText = delta > 0 ? QStringLiteral("+%1").arg( delta ) : QString::number( delta );
	const auto base = tr( "全班 %1" ).arg( deltaText );
	const auto label = reason.trimmed().isEmpty() ? base
												  : QStringLiteral("%1（%2）").arg( base, reason.trimmed() );
	QStringList failedSeats;
	int saved = 0;
	for( const auto& student : item->students )
	{
		if( m_scorePanel->addEntryForSeat( student.seat, delta, label ) )
		{
			++saved;
		}
		else
		{
			failedSeats.append( student.seat.isEmpty() ? student.name :
								QStringLiteral("%1 (%2)").arg( student.seat, student.name ) );
		}
	}

	const auto result = failedSeats.isEmpty()
		? tr( "已给全班 %1 名学生%2：%3" ).arg( item->students.size() ).arg( base, label )
		: tr( "全班 %1：已保存 %2/%3 名学生，失败 %4 名（%5）。" )
			  .arg( base ).arg( saved ).arg( item->students.size() )
			  .arg( failedSeats.size() ).arg( failedSeats.join( QStringLiteral(", ") ) );
	appendTeacherEvent( EventType::quickScore(), result );
	setToolStatus( result );
	refreshSeatGrid();
	if( failedSeats.isEmpty() == false )
	{
		QMessageBox::warning( this, windowTitle(),
							  tr( "部分学生的积分未能保存：已保存 %1 名，失败 %2 名（%3）。请检查积分账本是否被占用。" )
								  .arg( saved ).arg( failedSeats.size() )
								  .arg( failedSeats.join( QStringLiteral(", ") ) ) );
	}
}


void ClassroomMasterDialog::showWholeClassScoreDialog( bool add )
{
	const auto* item = m_roster.findClass( currentClassName() );
	if( item == nullptr || m_scorePanel == nullptr )
	{
		QMessageBox::information( this, windowTitle(), tr( "请先选择班级并打开积分面板。" ) );
		return;
	}
	if( item->students.isEmpty() )
	{
		QMessageBox::information( this, windowTitle(), tr( "当前班级还没有学生，暂不能批量加减分。" ) );
		return;
	}

	QDialog dialog( this );
	dialog.setObjectName( QStringLiteral("classroomScoreDialog") );
	dialog.setWindowTitle( add ? tr( "全部加分" ) : tr( "全部减分" ) );
	dialog.setMinimumWidth( 480 );
	Classroom::Theme::apply( &dialog );

	auto* layout = new QVBoxLayout( &dialog );
	layout->setContentsMargins( 22, 20, 22, 18 );
	layout->setSpacing( 14 );

	auto* heading = new QLabel( add ? tr( "给全班每人加分" ) : tr( "给全班每人减分" ), &dialog );
	heading->setProperty( "role", QStringLiteral("title") );
	layout->addWidget( heading );

	auto* context = new QLabel( tr( "班级：%1　学生：%2 人" )
								  .arg( currentClassName() ).arg( item->students.size() ), &dialog );
	context->setProperty( "role", QStringLiteral("hint") );
	layout->addWidget( context );

	auto* form = new QFormLayout;
	form->setSpacing( 12 );
	auto* spin = new QSpinBox( &dialog );
	spin->setRange( 1, 100 );
	spin->setValue( 1 );
	spin->setSuffix( tr( " 分" ) );
	spin->setPrefix( add ? QStringLiteral("+") : QStringLiteral("-") );
	auto* reason = new QLineEdit( &dialog );
	reason->setMaxLength( 120 );
	reason->setPlaceholderText( tr( "例如：课堂表现积极" ) );
	form->addRow( tr( "每人分数：" ), spin );
	form->addRow( tr( "原因（必填）：" ), reason );
	layout->addLayout( form );

	auto* hint = new QLabel( tr( "确认后将立即为当前班级每名学生保存一条积分记录。" ), &dialog );
	hint->setWordWrap( true );
	hint->setProperty( "role", QStringLiteral("hint") );
	layout->addWidget( hint );

	auto* error = new QLabel( &dialog );
	error->setVisible( false );
	error->setWordWrap( true );
	error->setProperty( "state", QStringLiteral("error") );
	layout->addWidget( error );

	auto* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
	auto* ok = buttons->button( QDialogButtonBox::Ok );
	auto* cancel = buttons->button( QDialogButtonBox::Cancel );
	ok->setText( add ? tr( "确认加分" ) : tr( "确认减分" ) );
	ok->setDefault( true );
	ok->setProperty( "danger", !add );
	cancel->setText( tr( "取消" ) );
	cancel->setProperty( "secondary", true );
	ok->setEnabled( false );
	connect( reason, &QLineEdit::textChanged, &dialog, [ok, error]( const QString& text ) {
		ok->setEnabled( text.trimmed().isEmpty() == false );
		error->setVisible( false );
	} );
	connect( buttons, &QDialogButtonBox::accepted, &dialog, [&dialog, reason, error]() {
		if( reason->text().trimmed().isEmpty() )
		{
			error->setText( tr( "请填写加减分原因。" ) );
			error->setVisible( true );
			reason->setFocus();
			return;
		}
		dialog.accept();
	} );
	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
	layout->addWidget( buttons );

	if( dialog.exec() != QDialog::Accepted ) { return; }
	const auto trimmedReason = reason->text().trimmed();
	if( trimmedReason.isEmpty() )
	{
		QMessageBox::warning( &dialog, dialog.windowTitle(), tr( "请填写加减分原因。" ) );
		return;
	}

	scoreWholeClass( add ? spin->value() : -spin->value(), trimmedReason );
}


void ClassroomMasterDialog::showKeywordDialog( bool websites )
{
	const auto key = websites ? SettingKey::blockedWebsites() : SettingKey::blockedApps();
	QStringList current;
	for( const auto& value : settingsJson().value( key ).toArray() )
	{
		current.append( value.toString() );
	}

	QDialog dialog( this );
	dialog.setWindowTitle( websites ? tr( "禁用网址 - 添加关键字" ) : tr( "禁用应用 - 添加关键字" ) );
	dialog.setMinimumWidth( 520 );
	auto* layout = new QVBoxLayout( &dialog );
	auto* hint = new QLabel( websites ?
		tr( "每行或逗号输入一个关键字（至少 2 个字）。学生访问网址命中时立即关闭当前标签页。" ) :
		tr( "每行或逗号输入一个关键字（至少 2 个字）。学生运行程序命中时立即终止该程序。" ), &dialog );
	hint->setWordWrap( true );
	layout->addWidget( hint );

	auto* editor = new QPlainTextEdit( &dialog );
	editor->setPlainText( current.join( QStringLiteral("\n") ) );
	editor->setMinimumHeight( 220 );
	layout->addWidget( editor, 1 );

	auto* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
	bool clearRequested = false;
	auto* clearButton = new QPushButton( tr( "清除规则并解除拦截" ), &dialog );
	buttons->addButton( clearButton, QDialogButtonBox::ActionRole );
	connect( clearButton, &QPushButton::clicked, &dialog, [&dialog, &clearRequested]() {
		clearRequested = true;
		dialog.accept();
	} );
	connect( buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
	layout->addWidget( buttons );

	if( dialog.exec() != QDialog::Accepted ) { return; }
	const auto text = clearRequested ? QString{} : editor->toPlainText();
	if( websites && m_toolWebRules ) { m_toolWebRules->setText( text ); }
	if( websites == false && m_toolAppRules ) { m_toolAppRules->setText( text ); }
	applyFuzzyRules( key, text );
	if( websites ) { m_webBlockOn = clearRequested == false; }
	else { m_appBlockOn = clearRequested == false; }
	setToolStatus( clearRequested ? tr( "已清除%1规则并解除拦截。" ).arg( websites ? tr( "网址" ) : tr( "应用" ) )
								  : tr( "已保存%1关键字，命中即拦截。" ).arg( websites ? tr( "网址" ) : tr( "应用" ) ) );
}


void ClassroomMasterDialog::showBatchOpenDialog( bool websites )
{
	QDialog dialog( this );
	dialog.setWindowTitle( websites ? tr( "批量打开网页" ) : tr( "批量打开程序" ) );
	dialog.setMinimumWidth( 560 );
	auto* layout = new QVBoxLayout( &dialog );
	auto* hint = new QLabel( websites ?
		tr( "每行输入一个网址，例如 https://www.example.com；留空的项会被跳过。" ) :
		tr( "每行输入一个学生机上已存在的 exe 完整路径；无效路径会被跳过。" ), &dialog );
	hint->setWordWrap( true );
	layout->addWidget( hint );

	auto* editor = new QPlainTextEdit( &dialog );
	editor->setPlaceholderText( websites ? QStringLiteral("https://www.example.com")
									      : QStringLiteral("C:\\Program Files\\App\\app.exe") );
	editor->setMinimumHeight( 200 );
	layout->addWidget( editor, 1 );

	auto* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
	connect( buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
	layout->addWidget( buttons );
	if( dialog.exec() != QDialog::Accepted ) { return; }

	int sent = 0;
	int skipped = 0;
	for( const auto& rawLine : editor->toPlainText().split( QLatin1Char('\n') ) )
	{
		auto value = rawLine.trimmed();
		if( value.isEmpty() ) { continue; }
		if( websites )
		{
			if( value.startsWith( QStringLiteral("http://"), Qt::CaseInsensitive ) == false &&
				value.startsWith( QStringLiteral("https://"), Qt::CaseInsensitive ) == false )
			{
				value.prepend( QStringLiteral("https://") );
			}
			if( QUrl( value ).isValid() == false ) { ++skipped; continue; }
		}
		else
		{
			// 路径在学生机上，教师端只校验 exe 后缀；存在性由学生端确认。
			const QFileInfo info( value );
			if( info.suffix().compare( QStringLiteral("exe"), Qt::CaseInsensitive ) != 0 )
			{
				++skipped;
				continue;
			}
		}
		openOnTargets( websites, value );
		++sent;
	}
	setToolStatus( tr( "已批量下发 %1 个%2到 %3 台学生机（跳过 %4 个无效项）。" )
				   .arg( sent ).arg( websites ? tr( "网页" ) : tr( "程序" ) )
				   .arg( toolTargets().size() ).arg( skipped ) );
}


void ClassroomMasterDialog::setDeployProgress( const QString& stage, int percent )
{
	if( m_deployProgressLabel ) { m_deployProgressLabel->setText( stage ); }
	if( m_deployProgressBar ) { m_deployProgressBar->setValue( qBound( 0, percent, 100 ) ); }
}


void ClassroomMasterDialog::refreshUwfStatus()
{
	const auto events = m_store.load( QDate::currentDate(), QDate::currentDate() );
	QMap<QString, QString> byIp;
	for( const auto& event : events )
	{
		if( event.type == EventType::uwf() && byIp.contains( event.ip ) == false )
		{
			byIp.insert( event.ip, event.detail );
		}
	}
	const auto* item = m_roster.findClass( currentClassName() );
	m_uwfStatus.clear();
	if( item == nullptr ) { return; }
	for( const auto& student : item->students )
	{
		if( byIp.contains( student.ip ) ) { m_uwfStatus.insert( student.seat, byIp.value( student.ip ) ); }
	}
}


QString ClassroomMasterDialog::timetableFilePath() const
{
	return QDir( dataDirectory() ).filePath( QStringLiteral("timetable.json") );
}


void ClassroomMasterDialog::refreshLessonRecords()
{
	if( m_lessonRecords == nullptr ) { return; }

	// Natural per-class record: what was taught (score book lessons), what
	// happened (today's activity log) and how the students did (score entries).
	ClassroomScoreBook book( dataDirectory() );
	book.load( currentClassName() );

	QString text;
	const auto& lessons = book.lessons();
	for( auto index = lessons.size() - 1; index >= 0; --index )
	{
		const auto& lesson = lessons.at( index );
		QVector<ClassroomScoreEntry> entries;
		int totalDelta = 0;
		for( const auto& entry : book.entries() )
		{
			if( entry.lessonId == lesson.id )
			{
				entries.append( entry );
				totalDelta += entry.delta;
			}
		}
		text += tr( "%1 - lesson content: %2\n" )
					.arg( lesson.date.toString( Qt::ISODate ) )
					.arg( lesson.topic.isEmpty() ? tr( "(not filled in)" ) : lesson.topic );
		text += tr( "  Performance: %1 score entries, total %2%3 points\n" )
					.arg( int( entries.size() ) )
					.arg( totalDelta > 0 ? QStringLiteral("+") : QString{} )
					.arg( totalDelta );
		for( const auto& entry : entries )
		{
			text += tr( "  - %1 %2 (%3)\n" )
						.arg( entry.student.isEmpty() ? entry.seat : entry.student )
						.arg( entry.delta > 0 ? QStringLiteral("+%1").arg( entry.delta ) : QString::number( entry.delta ) )
						.arg( entry.label );
		}
		text += QLatin1Char('\n');
	}

	const auto events = m_store.load( QDate::currentDate(), QDate::currentDate() );
	if( events.isEmpty() == false )
	{
		text += tr( "今日动态（最近活动）：\n" );
		const int first = qMax( 0, int( events.size() ) - 12 );
		for( int index = int( events.size() ) - 1; index >= first; --index )
		{
			const auto& event = events.at( index );
			text += tr( "  %1 - %2 - %3\n" )
						.arg( event.timestamp.toString( QStringLiteral("HH:mm") ) )
						.arg( event.type )
						.arg( event.detail );
		}
	}
	if( text.isEmpty() ) { text = tr( "暂无课次记录。开始上课或在“积分与报表”页给学生加分后，这里会显示记录。" ); }
	m_lessonRecords->setPlainText( text );

	if( m_timetableSummary != nullptr )
	{
		QFile file( timetableFilePath() );
		QString summary = tr( "手机端尚未上传课表。" );
		if( file.open( QFile::ReadOnly ) )
		{
			const auto document = QJsonDocument::fromJson( file.readAll() ).object();
			file.close();
			if( document.isEmpty() == false )
			{
				summary = tr( "课表：%1 - %2 节课 - %3 门课程 - 已保存在本机与教师机" )
							  .arg( document.value( QStringLiteral("name") ).toString( tr( "（未命名）" ) ) )
							  .arg( int( document.value( QStringLiteral("periods") ).toArray().size() ) )
							  .arg( int( document.value( QStringLiteral("courses") ).toArray().size() ) );
			}
		}
		m_timetableSummary->setText( summary );
	}
}


void ClassroomMasterDialog::setupTimetableTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );

	auto* timetableCard = new QWidget( page );
	auto* timetableLayout = new QVBoxLayout( timetableCard );
	timetableLayout->addWidget( new QLabel( tr( "课表（与手机端共享）" ), timetableCard ) );
	m_timetableSummary = new QLabel( tr( "手机端尚未上传课表。" ), timetableCard );
	m_timetableSummary->setWordWrap( true );
	timetableLayout->addWidget( m_timetableSummary );

	auto* timetableRow = new QHBoxLayout;
	auto* importTimetable = new QPushButton( tr( "导入课表 JSON" ), timetableCard );
	auto* exportTimetable = new QPushButton( tr( "导出课表 JSON" ), timetableCard );
	timetableRow->addWidget( importTimetable );
	timetableRow->addWidget( exportTimetable );
	timetableRow->addStretch( 1 );
	timetableLayout->addLayout( timetableRow );
	layout->addWidget( timetableCard );

	const auto writeAtomically = [this]( const QString& path, const QByteArray& bytes ) {
		QSaveFile file( path );
		if( file.open( QIODevice::WriteOnly ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法保存 %1：%2" )
								  .arg( path, file.errorString() ) );
			return false;
		}
		if( file.write( bytes ) != bytes.size() )
		{
			file.cancelWriting();
			QMessageBox::warning( this, windowTitle(), tr( "无法写入 %1：%2" )
								  .arg( path, file.errorString() ) );
			return false;
		}
		if( file.commit() ) { return true; }
		QMessageBox::warning( this, windowTitle(), tr( "无法保存 %1：%2" )
							  .arg( path, file.errorString() ) );
		return false;
	};

	connect( importTimetable, &QPushButton::clicked, this, [this, writeAtomically]() {
		const auto path = QFileDialog::getOpenFileName( this, tr( "导入课表 JSON" ),
													   QString{}, tr( "JSON (*.json);;All files (*)" ) );
		if( path.isEmpty() ) { return; }
		QFile source( path );
		if( source.open( QFile::ReadOnly ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法打开 %1：%2" )
								  .arg( path, source.errorString() ) );
			return;
		}
		const auto bytes = source.readAll();
		const auto readError = source.error();
		const auto readErrorString = source.errorString();
		source.close();
		if( readError != QFile::NoError )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法读取 %1：%2" )
								  .arg( path, readErrorString ) );
			return;
		}
		const auto document = QJsonDocument::fromJson( bytes );
		if( document.isObject() == false || document.object().isEmpty() )
		{
			QMessageBox::warning( this, windowTitle(), tr( "%1 is not a valid timetable JSON object." ).arg( path ) );
			return;
		}
		if( QDir().mkpath( dataDirectory() ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法创建数据目录：%1" )
								  .arg( dataDirectory() ) );
			return;
		}
		if( writeAtomically( timetableFilePath(), document.toJson( QJsonDocument::Compact ) ) == false ) { return; }
		refreshLessonRecords();
	} );
	connect( exportTimetable, &QPushButton::clicked, this, [this, writeAtomically]() {
		const auto path = QFileDialog::getSaveFileName( this, tr( "导出课表 JSON" ),
													   QStringLiteral("ikeback-timetable.json"),
													   tr( "JSON (*.json);;All files (*)" ) );
		if( path.isEmpty() ) { return; }
		QFile source( timetableFilePath() );
		if( source.open( QFile::ReadOnly ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法打开 %1：%2" )
								  .arg( source.fileName(), source.errorString() ) );
			return;
		}
		const auto bytes = source.readAll();
		const auto readError = source.error();
		const auto readErrorString = source.errorString();
		source.close();
		if( readError != QFile::NoError )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法读取 %1：%2" )
								  .arg( source.fileName(), readErrorString ) );
			return;
		}
		writeAtomically( path, bytes );
	} );

	// Per-lesson scoring, bound to the lesson topic the teacher types here.
	auto* lessonCard = new QWidget( page );
	auto* lessonLayout = new QVBoxLayout( lessonCard );
	lessonLayout->addWidget( new QLabel( tr( "本节课" ), lessonCard ) );
	auto* topicRow = new QHBoxLayout;
	topicRow->addWidget( new QLabel( tr( "课次内容：" ), lessonCard ) );
	m_lessonTopic = new QLineEdit( lessonCard );
	m_lessonTopic->setPlaceholderText( tr( "本节课讲了什么" ) );
	connect( m_lessonTopic, &QLineEdit::textChanged, this, [this]() { updateClassroomStatus(); } );
	topicRow->addWidget( m_lessonTopic, 1 );
	auto* saveTopic = new QPushButton( tr( "保存课次主题" ), lessonCard );
	topicRow->addWidget( saveTopic );
	lessonLayout->addLayout( topicRow );

	auto* scoreRow = new QHBoxLayout;
	scoreRow->addWidget( new QLabel( tr( "全班表现：" ), lessonCard ) );
	const QVector<int> deltas{ 5, 1, -1, -5 };
	for( const auto delta : deltas )
	{
		auto* button = new QPushButton( delta > 0 ? QStringLiteral("+%1").arg( delta ) : QString::number( delta ),
										lessonCard );
		scoreRow->addWidget( button );
		connect( button, &QPushButton::clicked, this, [this, delta]() {
			if( m_scorePanel != nullptr && m_lessonTopic != nullptr )
			{
				const auto topic = m_lessonTopic->text().trimmed();
				ClassroomScoreBook book( dataDirectory() );
				QLockFile lock( book.filePath( currentClassName() ) + QStringLiteral( ".lock" ) );
				if( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) == false ||
					lockScoreBook( lock ) == false || book.load( currentClassName() ) == false ||
					book.ensureLesson( QDate::currentDate(), topic ).isEmpty() )
				{
					QMessageBox::warning( this, windowTitle(), tr( "无法保存本节课主题。" ) );
					return;
				}
				lock.unlock();
				scoreWholeClass( delta );
				refreshLessonRecords();
			}
		} );
	}
	scoreRow->addStretch( 1 );
	lessonLayout->addLayout( scoreRow );
	connect( saveTopic, &QPushButton::clicked, this, [this]() {
		ClassroomScoreBook book( dataDirectory() );
		QLockFile lock( book.filePath( currentClassName() ) + QStringLiteral( ".lock" ) );
		if( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) == false ||
			lockScoreBook( lock ) == false || book.load( currentClassName() ) == false ||
			book.ensureLesson( QDate::currentDate(), m_lessonTopic->text().trimmed() ).isEmpty() )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法保存本节课主题。" ) );
			return;
		}
		appendTeacherEvent( EventType::score(), tr( "课次主题：%1" ).arg( m_lessonTopic->text().trimmed() ) );
		refreshLessonRecords();
	} );

	lessonLayout->addWidget( new QLabel( tr( "课次记录" ), lessonCard ) );
	m_lessonRecords = new QPlainTextEdit( lessonCard );
	m_lessonRecords->setReadOnly( true );
	m_lessonRecords->setMinimumHeight( 220 );
	lessonLayout->addWidget( m_lessonRecords, 1 );
	auto* refreshRecords = new QPushButton( tr( "刷新记录" ), lessonCard );
	connect( refreshRecords, &QPushButton::clicked, this, &ClassroomMasterDialog::refreshLessonRecords );
	lessonLayout->addWidget( refreshRecords );
	layout->addWidget( lessonCard, 1 );

	addPage( page, tr( "课表与课次" ), -1, QStringLiteral("course") );
	refreshLessonRecords();
}


void ClassroomMasterDialog::setupShopTab()
{
	m_shopPanel = new ClassroomShopPanel( dataDirectory(), m_roster, m_store, m_tabs );
	// Every teacher-side mutation (product, auction, open/close) pushes the
	// fresh catalog to all students; score changes also refresh the seat grid.
	connect( m_shopPanel, &ClassroomShopPanel::shopChanged, this, [this]() {
		broadcastShopState();
		refreshSeatGrid();
	} );
	addPage( m_shopPanel, tr( "商城与竞拍" ), -1, QStringLiteral("shop") );
}


void ClassroomMasterDialog::broadcastShopState( const QString& className )
{
	const auto targetClass = className.isEmpty() ? currentClassName() : className;
	if( targetClass.isEmpty() ) { return; }
	ClassroomShopBook book( dataDirectory() );
	if( book.load( targetClass ) == false )
	{
		// Failing silently leaves every student on a stale catalog while the
		// teacher believes the change was published.
		appendTeacherEvent( EventType::shop(),
			tr( "商城状态广播失败：无法读取 %1 的商城数据。" ).arg( targetClass ) );
		setToolStatus( tr( "商城状态广播失败：无法读取 %1 的商城数据，学生端商城可能不是最新。" ).arg( targetClass ) );
		return;
	}
	auto message = Classroom::message( Command::ShopState );
	message.addArgument( Argument::ClassName, targetClass );
	message.addArgument( Argument::ShopJson,
						 QJsonDocument( book.catalogJson() ).toJson( QJsonDocument::Compact ) );
	sendToAll( message );
}


void ClassroomMasterDialog::refreshShopPanel()
{
	if( m_shopPanel ) { m_shopPanel->refresh(); }
}


void ClassroomMasterDialog::setupToolsTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );

	auto* scopeRow = new QHBoxLayout;
	m_toolScope = new QComboBox( page );
	m_toolScope->addItem( tr( "全部学生" ) );
	m_toolScope->addItem( tr( "选中的学生（名单表格）" ) );
	m_toolsStatus = new QLabel( tr( "就绪。" ), page );
	m_toolsStatus->setWordWrap( true );
	scopeRow->addWidget( new QLabel( tr( "范围：" ), page ) );
	scopeRow->addWidget( m_toolScope );
	scopeRow->addWidget( m_toolsStatus, 1 );
	layout->addLayout( scopeRow );

	auto* note = new QLabel( tr( "客户端保护：学生无法退出 iKeback 卡片。"
								 "UWF：Windows 写保护，重启即还原，装软件前请先关闭。"
								 "两者是彼此独立的开关。" ), page );
	note->setWordWrap( true );
	note->setProperty( "role", QStringLiteral("hint") );
	layout->addWidget( note );

	// The buttons themselves live on the Ikeback Master tool bar (2.4.0: as
	// first-class buttons, not only inside a drop-down). This page keeps the
	// parameters those actions read and collects the exact same lambdas, so
	// both surfaces share one implementation.
	const auto group = [this]( const QString& label, const QString& icon,
							  const QVector<QuickToolAction>& actions ) {
		QuickToolGroup entry;
		entry.label = label;
		entry.icon = icon;
		entry.actions = actions;
		m_quickToolGroups.append( entry );
	};

	const auto input = [page, layout]( const QString& label, QLineEdit*& field, const QString& placeholder ) {
		auto* row = new QHBoxLayout;
		row->addWidget( new QLabel( label, page ) );
		auto* edit = new QLineEdit( page );
		edit->setPlaceholderText( placeholder );
		row->addWidget( edit, 1 );
		layout->addLayout( row );
		field = edit;
	};

	const auto send = [this]( Command command, bool enabled, const QString& text = QString{} ) {
		auto message = Classroom::message( command );
		message.addArgument( Argument::Enabled, enabled );
		message.addArgument( Argument::Ip,
							 m_teacherIp ? Classroom::sanitizeUnicastIp( m_teacherIp->text() ) : QString{} );
		if( text.isEmpty() == false ) { message.addArgument( Argument::Message, text ); }
		sendToTargets( message );
	};

	const auto feature = [this]( const QString& uid, bool start, bool all ) {
		const auto list = all ? controlInterfaces() : interfacesForIps( selectedIps() );
		IkebackCore::featureManager().controlFeature( Feature::Uid{ uid },
			start ? FeatureProviderInterface::Operation::Start : FeatureProviderInterface::Operation::Stop,
			QVariantMap{}, list );
	};

	// Real demo features. NOTE: 2aca1e9f... (DemoAllScreens) is only an OPTION
	// sub-feature and does NOT start a demo - older builds called controlFeature
	// on it and silently did nothing.
	const auto demoFullUid = QStringLiteral("07b375e1-8ab6-4b48-bcb7-75fb3d56035b");  //!< ShareOwnScreenFullScreen
	const auto demoWindowUid = QStringLiteral("68c55fb9-127e-4c9f-9c90-28b998bf1a47"); //!< ShareOwnScreenWindow
	const auto usbUid = QStringLiteral("e4a77879-e544-4fec-bc18-e534f33b934c");       //!< InputDevicesLock (desktop stays visible)

	const auto runFeature = [this]( const QString& uid, bool start, bool all ) {
		const auto list = all ? controlInterfaces() : interfacesForIps( selectedIps() );
		const auto& demo = IkebackCore::featureManager().feature( Feature::Uid{ uid } );
		if( start ) { IkebackCore::featureManager().startFeature( m_master, demo, list ); }
		else { IkebackCore::featureManager().stopFeature( m_master, demo, list ); }
	};

	// Broadcast: the teacher screen is shown on every student display (never a
	// black screen), USB input is blocked by default. "Watch & do" uses the
	// WINDOW demo so students keep keyboard/mouse and can follow along.
	const auto broadcast = [this, demoFullUid, demoWindowUid, usbUid]
		( bool selectedOnly, bool watchAndDo ) {
		const auto all = selectedOnly == false;
		auto targets = all ? controlInterfaces() : interfacesForIps( selectedIps() );
		for( auto it = targets.begin(); it != targets.end(); )
		{
			if( it->isNull() || ( *it )->state() != ComputerControlInterface::State::Connected )
			{
				it = targets.erase( it );
			}
			else
			{
				++it;
			}
		}
		targets.removeLocalHostInterfaces();
		if( targets.isEmpty() )
		{
			m_actionSucceeded = false;
			setToolStatus( tr( "没有在线学生机，无法开始屏幕广播，请检查学生端连接。" ) );
			return false;
		}

		if( watchAndDo )
		{
			const auto& demo = IkebackCore::featureManager().feature( Feature::Uid{ demoWindowUid } );
			IkebackCore::featureManager().startFeature( m_master, demo, targets );
			IkebackCore::featureManager().controlFeature( Feature::Uid{ usbUid },
				FeatureProviderInterface::Operation::Stop, {}, targets );
		}
		else
		{
			const auto& demo = IkebackCore::featureManager().feature( Feature::Uid{ demoFullUid } );
			IkebackCore::featureManager().startFeature( m_master, demo, targets );
			IkebackCore::featureManager().controlFeature( Feature::Uid{ usbUid },
				FeatureProviderInterface::Operation::Start, {}, targets );
		}
		setToolStatus( watchAndDo ?
			tr( "观演模式已开始（窗口演示，学生保留键盘鼠标，屏幕可见）。" ) :
			tr( "屏幕广播已开始（已禁用 USB 输入，屏幕可见）。" ) );
		appendTeacherEvent( EventType::demo(),
							watchAndDo ? tr( "观演模式已开始" ) : tr( "屏幕广播已开始" ) );
		return true;
	};

	group( tr( "屏幕广播" ), QStringLiteral(":/core/media-playback-start.png"), {
		{ QStringLiteral("broadcast.all"), tr( "全员广播" ),
		  [broadcast]() { broadcast( false, false ); } },
		{ QStringLiteral("broadcast.selected"), tr( "选中学生广播" ),
		  [broadcast]() { broadcast( true, false ); } },
		{ QStringLiteral("broadcast.watch"), tr( "观演模式" ),
		  [broadcast]() { broadcast( false, true ); } },
		{ QStringLiteral("broadcast.stop"), tr( "停止屏幕广播" ),
		  [this, runFeature, feature, demoFullUid, demoWindowUid, usbUid]() {
			runFeature( demoFullUid, false, true );
			runFeature( demoWindowUid, false, true );
			feature( usbUid, false, true );
			setToolStatus( tr( "屏幕广播已停止，USB 输入已恢复。" ) );
		} } } );

	group( tr( "客户端保护" ), QStringLiteral(":/core/icon22.png"), {
		{ QStringLiteral("protection.on"), tr( "开启" ), [this]() { setClientProtection( true ); } },
		{ QStringLiteral("protection.off"), tr( "关闭" ), [this]() { setClientProtection( false ); } },
		// Single tool-bar button: each click flips the current state.
		{ QStringLiteral("protection.toggle"), tr( "保护" ), [this]() {
			setClientProtection( m_protectionOn == false );
		} } } );

	group( tr( "UWF 恢复" ), QStringLiteral(":/core/document-save.png"), {
		{ QStringLiteral("uwf.on"), tr( "开启写入保护" ), [this]() { setUwfFilter( true ); } },
		{ QStringLiteral("uwf.off"), tr( "关闭写入保护" ), [this]() { setUwfFilter( false ); } },
		{ QStringLiteral("uwf.query"), tr( "查询 UWF" ), [this]() {
			sendToTargets( Classroom::message( Command::UwfQuery ) );
			QTimer::singleShot( 2000, this, [this]() { refreshUwfStatus(); refreshSeatGrid(); } );
			setToolStatus( tr( "已发送 UWF 查询；结果将显示在座位列表和活动日志中。" ) );
		} },
		{ QStringLiteral("uwf.restart"), tr( "重启学生机" ), [this]() {
			sendToTargets( Classroom::message( Command::UwfRestart ) );
			setToolStatus( tr( "重启命令已下发。" ) );
		} },
		{ QStringLiteral("uwf.toggle"), tr( "UWF" ), [this]() {
			m_uwfOn = !m_uwfOn;
			setUwfFilter( m_uwfOn );
		} } } );

	group( tr( "网关" ), QStringLiteral(":/core/go-next.png"), {
		{ QStringLiteral("gateway.disable"), tr( "禁用网关" ), [this, send]() {
			setInternetBlock( true );
		} },
		{ QStringLiteral("gateway.enable"), tr( "启用网关" ), [this, send]() {
			setInternetBlock( false );
		} } } );

	input( tr( "肃静页文字：" ), m_toolSilence,
		   tr( "显示在每个学生屏幕上的文字，例如：请阅读第 42 页" ) );
	m_toolSilence->setText( settingsJson().value( SettingKey::silencePageText() ).toString() );
	group( tr( "肃静页" ), QStringLiteral(":/core/document-edit.png"), {
		{ QStringLiteral("silence.show"), tr( "显示" ), [this, send]() {
			m_silenceShown = true;
			auto object = settingsJson();
			object.insert( SettingKey::silencePageText(), m_toolSilence->text() );
			m_settings.setObject( object );
			persistSettings();
			if( m_silenceText ) { m_silenceText->setText( m_toolSilence->text() ); }
			send( Command::ShowSilencePage, true, m_toolSilence->text() );
			setToolStatus( tr( "肃静页已显示，文字已保存。" ) );
		} },
		{ QStringLiteral("silence.hide"), tr( "隐藏" ),
		  [this, send]() { m_silenceShown = false; send( Command::HideSilencePage, false ); } },
		{ QStringLiteral("silence.toggle"), tr( "肃静页" ), [this, send]() {
			m_silenceShown = !m_silenceShown;
			if( m_silenceShown )
			{
				auto object = settingsJson();
				object.insert( SettingKey::silencePageText(), m_toolSilence ? m_toolSilence->text() : QString{} );
				m_settings.setObject( object );
				persistSettings();
				send( Command::ShowSilencePage, true, m_toolSilence ? m_toolSilence->text() : QString{} );
			}
			else
			{
				send( Command::HideSilencePage, false );
			}
		} } } );

	input( tr( "禁用应用（模糊）：" ), m_toolAppRules,
		   tr( "用逗号或换行分隔，例如：game、steam、notepad" ) );
	group( tr( "应用管控" ), QStringLiteral(":/core/edit-delete.png"), {
		{ QStringLiteral("appblock.apply"), tr( "应用规则" ),
		  [this]() { applyFuzzyRules( SettingKey::blockedApps(), m_toolAppRules->text() ); } },
		{ QStringLiteral("appblock.clear"), tr( "清除" ), [this]() {
			m_toolAppRules->clear();
			applyFuzzyRules( SettingKey::blockedApps(), {} );
		} },
		{ QStringLiteral("appblock.toggle"), tr( "禁用应用" ), [this]() {
			showKeywordDialog( false );
		} } } );

	input( tr( "禁用网址（模糊）：" ), m_toolWebRules,
		   tr( "用逗号或换行分隔，例如：douyin、bilibili、game" ) );
	group( tr( "网址管控" ), QStringLiteral(":/core/edit-delete.png"), {
		{ QStringLiteral("webblock.apply"), tr( "应用规则" ),
		  [this]() { applyFuzzyRules( SettingKey::blockedWebsites(), m_toolWebRules->text() ); } },
		{ QStringLiteral("webblock.clear"), tr( "清除" ), [this]() {
			m_toolWebRules->clear();
			applyFuzzyRules( SettingKey::blockedWebsites(), {} );
		} },
		{ QStringLiteral("webblock.toggle"), tr( "禁用网址" ), [this]() {
			showKeywordDialog( true );
		} } } );

	input( tr( "软件路径：" ), m_toolSoftware, tr( "学生机上程序的完整路径" ) );
	input( tr( "网址：" ), m_toolWebsite, tr( "https://..." ) );
	group( tr( "在学生机打开" ), QStringLiteral(":/core/document-open.png"), {
		{ QStringLiteral("open.software"), tr( "打开程序" ),
		  [this]() { openOnTargets( false, m_toolSoftware->text() ); } },
		{ QStringLiteral("open.website"), tr( "打开网页" ),
		  [this]() { openOnTargets( true, m_toolWebsite->text() ); } },
		{ QStringLiteral("batch.programs"), tr( "批量打开程序" ), [this]() { showBatchOpenDialog( false ); } },
		{ QStringLiteral("batch.websites"), tr( "批量打开网页" ), [this]() { showBatchOpenDialog( true ); } } } );

	group( tr( "全班积分" ), QStringLiteral(":/core/list-add.png"), {
		{ QStringLiteral("score.p5"), QStringLiteral("+5"), [this]() { scoreWholeClass( 5 ); } },
		{ QStringLiteral("score.p1"), tr( "全部加分" ), [this]() { showWholeClassScoreDialog( true ); } },
		{ QStringLiteral("score.m1"), tr( "全部减分" ), [this]() { showWholeClassScoreDialog( false ); } },
		{ QStringLiteral("score.m5"), QStringLiteral("-5"), [this]() { scoreWholeClass( -5 ); } },
		{ QStringLiteral("shop.open"), tr( "积分商城" ), [this]() {
			// 打开控制台并直达商城页签：上架商品、发起竞拍都在那里。
			showPage( QStringLiteral("shop") );
		} } } );

	// Check-in has its own button on the Ikeback tool bar, so it is deliberately
	// not repeated inside this menu.
	group( tr( "其他" ), QStringLiteral(":/core/icon22.png"), {
		{ QStringLiteral("other.mute"), tr( "全部静音" ), [this, send]() { m_muted = true; send( Command::SetMute, true ); } },
		{ QStringLiteral("other.unmute"), tr( "全部取消静音" ), [this, send]() { m_muted = false; send( Command::SetMute, false ); } },
		{ QStringLiteral("other.lock"), tr( "全部锁定" ), [this]() { lockAll( true ); } },
		{ QStringLiteral("other.unlock"), tr( "全部解锁" ), [this]() { lockAll( false ); } },
		{ QStringLiteral("other.refresh"), tr( "刷新" ),
		  [this]() { refreshStatus(); refreshMachines(); } },
		{ QStringLiteral("mute.toggle"), tr( "静音" ), [this, send]() {
			m_muted = !m_muted;
			send( Command::SetMute, m_muted );
		} } } );

	group( tr( "远程装软件" ), QStringLiteral(":/classroom/icons/remote-install.png"), {
		{ QStringLiteral("remote.install"), tr( "远程装软件" ), [this]() { deployInstaller(); } } } );

	group( tr( "远程卸软件" ), QStringLiteral(":/classroom/icons/remote-install.png"), {
		{ QStringLiteral("remote.uninstall"), tr( "远程卸软件" ), [this]() { openUninstallDialog(); } } } );

	auto* toolbarHint = new QLabel(
		tr( "所有动作都可直接在主工具栏上点击（图标下方有名称）。"
			"本页只保存这些动作的参数：肃静文案、禁用规则、软件路径与网址。" ), page );
	toolbarHint->setWordWrap( true );
	toolbarHint->setProperty( "role", QStringLiteral("hint") );
	layout->addWidget( toolbarHint );

	layout->addStretch( 1 );
	m_toolsPage = page;
	addPage( page, tr( "常用工具" ), 1, QStringLiteral("tools") );
}


bool ClassroomMasterDialog::runQuickTool( const QString& id, const ComputerControlInterfaceList& targets )
{
	auto actionTargets = targets;
	for( auto it = actionTargets.begin(); it != actionTargets.end(); )
	{
		if( it->isNull() || ( *it )->state() != ComputerControlInterface::State::Connected )
		{
			it = actionTargets.erase( it );
		}
		else
		{
			++it;
		}
	}
	if( targets.isEmpty() && id.endsWith( QStringLiteral(".selected") ) == false )
	{
		actionTargets = controlInterfaces();
		for( auto it = actionTargets.begin(); it != actionTargets.end(); )
		{
			if( it->isNull() || ( *it )->state() != ComputerControlInterface::State::Connected )
			{
				it = actionTargets.erase( it );
			}
			else
			{
				++it;
			}
		}
	}
	if( actionTargets.isEmpty() && id.startsWith( QStringLiteral("score.") ) == false &&
		id != QStringLiteral("broadcast.stop") && id != QStringLiteral("other.refresh") &&
		id != QStringLiteral("shop.open") )
	{
		setToolStatus( tr( "没有在线学生机，请检查学生端连接后再试。" ) );
		m_actionSucceeded = false;
		return false;
	}
	QScopedValueRollback<ComputerControlInterfaceList> targetsRollback( m_actionTargets, actionTargets );
	QScopedValueRollback<bool> activeRollback( m_actionTargetsActive, true );
	m_actionSucceeded = true;
	for( const auto& group : m_quickToolGroups )
	{
		for( const auto& action : group.actions )
		{
			if( action.id == id )
			{
				if( action.run ) { action.run(); }
				if( m_actionSucceeded )
				{
					const auto previousTools = m_activeTools;
					const auto setTool = [this]( const QString& tool, bool enabled ) {
						if( enabled && m_activeTools.contains( tool ) == false ) { m_activeTools.append( tool ); }
						if( enabled == false ) { m_activeTools.removeAll( tool ); }
					};
					if( id == QStringLiteral("broadcast.all") || id == QStringLiteral("broadcast.selected") ||
						id == QStringLiteral("broadcast.watch") )
					{
						setTool( QStringLiteral("broadcast.all"), true );
					}
					else if( id == QStringLiteral("broadcast.stop") ) { setTool( QStringLiteral("broadcast.all"), false ); }
					else if( id == QStringLiteral("protection.on") || id == QStringLiteral("protection.off") ||
						id == QStringLiteral("protection.toggle") )
					{
						if( m_protectionRequestId.isEmpty() == false )
						{
							setTool( QStringLiteral("protection.on"), m_protectionRequested );
						}
					}
					else if( id == QStringLiteral("uwf.on") ) { setTool( QStringLiteral("uwf.on"), true ); }
					else if( id == QStringLiteral("uwf.off") ) { setTool( QStringLiteral("uwf.on"), false ); }
					else if( id == QStringLiteral("uwf.toggle") ) { setTool( QStringLiteral("uwf.on"), m_uwfOn ); }
					else if( id == QStringLiteral("gateway.disable") || id == QStringLiteral("gateway.enable") )
					{
						if( m_internetBlockRequestId.isEmpty() == false )
						{
							setTool( QStringLiteral("gateway.disable"), m_internetBlockRequested );
						}
					}
					else if( id == QStringLiteral("silence.show") ) { setTool( QStringLiteral("silence.show"), true ); }
					else if( id == QStringLiteral("silence.hide") ) { setTool( QStringLiteral("silence.show"), false ); }
					else if( id == QStringLiteral("silence.toggle") ) { setTool( QStringLiteral("silence.show"), m_silenceShown ); }
					else if( id == QStringLiteral("appblock.apply") || id == QStringLiteral("appblock.clear") ||
						id == QStringLiteral("appblock.toggle") )
					{
						setTool( QStringLiteral("appblock.apply"), m_appBlockOn );
					}
					else if( id == QStringLiteral("webblock.apply") || id == QStringLiteral("webblock.clear") ||
						id == QStringLiteral("webblock.toggle") )
					{
						setTool( QStringLiteral("webblock.apply"), m_webBlockOn );
					}
					else if( id == QStringLiteral("other.mute") ) { setTool( QStringLiteral("other.mute"), true ); }
					else if( id == QStringLiteral("other.unmute") ) { setTool( QStringLiteral("other.mute"), false ); }
					else if( id == QStringLiteral("mute.toggle") ) { setTool( QStringLiteral("other.mute"), m_muted ); }
					else if( id == QStringLiteral("other.lock") ) { setTool( QStringLiteral("other.lock"), true ); }
					else if( id == QStringLiteral("other.unlock") ) { setTool( QStringLiteral("other.lock"), false ); }
					if( previousTools != m_activeTools )
					{
						updateActiveTools();
						persistActiveTools();
					}
				}
				return m_actionSucceeded;
			}
		}
	}
	return false;
}


void ClassroomMasterDialog::setupSeatTab()
{
	m_seatPage = new QWidget( m_tabs );
	auto* page = m_seatPage;
	auto* layout = new QVBoxLayout( page );
	layout->setContentsMargins( 8, 8, 8, 8 );
	layout->setSpacing( 8 );

	auto* contextBar = new QFrame( m_seatPage );
	contextBar->setObjectName( QStringLiteral("classroomContextBar") );
	auto* classRow = new QHBoxLayout( contextBar );
	classRow->setContentsMargins( 10, 6, 10, 6 );
	classRow->setSpacing( 8 );
	auto* classLabel = new QLabel( tr( "当前班级" ), contextBar );
	classLabel->setProperty( "role", QStringLiteral("heading") );
	m_seatClassCombo = new QComboBox( contextBar );
	m_seatClassCombo->setObjectName( QStringLiteral("classroomClassSelector") );
	m_seatClassCombo->addItem( m_classComboPlaceholder );
	classRow->addWidget( classLabel );
	classRow->addWidget( m_seatClassCombo, 1 );
	layout->addWidget( contextBar );
	connect( m_seatClassCombo, &QComboBox::currentTextChanged, this, [this]( const QString& className ) {
		if( m_updatingClassCombos == false ) { switchClass( className ); }
	} );

	auto* actionsTitle = new QLabel( tr( "课堂操作" ), m_seatPage );
	actionsTitle->setProperty( "role", QStringLiteral("heading") );
	layout->addWidget( actionsTitle );
	m_seatToolbar = new QGridLayout;
	m_seatToolbar->setContentsMargins( 0, 0, 0, 0 );
	m_seatToolbar->setHorizontalSpacing( 8 );
	m_seatToolbar->setVerticalSpacing( 8 );
	layout->addLayout( m_seatToolbar );
	const auto addAction = [this, page = m_seatPage]( int, int, const QString& text,
		const std::function<void()>& run, bool primary = false ) {
		auto* button = new QPushButton( text, page );
		button->setObjectName( QStringLiteral("classroomQuickAction") );
		button->setProperty( "secondary", !primary );
		button->setMinimumWidth( 96 );
		// An empty run leaves the button unconnected, so a caller that needs the
		// button pointer for its own handler does not get a dead extra connection.
		if( run ) { QObject::connect( button, &QPushButton::clicked, button, run ); }
		m_seatQuickActions.append( button );
		return button;
	};
	const auto quick = [this]( const QString& id ) {
		return runQuickTool( id, controlInterfaces() );
	};

	auto* checkInButton = addAction( 0, 0, tr( "点名" ),
		[this]() { startCheckInFromToolBar(); }, true );
	checkInButton->setToolTip( tr( "发起全班签到，学生在客户端填写姓名后确认。" ) );
	m_broadcastQuickButton = addAction( 0, 2, tr( "屏幕广播" ), {} );
	m_broadcastQuickButton->setToolTip( tr( "向全班广播教师屏幕；广播过程中再次点击即可停止。" ) );
	QObject::connect( m_broadcastQuickButton, &QPushButton::clicked, m_broadcastQuickButton,
		[this, quick]() {
			quick( m_activeTools.contains( QStringLiteral("broadcast.all") ) ?
					   QStringLiteral("broadcast.stop") : QStringLiteral("broadcast.all") );
			refreshQuickToggles();
		} );
	m_lockQuickButton = addAction( 0, 3, tr( "锁屏" ), {} );
	m_lockQuickButton->setToolTip( tr( "锁定全班学生屏幕；再次点击可解锁。" ) );
	QObject::connect( m_lockQuickButton, &QPushButton::clicked, m_lockQuickButton,
		[this, quick]() {
			quick( m_activeTools.contains( QStringLiteral("other.lock") ) ?
					   QStringLiteral("other.unlock") : QStringLiteral("other.lock") );
			refreshQuickToggles();
		} );
	auto* wholeClassScoreButton = addAction( 0, 4, tr( "全班 +1" ), [this]() { scoreWholeClass( 1 ); } );
	wholeClassScoreButton->setToolTip( tr( "为全班学生增加 1 分，并记录本次加分原因。" ) );

	m_protectionQuickButton = addAction( 1, 0, m_protectionOn ? tr( "解除保护" ) : tr( "保护" ), {} );
	m_protectionQuickButton->setToolTip( tr( "切换学生端退出保护状态。" ) );
	QObject::connect( m_protectionQuickButton, &QPushButton::clicked, m_protectionQuickButton, [this, quick]() {
		quick( m_protectionOn ? QStringLiteral("protection.off") : QStringLiteral("protection.on") );
		refreshQuickToggles();
	} );
	m_gatewayQuickButton = addAction( 1, 1, m_gatewayBlocked ? tr( "允许上网" ) : tr( "禁止上网" ), {} );
	m_gatewayQuickButton->setToolTip( tr( "切换全班学生的网络访问状态。" ) );
	QObject::connect( m_gatewayQuickButton, &QPushButton::clicked, m_gatewayQuickButton, [this, quick]() {
		quick( m_gatewayBlocked ? QStringLiteral("gateway.enable") : QStringLiteral("gateway.disable") );
		refreshQuickToggles();
	} );
	m_silenceQuickButton = addAction( 1, 2, tr( "肃静页" ), {} );
	m_silenceQuickButton->setToolTip( tr( "在学生端显示或关闭肃静提示页。" ) );
	QObject::connect( m_silenceQuickButton, &QPushButton::clicked, m_silenceQuickButton,
		[this, quick]() {
			quick( m_silenceShown ? QStringLiteral("silence.hide") : QStringLiteral("silence.toggle") );
			refreshQuickToggles();
		} );
	m_muteQuickButton = addAction( 1, 3, tr( "静音" ), {} );
	m_muteQuickButton->setToolTip( tr( "静音或恢复全班学生设备音量。" ) );
	QObject::connect( m_muteQuickButton, &QPushButton::clicked, m_muteQuickButton,
		[this, quick]() {
			quick( m_muted ? QStringLiteral("other.unmute") : QStringLiteral("other.mute") );
			refreshQuickToggles();
		} );
	auto* clearButton = addAction( 1, 4, tr( "清空签到" ), [this]() {
		const auto answer = QMessageBox::question( this, windowTitle(),
			tr( "确认清空本次签到记录吗？此操作不会删除学生名册。" ),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
		if( answer != QMessageBox::Yes ) { return; }
		m_checkInNames.clear();
		m_checkInTimes.clear();
		m_checkInStarted = {};
		refreshCheckIn();
	} );
	clearButton->setToolTip( tr( "清空本次签到结果，保留班级名册。" ) );

	m_checkInSummary = new QLabel( tr( "尚未开始签到。" ), page );
	m_checkInSummary->setObjectName( QStringLiteral("classroomCheckInSummary") );
	m_checkInSummary->setWordWrap( true );
	m_checkInSummary->setTextFormat( Qt::PlainText );
	layout->addWidget( m_checkInSummary );
	updateSeatToolbarLayout();

	m_seatGrid = new ClassroomSeatGrid( m_roster );
	m_seatGrid->setClassName( currentClassName() );
	m_seatGrid->setThumbnailProvider( [this]( const QString& ip ) -> QImage {
		for( const auto& controlInterface : controlInterfaces() )
		{
			if( ipOfInterface( controlInterface.data() ) == ip )
			{
				return controlInterface->scaledFramebuffer();
			}
		}
		return {};
	} );
	m_seatGrid->setScoreProvider( [this]( const QString& seat ) -> int {
		return m_scorePanel ? m_scorePanel->scoreForSeat( seat ) : 100;
	} );
	m_seatGrid->setLevelProvider( [this]( const QString& seat ) -> QString {
		return m_scorePanel ? m_scorePanel->levelForSeat( seat ) : QString{};
	} );
	m_seatGrid->setScoreSink( [this]( const QString& seat, int delta, const QString& reason ) -> bool {
		if( m_scorePanel == nullptr ) { return false; }
		if( m_scorePanel->addEntryForSeat( seat, delta,
											 reason.isEmpty() ? QString::number( delta ) : reason ) == false )
		{
			return false;
		}
		appendTeacherEvent( EventType::quickScore(),
							tr( "座位%2：%1 分，原因：%3" ).arg( delta ).arg( seat, reason ), {} );
		return true;
	} );
	// Shield icon = CLIENT protection (cannot quit the student card).
	m_seatGrid->setProtectionProvider( [this]( const QString& seat ) {
		const auto* classItem = m_roster.findClass( currentClassName() );
		if( classItem )
		{
			for( const auto& student : classItem->students )
			{
				if( student.seat == seat && m_protectionStatus.contains( student.ip ) )
				{
					return m_protectionStatus.value( student.ip );
				}
			}
		}
		return settingsJson().value( SettingKey::exitProtection() ).toBool( false );
	} );
	// List view additionally shows the per-machine UWF restore state.
	m_seatGrid->setUwfProvider( [this]( const QString& seat ) {
		return m_uwfStatus.value( seat );
	} );
	m_seatGrid->setIdentityProvider( [this]( const QString& seat ) {
		const auto* classItem = m_roster.findClass( currentClassName() );
		if( classItem == nullptr ) { return QString{}; }
		for( const auto& student : classItem->students )
		{
			if( student.seat == seat ) { return m_status.value( student.ip ); }
		}
		return QString{};
	} );

	// Scroll the cards locally so the class selector, lesson actions and
	// attendance summary stay visible while a large class is being monitored.
	auto* seatScroll = new QScrollArea( page );
	seatScroll->setObjectName( QStringLiteral("classroomSeatScroll") );
	seatScroll->setFrameShape( QFrame::NoFrame );
	seatScroll->setWidgetResizable( true );
	seatScroll->setSizeAdjustPolicy( QAbstractScrollArea::AdjustIgnored );
	seatScroll->setHorizontalScrollBarPolicy( Qt::ScrollBarAsNeeded );
	seatScroll->setVerticalScrollBarPolicy( Qt::ScrollBarAsNeeded );
	seatScroll->setMinimumHeight( 280 );
	m_seatGrid->setMinimumWidth( 0 );
	seatScroll->setWidget( m_seatGrid );
	layout->addWidget( seatScroll, 3 );

	m_checkInTable = new QTableWidget( 0, 6, page );
	m_checkInTable->setHorizontalHeaderLabels( QStringList{ tr( "座位" ), tr( "名单姓名" ),
														  tr( "填写的姓名" ), tr( "状态" ),
														  tr( "原因" ), tr( "时间" ) } );
	m_checkInTable->horizontalHeader()->setSectionResizeMode( QHeaderView::Stretch );
	m_checkInTable->setEditTriggers( QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed );
	m_checkInTable->setVisible( false );
	layout->addWidget( m_checkInTable, 1 );

	addPage( page, tr( "座位与签到" ), 0, QStringLiteral("seats") );
}


void ClassroomMasterDialog::updateSeatToolbarLayout()
{
	if( m_seatToolbar == nullptr ) { return; }
	const auto width = m_seatPage ? m_seatPage->width() : 0;
	const int columns = width >= 720 ? 6 : ( width >= 480 ? 3 : 2 );
	for( int index = 0; index < m_seatQuickActions.size(); ++index )
	{
		auto* button = m_seatQuickActions.at( index );
		m_seatToolbar->removeWidget( button );
		m_seatToolbar->addWidget( button, index / columns, index % columns );
	}
	for( int column = 0; column < 6; ++column )
	{
		m_seatToolbar->setColumnStretch( column, column < columns ? 1 : 0 );
	}
}


void ClassroomMasterDialog::refreshSeatGrid()
{
	if( m_seatGrid == nullptr ) { return; }
	// UWF reports arrive through the activity log; reading it every tick would
	// be wasteful, so refresh at most once every ~30 s (timer interval 5 s).
	if( m_refreshTicks % 6 == 0 ) { refreshUwfStatus(); }
	m_seatGrid->setClassName( currentClassName() );

	// Publish every student's current score to the matching Ikeback Master
	// thumbnail. Both live in the same process, so a dynamic QObject property
	// is enough - no cross-module ABI change and no file I/O.
	const auto* classItem = m_roster.findClass( currentClassName() );
	if( classItem )
	{
		for( const auto& student : classItem->students )
		{
			if( student.ip.isEmpty() == false ) { ensureDirectInterface( student.ip ); }
		}
	}
	m_seatGrid->setOnlineIps( onlineIps() );
	for( const auto& controlInterface : controlInterfaces() )
	{
		auto* object = static_cast<QObject*>( controlInterface.data() );
		object->setProperty( "ikebackSeat", QString{} );
		object->setProperty( "ikebackStudentName", QString{} );
		object->setProperty( "ikebackScore", 0 );
		object->setProperty( "ikebackProtected", false );
	}
	if( classItem == nullptr || m_scorePanel == nullptr ) { return; }

	for( const auto& controlInterface : controlInterfaces() )
	{
		const auto ip = ipOfInterface( controlInterface.data() );
		const auto& computer = controlInterface->computer();
		for( const auto& student : classItem->students )
		{
			if( student.ip.compare( ip, Qt::CaseInsensitive ) != 0 &&
				student.ip.compare( computer.hostName(), Qt::CaseInsensitive ) != 0 &&
				student.ip.compare( computer.hostAddress().toString(), Qt::CaseInsensitive ) != 0 )
			{
				continue;
			}
			// Qualify through QObject: ComputerControlInterface hides the
			// base setProperty() with a QUuid-keyed overload of its own.
			auto* object = static_cast<QObject*>( controlInterface.data() );
			object->setProperty( "ikebackSeat", student.seat );
			object->setProperty( "ikebackStudentName", student.name );
			object->setProperty( "ikebackScore", m_scorePanel->scoreForSeat( student.seat ) );
			object->setProperty( "ikebackProtected", m_protectionStatus.contains( student.ip ) ?
				m_protectionStatus.value( student.ip ) : settingsJson().value( SettingKey::exitProtection() ).toBool( false ) );
				break;
			}
		}
	}


void ClassroomMasterDialog::startCheckIn()
{
	m_checkInNames.clear();
	m_checkInTimes.clear();
	m_checkInStarted = QDateTime::currentDateTime();

	auto message = Classroom::message( Command::StartCheckIn );
	message.addArgument( Argument::ClassName, currentClassName() );
	sendToAll( message );
	appendTeacherEvent( EventType::checkIn(),
						tr( "已开始“%1”的签到。" ).arg( currentClassName() ), {} );
	refreshCheckIn();
}


void ClassroomMasterDialog::recordCheckIn( const QString& className, const QString& seat,
										   const QString& typedName )
{
	if( seat.isEmpty() || className != currentClassName() ) { return; }
	const auto checkInTime = QDateTime::currentDateTime();
	if( m_currentLessonId.isEmpty() == false )
	{
		ClassroomScoreBook book( dataDirectory() );
		QLockFile lock( book.filePath( currentClassName() ) + QStringLiteral( ".lock" ) );
		if( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) == false ||
			lockScoreBook( lock ) == false || book.load( currentClassName() ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法加载或锁定“%1”的积分账本。请关闭其他教师端窗口后重试。" )
								  .arg( currentClassName() ) );
			return;
		}
		const auto* student = m_roster.findStudent( currentClassName(), seat );
		ClassroomAttendance attendance;
		attendance.lessonId = m_currentLessonId;
		attendance.className = currentClassName();
		attendance.seat = seat;
		attendance.student = student ? student->name : QString{};
		attendance.status = student && typedName == student->name ?
								ClassroomAttendance::Present : ClassroomAttendance::Custom;
		attendance.reason = attendance.status == ClassroomAttendance::Custom ? tr( "姓名不符" ) : QString{};
		attendance.author = tr( "教师" );
		attendance.checkInTime = checkInTime;
		if( book.setAttendance( attendance ) == false )
		{
			QMessageBox::warning( this, windowTitle(), tr( "无法保存“%1”的签到记录（座位 %2）。" )
								  .arg( attendance.student.isEmpty() ? seat : attendance.student, seat ) );
			return;
		}
	}
	m_checkInNames.insert( seat, typedName );
	m_checkInTimes.insert( seat, checkInTime );
	refreshCheckIn();
}


void ClassroomMasterDialog::refreshCheckIn()
{
	if( m_checkInTable == nullptr ) { return; }
	m_checkInTable->setVisible( m_checkInStarted.isValid() );

	const auto* classItem = m_roster.findClass( currentClassName() );
	const int rows = classItem ? classItem->students.size() : 0;
	ClassroomScoreBook book( dataDirectory() );
	QLockFile lock( book.filePath( currentClassName() ) + QStringLiteral( ".lock" ) );
	if( m_currentLessonId.isEmpty() == false &&
		( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) == false ||
		  lockScoreBook( lock ) == false || book.load( currentClassName() ) == false ) )
	{
		QMessageBox::warning( this, windowTitle(), tr( "无法加载或锁定“%1”的积分账本。请关闭其他教师端窗口后重试。" )
							  .arg( currentClassName() ) );
		return;
	}
	int counts[5] = {};

	const auto persist = [&]( const QString& seat, const QString& student, int status,
							  const QString& reason, const QDateTime& checkInTime ) {
		if( m_currentLessonId.isEmpty() ) { return false; }
		ClassroomAttendance attendance;
		attendance.lessonId = m_currentLessonId;
		attendance.className = currentClassName();
		attendance.seat = seat;
		attendance.student = student;
		attendance.status = status;
		attendance.reason = reason;
		attendance.author = tr( "教师" );
		attendance.checkInTime = checkInTime;
		return book.setAttendance( attendance );
	};

	// Initialise missing attendance before replacing the table. A failed write
	// leaves the previous table intact rather than presenting unsaved state.
	const auto resolveStatus = [&]( const ClassroomStudent& student, int& status, QString& reason ) {
		const auto typed = m_checkInNames.value( student.seat );
		const auto saved = book.attendanceFor( m_currentLessonId, student.seat );
		status = ClassroomAttendance::Absent;
		reason.clear();
		if( saved.lessonId.isEmpty() == false )
		{
			status = saved.status;
			reason = saved.reason;
		}
		else if( typed.isEmpty() == false )
		{
			status = typed == student.name ? ClassroomAttendance::Present : ClassroomAttendance::Custom;
			reason = status == ClassroomAttendance::Custom ? tr( "姓名不符" ) : QString{};
		}
		return saved.lessonId.isEmpty() && m_currentLessonId.isEmpty() == false;
	};

	if( classItem )
	{
		for( const auto& student : classItem->students )
		{
			int status = ClassroomAttendance::Absent;
			QString reason;
			if( resolveStatus( student, status, reason ) &&
				persist( student.seat, student.name, status, reason, m_checkInTimes.value( student.seat ) ) == false )
			{
				QMessageBox::warning( this, windowTitle(), tr( "无法保存“%1”的考勤记录（座位 %2）。" )
									  .arg( student.name.isEmpty() ? student.seat : student.name, student.seat ) );
				return;
			}
		}
	}

	lock.unlock();
	m_checkInTable->setRowCount( rows );
	m_checkInTable->setEnabled( m_currentLessonId.isEmpty() == false );
	for( int row = 0; row < rows; ++row )
	{
		const auto& student = classItem->students.at( row );
		const auto typed = m_checkInNames.value( student.seat );
		const auto time = m_checkInTimes.value( student.seat );
		int status = ClassroomAttendance::Absent;
		QString reason;
		resolveStatus( student, status, reason );
		counts[qBound( 0, status, 4 )]++;

		m_checkInTable->setItem( row, 0, new QTableWidgetItem( student.seat ) );
		m_checkInTable->setItem( row, 1, new QTableWidgetItem( student.name ) );
		m_checkInTable->setItem( row, 2, new QTableWidgetItem( typed ) );
		m_checkInTable->setItem( row, 5, new QTableWidgetItem(
			time.isValid() ? time.toString( QStringLiteral("HH:mm:ss") ) : QString{} ) );

		auto* reasonEdit = new QLineEdit( m_checkInTable );
		reasonEdit->setAccessibleName( tr( "%1 seat %2 attendance reason" )
									   .arg( student.name.isEmpty() ? student.seat : student.name, student.seat ) );
		reasonEdit->setPlaceholderText( tr( "缺勤、迟到或自定义原因" ) );
		reasonEdit->setText( reason );
		m_checkInTable->setCellWidget( row, 4, reasonEdit );

		auto* statusCombo = new QComboBox( m_checkInTable );
		statusCombo->setAccessibleName( tr( "%1 seat %2 attendance status" )
										.arg( student.name.isEmpty() ? student.seat : student.name, student.seat ) );
		statusCombo->addItem( tr( "出勤" ), ClassroomAttendance::Present );
		statusCombo->addItem( tr( "缺勤" ), ClassroomAttendance::Absent );
		statusCombo->addItem( tr( "迟到" ), ClassroomAttendance::Late );
		statusCombo->addItem( tr( "请假" ), ClassroomAttendance::Leave );
		statusCombo->addItem( tr( "自定义" ), ClassroomAttendance::Custom );
		statusCombo->setCurrentIndex( statusCombo->findData( status ) );
		m_checkInTable->setCellWidget( row, 3, statusCombo );

		const auto saveRow = [this, seat = student.seat, studentName = student.name,
							  statusCombo, reasonEdit, lessonId = m_currentLessonId,
							  className = currentClassName()]() {
			ClassroomScoreBook freshBook( dataDirectory() );
			QLockFile lock( freshBook.filePath( className ) + QStringLiteral( ".lock" ) );
			if( QDir().mkpath( QFileInfo( lock.fileName() ).absolutePath() ) == false ||
				lockScoreBook( lock ) == false || freshBook.load( className ) == false )
			{
				QMessageBox::warning( this, windowTitle(), tr( "无法加载或锁定“%1”的积分账本。请关闭其他教师端窗口后重试。" )
									  .arg( className ) );
				return;
			}
			ClassroomAttendance attendance;
			attendance.lessonId = lessonId;
			attendance.className = className;
			attendance.seat = seat;
			attendance.student = studentName;
			attendance.status = statusCombo->currentData().toInt();
			attendance.reason = reasonEdit->text().trimmed();
			attendance.author = tr( "教师" );
			attendance.checkInTime = m_checkInTimes.value( seat );
			if( freshBook.setAttendance( attendance ) == false )
			{
				QMessageBox::warning( this, windowTitle(), tr( "无法保存“%1”的考勤记录（座位 %2）。" )
									  .arg( studentName.isEmpty() ? seat : studentName, seat ) );
			}
		};
		connect( statusCombo, QOverload<int>::of( &QComboBox::currentIndexChanged ), this, saveRow );
		connect( reasonEdit, &QLineEdit::editingFinished, this, saveRow );
	}

	if( m_checkInSummary )
	{
		m_checkInSummary->setText(
			m_checkInStarted.isValid()
				? tr( "签到 %1：出勤 %2，缺勤 %3，迟到 %4，请假 %5，自定义 %6（共 %7 人）" )
					  .arg( m_checkInStarted.toString( QStringLiteral("HH:mm:ss") ) )
					  .arg( counts[ClassroomAttendance::Present] ).arg( counts[ClassroomAttendance::Absent] )
					  .arg( counts[ClassroomAttendance::Late] ).arg( counts[ClassroomAttendance::Leave] )
					  .arg( counts[ClassroomAttendance::Custom] ).arg( rows )
				: ( m_currentLessonId.isEmpty() ? tr( "点击“开始上课”后才能登记考勤。" ) : tr( "尚未开始签到。" ) ) );
	}
}


void ClassroomMasterDialog::setupSystemTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );

	m_systemStatus = new QLabel( tr( "就绪。" ), page );
	m_systemStatus->setWordWrap( true );
	layout->addWidget( m_systemStatus );

	auto* form = new QFormLayout;
	m_teacherIp = new QLineEdit( page );
	// The old code silently picked the first non-loopback address, which on a
	// machine with VMware/VirtualBox/Hyper-V adapters is often NOT the LAN
	// address the phone should use. Offer every address explicitly instead.
	m_teacherIpPicker = new QComboBox( page );
	QString preferredIp;
	for( const auto& address : QNetworkInterface::allAddresses() )
	{
		if( address.isLoopback() || address.protocol() != QAbstractSocket::IPv4Protocol ) { continue; }
		const auto ipv4 = address.toIPv4Address();
		const auto first = static_cast<quint8>( ipv4 >> 24 );
		const auto second = static_cast<quint8>( ipv4 >> 16 );
		const auto isPrivate = first == 10 || ( first == 192 && second == 168 ) ||
							   ( first == 172 && second >= 16 && second <= 31 );
		m_teacherIpPicker->addItem( address.toString() );
		if( isPrivate && preferredIp.isEmpty() ) { preferredIp = address.toString(); }
	}
	if( preferredIp.isEmpty() && m_teacherIpPicker->count() > 0 )
	{
		preferredIp = m_teacherIpPicker->itemText( 0 );
	}
	m_teacherIp->setText( preferredIp );
	connect( m_teacherIpPicker, QOverload<int>::of( &QComboBox::activated ), this,
			 [this]( int index ) {
				 m_teacherIp->setText( m_teacherIpPicker->itemText( index ) );
				 syncNow();
			 } );
	m_teacherIp->setPlaceholderText( tr( "断网时保持教师机 IP 可达" ) );
	m_teacherIp->setToolTip( tr( "手机端要使用的地址。请选择与手机处于同一 Wi-Fi/局域网的网卡地址。" ) );
	m_packagePath = new QLineEdit( page );
	m_packagePath->setPlaceholderText( tr( "教师机上的安装包路径" ) );
	m_silenceText = new QLineEdit( page );
	m_silenceText->setText( settingsJson().value( SettingKey::silencePageText() ).toString() );
	m_bridgeEnabled = new QCheckBox( tr( "启动手机桥" ), page );
	// The bridge is what makes the phone work at all, so it starts by default.
	m_bridgeEnabled->setChecked( settingsJson().value( SettingKey::bridgeEnabled() ).toBool( true ) );
	m_bridgePort = new QSpinBox( page );
	m_bridgePort->setRange( 1024, 65535 );
	m_bridgePort->setValue( settingsJson().value( SettingKey::bridgePort() ).toInt( defaultBridgePort() ) );
	form->addRow( tr( "教师机 IP：" ), m_teacherIp );
	form->addRow( tr( "网卡：" ), m_teacherIpPicker );
	form->addRow( tr( "安装包：" ), m_packagePath );
	form->addRow( tr( "肃静页：" ), m_silenceText );
	form->addRow( m_bridgeEnabled );
	form->addRow( tr( "桥端口：" ), m_bridgePort );
	layout->addLayout( form );

	// ---------------------------------------------------------- connectivity
	auto* checkRow = new QHBoxLayout;
	m_connectivityLabel = new QLabel( page );
	m_connectivityLabel->setWordWrap( true );
	m_connectivityLabel->setText( tr( "尚未检测。" ) );
	auto* checkButton = new QPushButton( tr( "检测连接" ), page );
	auto* restartButton = new QPushButton( tr( "重启 ikeback 服务" ), page );
	restartButton->setToolTip( tr( "本机显示红色图标或无法联系学生时使用。需要管理员权限。" ) );
	checkRow->addWidget( checkButton );
	checkRow->addWidget( restartButton );
	checkRow->addWidget( m_connectivityLabel, 1 );
	layout->addLayout( checkRow );
	connect( checkButton, &QPushButton::clicked, this, &ClassroomMasterDialog::runConnectivityCheck );
	connect( restartButton, &QPushButton::clicked, this, &ClassroomMasterDialog::restartService );

	const auto addRow = [this, page, layout]( const QString& label, const QVector<QPair<QString, std::function<void()>>>& actions ) {
		auto* row = new QHBoxLayout;
		if( label.isEmpty() == false ) { row->addWidget( new QLabel( label, page ) ); }
		for( const auto& action : actions )
		{
			auto* button = new QPushButton( action.first, page );
			row->addWidget( button );
			connect( button, &QPushButton::clicked, this, action.second );
		}
		row->addStretch( 1 );
		layout->addLayout( row );
	};

	const auto send = [this]( Command command, bool enabled = true, const QString& text = QString{} ) {
		auto message = Classroom::message( command );
		message.addArgument( Argument::Enabled, enabled );
		message.addArgument( Argument::Ip, Classroom::sanitizeUnicastIp( m_teacherIp->text() ) );
		if( text.isEmpty() == false ) { message.addArgument( Argument::Message, text ); }
		sendToAll( message );
	};

	const auto feature = [this]( const QString& uid, bool start, const QVariantMap& arguments = QVariantMap{} ) {
		IkebackCore::featureManager().controlFeature( Feature::Uid{ uid },
			start ? FeatureProviderInterface::Operation::Start : FeatureProviderInterface::Operation::Stop,
			arguments, controlInterfaces() );
	};

	const auto demo = [this]( const QString& uid, bool start ) {
		const auto& item = IkebackCore::featureManager().feature( Feature::Uid{ uid } );
		if( start ) { IkebackCore::featureManager().startFeature( m_master, item, controlInterfaces() ); }
		else { IkebackCore::featureManager().stopFeature( m_master, item, controlInterfaces() ); }
	};

	addRow( tr( "声音：" ), {
		{ tr( "静音" ), [send]() { send( Command::SetMute, true ); } },
		{ tr( "取消静音" ), [send]() { send( Command::SetMute, false ); } } } );
	addRow( tr( "上网：" ), {
		{ tr( "阻断" ), [this]() { setInternetBlock( true ); } },
		{ tr( "放行" ), [this]() { setInternetBlock( false ); } } } );
	addRow( tr( "USB 输入：" ), {
		{ tr( "阻断" ), [feature]() { feature( QStringLiteral("e4a77879-e544-4fec-bc18-e534f33b934c"), true ); } },
		{ tr( "恢复" ), [feature]() { feature( QStringLiteral("e4a77879-e544-4fec-bc18-e534f33b934c"), false ); } } } );
	addRow( tr( "肃静页：" ), {
		{ tr( "显示" ), [this, send]() { send( Command::ShowSilencePage, true, m_silenceText->text() ); } },
		{ tr( "隐藏" ), [send]() { send( Command::HideSilencePage, false ); } } } );
	addRow( tr( "屏幕：" ), {
		{ tr( "远程控制" ), [feature]() { feature( QStringLiteral("ca00ad68-1709-4abe-85e2-48dff6ccf8a2"), true ); } },
		{ tr( "全屏广播" ), [demo]() { demo( QStringLiteral("07b375e1-8ab6-4b48-bcb7-75fb3d56035b"), true ); } },
		{ tr( "窗口演示" ), [demo]() { demo( QStringLiteral("68c55fb9-127e-4c9f-9c90-28b998bf1a47"), true ); } },
		{ tr( "停止演示" ), [demo]() {
			demo( QStringLiteral("07b375e1-8ab6-4b48-bcb7-75fb3d56035b"), false );
			demo( QStringLiteral("68c55fb9-127e-4c9f-9c90-28b998bf1a47"), false );
		} } } );
	addRow( tr( "UWF：" ), {
		{ tr( "查询" ), [this]() {
			sendToTargets( Classroom::message( Command::UwfQuery ) );
			m_systemStatus->setText( tr( "正在查询本机 UWF 状态…" ) );
			// uwfmgr.exe may block for seconds; run it off the GUI thread and
			// deliver the result through a watcher parented to this dialog.
			auto* watcher = new QFutureWatcher<ClassroomSystem::UwfState>( this );
			connect( watcher, &QFutureWatcherBase::finished, this, [this, watcher]() {
				const auto state = watcher->result();
				watcher->deleteLater();
				m_systemStatus->setText( tr( "本机 UWF：支持=%1 已启用=%2；学生端结果见活动日志" )
										 .arg( state.supported ? tr( "是" ) : tr( "否" ),
											   state.currentEnabled ? tr( "是" ) : tr( "否" ) ) );
			} );
			watcher->setFuture( QtConcurrent::run( &ClassroomSystem::uwfState ) );
		} },
		{ tr( "禁用并重启" ), [this]() {
			sendToAll( Classroom::message( Command::UwfSetFilter ) );
			sendToAll( Classroom::message( Command::UwfRestart ) );
			m_systemStatus->setText( tr( "已向全部学生端发送禁用 UWF 指令；重启指令已发出。" ) );
		} },
		{ tr( "启用并重启" ), [this]() {
			auto message = Classroom::message( Command::UwfSetFilter );
			message.addArgument( Argument::Enabled, true );
			sendToAll( message );
			sendToAll( Classroom::message( Command::UwfRestart ) );
			m_systemStatus->setText( tr( "已向全部学生端发送启用 UWF 指令；重启指令已发出。" ) );
		} } } );
	addRow( tr( "卸载保护：" ), {
		{ tr( "为全部学生开启" ), [this]() { setClientProtection( true ); } },
		{ tr( "解除" ), [this]() { setClientProtection( false ); } } } );
	addRow( tr( "部署：" ), {
		{ tr( "分发并安装" ), [this]() {
			// 5.2.2: same guided flow as the tool-bar button - chunked transfer
			// through the classroom channel plus optional UWF handling.
			deployInstaller();
		} },
		{ tr( "刷新状态" ), [this]() { sendToAll( Classroom::message( Command::UwfQuery ) ); } } } );
	addRow( tr( "手机端：" ), {
		{ tr( "立即同步" ), [this]() { syncNow(); } },
		{ tr( "停止手机桥" ), [this]() {
			if( m_bridge ) { m_bridge->stop(); m_systemStatus->setText( m_bridge->status() ); }
		} } } );

	layout->addStretch( 1 );
	m_bridge = new ClassroomBridge( dataDirectory(), m_roster, m_store, settingsJson(), m_master, this );
	m_bridge->setTargetProvider( [this]() { return controlInterfaces(); } );
	if( m_bridgeEnabled->isChecked() )
	{
		if( m_bridge->start( m_bridgePort->value(), QHostAddress( m_teacherIp->text().trimmed() ) ) == false )
		{
			qWarning( "ikeback: mobile bridge did not start" );
		}
		m_systemStatus->setText( m_bridge->status() );
	}
	// Show the local server/bridge state right away: the red "this computer"
	// icon in the Ikeback window finally gets an explanation.
	QTimer::singleShot( 400, this, &ClassroomMasterDialog::runConnectivityCheck );
	addPage( page, tr( "系统与设备" ), -1, QStringLiteral("system") );
}
