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


#define SEISCOMP_COMPONENT ComputeAmplitudes

#include <seiscomp/logging/log.h>
#include <seiscomp/gui/datamodel/calculateamplitudes.h>
#include <seiscomp/gui/core/application.h>
#include <seiscomp/gui/core/utils.h>
#include <seiscomp/math/geo.h>
#include <seiscomp/seismology/magnitudes.h>
#include <seiscomp/datamodel/origin.h>
#include <seiscomp/datamodel/amplitude.h>
#include <seiscomp/datamodel/magnitude.h>
#include <seiscomp/datamodel/stationmagnitude.h>
#include <seiscomp/datamodel/pick.h>
#include <seiscomp/datamodel/eventparameters.h>
#include <seiscomp/datamodel/databasequery.h>
#include <seiscomp/client/inventory.h>
#include <seiscomp/utils/misc.h>
#include <seiscomp/math/geo.h>
#include <seiscomp/math/mean.h>

#include <QProgressBar>
#include <QHeaderView>
#include <QMessageBox>
#include <QTimer>

#include <functional>
#include <tuple>


using namespace std;
using namespace Seiscomp::DataModel;
using namespace Seiscomp::Processing;


namespace Seiscomp {

namespace Gui {

namespace {


class ValueItem : public QTableWidgetItem {
	public:
		bool operator<(const QTableWidgetItem &other) const override {
			return data(Qt::UserRole).toDouble() < other.data(Qt::UserRole).toDouble();
		}
};


enum StateRole {
	StateSuccess  = 0,
	StateError    = 1,
	StateInfo     = 2,
	StateProgress = 3,
	StatePending  = 4
};


bool isPending(const QTableWidget *table, int row) {
	const QTableWidgetItem *item = table->item(row, 3);
	return item && item->data(Qt::UserRole).toInt() == StatePending;
}


class StateItem : public QTableWidgetItem {
	public:
		using QTableWidgetItem::QTableWidgetItem;

		bool operator<(const QTableWidgetItem &other) const override {
			return sortKey(*this) < sortKey(other);
		}

