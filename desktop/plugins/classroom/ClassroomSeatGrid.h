/*
 * ClassroomSeatGrid.h - live seat grid with thumbnails and one-click scoring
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

#include <QImage>
#include <QMap>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <QPointer>
#include <functional>

class QComboBox;
class QEvent;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QObject;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;
class ClassroomRoster;

//! Teacher-side seat map. Deliberately lives inside the plugin: Ikeback's
//! ComputerItemDelegate is compiled into the ikeback-master executable and is
//! not exported, so drawing/clicking inside that delegate would require the
//! master to depend on classroom business data. This grid uses only public
//! core APIs (ComputerControlInterface::scaledFramebuffer) via callbacks.
class ClassroomSeatGrid : public QWidget
{
	Q_OBJECT
public:
	explicit ClassroomSeatGrid( ClassroomRoster& roster, QWidget* parent = nullptr );

	void setClassName( const QString& className );

	//! Grid = live thumbnails, draggable cards. List = all information (including
	//! UWF state) without any student screen capture.
	enum class ViewMode { Grid, List };

	using ThumbnailProvider = std::function<QImage( const QString& ip )>;
	using ScoreProvider = std::function<int( const QString& seat )>;
	using LevelProvider = std::function<QString( const QString& seat )>;
	using ScoreSink = std::function<bool( const QString& seat, int delta, const QString& reason )>;
	//! Client-process protection (student cannot quit the ikeback worker).
	using ProtectionProvider = std::function<bool( const QString& seat )>;
	//! OS-level UWF restore state, as text for the list view.
	using UwfProvider = std::function<QString( const QString& seat )>;
	using IdentityProvider = std::function<QString( const QString& seat )>;

	void setThumbnailProvider( ThumbnailProvider provider ) { m_thumbnailProvider = std::move( provider ); }
	void setScoreProvider( ScoreProvider provider ) { m_scoreProvider = std::move( provider ); }
	void setLevelProvider( LevelProvider provider ) { m_levelProvider = std::move( provider ); }
	void setScoreSink( ScoreSink sink ) { m_scoreSink = std::move( sink ); }
	void setProtectionProvider( ProtectionProvider provider ) { m_protectionProvider = std::move( provider ); }
	void setUwfProvider( UwfProvider provider ) { m_uwfProvider = std::move( provider ); }
	void setIdentityProvider( IdentityProvider provider ) { m_identityProvider = std::move( provider ); }
	void setOnlineIps( const QStringList& ips );

	void setViewMode( ViewMode mode );
	ViewMode viewMode() const { return m_viewMode; }

protected:
	//! Mouse drag-and-drop and keyboard seat swapping (installed on each card
	//! and thumbnail; child controls keep their normal key handling).
	bool eventFilter( QObject* watched, QEvent* event ) override;
	void resizeEvent( QResizeEvent* event ) override;

private:
	struct SeatCard
	{
		QFrame* root = nullptr;
		QLabel* thumbnail = nullptr;
		QPushButton* score = nullptr;
		QPushButton* scoreConfirm = nullptr;
		QPushButton* scoreCancel = nullptr;
		QSpinBox* scoreDelta = nullptr;
		QLineEdit* scoreReason = nullptr;
		QWidget* scoreEditor = nullptr;
		QLabel* caption = nullptr;
		QLabel* state = nullptr;
		QString ip;
		QString expectedName;
		QString seat;
		//! cacheKey() of the last frame rendered into the thumbnail; unchanged
		//! frames skip the expensive pixmap rescale in refresh().
		qint64 frameKey = 0;
		//! Last-rendered text/property values; refresh() skips setText and
		//! setProperty calls when the new value matches, avoiding needless
		//! QLabel repaints and layout invalidations on idle classrooms.
		QString lastCaptionText;
		QString lastStateText;
		QString lastToolTip;
		bool lastOnline = false;
	};

	void rebuild();
	void rebuildList();
	void refresh();
	void refreshList();
	void chooseDelta( const QString& seat );
	void commitScore( const QString& seat );
	void cancelScore( const QString& seat );
	void reflow();
	int columnCount() const;
	void updateZoom( int index );
	void applyFitZoom();
	void swapSeats( const QString& from, const QString& to );
	void moveSeat( const QString& from, const QString& to, bool after );
	void cancelKeyboardSwap();
	QString protectionText( const QString& seat ) const;

	ClassroomRoster& m_roster;
	QString m_className;
	QStringList m_onlineIps;
	ThumbnailProvider m_thumbnailProvider;
	ScoreProvider m_scoreProvider;
	LevelProvider m_levelProvider;
	ScoreSink m_scoreSink;
	ProtectionProvider m_protectionProvider;
	UwfProvider m_uwfProvider;
	IdentityProvider m_identityProvider;

	ViewMode m_viewMode = ViewMode::Grid;
	QWidget* m_gridPage = nullptr;
	QGridLayout* m_grid = nullptr;
	QTableWidget* m_table = nullptr;
	QPushButton* m_viewButton = nullptr;
	QPushButton* m_gridButton = nullptr;
	QComboBox* m_zoomCombo = nullptr;
	QLabel* m_summary = nullptr;
	QTimer* m_timer = nullptr;
	QMap<QString, SeatCard> m_cards;
	QString m_activeScoreSeat;
	QPointer<QPushButton> m_scoreFocusButton;
	QString m_keyboardSwapSeat;
	int m_thumbWidth = 126;
	int m_thumbHeight = 79;
	//! Page width the last fit computation used; guards against scrollbar
	//! appearance toggling a rebuild loop in fit mode.
	int m_lastFitWidth = -1;

	//! Persisted custom order. The file is shared with the mobile bridge.
	QStringList m_order;
	QPoint m_dragStart;
	QString m_dragSeat;
};
