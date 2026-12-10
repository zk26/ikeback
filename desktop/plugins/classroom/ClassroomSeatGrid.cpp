/*
 * ClassroomSeatGrid.cpp - live seat grid with thumbnails and one-click scoring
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

#include "ClassroomSeatGrid.h"

#include <QtGlobal>

#include <QAbstractItemView>
#include <QComboBox>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include "ClassroomData.h"
#include "ClassroomSeatOrder.h"
#include "ClassroomTheme.h"

namespace
{
constexpr int CardSpacing = 10;
constexpr int MinimumCardWidth = 150;
}


ClassroomSeatGrid::ClassroomSeatGrid( ClassroomRoster& roster, QWidget* parent ) :
	QWidget( parent ),
	m_roster( roster )
{
	setObjectName( QStringLiteral("classroomSeatGrid") );
	installEventFilter( this );
	Classroom::Theme::apply( this );
	auto* root = new QVBoxLayout( this );

	auto* bar = new QHBoxLayout;
	m_viewButton = new QPushButton( tr( "列表视图" ), this );
	m_viewButton->setObjectName( QStringLiteral("classroomListViewButton") );
	m_viewButton->setProperty( "secondary", true );
	m_viewButton->setToolTip( tr( "列表视图显示全部详情（包括 UWF 状态），不显示学生屏幕画面" ) );
	m_gridButton = new QPushButton( tr( "网格" ), this );
	m_gridButton->setObjectName( QStringLiteral("classroomGridViewButton") );
	m_gridButton->setProperty( "secondary", true );
	m_gridButton->setToolTip( tr( "网格视图显示学生屏幕画面，可拖动卡片调整顺序" ) );
	m_zoomCombo = new QComboBox( this );
	m_zoomCombo->addItem( tr( "适应窗口" ), 0 );
	m_zoomCombo->addItem( tr( "紧凑 50%" ), 50 );
	m_zoomCombo->addItem( tr( "舒适 75%" ), 75 );
	m_zoomCombo->addItem( tr( "大图 100%" ), 100 );
	QSettings settings( QStringLiteral("ikeback"), QStringLiteral("classroom") );
	const auto storedZoom = settings.contains( QStringLiteral("seatZoom") ) ?
		settings.value( QStringLiteral("seatZoom") ).toInt() : 100;
	const auto savedZoom = qBound( 0, storedZoom, 100 );
	const auto savedIndex = m_zoomCombo->findData( savedZoom );
	m_zoomCombo->setCurrentIndex( savedIndex >= 0 ? savedIndex : 3 );
	m_zoomCombo->setToolTip( tr( "座位卡片缩放；“适应窗口”自动铺满当前窗口宽度。" ) );
	bar->addWidget( m_viewButton );
	bar->addWidget( m_gridButton );
	bar->addWidget( m_zoomCombo );
	bar->addStretch( 1 );
	root->addLayout( bar );

	m_summary = new QLabel( this );
	m_summary->setProperty( "role", QStringLiteral("hint") );
	m_summary->setWordWrap( true );
	root->addWidget( m_summary );

	// Grid view: draggable cards with live thumbnails.
	m_gridPage = new QWidget( this );
	auto* gridWrapper = new QVBoxLayout( m_gridPage );
	m_grid = new QGridLayout;
	m_grid->setSpacing( CardSpacing );
	gridWrapper->addLayout( m_grid );
	gridWrapper->addStretch( 1 );
	root->addWidget( m_gridPage, 1 );

	// List view: full information, deliberately NO student screen capture.
	m_table = new QTableWidget( 0, 10, this );
	m_table->setHorizontalHeaderLabels( QStringList{
		tr( "座位" ), tr( "名册姓名" ), tr( "当前签到" ), tr( "IP 地址" ),
		tr( "在线状态" ), tr( "退出保护" ), tr( "UWF 还原" ),
		tr( "积分" ), tr( "等级" ), tr( "最近活动" ) } );
	m_table->horizontalHeader()->setSectionResizeMode( QHeaderView::ResizeToContents );
	// Ten content-sized columns overflow the console at 1024 px; the free-text
	// activity column takes whatever width is left instead of scrolling.
	m_table->horizontalHeader()->setStretchLastSection( true );
	m_table->setEditTriggers( QAbstractItemView::NoEditTriggers );
	m_table->setSelectionBehavior( QAbstractItemView::SelectRows );
	m_table->setAlternatingRowColors( true );
	m_table->setVisible( false );
	root->addWidget( m_table, 1 );

	connect( m_viewButton, &QPushButton::clicked, this, [this]() {
		setViewMode( ViewMode::List );
	} );
	connect( m_gridButton, &QPushButton::clicked, this, [this]() {
		setViewMode( ViewMode::Grid );
	} );
	connect( m_zoomCombo, QOverload<int>::of( &QComboBox::currentIndexChanged ),
			 this, &ClassroomSeatGrid::updateZoom );
	updateZoom( m_zoomCombo->currentIndex() );
	setViewMode( ViewMode::Grid );

	m_timer = new QTimer( this );
	m_timer->setInterval( 2000 );
	connect( m_timer, &QTimer::timeout, this, &ClassroomSeatGrid::refresh );
	m_timer->start();
}


void ClassroomSeatGrid::setViewMode( ViewMode mode )
{
	const auto changed = m_viewMode != mode;
	m_viewMode = mode;
	const auto grid = mode == ViewMode::Grid;
	m_gridPage->setVisible( grid );
	m_table->setVisible( grid == false );
	m_viewButton->setProperty( "secondary", grid );
	m_gridButton->setProperty( "secondary", grid == false );
	for( auto* button : { m_viewButton, m_gridButton } )
	{
		button->style()->unpolish( button );
		button->style()->polish( button );
	}
	if( changed ) { refresh(); }
}


void ClassroomSeatGrid::setClassName( const QString& className )
{
	if( m_className == className ) { return; }
	m_className = className;
	m_order = Classroom::loadSeatOrder( className );
	rebuild();
}


void ClassroomSeatGrid::setOnlineIps( const QStringList& ips )
{
	if( m_onlineIps == ips ) { return; }
	m_onlineIps = ips;
	refresh();
}


void ClassroomSeatGrid::rebuild()
{
	while( m_grid->count() > 0 )
	{
		auto* item = m_grid->takeAt( 0 );
		if( item->widget() ) { item->widget()->hide(); item->widget()->deleteLater(); }
		delete item;
	}
	m_cards.clear();
	m_activeScoreSeat.clear();
	m_scoreFocusButton.clear();
	m_keyboardSwapSeat.clear();

	const auto* classItem = m_className.isEmpty() ? nullptr : m_roster.findClass( m_className );
	if( classItem == nullptr )
	{
		m_summary->setText( tr( "尚未选择班级。" ) );
		m_table->setRowCount( 0 );
		return;
	}

	if( classItem->students.isEmpty() )
	{
		m_summary->setText( tr( "“%1”尚未导入学生名册。请到“班级与签到”导入名单；屏幕广播等全班操作仍会发送到在线学生机。" )
							.arg( m_className ) );
		m_table->setRowCount( 0 );
		return;
	}

	// Replay the persisted drag order, then append newly added students.
	QVector<ClassroomStudent> ordered;
	for( const auto& seat : m_order )
	{
		for( const auto& student : classItem->students )
		{
			if( student.seat == seat ) { ordered.append( student ); break; }
		}
	}
	for( const auto& student : classItem->students )
	{
		bool placed = false;
		for( const auto& item : ordered )
		{
			if( item.seat == student.seat ) { placed = true; break; }
		}
		if( placed == false ) { ordered.append( student ); }
	}
	m_order.clear();
	for( const auto& student : ordered ) { m_order.append( student.seat ); }
	Classroom::saveSeatOrder( m_className, m_order );

	int index = 0;
	const auto columns = columnCount();
	for( const auto& student : ordered )
	{
		auto* card = new QFrame( this );
		card->setFrameShape( QFrame::StyledPanel );
		card->setProperty( "seatCard", true );
		card->setFixedWidth( m_thumbWidth + 16 );
		card->setFocusPolicy( Qt::StrongFocus );
		card->setToolTip( tr( "拖动到另一张卡片可调整顺序；聚焦卡片后按 Enter/空格选择目标，再按 Enter/空格交换；Esc 取消。" ) );
		card->setProperty( "ikebackSeat", student.seat );
		card->setAccessibleName( tr( "座位 %1，%2" ).arg( student.seat, student.name ) );
		card->setAccessibleDescription( card->toolTip() );
		card->setAcceptDrops( true );
		card->installEventFilter( this );

		auto* layout = new QVBoxLayout( card );
		layout->setContentsMargins( 8, 8, 8, 8 );
		layout->setSpacing( 6 );

		auto* thumbnail = new QLabel( card );
		thumbnail->setFixedSize( m_thumbWidth, m_thumbHeight );
		thumbnail->setAlignment( Qt::AlignCenter );
		thumbnail->setProperty( "seatThumbnail", true );
		thumbnail->setProperty( "ikebackSeat", student.seat );
		thumbnail->setAcceptDrops( true );
		thumbnail->installEventFilter( this );
		layout->addWidget( thumbnail );

		auto* caption = new QLabel( card );
		caption->setWordWrap( true );
		caption->setProperty( "seatCaption", true );
		layout->addWidget( caption );

		auto* state = new QLabel( card );
		state->setWordWrap( true );
		state->setProperty( "role", QStringLiteral("hint") );
		layout->addWidget( state );

		auto* score = new QPushButton( tr( "积分" ), card );
		score->setProperty( "secondary", true );
		score->setToolTip( tr( "加减积分（-5..+5）" ) );
		layout->addWidget( score );

		auto* editor = new QWidget( card );
		auto* editorLayout = new QVBoxLayout( editor );
		editorLayout->setContentsMargins( 0, 0, 0, 0 );
		editorLayout->setSpacing( 4 );
		auto* deltaRow = new QHBoxLayout;
		auto* delta = new QSpinBox( editor );
		delta->setRange( -5, 5 );
		delta->setValue( 1 );
		delta->setSuffix( tr( " 分" ) );
		deltaRow->addWidget( delta );
		auto* confirm = new QPushButton( tr( "应用" ), editor );
		auto* cancel = new QPushButton( tr( "取消" ), editor );
		cancel->setProperty( "secondary", true );
		deltaRow->addWidget( confirm );
		deltaRow->addWidget( cancel );
		editorLayout->addLayout( deltaRow );
		auto* reason = new QLineEdit( editor );
		reason->setPlaceholderText( tr( "原因（可选）" ) );
		editorLayout->addWidget( reason );
		editor->hide();
		layout->addWidget( editor );

		const auto seat = student.seat;
		connect( score, &QPushButton::clicked, this, [this, seat]() { chooseDelta( seat ); } );
		connect( confirm, &QPushButton::clicked, this, [this, seat]() { commitScore( seat ); } );
		connect( cancel, &QPushButton::clicked, this, [this, seat]() { cancelScore( seat ); } );
		connect( reason, &QLineEdit::returnPressed, this, [this, seat]() { commitScore( seat ); } );

		m_grid->addWidget( card, index / columns, index % columns );
		m_cards.insert( seat, SeatCard{ card, thumbnail, score, confirm, cancel, delta, reason,
										editor, caption, state, student.ip, student.name, seat } );
		++index;
	}

	m_summary->setText( tr( "%2 共 %1 名学生。拖动卡片可调整顺序，聚焦后按 Enter/空格交换座位，Esc 取消；点击积分可加减 -5..+5 分。" )
						.arg( classItem->students.size() ).arg( m_className ) );
	rebuildList();
	refresh();
}


void ClassroomSeatGrid::rebuildList()
{
	m_table->setRowCount( int( m_order.size() ) );
	int row = 0;
	for( const auto& seat : m_order )
	{
		const auto it = m_cards.constFind( seat );
		if( it == m_cards.constEnd() ) { continue; }
		const auto& card = it.value();
		m_table->setItem( row, 0, new QTableWidgetItem( seat ) );
		m_table->setItem( row, 1, new QTableWidgetItem( card.expectedName ) );
		m_table->setItem( row, 2, new QTableWidgetItem( QString{} ) );
		m_table->setItem( row, 3, new QTableWidgetItem( card.ip ) );
		m_table->setItem( row, 4, new QTableWidgetItem( QString{} ) );
		m_table->setItem( row, 5, new QTableWidgetItem( QString{} ) );
		m_table->setItem( row, 6, new QTableWidgetItem( QString{} ) );
		m_table->setItem( row, 7, new QTableWidgetItem( QString{} ) );
		m_table->setItem( row, 8, new QTableWidgetItem( QString{} ) );
		m_table->setItem( row, 9, new QTableWidgetItem( QString{} ) );
		++row;
	}
	m_table->setRowCount( row );
	refreshList();
}


QString ClassroomSeatGrid::protectionText( const QString& seat ) const
{
	const auto enabled = m_protectionProvider ? m_protectionProvider( seat ) : false;
	return enabled ? tr( "已保护" ) : tr( "未保护" );
}


void ClassroomSeatGrid::refreshList()
{
	for( int row = 0; row < m_table->rowCount(); ++row )
	{
		auto* seatItem = m_table->item( row, 0 );
		if( seatItem == nullptr ) { continue; }
		const auto seat = seatItem->text();
		const auto it = m_cards.constFind( seat );
		if( it == m_cards.constEnd() ) { continue; }
		const auto& card = it.value();

		const auto online = m_onlineIps.contains( card.ip );
		const auto identity = m_identityProvider ? m_identityProvider( seat ) : QString{};
		const auto uwf = m_uwfProvider ? m_uwfProvider( seat ) : QString{};
		int total = 100;
		if( m_scoreProvider ) { total = m_scoreProvider( seat ); }

		const auto set = [this, row]( int column, const QString& text ) {
			if( auto* item = m_table->item( row, column ) )
			{
				if( item->text() != text ) { item->setText( text ); }
			}
		};
		set( 2, identity.isEmpty() ? tr( "未签到" ) : identity );
		set( 4, online ? tr( "在线" ) : tr( "离线" ) );
		const auto protectedNow = m_protectionProvider && m_protectionProvider( seat );
		set( 5, protectedNow ? tr( "已保护（不能退出）" ) : tr( "未保护" ) );
		if( auto* protectionItem = m_table->item( row, 5 ) )
		{
			const auto wantedIcon = protectedNow ? QStringLiteral(":/classroom/icons/shield-on.png" ) :
				QStringLiteral(":/classroom/icons/shield-off.png" );
			if( protectionItem->data( Qt::UserRole ).toString() != wantedIcon )
			{
				protectionItem->setIcon( QIcon( wantedIcon ) );
				protectionItem->setData( Qt::UserRole, wantedIcon );
			}
		}
		set( 6, uwf.isEmpty() ? tr( "未知，请查询 UWF" ) : uwf );
		set( 7, QString::number( total ) );
		set( 8, m_levelProvider ? m_levelProvider( seat ) : QString{} );
		set( 9, online ? tr( "活跃" ) : tr( "-" ) );
	}
}


void ClassroomSeatGrid::refresh()
{
	int online = 0;
	for( auto it = m_cards.begin(); it != m_cards.end(); ++it )
	{
		auto& card = it.value();
		const auto onlineNow = m_onlineIps.contains( card.ip );

		if( m_thumbnailProvider && onlineNow )
		{
			const auto image = m_thumbnailProvider( card.ip );
			if( image.isNull() == false )
			{
				// Rescale only when a new frame arrived: QImage::cacheKey()
				// changes with every framebuffer update, so idle screens skip
				// the SmoothTransformation rescale entirely.
				if( image.cacheKey() != card.frameKey )
				{
					card.frameKey = image.cacheKey();
					card.thumbnail->setPixmap( QPixmap::fromImage( image ).scaled(
						m_thumbWidth, m_thumbHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation ) );
				}
			}
		}
		else
		{
			card.frameKey = 0;
			card.thumbnail->setPixmap( QPixmap() );
			card.thumbnail->setText( tr( "离线" ) );
		}

		int total = 100;
		if( m_scoreProvider ) { total = m_scoreProvider( card.seat ); }
		card.score->setText( tr( "积分" ) );
		card.score->setEnabled( m_scoreSink != nullptr );

		const auto state = onlineNow ? tr( "在线" ) : tr( "离线" );
		const auto level = m_levelProvider ? m_levelProvider( card.seat ) : QString{};
		const auto captionText = level.isEmpty() ? QStringLiteral("%1 · %2").arg( card.expectedName ).arg( total ) :
			QStringLiteral("%1 · %2 · %3").arg( card.expectedName ).arg( total ).arg( level );
		if( captionText != card.lastCaptionText )
		{
			card.lastCaptionText = captionText;
			card.caption->setText( captionText );
		}
		const auto stateText = QStringLiteral("%1 · %2").arg( state, protectionText( card.seat ) );
		if( onlineNow != card.lastOnline )
		{
			card.lastOnline = onlineNow;
			card.state->setProperty( "online", onlineNow );
		}
		if( stateText != card.lastStateText )
		{
			card.lastStateText = stateText;
			card.state->setText( stateText );
		}
		const auto uwf = m_uwfProvider ? m_uwfProvider( card.seat ) : QString{};
		const auto toolTip = tr( "拖动这张卡片可调整显示顺序\n%1\nUWF：%2" )
							   .arg( state, uwf.isEmpty() ? tr( "未知" ) : uwf );
		if( toolTip != card.lastToolTip )
		{
			card.lastToolTip = toolTip;
			card.root->setToolTip( toolTip );
		}
		if( onlineNow ) { ++online; }
	}
	if( m_keyboardSwapSeat.isEmpty() == false )
	{
		m_summary->setText( tr( "已选择座位 %1。请焦点移到目标座位后按 Enter/空格交换，Esc 取消。" )
							.arg( m_keyboardSwapSeat ) );
	}
	else if( m_cards.isEmpty() == false )
	{
		m_summary->setText( tr( "%1：%2/%3 名学生在线。拖动卡片可调整顺序，或按 Enter/空格交换座位，Esc 取消；可点击“积分”直接加减分。" )
							.arg( m_className, QString::number( online ), QString::number( m_cards.size() ) ) );
	}
	refreshList();
}


void ClassroomSeatGrid::chooseDelta( const QString& seat )
{
	if( m_scoreSink == nullptr ) { return; }
	const auto it = m_cards.find( seat );
	if( it == m_cards.end() ) { return; }

	if( m_activeScoreSeat == seat )
	{
		cancelScore( seat );
		return;
	}
	if( m_activeScoreSeat.isEmpty() == false ) { cancelScore( m_activeScoreSeat ); }

	auto& card = it.value();
	card.scoreDelta->setValue( 1 );
	card.scoreReason->clear();
	m_scoreFocusButton = card.score;
	card.scoreEditor->show();
	card.scoreDelta->setFocus();
	m_activeScoreSeat = seat;
}


void ClassroomSeatGrid::commitScore( const QString& seat )
{
	const auto it = m_cards.find( seat );
	if( it == m_cards.end() || m_scoreSink == nullptr ) { return; }
	auto& card = it.value();
	const auto delta = card.scoreDelta->value();
	if( delta == 0 )
	{
		QMessageBox::information( this, windowTitle(), tr( "请选择非零的积分变化。" ) );
		return;
	}
	const auto reason = card.scoreReason->text().trimmed();
	if( m_scoreSink( seat, delta, reason ) == false )
	{
		QMessageBox::warning( this, windowTitle(), tr( "积分保存失败，未做任何更改。" ) );
		return;
	}
	cancelScore( seat );
	refresh();
}


void ClassroomSeatGrid::cancelScore( const QString& seat )
{
	const auto it = m_cards.find( seat );
	if( it != m_cards.end() ) { it.value().scoreEditor->hide(); }
	if( m_activeScoreSeat == seat )
	{
		m_activeScoreSeat.clear();
		if( m_scoreFocusButton ) { m_scoreFocusButton->setFocus(); }
		m_scoreFocusButton.clear();
	}
}


int ClassroomSeatGrid::columnCount() const
{
	const auto available = qMax( MinimumCardWidth, m_gridPage->width() );
	const auto cardWidth = m_thumbWidth + 16;
	return qMax( 1, ( available + CardSpacing ) / ( cardWidth + CardSpacing ) );
}


void ClassroomSeatGrid::reflow()
{
	if( m_cards.isEmpty() ) { return; }
	const auto columns = columnCount();
	int index = 0;
	for( const auto& seat : m_order )
	{
		const auto it = m_cards.constFind( seat );
		if( it == m_cards.constEnd() ) { continue; }
		auto* card = it.value().root;
		m_grid->removeWidget( card );
		m_grid->addWidget( card, index / columns, index % columns );
		++index;
	}
}


void ClassroomSeatGrid::updateZoom( int index )
{
	if( m_zoomCombo == nullptr ) { return; }
	const auto zoom = m_zoomCombo->itemData( index ).toInt();
	if( zoom < 0 ) { return; }
	if( zoom == 0 )
	{
		applyFitZoom();
		return;
	}
	m_thumbWidth = qRound( 168.0 * zoom / 100.0 );
	m_thumbHeight = qRound( 105.0 * zoom / 100.0 );
	QSettings settings( QStringLiteral("ikeback"), QStringLiteral("classroom") );
	settings.setValue( QStringLiteral("seatZoom"), zoom );
	rebuild();
}


void ClassroomSeatGrid::applyFitZoom()
{
	// Lay the class out in about sqrt(n) columns inside the current page width,
	// so every card of a full class stays visible without scrolling.
	const auto available = m_gridPage->width() - 12;
	// Aim for a near-square grid, so a small class gets large cards instead of
	// one lonely column; the width clamp below guards readability.
	auto columns = 1;
	const auto count = m_order.size();
	while( ( columns + 1 ) * ( columns + 1 ) < count * 2 ) { ++columns; }
	const auto minThumb = qRound( 168.0 * 50 / 100.0 );
	const auto maxColumns = qMax( 1, ( available - minThumb ) / ( minThumb + 16 + CardSpacing ) );
	columns = qBound( 1, columns, maxColumns );
	const auto width = qBound( minThumb,
		( available - 16 * columns - CardSpacing * ( columns - 1 ) ) / columns, 168 );
	m_thumbWidth = width;
	m_thumbHeight = qRound( 105.0 * width / 168.0 );
	m_lastFitWidth = m_gridPage->width();
	QSettings settings( QStringLiteral("ikeback"), QStringLiteral("classroom") );
	settings.setValue( QStringLiteral("seatZoom"), 0 );
	rebuild();
}


void ClassroomSeatGrid::resizeEvent( QResizeEvent* event )
{
	QWidget::resizeEvent( event );
	// Re-fit only on real width changes; a scrollbar appearing shifts the page
	// by ~12 px, which must not toggle a rebuild loop.
	if( m_zoomCombo && m_zoomCombo->currentData().toInt() == 0 &&
		m_viewMode == ViewMode::Grid &&
		qAbs( m_gridPage->width() - m_lastFitWidth ) > 16 )
	{
		applyFitZoom();
	}
	reflow();
}


bool ClassroomSeatGrid::eventFilter( QObject* watched, QEvent* event )
{
	const auto seat = watched->property( "ikebackSeat" ).toString();
	if( seat.isEmpty() )
	{
		if( watched == this && event->type() == QEvent::KeyPress &&
			static_cast<QKeyEvent*>( event )->key() == Qt::Key_Escape &&
			m_keyboardSwapSeat.isEmpty() == false )
		{
			cancelKeyboardSwap();
			return true;
		}
		return false;
	}

	if( event->type() == QEvent::KeyPress )
	{
		auto* key = static_cast<QKeyEvent*>( event );
		if( key->key() == Qt::Key_Escape && m_keyboardSwapSeat.isEmpty() == false )
		{
			cancelKeyboardSwap();
			return true;
		}
		if( key->key() != Qt::Key_Return && key->key() != Qt::Key_Enter &&
			key->key() != Qt::Key_Space ) { return false; }
		if( m_keyboardSwapSeat.isEmpty() )
		{
			m_keyboardSwapSeat = seat;
			m_summary->setText( tr( "已选择座位 %1。请焦点移到目标座位后按 Enter/空格交换，Esc 取消。" ).arg( seat ) );
			return true;
		}
		if( m_keyboardSwapSeat == seat ) { cancelKeyboardSwap(); return true; }
		const auto from = m_keyboardSwapSeat;
		swapSeats( from, seat );
		m_keyboardSwapSeat.clear();
		return true;
	}

	if( event->type() == QEvent::MouseButtonPress )
	{
		auto* mouse = static_cast<QMouseEvent*>( event );
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		m_dragStart = mouse->position().toPoint();
#else
		m_dragStart = mouse->pos();
#endif
		m_dragSeat = seat;
		return false;
	}

	if( event->type() == QEvent::MouseMove && m_dragSeat.isEmpty() == false )
	{
		auto* mouse = static_cast<QMouseEvent*>( event );
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const QPoint current = mouse->position().toPoint();
#else
		const QPoint current = mouse->pos();
#endif
		if( ( mouse->buttons() & Qt::LeftButton ) &&
			( current - m_dragStart ).manhattanLength() > 12 )
		{
			auto* drag = new QDrag( watched );
			auto* mime = new QMimeData;
			mime->setText( m_dragSeat );
			drag->setMimeData( mime );
			drag->exec( Qt::MoveAction );
			m_dragSeat.clear();
			return true;
		}
		return false;
	}

	if( event->type() == QEvent::DragEnter )
	{
		auto* enter = static_cast<QDragEnterEvent*>( event );
		if( enter->mimeData()->hasText() )
		{
			enter->acceptProposedAction();
			return true;
		}
	}

	if( event->type() == QEvent::Drop )
	{
		auto* drop = static_cast<QDropEvent*>( event );
		const auto from = drop->mimeData()->text();
		if( from.isEmpty() == false && from != seat )
		{
			const auto it = m_cards.constFind( seat );
			if( it != m_cards.constEnd() )
			{
				const auto* target = it.value().root;
				const auto position = target->mapFrom( static_cast<QWidget*>( watched ), drop->position().toPoint() );
				moveSeat( from, seat, position.x() >= target->width() / 2 );
			}
			drop->acceptProposedAction();
			return true;
		}
	}

	return QWidget::eventFilter( watched, event );
}


void ClassroomSeatGrid::cancelKeyboardSwap()
{
	const auto selected = m_keyboardSwapSeat;
	m_keyboardSwapSeat.clear();
	const auto it = m_cards.find( selected );
	if( it != m_cards.end() ) { it.value().root->setFocus(); }
	refresh();
}


void ClassroomSeatGrid::swapSeats( const QString& from, const QString& to )
{
	const auto left = m_order.indexOf( from );
	const auto right = m_order.indexOf( to );
	if( left < 0 || right < 0 || left == right ) { return; }

	const auto previous = m_order.at( left );
	m_order[ left ] = m_order.at( right );
	m_order[ right ] = previous;

	// "下一次开机不变": persist immediately, not on exit.
	Classroom::saveSeatOrder( m_className, m_order );
	rebuild();
	const auto destination = m_cards.find( to );
	if( destination != m_cards.end() ) { destination.value().root->setFocus(); }
}


void ClassroomSeatGrid::moveSeat( const QString& from, const QString& to, bool after )
{
	if( m_order.indexOf( from ) < 0 || m_order.indexOf( to ) < 0 || from == to ) { return; }
	m_order.removeOne( from );
	const auto target = m_order.indexOf( to );
	if( target < 0 ) { return; }
	m_order.insert( target + ( after ? 1 : 0 ), from );
	Classroom::saveSeatOrder( m_className, m_order );
	rebuild();
	const auto moved = m_cards.find( from );
	if( moved != m_cards.end() ) { moved.value().root->setFocus(); }
}