	private:
		static std::tuple<int, int, double, QString> sortKey(const QTableWidgetItem &item) {
			int state = item.data(Qt::UserRole).toInt();
			if ( state == StatePending ) {
				return {-1, 0, 0.0, QString()};
			}

			if ( state == StateError ) {
				return {0, 0, 0.0, item.text()};
			}

			if ( state == StateProgress ) {
				double progress = item.data(Qt::UserRole + 1).toDouble();
				if ( progress < 100 ) {
					return {1, 0, progress, QString()};
				}
				return {2, 0, 0.0, QString()};
			}

			return {2, 1, 0.0, item.text()};
		}
};


string waveformIDToStdString(const WaveformStreamID& id) {
	return (id.networkCode() + "." + id.stationCode() + "." +
	        id.locationCode() + "." + id.channelCode());
}


/*
WaveformStreamID setWaveformIDComponent(const WaveformStreamID& id, char component) {
	return WaveformStreamID(id.networkCode(), id.stationCode(), id.locationCode(),
                            id.channelCode().substr(0,2) + component, id.resourceURI());
}

bool hasHigherPriority(AmplitudePtr candidate, AmplitudePtr reference) {
	return false;
}
*/


}



CalculateAmplitudes::CalculateAmplitudes(Origin *origin,
                                         QWidget * parent, Qt::WindowFlags f)
 : QDialog(parent, f)
{
	_ui.setupUi(this);
	QFont font = _ui.source->font();
	font.setUnderline(true);
	_ui.source->setFont(font);
	_ui.source->installEventFilter(new ElideFadeDrawer(this));
	_ui.table->horizontalHeader()->setStretchLastSection(true);
	_ui.table->horizontalHeader()->setSectionsClickable(true);
	_ui.table->horizontalHeader()->setSortIndicatorShown(true);
	_ui.table->horizontalHeader()->setSortIndicator(3, Qt::AscendingOrder);
	_ui.table->horizontalHeader()->setHighlightSections(false);
	_ui.table->setSelectionBehavior(QAbstractItemView::SelectRows);
	connect(_ui.table->horizontalHeader(), &QHeaderView::sortIndicatorChanged,
	        this, &CalculateAmplitudes::sortTable);

	_origin = origin;
	_thread = nullptr;
	_query = nullptr;
	_recomputeAmplitudes = false;
	_computeSilently = false;

	_externalAmplitudeCache = nullptr;

	connect(_ui.comboFilterState, SIGNAL(currentIndexChanged(int)),
	        this, SLOT(filterStateChanged(int)));

	connect(_ui.comboFilterType, SIGNAL(currentIndexChanged(int)),
	        this, SLOT(filterTypeChanged(int)));
}


CalculateAmplitudes::~CalculateAmplitudes() {
	closeAcquisition();
}


void CalculateAmplitudes::setOrigin(DataModel::Origin *origin) {
	_origin = origin;
}


void CalculateAmplitudes::setStreamURL(const string& streamURL) {
	closeAcquisition();

	_ui.source->setText(streamURL.c_str());

	_thread = new RecordStreamThread(streamURL);
	connect(_thread, SIGNAL(receivedRecord(Seiscomp::Record*)),
	        this, SLOT(receivedRecord(Seiscomp::Record*)));
	connect(_thread, SIGNAL(finished()),
	        this, SLOT(finishedAcquisition()));
}


void CalculateAmplitudes::setDatabase(DatabaseQuery *q) {
	_query = q;
}


void CalculateAmplitudes::setRecomputeAmplitudes(bool e) {
	_recomputeAmplitudes = e;
}


void CalculateAmplitudes::setAmplitudeCache(PickAmplitudeMap *cache) {
	_externalAmplitudeCache = cache;
}


void CalculateAmplitudes::setAmplitudeTypes(const TypeSet &types) {
	_amplitudeTypes = types;
}


int CalculateAmplitudes::exec() {
	if ( !process() )
		return QDialog::Rejected;

	if ( _computeSilently && (!_thread || !_thread->isRunning()) )
		return QDialog::Accepted;

	return QDialog::exec();
}


void CalculateAmplitudes::done(int r) {
	if ( !_processors.empty() ) {
		if ( r == Rejected ) {
			if ( QMessageBox::question(this, tr("Cancel"),
			                           tr("Do you really want to cancel?"),
			                           QMessageBox::Yes | QMessageBox::No) == QMessageBox::No )
				return;
		}
		else {
			if ( QMessageBox::question(this, tr("OK"),
			                           tr("There are pending records to compute missing amplitudes.\n"
			                              "Do you really want to cancel and use all available results?"),
			                           QMessageBox::Yes | QMessageBox::No) == QMessageBox::No )
				return;
		}
	}

	closeAcquisition();

	if ( r == Accepted ) {
		QStringList types;
		for ( const auto &type : _amplitudeTypes )
			types.append(type.c_str());
		announceToScreenReader(this, 
			QString("Computing amplitudes with configuration: %1 types, %2 rows")
				.arg(types.join(", "))
				.arg(_ui.table->rowCount())
		);
	}

	QDialog::done(r);
}


void CalculateAmplitudes::closeAcquisition() {
	if ( _thread ) {
		_thread->stop(true);
		delete _thread;
		_thread = nullptr;
	}
}


void CalculateAmplitudes::checkPriority(const AmplitudeEntry &newAmp) {
	iterator_range itp;
	itp = _amplitudes.equal_range(newAmp.first->pickID());
	for ( iterator it = itp.first; it != itp.second; ++it ) {
		if ( it->second.first->type() != newAmp.first->type() ) continue;

		DataModel::EvaluationMode cm = DataModel::AUTOMATIC;
		DataModel::EvaluationMode rm = DataModel::AUTOMATIC;

		try { cm = newAmp.first->evaluationMode(); }
		catch ( ... ) {}

		try { rm = it->second.first->evaluationMode(); }
		catch ( ... ) {}

		// Different evaluationMode: prefer MANUAL solutions
		if ( cm != rm ) {
			if ( cm == DataModel::MANUAL ) {
				it->second = newAmp;
				return;
			}
		}

		try {
			// Candidate is more recent than reference: prefer it
			if ( newAmp.first->creationInfo().creationTime() >
			     it->second.first->creationInfo().creationTime() ) {
				it->second = newAmp;
				return;
			}
		}
		catch ( ... ) {}
	}
}


namespace {

struct PickStreamEntry {
	PickCPtr        pick;
	double          dist;
	SensorLocation *loc;
	bool            used{false};
};

}


bool CalculateAmplitudes::process() {
	//_ui.btnOK->setEnabled(false);

	_processors.clear();
	_ui.table->setRowCount(0);
	_rows.clear();

	if ( !_origin || (_recomputeAmplitudes && !_thread) ) {
		return false;
	}

	if ( _amplitudeTypes.empty() ) {
		return false;
	}

	std::map<std::string, bool> considerUnusedArrivals;

	for ( const auto &type : _amplitudeTypes ) {
		bool consider = false;
		try {
			consider = SCApp->configGetBool(
				fmt::format("amplitudes.{}.considerUnusedArrivals", type)
			);
		}
		catch ( ... ) {}
		considerUnusedArrivals[type] = consider;
		SEISCOMP_DEBUG("%s: consider unused arrivals = %s", type, consider ? "true" : "false");
	}

	_timeWindow = Core::TimeWindow();

	/*
	TypeSet wantedAmpTypes;

	wantedAmpTypes.insert("MLv");
	wantedAmpTypes.insert("mb");
	wantedAmpTypes.insert("mB");
	wantedAmpTypes.insert("Mwp");

	try {
		vector<string> amps = SCApp->configGetStrings("amplitudes");
		wantedAmpTypes.clear();
		wantedAmpTypes.insert(amps.begin(), amps.end());
	}
	catch (...) {}
	*/

	QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));

	if ( _thread ) {
		_thread->connect();
	}

	// Typedef a pickmap that maps a streamcode to a pick
	using PickStreamMap = map<string, PickStreamEntry>;

	// This map is needed to find the earliest P pick of
	// a certain stream
	PickStreamMap pickStreamMap;

