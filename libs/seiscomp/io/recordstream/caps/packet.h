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


#ifndef SEISCOMP_IO_CAPS_PACKET_H
#define SEISCOMP_IO_CAPS_PACKET_H


#include <seiscomp/core/datetime.h>
#include <seiscomp/core/endianess.h>
#include <seiscomp/core/optional.h>

#include <boost/shared_ptr.hpp>

#include <cstdint>
#include <string>
#include <vector>


namespace Seiscomp {
namespace IO {
namespace CAPS {


using TimeSpan = Seiscomp::Core::TimeSpan;
using Time = Seiscomp::Core::Time;


enum PacketType {
	UnknownPacket = 0,
	RawDataPacket,
	MSEEDPacket,
	ANYPacket,
	RTCM2Packet,
	MetaDataPacket,
	FixedRawDataPacket,
	PacketTypeCount
};


enum DataType {
	DT_Unknown = 0,
	DT_DOUBLE  = 1,
	DT_FLOAT   = 2,
	DT_INT64   = 100,
	DT_INT32   = 101,
	DT_INT16   = 102,
	DT_INT8    = 103
};


union UOM {
	char    str[4];
	int32_t ID;
};


struct TimeStamp {
	int16_t  year;   /* year, eg. 2003                   */
	uint16_t yday;   /* day of year (1-366)              */
	uint8_t  hour;   /* hour (0-23)                      */
	uint8_t  minute; /* minute (0-59)                    */
	uint8_t  second; /* second (0-59), 60 if leap second */
	uint8_t  unused; /* unused byte */
	int32_t  usec;   /* microsecond (0-999999)           */
};


struct ResponseHeader {
	uint16_t id;
	int32_t  size;

	bool get(std::streambuf &buf) {
		Core::Endianess::Reader get(buf);

		get(id);
		get(size);

		return get.good;
	}
};


struct RecordHeader {
	DataType   dataType;
	TimeStamp  samplingTime;
	uint16_t   samplingFrequencyNumerator;
	uint16_t   samplingFrequencyDenominator;

	bool get(std::streambuf &buf) {
		Core::Endianess::Reader get(buf);
		char dt;
		get(dt);
		dataType = (DataType)dt;

		get(samplingTime.year);
		get(samplingTime.yday);
		get(samplingTime.hour);
		get(samplingTime.minute);
		get(samplingTime.second);
		get(samplingTime.usec);
		get(samplingFrequencyNumerator);
		get(samplingFrequencyDenominator);

		return get.good;
	}

	int dataSize() const {
		return sizeof(samplingTime.year) +
			   sizeof(samplingTime.yday) +
			   sizeof(samplingTime.hour) +
			   sizeof(samplingTime.minute) +
			   sizeof(samplingTime.second) +
			   sizeof(samplingTime.usec) +
			   sizeof(samplingFrequencyNumerator) +
			   sizeof(samplingFrequencyDenominator) +
			   sizeof(char);
	}
};


struct AnyRecordHeader {
	char         type[5];
	RecordHeader dataHeader;
	TimeStamp    endTime;

	bool get(std::streambuf &buf) {
		Core::Endianess::Reader get(buf);
		get(type, sizeof(type)-1);
		type[sizeof(type)-1] = '\0';
		dataHeader.get(buf);

		get(endTime.year);
		get(endTime.yday);
		get(endTime.hour);
		get(endTime.minute);
		get(endTime.second);
		get(endTime.usec);

		return get.good;
	}

	// 4 additional bytes (type) with respect to the original
	// data header
	int dataSize() const {
		return sizeof(type)-1 +
			   dataHeader.dataSize() +
			   sizeof(endTime.year) +
			   sizeof(endTime.yday) +
			   sizeof(endTime.hour) +
			   sizeof(endTime.minute) +
			   sizeof(endTime.second) +
			   sizeof(endTime.usec);
	}
};


}
}
}


#endif
