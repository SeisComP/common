/***************************************************************************
 * Copyright (C) gempa GmbH                                                *
 * All rights reserved.                                                    *
 * Contact: gempa GmbH (seiscomp-dev@gempa.de)                             *
 *                                                                         *
 * GNU Affero General Public License Usage                                 *
 * This file may be used under the terms of the GNU Affero                 *
 * Public License version 3.0 as published by the Free Software Foundation *
 * and appearing in the file LICENSE included in the packaging of this     *
 * file. Please review the following information to ensure the GNU Affero  *
 * Public License version 3.0 requirements will be met:                    *
 * https://www.gnu.org/licenses/agpl-3.0.html.                             *
 *                                                                         *
 * Other Usage                                                             *
 * Alternatively, this file may be used in accordance with the terms and   *
 * conditions contained in a signed written agreement between you and      *
 * gempa GmbH.                                                             *
 ***************************************************************************/



#ifndef SEISCOMP_GUI_UTIL_H
#define SEISCOMP_GUI_UTIL_H


#include <seiscomp/gui/qt.h>
#include <seiscomp/core/datetime.h>
#include <seiscomp/core/defs.h>

#include <QIcon>
#include <QWidget>

#include <string_view>
#include <vector>


class QLabel;


namespace Seiscomp::Gui {


struct AuxiliaryChannelProfile {
	QString                  name;
	std::vector<std::string> patterns;
	double                   minimumDistance{0};
	double                   maximumDistance{1000};
	bool                     visible{true};
};

using AuxiliaryChannelProfiles = std::vector<AuxiliaryChannelProfile>;


/**
 * @brief A named set of stations offered as preset in the add stations
 *        dialog. Patterns are matched against NET.STA codes and the
 *        distance range is applied in degrees.
 */
struct StationSet {
	QString                  name;
	std::vector<std::string> patterns;
	double                   minimumDistance{0};
	double                   maximumDistance{180};
};

using StationSets = std::vector<StationSet>;


SC_GUI_API extern QChar degrees;

SC_GUI_API extern std::string colorConvertError;

SC_GUI_API bool fromString(QColor &value, std::string_view str);
SC_GUI_API QColor readColor(const std::string &query, const std::string &str,
                            const QColor &base, bool *ok = nullptr);

SC_GUI_API Qt::PenStyle stringToPenStyle(const std::string &str);
SC_GUI_API Qt::PenStyle readPenStyle(const std::string &query,
                                     const std::string &str,
                                     Qt::PenStyle base, bool *ok = nullptr);

SC_GUI_API Qt::BrushStyle stringToBrushStyle(const std::string &str);
SC_GUI_API Qt::BrushStyle readBrushStyle(const std::string &query,
                                         const std::string &str,
                                         Qt::BrushStyle base,
                                         bool *ok = nullptr);


SC_GUI_API QString latitudeToString(double lat, bool withValue = true,
                                    bool withUnit = true, int precision = 2);
SC_GUI_API QString longitudeToString(double lon, bool withValue = true,
                                     bool withUnit = true, int precision = 2);
SC_GUI_API QString depthToString(double depth, int precision = 0);
SC_GUI_API QString timeToString(const Core::Time &t, const char *fmt,
                                bool addTimeZone = false);
SC_GUI_API void timeToLabel(QLabel *label, const Core::Time &t, const char *fmt,
                            bool addTimeZone = false);
SC_GUI_API QString elapsedTimeString(const Core::TimeSpan &dt);
SC_GUI_API QString numberToEngineering(double value, int precision = 1);

/**
 * @brief Derives the hypocentral distance from an epicentral distance
 *        and the source depth and the target elevation.
 * @param epicentral Epicentral distance in degrees.
 * @param depth Source depth in km.
 * @param elev Target elevation in meters.
 * @return The hypocentral distance in degrees.
 */
SC_GUI_API double hypocentralDistance(double epicentral, double depth,
                                      double elev);

/**
 * @brief Computes the distance in degrees according to the scheme setting.
 * This is either the epicentral or hypocentral distance.
 * @param lat1 Source latitude.
 * @param lon1 Source longitude.
 * @param depth1 Source depth in km.
 * @param lat2 Target latitude.
 * @param lon2 Target longitude.
 * @param elev2 Target elevation in meters.
 * @param az The output azimuth from source to target.
 * @param baz The output back-azimuth from target to source.
 * @param epicentral The output epicentral distance.
 * @return Distance in degrees.
 */
SC_GUI_API double computeDistance(double lat1, double lon1, double depth1,
                                  double lat2, double lon2, double elev2,
                                  double *az = nullptr, double *baz = nullptr,
                                  double *epicentral = nullptr);

SC_GUI_API void setMaxWidth(QWidget *w, int numCharacters);
SC_GUI_API void fixWidth(QWidget *w, int numCharacters);

SC_GUI_API void setBold(QWidget *w, bool bold = true);
SC_GUI_API void setItalic(QWidget *w, bool italic = true);

/**
 * @brief Announces a message to screen readers.
 *
 * Sends an accessibility announcement associated with the given
 * widget so that users of assistive technologies (e.g. screen
 * readers) are notified about state changes that are otherwise
 * only shown visually. On Qt < 6.8 a text-insert announcement is
 * sent instead, if accessibility support is active.
 *
 * @param widget Widget the announcement is associated with.
 * @param message The message to announce.
 */
SC_GUI_API void announceToScreenReader(QWidget *widget, const QString &message);


class SC_GUI_API ElideFadeDrawer : public QObject {
	public:
		ElideFadeDrawer(QObject *parent = 0);