	for ( size_t i = 0; i < _origin->arrivalCount(); ++i ) {
		Arrival *arr = _origin->arrival(i);

		double weight = 1.;
		try { weight = arr->weight(); }
		catch (Seiscomp::Core::ValueException &) {}

		if ( Util::getShortPhaseName(arr->phase().code()) != 'P' ) {
			continue;
		}

		auto pick = Pick::Find(arr->pickID());
		if ( !pick ) {
			//cerr << " - Skipping arrival " << i << " -> no pick found" << endl;
			continue;
		}

		double dist = -1;
		DataModel::SensorLocation *loc = nullptr;
		loc = Client::Inventory::Instance()->getSensorLocation(pick);

		try {
			dist = arr->distance();
		}
		catch ( Core::ValueError & ) {
			try {
				double azi1, azi2;

				if ( loc ) {
					Math::Geo::delazi_wgs84(loc->latitude(), loc->longitude(),
					                        _origin->latitude(), _origin->longitude(),
					                        &dist, &azi1, &azi2);
				}
			}
			catch ( Core::GeneralException &e ) {}
		}


		DataModel::WaveformStreamID wfid = pick->waveformID();
		// Strip the component code because every AmplitudeProcessor
		// will use its own component to pick the amplitude on
		wfid.setChannelCode(wfid.channelCode().substr(0,2));

		string streamID = waveformIDToStdString(wfid);
		auto &e = pickStreamMap[streamID];

		// When there is already a pick registered for this stream which has
		// been picked earlier, ignore the current pick
		if ( e.pick && e.pick->time().value() < pick->time().value() ) {
			continue;
		}

		e.pick = pick;
		e.dist = dist;
		e.loc = loc;
		if ( !e.used ) {
			e.used = weight >= 0.5;
		}
	}

	for ( const auto &[streamID, e] : pickStreamMap ) {
		PickCPtr pick = e.pick;
		SensorLocation *loc = e.loc;
		double dist = e.dist;

		_ui.comboFilterType->clear();
		_ui.comboFilterType->addItem("- Any -");
		for ( const auto &type : _amplitudeTypes ) {
			_ui.comboFilterType->addItem(type.c_str());
		}

		if ( _recomputeAmplitudes ) {
			for ( const auto &type : _amplitudeTypes ) {
				if ( !e.used && !considerUnusedArrivals[type] ) {
					continue;
				}

				addProcessor(type, pick.get(), loc, dist);
			}
		}
		else {
			string streamID = waveformIDToStdString(pick->waveformID());
			TypeSet usedTypes;

			if ( !_amplitudes.empty() ) {
				auto itp = _amplitudes.equal_range(pick->publicID());

				for ( iterator it = itp.first; it != itp.second; ) {
					AmplitudePtr amp = it->second.first;

					// The amplitude type is not one of the wanted types
					if ( _amplitudeTypes.find(amp->type()) == _amplitudeTypes.end() ) {
						++it;
						continue;
					}

					// Station is disabled, check if amplitude type is overriden
					if ( !e.used ) {
						if ( auto ait = considerUnusedArrivals.find(amp->type());
						     ait == considerUnusedArrivals.end() || !ait->second ) {
							++it;
							continue;
						}
					}

					// Already has an amplitude of this type processed
					if ( usedTypes.find(amp->type()) != usedTypes.end() ) {
						++it;
						continue;
					}

					usedTypes.insert(amp->type());

					int row = addProcessingRow(waveformIDToStdString(amp->waveformID()), amp->type());
					setMessage(row, "read from cache");
					setValue(row, amp->amplitude().value());

					++it;
				}
			}

			bool foundAmplitudes = false;
			if ( _externalAmplitudeCache ) {
				auto itp = _externalAmplitudeCache->equal_range(pick->publicID());

				for ( auto ita = itp.first; ita != itp.second; ++ita ) {
					AmplitudePtr amp = ita->second.first;

					// The amplitude type is not one of the wanted types
					if ( _amplitudeTypes.find(amp->type()) == _amplitudeTypes.end() ) {
						continue;
					}

					// Station is disabled, check if amplitude type is overriden
					if ( !e.used ) {
						if ( auto ait = considerUnusedArrivals.find(amp->type());
						     ait == considerUnusedArrivals.end() || !ait->second ) {
							continue;
						}
					}

					// Already has an amplitude of this type processed
					if ( usedTypes.find(amp->type()) != usedTypes.end() ) {
						checkPriority(ita->second);
						continue;
					}

					usedTypes.insert(amp->type());

					int row = addProcessingRow(waveformIDToStdString(amp->waveformID()), amp->type());
					setMessage(row, "read from cache");
					setValue(row, amp->amplitude().value());

					_amplitudes.insert(PickAmplitudeMap::value_type(ita->first, ita->second));
				}
			}

			if ( _query && !foundAmplitudes ) {
				auto it = _query->getAmplitudesForPick(pick->publicID());
				for ( ; *it; ++it ) {
					AmplitudePtr amp = Amplitude::Cast(*it);
					if ( !amp ) {
						continue;
					}

					foundAmplitudes = true;

					// The amplitude type is not one of the wanted types
					if ( _amplitudeTypes.find(amp->type()) == _amplitudeTypes.end() ) {
						continue;
					}

					// Station is disabled, check if amplitude type is overriden
					if ( !e.used ) {
						if ( auto ait = considerUnusedArrivals.find(amp->type());
						     ait == considerUnusedArrivals.end() || !ait->second ) {
							continue;
						}
					}

					// Already has an amplitude of this type processed
					if ( usedTypes.find(amp->type()) != usedTypes.end() ) {
						checkPriority(AmplitudeEntry(amp, false));
						continue;
					}

					usedTypes.insert(amp->type());

					int row = addProcessingRow(waveformIDToStdString(amp->waveformID()), amp->type());
					setMessage(row, "read from database");
					setValue(row, amp->amplitude().value());
					_amplitudes.insert(PickAmplitudeMap::value_type(pick->publicID(), AmplitudeEntry(amp, false)));
				}
			}

			if ( !foundAmplitudes ) {
				EventParameters *ep = EventParameters::Cast(PublicObject::Find("EventParameters"));
				if ( ep ) {
					for ( size_t i = 0; i < ep->amplitudeCount(); ++i ) {
						Amplitude *amp = ep->amplitude(i);
						if ( amp->pickID() != pick->publicID() ) {
							continue;
						}

						// The amplitude type is not one of the wanted types
						if ( _amplitudeTypes.find(amp->type()) == _amplitudeTypes.end() ) {
							continue;
						}

						// Station is disabled, check if amplitude type is overriden
						if ( !e.used ) {
							if ( auto ait = considerUnusedArrivals.find(amp->type());
							     ait == considerUnusedArrivals.end() || !ait->second ) {
								continue;
							}
						}

						// Already has an amplitude of this type processed
						if ( usedTypes.find(amp->type()) != usedTypes.end() ) {
							checkPriority(AmplitudeEntry(amp, false));
							continue;
						}

						usedTypes.insert(amp->type());

						int row = addProcessingRow(waveformIDToStdString(amp->waveformID()), amp->type());
						setMessage(row, "read from memory");
						setValue(row, amp->amplitude().value());
						_amplitudes.insert(PickAmplitudeMap::value_type(pick->publicID(), AmplitudeEntry(amp, false)));
					}
				}
			}

			TypeSet remainingTypes;
			set_difference(_amplitudeTypes.begin(), _amplitudeTypes.end(),
			               usedTypes.begin(), usedTypes.end(),
			               inserter(remainingTypes, remainingTypes.begin()));

			for ( const auto &type : remainingTypes ) {
				if ( !e.used ) {
					if ( auto ait = considerUnusedArrivals.find(type);
					     ait == considerUnusedArrivals.end() || !ait->second ) {
						continue;
					}
				}

				if ( _thread ) {
					addProcessor(type, pick.get(), loc, dist);
				}
				else {
					int row = addProcessingRow(streamID, type);
					setError(row, "missing");
				}
			}
		}
	}

