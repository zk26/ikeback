/*
 * ClassroomScorePanel.cpp - teacher UI for daily scoring, rules, word clouds and term reports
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

#include <QAbstractItemView>
#include <QBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLockFile>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>

#include "ClassroomData.h"
#include "ClassroomProtocol.h"
#include "ClassroomScorePanel.h"

#include "ClassroomTheme.h"
#include "ClassroomTermReport.h"
#include "ClassroomWordCloud.h"

namespace
{

//! Whole file or nothing: the data is written to a temporary file first and
//! then replaces the target in one step.
bool writeFileCompletely( const QString& fileName, const QByteArray& data, QString* error )
{
	QSaveFile file( fileName );
	if( file.open( QIODevice::WriteOnly ) == false )
	{
		*error = file.errorString();
		return false;
	}
	if( file.write( data ) != data.size() )
	{
		file.cancelWriting();
		*error = file.errorString();
		return false;
	}
	if( file.commit() ) { return true; }
	*error = file.errorString();
	return false;
}


bool tryLockScoreBook( const QString& fileName, QLockFile& lock )
{
	if( QDir().mkpath( QFileInfo( fileName ).absolutePath() ) == false ) { return false; }
	if( lock.tryLock( 1000 ) ) { return true; }
	// A crashed writer leaves a stale lock file behind; remove it only when the
	// recorded process is really gone, then try once more.
	return lock.removeStaleLockFile() && lock.tryLock( 1000 );
}


}


ClassroomScorePanel::ClassroomScorePanel( const QString& dataDirectory, ClassroomRoster& roster,
										  ClassroomLogStore& store, const QJsonObject& settings,
										  QWidget* parent ) :
	QWidget( parent ),
	m_dataDirectory( dataDirectory ),
	m_roster( roster ),
	m_store( store ),
	m_settings( settings ),
	m_book( dataDirectory )
{
	setObjectName( QStringLiteral("classroomScorePanel") );
	Classroom::Theme::apply( this );
	m_tabs = new QTabWidget( this );
	auto* layout = new QVBoxLayout( this );
	layout->addWidget( m_tabs );

	setupDailyTab();
	setupRulesTab();
	setupCloudTab();
	setupReportTab();
}


void ClassroomScorePanel::setClassName( const QString& className )
{
	if( className.isEmpty() || ( className == m_className && m_classReady ) ) { return; }
	m_className = className;
	m_lessonId.clear();
	m_lessonPinned = false;
	m_classReady = false;
	setEnabled( false );
	refresh();
}


void ClassroomScorePanel::setCurrentLessonId( const QString& lessonId )
{
	if( lessonId.isEmpty() ) { return; }
	if( m_book.load( m_className ) == false )
	{
		m_classReady = false;
		setEnabled( false );
		QMessageBox::warning( this, windowTitle(), tr( "无法加载积分账本。" ) );
		return;
	}
	m_classReady = true;
	setEnabled( true );
	m_lessonId = lessonId;
	m_lessonPinned = true;
	for( const auto& lesson : m_book.lessons() )
	{
		if( lesson.id == lessonId )
		{
			m_lessonDate->setDate( lesson.date );
			m_lessonTopic->setText( lesson.topic );
			break;
		}
	}
	refreshStudentTable();
}


void ClassroomScorePanel::showRules()
{
	m_tabs->setCurrentIndex( 1 );
}


void ClassroomScorePanel::refresh()
{
	if( m_className.isEmpty() ) { return; }
	ClassroomScoreBook candidate( m_dataDirectory );
	if( candidate.load( m_className ) == false )
	{
		m_classReady = false;
		m_book = ClassroomScoreBook( m_dataDirectory );
		m_studentTable->setRowCount( 0 );
		setEnabled( false );
		QMessageBox::warning( this, windowTitle(), tr( "无法加载积分账本。" ) );
		return;
	}
	m_book = candidate;
	m_classReady = true;
	setEnabled( true );
	refreshStudentTable();

	const auto rules = m_book.rules();
	m_baseScore->setValue( rules.baseScore );
	m_publish->setChecked( rules.published );
	m_rulesEditor->setHtml( rules.html );
	QStringList quick;
	for( const auto& action : rules.quickActions )
	{
		quick.append( QStringLiteral("%1:%2").arg( action.first ).arg( action.second ) );
	}
	m_quickActions->setPlainText( quick.join( QLatin1Char('\n') ) );

	m_levelScheme->setCurrentIndex( rules.levelSchemeName == QStringLiteral("自定义等级") ? 1 : 0 );
	const auto levels = rules.levels.isEmpty() ? ClassroomScoreBook::defaultLevels() : rules.levels;
	{
		QSignalBlocker blocker( m_levelTable );
		m_levelTable->setRowCount( levels.size() );
		for( int row = 0; row < levels.size(); ++row )
		{
			m_levelTable->setItem( row, 0, new QTableWidgetItem( QString::number( levels.at( row ).first ) ) );
			m_levelTable->setItem( row, 1, new QTableWidgetItem( levels.at( row ).second ) );
		}
	}

	const auto previous = m_cloudStudent->currentData().toString();
	m_cloudStudent->clear();
	if( const auto* item = m_roster.findClass( m_className ) )
	{
		for( const auto& student : item->students )
		{
			m_cloudStudent->addItem( QStringLiteral("%1 %2").arg( student.seat, student.name ), student.seat );
		}
	}
	m_cloudStudent->setCurrentIndex( m_cloudStudent->findData( previous ) < 0 ? 0 : m_cloudStudent->findData( previous ) );
}


void ClassroomScorePanel::showCall( const QString& ip, const QString& seat, const QString& student )
{
	m_callLabel->setText( tr( "来自 %1 的呼叫（%2，座位 %3）" ).arg( student, ip, seat ) );
	m_callLabel->setProperty( "state", QStringLiteral("error") );
	m_tabs->setCurrentIndex( 0 );
}


void ClassroomScorePanel::setupDailyTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );

	m_callLabel = new QLabel( page );
	layout->addWidget( m_callLabel );

	auto* lessonRow = new QHBoxLayout;
	m_lessonDate = new QDateEdit( page );
	m_lessonDate->setCalendarPopup( true );
	m_lessonDate->setDate( QDate::currentDate() );
	m_lessonTopic = new QLineEdit( page );
	m_lessonTopic->setPlaceholderText( tr( "课堂内容" ) );
	auto* lessonButton = new QPushButton( tr( "确定课次" ), page );
	lessonRow->addWidget( new QLabel( tr( "日期：" ), page ) );
	lessonRow->addWidget( m_lessonDate );
	lessonRow->addWidget( m_lessonTopic, 1 );
	lessonRow->addWidget( lessonButton );
	layout->addLayout( lessonRow );
	connect( lessonButton, &QPushButton::clicked, this, [this]() { ensureLesson(); refreshStudentTable(); } );

	m_studentTable = new QTableWidget( 0, 5, page );
	m_studentTable->setHorizontalHeaderLabels( { tr( "座位号" ), tr( "姓名" ),
												 tr( "本节课" ), tr( "当前总分" ), tr( "等级" ) } );
	m_studentTable->horizontalHeader()->setSectionResizeMode( QHeaderView::Stretch );
	m_studentTable->setSelectionBehavior( QAbstractItemView::SelectRows );
	m_studentTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
	layout->addWidget( m_studentTable, 1 );
	m_emptyState = new QLabel( tr( "请先选择班级以加载学生名单。" ), page );
	m_emptyState->setWordWrap( true );
	layout->addWidget( m_emptyState );

	auto* entryRow = new QHBoxLayout;
	m_delta = new QSpinBox( page );
	m_delta->setRange( -100, 100 );
	auto* addButton = new QPushButton( tr( "添加记录" ), page );
	auto* removeButton = new QPushButton( tr( "删除最后一条" ), page );
	for( int delta : { -10, -5, 1, 3, 5 } )
	{
		auto* quick = new QPushButton( QString::number( delta ), page );
		entryRow->addWidget( quick );
		connect( quick, &QPushButton::clicked, this, [this, delta]() { addEntry( delta, QString::number( delta ) ); } );
	}
	entryRow->addWidget( m_delta );
	entryRow->addWidget( addButton );
	entryRow->addWidget( removeButton );
	layout->addLayout( entryRow );
	connect( addButton, &QPushButton::clicked, this, [this]() {
		addEntry( m_delta->value(), m_detail->toPlainText().trimmed() );
	} );
	connect( removeButton, &QPushButton::clicked, this, [this]() {
		if( m_className.isEmpty() ) { return; }
		QLockFile lock( m_book.filePath( m_className ) + QStringLiteral( ".lock" ) );
		if( tryLockScoreBook( lock.fileName(), lock ) == false || m_book.load( m_className ) == false ) { return; }
		ensureLessonLocked();
		const auto entries = m_book.entriesForCell( m_lessonId, currentSeat() );
		if( entries.isEmpty() == false )
		{
			if( m_book.removeEntry( entries.last().id ) )
			{
				queueStudentTableRefresh();
			}
			else
			{
				m_book.load( m_className );
			}
		}
	} );

	m_detail = new QTextEdit( page );
	m_detail->setMaximumHeight( 130 );
	m_detail->setPlaceholderText( tr( "富文本说明（加粗、下划线、颜色、字体、字号、图片）" ) );
	layout->addWidget( m_detail );
	setupRichTextTools( m_detail, layout );

	m_tabs->addTab( page, tr( "日常积分" ) );
}


void ClassroomScorePanel::setupRichTextTools( QTextEdit* editor, QBoxLayout* layout )
{
	auto* row = new QHBoxLayout;
	auto* bold = new QPushButton( tr( "加粗" ), this );
	auto* underline = new QPushButton( tr( "下划线" ), this );
	auto* colour = new QPushButton( tr( "颜色" ), this );
	auto* font = new QPushButton( tr( "字体" ), this );
	auto* size = new QSpinBox( this );
	size->setRange( 8, 48 );
	size->setValue( 12 );
	auto* image = new QPushButton( tr( "插入图片" ), this );
	for( auto* button : { bold, underline, colour, font, image } ) { row->addWidget( button ); }
	row->addWidget( size );
	row->addStretch( 1 );

	connect( bold, &QPushButton::clicked, this, [editor]() {
		editor->setFontWeight( editor->fontWeight() > QFont::Normal ? QFont::Normal : QFont::Bold );
	} );
	connect( underline, &QPushButton::clicked, this, [editor]() {
		editor->setFontUnderline( editor->fontUnderline() == false );
	} );
	connect( colour, &QPushButton::clicked, this, [editor, this]() {
		const auto selected = QColorDialog::getColor( editor->textColor(), this, tr( "文字颜色" ) );
		if( selected.isValid() ) { editor->setTextColor( selected ); }
	} );
	connect( font, &QPushButton::clicked, this, [editor, this]() {
		bool ok = false;
		const auto selected = QFontDialog::getFont( &ok, editor->currentFont(), this, tr( "字体" ) );
		if( ok ) { editor->setCurrentFont( selected ); }
	} );
	connect( size, QOverload<int>::of( &QSpinBox::valueChanged ), this, [editor]( int value ) {
		editor->setFontPointSize( static_cast<qreal>( value ) );
	} );
	connect( image, &QPushButton::clicked, this, [this, editor]() { insertImage( editor ); } );

	layout->addLayout( row );
}


void ClassroomScorePanel::insertImage( QTextEdit* editor )
{
	const auto fileName = QFileDialog::getOpenFileName( this, tr( "插入图片" ), {},
													   tr( "图片 (*.png *.jpg *.jpeg *.bmp)" ) );
	if( fileName.isEmpty() ) { return; }
	QFile file( fileName );
	if( file.open( QFile::ReadOnly ) == false ) { return; }
	const auto mime = fileName.endsWith( QStringLiteral(".png"), Qt::CaseInsensitive ) ?
						  QStringLiteral("image/png") : QStringLiteral("image/jpeg");
	editor->insertHtml( QStringLiteral("<img src=\"data:%1;base64,%2\" />")
							.arg( mime, QString::fromLatin1( file.readAll().toBase64() ) ) );
}


void ClassroomScorePanel::setupRulesTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );
	auto* form = new QHBoxLayout;
	m_baseScore = new QSpinBox( page );
	m_baseScore->setRange( 0, 10000 );
	m_baseScore->setValue( 100 );
	m_publish = new QCheckBox( tr( "向学生发布评分规则" ), page );
	form->addWidget( new QLabel( tr( "基础分：" ), page ) );
	form->addWidget( m_baseScore );
	form->addWidget( m_publish );
	form->addStretch( 1 );
	layout->addLayout( form );

	m_rulesEditor = new QTextEdit( page );
	m_rulesEditor->setPlaceholderText( tr( "评分规则（富文本）" ) );
	layout->addWidget( m_rulesEditor, 1 );
	setupRichTextTools( m_rulesEditor, layout );

	m_quickActions = new QPlainTextEdit( page );
	m_quickActions->setMaximumHeight( 90 );
	m_quickActions->setPlaceholderText( tr( "快捷操作，每行一条：名称:分数" ) );
	layout->addWidget( m_quickActions );

	auto* levelRow = new QHBoxLayout;
	levelRow->addWidget( new QLabel( tr( "等级方案：" ), page ) );
	m_levelScheme = new QComboBox( page );
	m_levelScheme->addItem( tr( "默认课堂等级" ) );
	m_levelScheme->addItem( tr( "自定义等级" ) );
	levelRow->addWidget( m_levelScheme );
	levelRow->addStretch( 1 );
	layout->addLayout( levelRow );
	m_levelTable = new QTableWidget( 0, 2, page );
	m_levelTable->setHorizontalHeaderLabels( { tr( "最低积分" ), tr( "等级名称" ) } );
	m_levelTable->horizontalHeader()->setSectionResizeMode( QHeaderView::Stretch );
	m_levelTable->setMaximumHeight( 190 );
	layout->addWidget( m_levelTable );
	connect( m_levelTable, &QTableWidget::itemChanged, this, [this]() {
		if( m_levelScheme ) { m_levelScheme->setCurrentIndex( 1 ); }
	} );

	auto* saveButton = new QPushButton( tr( "保存并发布规则" ), page );
	layout->addWidget( saveButton );
	connect( saveButton, &QPushButton::clicked, this, [this]() { saveRules(); } );
	m_tabs->addTab( page, tr( "评分规则" ) );
}


void ClassroomScorePanel::saveRules()
{
	ClassroomScoreRules rules;
	rules.published = m_publish->isChecked();
	rules.baseScore = m_baseScore->value();
	rules.html = m_rulesEditor->toHtml();
	const auto lines = m_quickActions->toPlainText().split( QLatin1Char('\n'), Qt::SkipEmptyParts );
	for( const auto& line : lines )
	{
		const auto parts = line.split( QLatin1Char(':'), Qt::SkipEmptyParts );
		if( parts.size() >= 2 ) { rules.quickActions.append( { parts.at( 0 ).trimmed(), parts.at( 1 ).trimmed().toInt() } ); }
	}
	rules.levelSchemeName = m_levelScheme->currentIndex() == 1 ? tr( "自定义等级" ) : tr( "默认课堂等级" );
	for( int row = 0; row < m_levelTable->rowCount(); ++row )
	{
		const auto threshold = m_levelTable->item( row, 0 );
		const auto name = m_levelTable->item( row, 1 );
		if( threshold && name && name->text().trimmed().isEmpty() == false )
		{
			rules.levels.append( { threshold->text().toInt(), name->text().trimmed() } );
		}
	}
	std::stable_sort( rules.levels.begin(), rules.levels.end(), []( const auto& a, const auto& b ) {
		return a.first < b.first;
	} );
	if( rules.levels.isEmpty() ) { rules.levels = ClassroomScoreBook::defaultLevels(); }
	bool saved = false;
	if( m_className.isEmpty() == false )
	{
		QLockFile lock( m_book.filePath( m_className ) + QStringLiteral( ".lock" ) );
		if( tryLockScoreBook( lock.fileName(), lock ) && m_book.load( m_className ) )
		{
			saved = m_book.setRules( rules );
			if( saved == false )
			{
				// setRules() mutates first; discard its unsaved in-memory copy.
				m_book.load( m_className );
			}
			else
			{
				m_bookReloadTimer.restart();
			}
		}
	}
	QMessageBox::information( this, windowTitle(), saved ? tr( "评分规则已保存。" ) : tr( "无法保存评分规则。" ) );
}


void ClassroomScorePanel::setupCloudTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );
	auto* row = new QHBoxLayout;
	m_cloudStudent = new QComboBox( page );
	auto* generate = new QPushButton( tr( "生成词云" ), page );
	auto* exportSvg = new QPushButton( tr( "导出 SVG" ), page );
	row->addWidget( m_cloudStudent, 1 );
	row->addWidget( generate );
	row->addWidget( exportSvg );
	layout->addLayout( row );

	m_cloudView = new QLabel;
	m_cloudView->setAlignment( Qt::AlignCenter );
	m_cloudView->setMinimumSize( 640, 380 );
	auto* cloudScroll = new QScrollArea( page );
	cloudScroll->setWidgetResizable( true );
	cloudScroll->setAlignment( Qt::AlignCenter );
	cloudScroll->setWidget( m_cloudView );
	layout->addWidget( cloudScroll, 1 );

	connect( generate, &QPushButton::clicked, this, [this]() { generateCloud(); } );
	connect( exportSvg, &QPushButton::clicked, this, [this]() {
		generateCloud();
		const auto fileName = QFileDialog::getSaveFileName( this, tr( "导出词云" ), {},
														   tr( "SVG 文件 (*.svg)" ) );
		if( fileName.isEmpty() ) { return; }
		QSaveFile file( fileName );
		const auto ok = file.open( QFile::WriteOnly ) &&
						file.write( m_lastCloudSvg ) == m_lastCloudSvg.size() &&
						file.commit();
		QMessageBox::information( this, windowTitle(),
								  ok ? tr( "词云已导出。" ) : tr( "无法写入 %1" ).arg( fileName ) );
	} );
	m_tabs->addTab( page, tr( "词云" ) );
}


void ClassroomScorePanel::generateCloud()
{
	const auto seat = m_cloudStudent->currentData().toString();
	QStringList lines;
	const auto events = m_store.load( m_reportFrom ? m_reportFrom->date() : QDate::currentDate().addDays( -180 ),
									  m_reportTo ? m_reportTo->date() : QDate::currentDate() );
	for( const auto& event : events )
	{
		if( event.seat == seat && event.className == m_className )
		{
			lines.append( QStringLiteral("%1 %2").arg( event.detail, event.app ) );
		}
	}

	const auto categories = ClassroomInterestAnalyzer::categoriesFromJson(
		m_settings.value( QStringLiteral("interestCategories") ).toString() );
	QStringList keywords;
	for( const auto& category : categories ) { keywords += category.keywords; }
	QStringList stopWords = m_settings.value( Classroom::SettingKey::wordCloudStopWords() ).
							toString().split( QRegularExpression( QStringLiteral("[,;\\s]+") ), Qt::SkipEmptyParts );

	const auto words = ClassroomWordCloud::tokenize( lines, keywords, 60, stopWords );
	m_lastCloudSvg = ClassroomWordCloud::toSvg( words );
	m_cloudView->setPixmap( ClassroomWordCloud::toPixmap( words, 640, 380 ) );
}


void ClassroomScorePanel::setupReportTab()
{
	auto* page = new QWidget( m_tabs );
	auto* layout = new QVBoxLayout( page );
	auto* row = new QHBoxLayout;
	m_reportFrom = new QDateEdit( page );
	m_reportFrom->setCalendarPopup( true );
	m_reportFrom->setDate( QDate::currentDate().addDays( -180 ) );
	m_reportTo = new QDateEdit( page );
	m_reportTo->setCalendarPopup( true );
	m_reportTo->setDate( QDate::currentDate() );
	m_term = new QLineEdit( page );
	m_term->setPlaceholderText( tr( "学期名称" ) );
	row->addWidget( new QLabel( tr( "开始日期：" ), page ) );
	row->addWidget( m_reportFrom );
	row->addWidget( new QLabel( tr( "结束日期：" ), page ) );
	row->addWidget( m_reportTo );
	row->addWidget( m_term, 1 );
	layout->addLayout( row );

	m_includeRules = new QCheckBox( tr( "包含评分规则工作表" ), page );
	m_attendanceColumn = new QCheckBox( tr( "包含考勤列" ), page );
	m_attendanceColumn->setChecked( true );
	m_includeDetails = new QCheckBox( tr( "包含每条积分明细" ), page );
	m_includeDetails->setChecked( true );
	layout->addWidget( m_includeRules );
	layout->addWidget( m_attendanceColumn );
	layout->addWidget( m_includeDetails );

	auto* buttons = new QHBoxLayout;
	auto* xlsButton = new QPushButton( tr( "导出 Excel（.xls）" ), page );
	auto* csvButton = new QPushButton( tr( "导出 CSV" ), page );
	buttons->addWidget( xlsButton );
	buttons->addWidget( csvButton );
	buttons->addStretch( 1 );
	layout->addLayout( buttons );
	layout->addStretch( 1 );
	connect( xlsButton, &QPushButton::clicked, this, [this]() { exportReport( true ); } );
	connect( csvButton, &QPushButton::clicked, this, [this]() { exportReport( false ); } );
	m_tabs->addTab( page, tr( "学期报表" ) );
}


void ClassroomScorePanel::exportReport( bool xls )
{
	ClassroomTermReport::Options options;
	options.className = m_className;
	options.term = m_term->text().trimmed();
	options.from = m_reportFrom->date();
	options.to = m_reportTo->date();
	options.includeRules = m_includeRules->isChecked();
	options.attendanceColumn = m_attendanceColumn->isChecked();
	options.includeDetails = m_includeDetails->isChecked();

	const auto filter = xls ? tr( "Excel 2003 XML (*.xls)" ) : tr( "CSV 文件 (*.csv)" );
	const auto fileName = QFileDialog::getSaveFileName( this, tr( "导出班级报表" ), {}, filter );
	if( fileName.isEmpty() ) { return; }

	QString error;
	bool ok = false;
	if( xls )
	{
		ok = ClassroomTermReport::exportXls( fileName, m_roster, m_book, options, &error );
	}
	else
	{
		// Both files are written completely and atomically; a half-written or
		// failed details file is reported instead of counted as a success.
		ok = writeFileCompletely( fileName, ClassroomTermReport::toCsv( m_roster, m_book, options ), &error );

		if( ok && options.includeDetails )
		{
			const QFileInfo info( fileName );
			const QString detailsName = info.absolutePath() + QLatin1Char('/') +
										 info.completeBaseName() + QStringLiteral("-details.csv");
			ok = writeFileCompletely( detailsName, ClassroomTermReport::toDetailsCsv( m_book, options ), &error );
		}
	}
	if( ok ) { QMessageBox::information( this, windowTitle(), tr( "报表已导出。" ) ); }
	else { QMessageBox::warning( this, windowTitle(), tr( "无法写入 %1：%2" ).arg( fileName, error ) ); }
}


void ClassroomScorePanel::ensureLesson()
{
	if( m_className.isEmpty() ) { return; }
	QLockFile lock( m_book.filePath( m_className ) + QStringLiteral( ".lock" ) );
	if( tryLockScoreBook( lock.fileName(), lock ) == false || m_book.load( m_className ) == false ) { return; }
	ensureLessonLocked();
}


bool ClassroomScorePanel::ensureLessonLocked()
{
	if( m_className.isEmpty() ) { return false; }
	if( m_lessonPinned && m_lessonId.isEmpty() == false ) { return true; }
	m_lessonId = m_book.ensureLesson( m_lessonDate->date(), m_lessonTopic->text().trimmed() );
	return m_lessonId.isEmpty() == false;
}


void ClassroomScorePanel::refreshStudentTable()
{
	if( m_classReady == false || m_className.isEmpty() )
	{
		m_studentTable->setRowCount( 0 );
		if( m_emptyState )
		{
			m_emptyState->setVisible( true );
			m_emptyState->setText( tr( "无法加载班级积分账本，积分暂不可用。" ) );
		}
		return;
	}
	const auto* item = m_roster.findClass( m_className );
	if( m_emptyState )
	{
		m_emptyState->setVisible( item == nullptr || item->students.isEmpty() );
		m_emptyState->setText( item == nullptr ? tr( "请先选择班级以加载学生名单。" ) :
			tr( "该班级还没有学生，请先在班级管理中添加。" ) );
	}
	if( item == nullptr ) { m_studentTable->setRowCount( 0 ); return; }

	ensureLesson();
	m_studentTable->setRowCount( item->students.size() );
	int row = 0;
	for( const auto& student : item->students )
	{
		QStringList labels;
		for( const auto& entry : m_book.entriesForCell( m_lessonId, student.seat ) ) { labels.append( entry.label ); }
		m_studentTable->setItem( row, 0, new QTableWidgetItem( student.seat ) );
		m_studentTable->setItem( row, 1, new QTableWidgetItem( student.name ) );
		m_studentTable->setItem( row, 2, new QTableWidgetItem( labels.join( QStringLiteral("; ") ) ) );
		m_studentTable->setItem( row, 3, new QTableWidgetItem( QString::number( m_book.total( student.seat, m_lessonId ) ) ) );
		m_studentTable->setItem( row, 4, new QTableWidgetItem( m_book.levelName( m_book.total( student.seat ) ) ) );
		++row;
	}
}


void ClassroomScorePanel::queueStudentTableRefresh()
{
	if( m_studentTableRefreshQueued ) { return; }
	m_studentTableRefreshQueued = true;
	// A whole-class score is a synchronous run of addEntryForSeat() calls.
	// Coalescing their refreshes leaves one rebuild; a single edit still
	// refreshes as soon as control returns to the event loop.
	QTimer::singleShot( 0, this, [this]() {
		m_studentTableRefreshQueued = false;
		refreshStudentTable();
	} );
}


QString ClassroomScorePanel::currentSeat() const
{
	const auto row = m_studentTable->currentRow();
	const auto* item = row >= 0 ? m_studentTable->item( row, 0 ) : nullptr;
	return item ? item->text() : QString{};
}


QString ClassroomScorePanel::studentName( const QString& seat ) const
{
	if( const auto* item = m_roster.findClass( m_className ) )
	{
		for( const auto& student : item->students )
		{
			if( student.seat == seat ) { return student.name; }
		}
	}
	return {};
}


void ClassroomScorePanel::addEntry( int delta, const QString& label )
{
	const auto seat = currentSeat();
	if( seat.isEmpty() )
	{
		QMessageBox::information( this, windowTitle(), tr( "请先选择一名学生。" ) );
		return;
	}
	if( addEntryForSeat( seat, delta, label, m_detail->toHtml() ) == false )
	{
		QMessageBox::warning( this, windowTitle(),
			tr( "无法保存积分。积分账本可能被占用或暂不可用；填写内容已保留，可稍后重试。" ) );
		return;
	}
	m_detail->clear();
}


//! Seat cards ask for every seat on each refresh. Reloading the book once per
//! refresh instead of once per seat keeps a large class from re-reading the
//! same JSON file dozens of times.
void ClassroomScorePanel::ensureBookFresh() const
{
	if( m_bookReloadTimer.isValid() == false || m_bookReloadTimer.elapsed() > BookReloadIntervalMs )
	{
		m_book.load( m_className );
		m_bookReloadTimer.restart();
	}
}


int ClassroomScorePanel::scoreForSeat( const QString& seat ) const
{
	if( seat.isEmpty() || m_className.isEmpty() ) { return 0; }
	ensureBookFresh();
	return m_book.total( seat );
}


QString ClassroomScorePanel::levelForSeat( const QString& seat ) const
{
	if( seat.isEmpty() || m_className.isEmpty() ) { return {}; }
	ensureBookFresh();
	return m_book.levelName( m_book.total( seat ) );
}


bool ClassroomScorePanel::addEntryForSeat( const QString& seat, int delta, const QString& label,
										   const QString& richText )
{
	if( seat.isEmpty() || m_className.isEmpty() || m_classReady == false ) { return false; }
	QLockFile lock( m_book.filePath( m_className ) + QStringLiteral( ".lock" ) );
	if( tryLockScoreBook( lock.fileName(), lock ) == false || m_book.load( m_className ) == false ) { return false; }
	if( ensureLessonLocked() == false ) { return false; }

	ClassroomScoreEntry entry;
	entry.lessonId = m_lessonId;
	entry.className = m_className;
	entry.seat = seat;
	entry.student = studentName( seat );
	entry.delta = delta;
	entry.label = label;
	entry.richText = richText;
	entry.author = tr( "教师" );
	if( m_book.addEntry( entry ) == false )
	{
		m_book.load( m_className );
		return false;
	}
	m_bookReloadTimer.restart();
	queueStudentTableRefresh();
	return true;
}
