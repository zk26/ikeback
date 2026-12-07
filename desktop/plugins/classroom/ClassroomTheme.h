/*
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

#include <QColor>
#include <QVector>

class QWidget;

namespace Classroom
{

class Theme
{
public:
	enum class ColorRole
	{
		Background,
		Surface,
		SurfaceAlternate,
		Text,
		Muted,
		Border,
		Primary,
		PrimaryHover,
		Secondary,
		Accent,
		Success,
		Warning,
		Danger,
		DangerFill,
		Disabled
	};

	static void apply( QWidget* widget );
	static QColor color( ColorRole role );
	//! WCAG 2.x relative-luminance contrast ratio (1.0 through 21.0).
	static double contrastRatio( const QColor& foreground, const QColor& background );
	//! Adjust HSL lightness until every intended background meets `minimum`.
	static QColor accessibleColor( const QColor& color, const QVector<QColor>& backgrounds, double minimum );
};

}