	_ui.table->resizeColumnsToContents();
	_ui.table->resizeRowsToContents();

	updateTitle();

	if ( _thread ) {
		if ( _timeWindow ) {
			_thread->setTimeWindow(_timeWindow);
			_thread->start();
		}
		else {

		}
	}

	QApplication::restoreOverrideCursor();

	return true;
}


void CalculateAmplitudes::addProcessor(
	const string &type,
	const DataModel::Pick *pick,
	const DataModel::SensorLocation *loc,
	double dist) {

	AmplitudeProcessorPtr proc = nullptr;

	int row;

	proc = AmplitudeProcessorFactory::Create(type.c_str());
	if ( !proc ) {
		row = addProcessingRow(waveformIDToStdString(pick->waveformID()), type);
		setError(row, "no processor");
		return;
	}

	proc->setTrigger(pick->time().value());

	Util::KeyValues *keys = nullptr;
	std::string stationID = pick->waveformID().networkCode() + "." +
	                        pick->waveformID().stationCode();
	ParameterMap::iterator it = _parameters.find(stationID);
	if ( it != _parameters.end() )
		keys = it->second.get();
	else if ( SCApp->configModule() != nullptr ) {
		for ( size_t i = 0; i < SCApp->configModule()->configStationCount(); ++i ) {
			ConfigStation *station = SCApp->configModule()->configStation(i);

			if ( station->networkCode() != pick->waveformID().networkCode() ) continue;
			if ( station->stationCode() != pick->waveformID().stationCode() ) continue;

			Setup *setup = findSetup(station, SCApp->name());
			if ( setup ) {
				ParameterSet *ps = ParameterSet::Find(setup->parameterSetID());
				if ( !ps ) continue;

				Util::KeyValuesPtr keys_ = new Util::KeyValues;
				keys_->init(ps);
				_parameters[stationID] = keys_;
				keys = keys_.get();
			}
		}
	}

	proc->setReferencingPickID(pick->publicID());
	proc->setPublishFunction(bind(&CalculateAmplitudes::emitAmplitude, this, placeholders::_1, placeholders::_2));

	switch ( proc->usedComponent() ) {
		case AmplitudeProcessor::Vertical:
			addProcessor(proc.get(), pick, WaveformProcessor::VerticalComponent);
			break;
		case AmplitudeProcessor::FirstHorizontal:
			addProcessor(proc.get(), pick, WaveformProcessor::FirstHorizontalComponent);
			break;
		case AmplitudeProcessor::SecondHorizontal:
			addProcessor(proc.get(), pick, WaveformProcessor::SecondHorizontalComponent);
			break;
		case AmplitudeProcessor::Horizontal:
			addProcessor(proc.get(), pick, WaveformProcessor::FirstHorizontalComponent);
			addProcessor(proc.get(), pick, WaveformProcessor::SecondHorizontalComponent);
			break;
		case AmplitudeProcessor::Any:
			addProcessor(proc.get(), pick, WaveformProcessor::VerticalComponent);
			addProcessor(proc.get(), pick, WaveformProcessor::FirstHorizontalComponent);
			addProcessor(proc.get(), pick, WaveformProcessor::SecondHorizontalComponent);
			break;
		default:
			row = addProcessingRow(waveformIDToStdString(pick->waveformID()), type);
			setError(row, "unsupported processor component");
			return;
	}

	// If initialization fails, abort
	if ( !proc->setup(
		Settings(
			SCApp->configModuleName(),
			pick->waveformID().networkCode(), pick->waveformID().stationCode(),
			pick->waveformID().locationCode(), pick->waveformID().channelCode().substr(0,2),
			&SCCoreApp->configuration(), keys)) ) {
		pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(proc.get());
		for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
			setError(row_it->second->row(), QString("Setup failed (%1: %2)")
			         .arg(proc->status().toString()).arg(proc->statusValue()));
		return;
	}

	proc->setEnvironment(_origin, loc, pick);

	if ( proc->isFinished() ) {
		pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(proc.get());
		for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
			setInfo(row_it->second->row(), QString("%1 (%2)").arg(proc->status().toString()).arg(proc->statusValue(), 0, 'f', 2));
		return;
	}

	proc->computeTimeWindow();

	if ( proc->isFinished() ) {
		pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(proc.get());
		for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
			setInfo(row_it->second->row(), QString("%1 (%2)").arg(proc->status().toString()).arg(proc->statusValue(), 0, 'f', 2));
		return;
	}

	if ( !proc->safetyTimeWindow() ) {
		pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(proc.get());
		for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
			setError(row_it->second->row(), tr("invalid time window"));
	}
	else {
		switch ( proc->usedComponent() ) {
			case AmplitudeProcessor::Vertical:
				subscribeData(proc.get(), pick, WaveformProcessor::VerticalComponent);
				break;
			case AmplitudeProcessor::FirstHorizontal:
				subscribeData(proc.get(), pick, WaveformProcessor::FirstHorizontalComponent);
				break;
			case AmplitudeProcessor::SecondHorizontal:
				subscribeData(proc.get(), pick, WaveformProcessor::SecondHorizontalComponent);
				break;
			case AmplitudeProcessor::Horizontal:
				subscribeData(proc.get(), pick, WaveformProcessor::FirstHorizontalComponent);
				subscribeData(proc.get(), pick, WaveformProcessor::SecondHorizontalComponent);
				break;
			case AmplitudeProcessor::Any:
				subscribeData(proc.get(), pick, WaveformProcessor::VerticalComponent);
				subscribeData(proc.get(), pick, WaveformProcessor::FirstHorizontalComponent);
				subscribeData(proc.get(), pick, WaveformProcessor::SecondHorizontalComponent);
				break;
			default:
				return;
		}
	}
}