	protected:
		bool eventFilter(QObject *obj, QEvent *event);
};


class SC_GUI_API EllipsisDrawer : public QObject {
	public:
		EllipsisDrawer(QObject *parent = 0);

	protected:
		bool eventFilter(QObject *obj, QEvent *event);
};

/**
 * @brief Constructs an icon from a file path, application resource file or
 * SeisComP icon identifier. Supported schemes:
 *  - file: File path
 *  - qrc:  Application resource read from qrc file
 *  - sc:   SeisComP::Gui icon
 *
 *  If the URL contains no scheme the default QIcon(QString) constructor is
 *  used.
 *
 * Examples:
 *   file:/path/to/file.png             File path
 *   /path/to/file.png                  File path, same as above
 *   qrc:images/images/connect_no.png   Application resource read from qrc file
 *   :images/images/connect_no.png      Application resource, same as above
 *   sc:check                           SeisComP check icon
 *
 * @param url Icon URL string.
 * @return QIcon instanance.
 */
SC_GUI_API QIcon iconFromURL(const QString &url);


template <typename T>
using ObjectChangeList = std::vector<std::pair<Core::SmartPointer<T>, bool>>;


class ColorTheme {
	private:
		/**
		 * @brief Private constructor
		 * This avoids static instances in custom code and maintains binary compatibility
		 * if more attributes are added as the only interface is via pointers.
		 */
		ColorTheme() = default;

		/**
		 * @brief Private copy constructor
		 * This avoids static instances in custom code and maintains binary compatibility
		 * if more attributes are added as the only interface is via pointers.
		 */
		ColorTheme(const ColorTheme &) = default;

	public:
		/**
		 * @brief Figure if Dark Mode has been set.
		 * @return true if dark mode, false otherwise.
		 */
		static bool IsDarkMode();

		/**
		 * @brief Returns the current color theme based on mode (light or dark).
		 * @return A constant pointer to the current instance.
		 */
		static const ColorTheme *Current();

	public:
		QColor backgroundConfirm;
		QColor foregroundConfirm;
		QColor green;
		QColor orange;
		QColor petrol;
		QColor slateBlue;
		QColor blue;
		QColor red;
		QColor lightRed;
		QColor white;
};




} // ns Seiscomp::Gui


#endif
