/*
 * ClassroomConfigurationPage.h - Ikeback Configurator page for the classroom extension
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

#include "ConfigurationPage.h"

class QCheckBox;
class QLineEdit;
class QSpinBox;
class ClassroomConfiguration;

class ClassroomConfigurationPage : public ConfigurationPage
{
	Q_OBJECT
public:
	explicit ClassroomConfigurationPage( ClassroomConfiguration& configuration, QWidget* parent = nullptr );

	void resetWidgets() override;
	void connectWidgetsToProperties() override;
	void applyConfiguration() override {}

private:
	ClassroomConfiguration& m_configuration;

	QCheckBox* m_enabled = nullptr;
	QLineEdit* m_dataDirectory = nullptr;
	QCheckBox* m_exitProtection = nullptr;
	QLineEdit* m_exitAdminUsername = nullptr;
	QCheckBox* m_allowSelfLogin = nullptr;
	QCheckBox* m_aiEnabled = nullptr;
	QLineEdit* m_aiEndpoint = nullptr;
	QLineEdit* m_aiApiKey = nullptr;
	QLineEdit* m_aiModel = nullptr;
	QLineEdit* m_aiSystemPrompt = nullptr;
	QSpinBox* m_aiTimeout = nullptr;
	QCheckBox* m_monitoringEnabled = nullptr;
	QSpinBox* m_captureInterval = nullptr;
	QSpinBox* m_retentionDays = nullptr;
	QCheckBox* m_syncEnabled = nullptr;
	QLineEdit* m_silencePageText = nullptr;
	QLineEdit* m_wordCloudStopWords = nullptr;
};