void CalculateAmplitudes::addProcessor(Processing::AmplitudeProcessor *proc,
                                       const DataModel::Pick *pick,
                                       int c) {
	static const char *names[3] = {"vertical", "first horizontal", "second horizontal"};
	char component;
	ThreeComponents tc;

	try {
		tc = Client::Inventory::Instance()->getThreeComponents(pick);
	}
	catch ( ... ) {}

	WaveformStreamID cwid = pick->waveformID();

	if ( tc.comps[ThreeComponents::Component(c)] == nullptr )
		component = '\0';
	else {
		cwid.setChannelCode(tc.comps[ThreeComponents::Component(c)]->code());
		component = *cwid.channelCode().rbegin();
	}

	std::string streamID = waveformIDToStdString(cwid);

	int row = addProcessingRow(streamID, proc->type());

	if ( component == '\0' ) {
		setError(row, QString("no %1 component found").arg(names[c]));
		return;
	}

	StreamMap::iterator it = _streams.find(streamID);
	if ( it != _streams.end() )
		proc->streamConfig((WaveformProcessor::Component)c) = *it->second;
	else {
		Processing::StreamPtr stream = new Processing::Stream;
		stream->init(cwid.networkCode(),
		             cwid.stationCode(),
		             cwid.locationCode(),
		             cwid.channelCode(),
		             pick->time().value());
		_streams[streamID] = stream;

		proc->streamConfig((WaveformProcessor::Component)c) = *stream;
	}

	if ( proc->streamConfig((WaveformProcessor::Component)c).gain == 0.0 ) {
		setError(row, "no gain found");
		return;
	}

	if ( proc->status() != WaveformProcessor::WaitingForData ) {
		setError(row, QString("%1 (%2)").arg(proc->status().toString()).arg(proc->statusValue(), 0, 'f', 2));
		return;
	}
	else
		setError(row, proc->status().toString());

	_rows.insert(TableRowMap::value_type(proc, _ui.table->item(row, 0)));
}


void CalculateAmplitudes::subscribeData(Processing::AmplitudeProcessor *proc,
                                        const DataModel::Pick *pick,
                                        int c) {
	if ( proc->streamConfig((WaveformProcessor::Component)c).code().empty() ) {
		SEISCOMP_WARNING("Empty channel code");
		return;
	}

	if ( proc->streamConfig((WaveformProcessor::Component)c).gain == 0.0 ) {
		SEISCOMP_WARNING("Invalid gain");
		return;
	}

	WaveformStreamID cwid = pick->waveformID();
	cwid.setChannelCode(proc->streamConfig((WaveformProcessor::Component)c).code());
	std::string streamID = waveformIDToStdString(cwid);

	pair<ProcessorMap::iterator, bool> handle = _processors.insert(ProcessorMap::value_type(streamID, ProcessorSlot()));
	if ( handle.second )
		_thread->addStream(cwid.networkCode(), cwid.stationCode(), cwid.locationCode(), cwid.channelCode());

	handle.first->second.push_back(proc);

	// Add processors timewindow to global acquisition timewindow
	_timeWindow = _timeWindow | proc->safetyTimeWindow();
}


int CalculateAmplitudes::addProcessingRow(const string &streamID, const string &type) {
	// Insert table row here
	int row = _ui.table->rowCount();

	_ui.table->insertRow(row);
	QTableWidgetItem *itemStream = new QTableWidgetItem(streamID.c_str());
	itemStream->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
	QTableWidgetItem *itemType = new QTableWidgetItem(type.c_str());
	itemType->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

	QTableWidgetItem *itemState = new StateItem;
	itemState->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
	itemState->setData(Qt::UserRole, StatePending);

	_ui.table->setItem(row, 0, itemStream);
	_ui.table->setItem(row, 1, itemType);
	_ui.table->setItem(row, 3, itemState);

	scheduleResort();

	return row;
}


void CalculateAmplitudes::scheduleResort() {
	if ( _resortScheduled || _ui.table->horizontalHeader()->sortIndicatorSection() != 3 ) {
		return;
	}

	_resortScheduled = true;
	QTimer::singleShot(200, this, [this]() {
		_resortScheduled = false;
		auto *header = _ui.table->horizontalHeader();
		sortTable(header->sortIndicatorSection(), header->sortIndicatorOrder());
	});
}


CalculateAmplitudes::iterator CalculateAmplitudes::begin() {
	return _amplitudes.begin();
}


CalculateAmplitudes::iterator CalculateAmplitudes::end() {
	return _amplitudes.end();
}


CalculateAmplitudes::iterator_range
CalculateAmplitudes::pickAmplitudes(const std::string &pickID) {
	return _amplitudes.equal_range(pickID);
}


CalculateAmplitudes::iterator
CalculateAmplitudes::amplitude(const std::string &amplitudeID) {
	for ( iterator it = _amplitudes.begin(); it != _amplitudes.end(); ++it ) {
		if ( it->second.first->publicID() == amplitudeID )
			return it;
	}

	return _amplitudes.end();
}


bool CalculateAmplitudes::isNewlyCreated(const iterator &it) const {
	return it->second.second;
}


DataModel::AmplitudePtr
CalculateAmplitudes::amplitude(const iterator &it) const {
	return it->second.first;
}


void CalculateAmplitudes::setState(iterator it, bool e) {
	it->second.second = e;
}


void CalculateAmplitudes::setSilentMode(bool f) {
	_computeSilently = f;
}


void CalculateAmplitudes::emitAmplitude(const AmplitudeProcessor *proc,
                                        const Processing::AmplitudeProcessor::Result &res) {
	AmplitudePtr amp = Amplitude::Create();
	amp->setAmplitude(
		RealQuantity(
			res.amplitude.value, Core::None,
			res.amplitude.lowerUncertainty, res.amplitude.upperUncertainty,
			Core::None
		)
	);
	amp->setCreationInfo(SCApp->generateCreationInfo());
	if ( res.period > 0 ) {
		amp->setPeriod(RealQuantity(res.period));
	}
	if ( res.snr >= 0 ) {
		amp->setSnr(res.snr);
	}
	amp->setType(proc->type());
	amp->setTimeWindow(
		TimeWindow(res.time.reference, res.time.begin, res.time.end)
	);

	if ( res.component >= 0 &&
	     res.component <= Processing::WaveformProcessor::SecondHorizontal )
		amp->setWaveformID(
			WaveformStreamID(
				res.record->networkCode(), res.record->stationCode(),
				res.record->locationCode(), proc->streamConfig((Processing::WaveformProcessor::Component)res.component).code(), ""
			)
		);
	else
		amp->setWaveformID(
			WaveformStreamID(
				res.record->networkCode(), res.record->stationCode(),
				res.record->locationCode(), res.record->channelCode().substr(0,2), ""
			)
		);

	amp->setPickID(proc->referencingPickID());
	proc->finalizeAmplitude(amp.get());

	TableRowMap::const_iterator it = _rows.find(proc);
	if ( it != _rows.end() )
		setValue(it->second->row(), res.amplitude.value);

	_amplitudes.insert(PickAmplitudeMap::value_type(proc->referencingPickID(), AmplitudeEntry(amp, true)));
}


void CalculateAmplitudes::setValue(int row, double value) {
	QTableWidgetItem *itemValue = _ui.table->item(row, 2);
	if ( itemValue == nullptr ) {
		itemValue = new ValueItem;
		itemValue->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
		itemValue->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		_ui.table->setItem(row, 2, itemValue);
	}

	itemValue->setText(QString::number(value));
	itemValue->setData(Qt::UserRole, value);
}


void CalculateAmplitudes::receivedRecord(Seiscomp::Record *rec) {
	Seiscomp::RecordPtr tmp(rec);

	ProcessorMap::iterator slot_it = _processors.find(rec->streamID());
	if ( slot_it == _processors.end() ) return;

	for ( ProcessorSlot::iterator it = slot_it->second.begin(); it != slot_it->second.end(); ) {
		(*it)->feed(rec);

		if ( (*it)->status() == WaveformProcessor::InProgress ) {
			pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(it->get());
			for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
				setProgress(row_it->second->row(), (int)(*it)->statusValue());
			++it;
		}
		else if ( (*it)->status() == WaveformProcessor::Finished ) {
			pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(it->get());
			for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
				setProgress(row_it->second->row(), 100);
			it = slot_it->second.erase(it);
		}
		else if ( (*it)->isFinished() ) {
			pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(it->get());
			for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
				setInfo(row_it->second->row(), QString("%1 (%2)").arg((*it)->status().toString()).arg((*it)->statusValue(), 0, 'f', 2));
			it = slot_it->second.erase(it);
		}
		else
			++it;
	}

	if ( slot_it->second.empty() )
		_processors.erase(slot_it);

	updateTitle();
}


void CalculateAmplitudes::updateTitle() {
	size_t unfinished = 0;
	for ( auto it : _rows ) {
		if ( !it.first->isFinished() )
			++unfinished;
	}

	auto done = static_cast<size_t>(_ui.table->rowCount()) - unfinished;
	setWindowTitle(tr("Measure amplitudes: %1 / %2 processors finished")
	               .arg(done).arg(_ui.table->rowCount()));
}


void CalculateAmplitudes::finishedAcquisition() {
	for ( ProcessorMap::iterator slot_it = _processors.begin(); slot_it != _processors.end(); ) {
		for ( ProcessorSlot::iterator it = slot_it->second.begin(); it != slot_it->second.end(); ) {
			if ( (*it)->status() == WaveformProcessor::InProgress ) {
				pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(it->get());
				for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
					setError(row_it->second->row(), QString("incomplete data (%1% ok)").arg((*it)->statusValue(), 0, 'f', 2));
				(*it)->close();
				it = slot_it->second.erase(it);
			}
			else if ( (*it)->status() == WaveformProcessor::WaitingForData ) {
				pair<TableRowMap::iterator, TableRowMap::iterator> itp = _rows.equal_range(it->get());
				for ( TableRowMap::iterator row_it = itp.first; row_it != itp.second; ++row_it )
					setError(row_it->second->row(), "no data");
				(*it)->close();
				it = slot_it->second.erase(it);
			}
			else if ( (*it)->isFinished() ) {
				(*it)->close();
				it = slot_it->second.erase(it);
			}
			else {
				(*it)->close();
				++it;
			}
		}

		if ( slot_it->second.empty() )
			_processors.erase(slot_it++);
		else
			++slot_it;
	}

	//_ui.btnOK->setEnabled(true);
	bool hasErrors = false;
	for ( int i = 0; i < _ui.table->rowCount(); ++i ) {
		if ( _ui.table->cellWidget(i, 3) != nullptr ||
		     _ui.table->item(i, 3)->data(Qt::UserRole) == 1 )
			hasErrors = true;
	}

	if ( !hasErrors || _computeSilently )
		accept();
}


void CalculateAmplitudes::setError(int row, QString text) {
	// Remove progress bar if set
	_ui.table->setCellWidget(row, 3, nullptr);

	QTableWidgetItem *itemState = new StateItem(text);
	itemState->setData(Qt::ForegroundRole, QVariant::fromValue(QColor(Qt::red)));
	// Signal an error state
	itemState->setData(Qt::UserRole, StateError);
	itemState->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
	_ui.table->setItem(row, 3, itemState);
	filterView(row,1);
	scheduleResort();
}


void CalculateAmplitudes::setInfo(int row, QString text) {
	// Remove progress bar if set
	_ui.table->setCellWidget(row, 3, nullptr);

	QTableWidgetItem *itemState = new StateItem(text);
	itemState->setData(Qt::ForegroundRole, QVariant::fromValue(palette().color(QPalette::Highlight)));
	// Signal an info state
	itemState->setData(Qt::UserRole, StateInfo);
	itemState->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
	_ui.table->setItem(row, 3, itemState);
	filterView(row,1);
	scheduleResort();
}


void CalculateAmplitudes::setMessage(int row, QString text) {
	_ui.table->setCellWidget(row, 3, nullptr);

	QTableWidgetItem *itemState = new StateItem(text);
	itemState->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
	// Signal an non error state
	itemState->setData(Qt::UserRole, StateSuccess);
	_ui.table->setItem(row, 3, itemState);
	_ui.table->showRow(row);
	filterView(row,1);
	scheduleResort();
}


void CalculateAmplitudes::setProgress(int row, int progress) {
	QTableWidgetItem *itemState = _ui.table->item(row, 3);
	if ( !itemState || itemState->data(Qt::UserRole).toInt() != StateProgress ) {
		itemState = new StateItem;
		itemState->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
		itemState->setData(Qt::UserRole, StateProgress);
		_ui.table->setItem(row, 3, itemState);
	}
	itemState->setData(Qt::UserRole + 1, progress);

	QProgressBar *progressBar = static_cast<QProgressBar*>(_ui.table->cellWidget(row, 3));
	if ( !progressBar ) {
		progressBar = new QProgressBar;
		progressBar->setVisible(false);
		progressBar->setRange(0, 100);
		progressBar->setAlignment(Qt::AlignHCenter);
		QPalette pal = progressBar->palette();
		pal.setColor(QPalette::Highlight, Qt::darkGreen);
		progressBar->setPalette(pal);

		_ui.table->setCellWidget(row, 3, progressBar);
		_ui.table->update();
	}

	progressBar->setValue(progress);
	filterView(row, 1);
	scheduleResort();
}


void CalculateAmplitudes::filterStateChanged(int index) {
	filterView();
	announceToScreenReader(this, 
		QString("Filter state changed to: %1")
			.arg(_ui.comboFilterState->itemText(index))
	);
}


void CalculateAmplitudes::filterTypeChanged(int index) {
	filterView();
	announceToScreenReader(this, 
		QString("Filter type changed to: %1")
			.arg(_ui.comboFilterType->itemText(index))
	);
}


void CalculateAmplitudes::sortTable(int column, Qt::SortOrder order) {
	_ui.table->sortItems(column, order);

	int top = 0;
	for ( int row = 0; row < _ui.table->rowCount(); ++row ) {
		if ( !isPending(_ui.table, row) ) {
			continue;
		}

		if ( row != top ) {
			QList<QTableWidgetItem*> items;
			for ( int col = 0; col < _ui.table->columnCount(); ++col ) {
				items.append(_ui.table->takeItem(row, col));
			}

			_ui.table->removeRow(row);
			_ui.table->insertRow(top);

			for ( int col = 0; col < items.size(); ++col ) {
				if ( items[col] ) {
					_ui.table->setItem(top, col, items[col]);
				}
			}
		}

		++top;
	}

	filterView();
}


void CalculateAmplitudes::filterView(int startRow, int cnt) {
	bool showSuccess = _ui.comboFilterState->currentIndex() == 1;
	bool showErrors = _ui.comboFilterState->currentIndex() == 2;
	bool showProgress = _ui.comboFilterState->currentIndex() == 3;

	QString type = _ui.comboFilterType->currentIndex() == 0?"":_ui.comboFilterType->currentText();

	int endRow;
	if ( cnt < 0 )
		endRow = _ui.table->rowCount();
	else
		endRow = startRow + cnt;

	for ( int i = startRow; i < endRow; ++i ) {
		bool hide = false;

		if ( showSuccess ) {
			QProgressBar *progressBar = static_cast<QProgressBar*>(_ui.table->cellWidget(i, 3));
			QTableWidgetItem *item = _ui.table->item(i, 3);
			if ( progressBar != nullptr && progressBar->value() < 100 )
				hide = true;
			else if ( item && item->data(Qt::UserRole) == 1 )
				hide = true;
		}

		if ( showErrors ) {
			QTableWidgetItem *item = _ui.table->item(i, 3);
			if ( _ui.table->cellWidget(i, 3) != nullptr ||
				 (item && item->data(Qt::UserRole) != 1) )
				hide = true;
		}

		if ( showProgress ) {
			QProgressBar *progressBar = static_cast<QProgressBar*>(_ui.table->cellWidget(i, 3));
			QTableWidgetItem *item = _ui.table->item(i, 3);
			if ( progressBar == nullptr || progressBar->value() == 100 )
				hide = true;
			else if ( item && item->data(Qt::UserRole) == 1 )
				hide = true;
		}

		if ( isPending(_ui.table, i) ) {
			hide = false;
		}

		if ( !type.isEmpty() ) {
			if ( _ui.table->item(i, 1)->text() != type )
				hide = true;
		}

		if ( hide )
			_ui.table->hideRow(i);
		else
			_ui.table->showRow(i);
	}
}


}

}
