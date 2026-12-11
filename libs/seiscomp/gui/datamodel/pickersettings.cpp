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


#include <seiscomp/gui/core/icon.h>
#include <seiscomp/gui/core/utils.h>
#include <seiscomp/gui/datamodel/pickersettings.h>
#include <seiscomp/math/filter.h>
#include <QHeaderView>
#include <QLineEdit>
#include <QStyledItemDelegate>

#include <memory>
#include <string>


namespace Seiscomp {
namespace Gui {


namespace {


bool validateFilter(const QString &filter, QString *error) {
	if ( filter.trimmed().isEmpty() ) {
		if ( error ) {
			*error = QObject::tr("The filter is empty");
		}
		return false;
	}

	std::string strError;
	std::unique_ptr<Math::Filtering::InPlaceFilter<double>> f(
		Math::Filtering::InPlaceFilter<double>::Create(filter.toStdString(), &strError)
	);

	if ( !f ) {
		if ( error ) {
			*error = strError.empty() ? QObject::tr("Syntax error") : QString(strError.c_str());
		}
		return false;
	}

	return true;
}


class FilterValidator : public QValidator {
	public:
		FilterValidator(QLineEdit *target)
		: QValidator(target)
		, _target(target) {}

	public:
		State validate(QString &input, int &) const override {
			QPalette p = _target->palette();
			if ( !validateFilter(input, nullptr) ) {
				p.setColor(QPalette::Text, Qt::red);
			}
			else {
				p.setColor(QPalette::Text, {});
			}
			_target->setPalette(p);
			return Acceptable;
		}

	private:
		QLineEdit *_target;
};


class FilterModel : public QAbstractListModel {
	public:
		using FilterEntry = QPair<QString, QString>;
		using FilterList = QVector<FilterEntry>;

		FilterModel(FilterList &data, QObject *parent = 0)
		: QAbstractListModel(parent), _data(data) {}

		int columnCount(const QModelIndex &parent = QModelIndex()) const {
			return 2;
		}

		int rowCount(const QModelIndex &parent = QModelIndex()) const {
			return _data.count();
		}

		QVariant headerData(int section, Qt::Orientation orientation,
		                    int role = Qt::DisplayRole) const {
			if ( role != Qt::DisplayRole )
				return {};

			if ( orientation == Qt::Horizontal ) {
				switch ( section ) {
					case 0:
						return "Name";
					case 1:
						return "Filter";
					default:
						return {};
				}
			}
			else
				return section;
		}

		Qt::ItemFlags flags(const QModelIndex &index) const {
			if ( !index.isValid() )
				return Qt::ItemIsEnabled;

			return QAbstractItemModel::flags(index) | Qt::ItemIsEditable;
		}

		QVariant data(const QModelIndex &index, int role) const {
			if ( !index.isValid() ) {
				return {};
			}

			if ( index.row() >= _data.size() ) {
				return {};
			}

			if ( role == Qt::DisplayRole || role == Qt::EditRole ) {
				switch ( index.column() ) {
					case 0:
						return _data[index.row()].first;
					case 1:
						return _data[index.row()].second;
				}
			}

			if ( index.column() == 1 && (role == Qt::ForegroundRole || role == Qt::ToolTipRole) ) {
				QString error;
				if ( !validateFilter(_data[index.row()].second, &error) ) {
					if ( role == Qt::ForegroundRole ) {
						return QColor(Qt::red);
					}

					return QObject::tr("Invalid filter: %1").arg(error);
				}
			}

			return {};
		}

		bool setData(const QModelIndex &index, const QVariant &value,
		             int role = Qt::EditRole) {
			if ( index.isValid() && role == Qt::EditRole ) {
				FilterList::value_type v = _data[index.row()];
				switch ( index.column() ) {
					case 0:
						_data[index.row()].first = value.toString();
						break;
					case 1:
						_data[index.row()].second = value.toString();
						break;
					default:
						return false;
				}

				emit dataChanged(index, index);
				return true;
			}
			return false;
		}

		bool insertRows(int position, int rows, const QModelIndex &index = QModelIndex()) {
			beginInsertRows(QModelIndex(), position, position+rows-1);

			for ( int row = 0; row < rows; ++row )
				_data.insert(position, FilterList::value_type());

			endInsertRows();
			return true;
		}

		bool removeRows(int position, int rows, const QModelIndex &index = QModelIndex()) {
			beginRemoveRows(QModelIndex(), position, position+rows-1);

			for ( int row = 0; row < rows; ++row )
				_data.remove(position);

			endRemoveRows();
			return true;
		}

	private:
		FilterList &_data;
};


// Marks an invalid filter string while typing and shows the parser error
class FilterEditDelegate : public QStyledItemDelegate {
	public:
		using QStyledItemDelegate::QStyledItemDelegate;

		QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &,
		                      const QModelIndex &) const override {
			auto edit = new QLineEdit(parent);
			QPalette validPalette = edit->palette();

			QObject::connect(edit, &QLineEdit::textChanged, edit,
			[edit, validPalette](const QString &text) {
				QString error;
				QPalette palette = validPalette;

				if ( validateFilter(text, &error) ) {
					edit->setToolTip(QString());
				}
				else {
					palette.setColor(QPalette::Text, Qt::red);
					edit->setToolTip(QObject::tr("Invalid filter: %1").arg(error));
				}

				edit->setPalette(palette);
			});

			return edit;
		}
};

}


PickerSettings::PickerSettings(const OriginLocatorView::Config &c1,
                               const PickerView::Config &c2,
                               const AmplitudeView::Config &c3,
                               QWidget *parent, Qt::WindowFlags f)
: QDialog(parent, f) {
	_ui.setupUi(this);

	_locatorConfig = c1;
	_pickerConfig = c2;
	_amplitudeConfig = c3;

	_pickerFilterModel = new FilterModel(_pickerConfig.filters, this);
	_ui.tableFilter->setModel(_pickerFilterModel);
	_ui.tableFilter->horizontalHeader()->setStretchLastSection(true);
	_ui.tableFilter->setItemDelegateForColumn(1, new FilterEditDelegate(this));

	_amplitudeFilterModel = new FilterModel(_amplitudeConfig.filters, this);
	_ui.tableAFilter->setModel(_amplitudeFilterModel);
	_ui.tableAFilter->horizontalHeader()->setStretchLastSection(true);
	_ui.tableAFilter->setItemDelegateForColumn(1, new FilterEditDelegate(this));

	_ui.btnAddPickFilter->setIcon(icon("add"));
	_ui.btnRemovePickFilter->setIcon(icon("remove"));
	_ui.btnMovePickFilterUp->setIcon(icon("up"));
	_ui.btnMovePickFilterDown->setIcon(icon("down"));

	_ui.btnAddAmplitudeFilter->setIcon(icon("add"));
	_ui.btnRemoveAmplitudeFilter->setIcon(icon("remove"));
	_ui.btnMoveAmplitudeFilterUp->setIcon(icon("up"));
	_ui.btnMoveAmplitudeFilterDown->setIcon(icon("down"));

	connect(_ui.slPreOffset, SIGNAL(sliderMoved(int)),
	        this, SLOT(adjustPreTime(int)));

	connect(_ui.preTimeEdit, SIGNAL(timeChanged(const QTime&)),
	        this, SLOT(adjustPreSlider(const QTime&)));

	connect(_ui.slPostOffset, SIGNAL(sliderMoved(int)),
	        this, SLOT(adjustPostTime(int)));

	connect(_ui.postTimeEdit, SIGNAL(timeChanged(const QTime&)),
	        this, SLOT(adjustPostSlider(const QTime&)));

	connect(_ui.slMinimumLength, SIGNAL(sliderMoved(int)),
	        this, SLOT(adjustLength(int)));

	connect(_ui.minimumLengthTimeEdit, SIGNAL(timeChanged(const QTime&)),
	        this, SLOT(adjustLengthSlider(const QTime&)));

	connect(_ui.slWaveformAlignment, SIGNAL(sliderMoved(int)),
	        _ui.waveformAlignmentEdit, SLOT(setValue(int)));
	connect(_ui.waveformAlignmentEdit, SIGNAL(valueChanged(int)),
	        _ui.slWaveformAlignment, SLOT(setValue(int)));

	connect(_ui.minimumLengthTimeEdit, SIGNAL(timeChanged(const QTime&)),
	        this, SLOT(adjustLengthSlider(const QTime&)));


	connect(_ui.slAmplitudePreOffset, SIGNAL(sliderMoved(int)),
	        this, SLOT(adjustAmplitudePreTime(int)));

	connect(_ui.preAmplitudeTimeEdit, SIGNAL(timeChanged(const QTime&)),
	        this, SLOT(adjustAmplitudePreSlider(const QTime&)));

	connect(_ui.slAmplitudePostOffset, SIGNAL(sliderMoved(int)),
	        this, SLOT(adjustAmplitudePostTime(int)));

	connect(_ui.postAmplitudeTimeEdit, SIGNAL(timeChanged(const QTime&)),
	        this, SLOT(adjustAmplitudePostSlider(const QTime&)));

	connect(_ui.cbRepickerStart, SIGNAL(toggled(bool)),
	        _ui.editRepickerStart, SLOT(setEnabled(bool)));

	connect(_ui.cbRepickerEnd, SIGNAL(toggled(bool)),
	        _ui.editRepickerEnd, SLOT(setEnabled(bool)));

	// Connect pick filter signals/slots
	connect(_ui.btnAddPickFilter, SIGNAL(clicked()),
	        this, SLOT(addPickFilter()));

	connect(_ui.btnRemovePickFilter, SIGNAL(clicked()),
	        this, SLOT(removePickFilter()));

	connect(_ui.btnMovePickFilterUp, SIGNAL(clicked()),
	        this, SLOT(movePickFilterUp()));

	connect(_ui.btnMovePickFilterDown, SIGNAL(clicked()),
	        this, SLOT(movePickFilterDown()));

	// Connect amplitude filter signals/slots
	connect(_ui.btnAddAmplitudeFilter, SIGNAL(clicked()),
	        this, SLOT(addAmplitudeFilter()));

	connect(_ui.btnRemoveAmplitudeFilter, SIGNAL(clicked()),
	        this, SLOT(removeAmplitudeFilter()));

	connect(_ui.btnMoveAmplitudeFilterUp, SIGNAL(clicked()),
	        this, SLOT(moveAmplitudeFilterUp()));

	connect(_ui.btnMoveAmplitudeFilterDown, SIGNAL(clicked()),
	        this, SLOT(moveAmplitudeFilterDown()));

	connect(_ui.saveButton, SIGNAL(clicked()),
	        this, SLOT(save()));

	connect(this, &QDialog::finished, this, [this](int result) {
		if ( result == QDialog::Accepted ) {
			announceToScreenReader(this, tr("Picker settings saved"));
		}
	});

	connect(_ui.slPreOffset, &QSlider::sliderReleased, this, [this]() {
		announceToScreenReader(this, tr("Pre-offset set to %1 minutes")
			.arg(_ui.slPreOffset->value()));
	});
	connect(_ui.slPostOffset, &QSlider::sliderReleased, this, [this]() {
		announceToScreenReader(this, tr("Post-offset set to %1 minutes")
			.arg(_ui.slPostOffset->value()));
	});
	connect(_ui.slAmplitudePreOffset, &QSlider::sliderReleased, this, [this]() {
		announceToScreenReader(this, tr("Amplitude pre-offset set to %1 minutes")
			.arg(_ui.slAmplitudePreOffset->value()));
	});
	connect(_ui.slAmplitudePostOffset, &QSlider::sliderReleased, this, [this]() {
		announceToScreenReader(this, tr("Amplitude post-offset set to %1 minutes")
			.arg(_ui.slAmplitudePostOffset->value()));
	});

	_ui.spinPVel->setValue(_locatorConfig.reductionVelocityP);
	_ui.cbMaplines->setChecked(_locatorConfig.drawMapLines);
	_ui.cbPlotGridlines->setChecked(_locatorConfig.drawGridLines);
	_ui.cbComputeMissingTakeOffAngles->setChecked(_locatorConfig.computeMissingTakeOffAngles);
	_ui.spinAddStationsDistance->setValue(_pickerConfig.defaultAddStationsDistance);
	_ui.cbHideStationsWithoutData->setChecked(_pickerConfig.hideStationsWithoutData);
	_ui.cbHideDisabledStations->setChecked(_pickerConfig.hideDisabledStations);
	_ui.cbIgnoreDisabledStations->setChecked(_pickerConfig.ignoreDisabledStations);

	_ui.cbShowCrossHair->setChecked(_pickerConfig.showCrossHair);
	_ui.cbIgnoreUnconfiguredStations->setChecked(_pickerConfig.ignoreUnconfiguredStations);
	_ui.cbAllComponents->setChecked(_pickerConfig.loadAllComponents);
	_ui.cbLoadAllPicks->setChecked(_pickerConfig.loadAllPicks);
	_ui.cbShowSensorUnits->setChecked(_pickerConfig.showDataInSensorUnit);
	_ui.cbShowArrivalResiduals->setChecked(_pickerConfig.showArrivalResiduals);
	_ui.cbStrongMotion->setChecked(_pickerConfig.loadStrongMotionData);
	_ui.cbLimitStationCount->setChecked(_pickerConfig.limitStations);
	_ui.spinLimitStationCount->setValue(_pickerConfig.limitStationCount);
	_ui.spinLimitStationCount->setEnabled(_ui.cbLimitStationCount->isChecked());
	_ui.cbShowAllComponents->setChecked(_pickerConfig.showAllComponents);
	_ui.maximumDistanceEdit->setValue(_pickerConfig.allComponentsMaximumStationDistance);
	_ui.frameMaximumDistance->setEnabled(_ui.cbShowAllComponents->isChecked());
	_ui.cbRemoveAllAutomaticStationPicks->setChecked(_pickerConfig.removeAutomaticStationPicks);
	_ui.cbRemoveAllAutomaticPicks->setChecked(_pickerConfig.removeAutomaticPicks);

	_ui.cbUsePerStreamTimeWindow->setChecked(_pickerConfig.usePerStreamTimeWindows);
	_ui.preTimeEdit->setDisplayFormat("hh:mm:ss.zzz");
	_ui.preTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(_pickerConfig.preOffset.seconds()).addMSecs(_pickerConfig.preOffset.microseconds() / 1000));
	adjustPreSlider(_ui.preTimeEdit->time());
	_ui.postTimeEdit->setDisplayFormat("hh:mm:ss.zzz");
	_ui.postTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(_pickerConfig.postOffset.seconds()).addMSecs(_pickerConfig.postOffset.microseconds() / 1000));
	adjustPostSlider(_ui.postTimeEdit->time());
	_ui.minimumLengthTimeEdit->setDisplayFormat("hh:mm:ss.zzz");
	_ui.minimumLengthTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(_pickerConfig.minimumTimeWindow.seconds()).addMSecs(_pickerConfig.minimumTimeWindow.microseconds() / 1000));

	_ui.slWaveformAlignment->setValue(_pickerConfig.alignmentPosition*100);
	_ui.waveformAlignmentEdit->setValue(_pickerConfig.alignmentPosition*100);
	_ui.cbInitialAlignment->setEditText(_pickerConfig.initialAlignment);

	_ui.editIntegrationPreFilter->setValidator(new FilterValidator(_ui.editIntegrationPreFilter));
	_ui.editIntegrationPreFilter->setText(_pickerConfig.integrationFilter);
	_ui.checkIntegrationPreFilterOnce->setChecked(_pickerConfig.onlyApplyIntegrationFilterOnce);

	_ui.editRecordSource->setText(_pickerConfig.recordURL);

	_ui.preAmplitudeTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(_amplitudeConfig.preOffset.seconds()));
	adjustAmplitudePreSlider(_ui.preAmplitudeTimeEdit->time());
	_ui.postAmplitudeTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(_amplitudeConfig.postOffset.seconds()));
	adjustAmplitudePostSlider(_ui.postAmplitudeTimeEdit->time());

	QFont font;

	font = _ui.labelRemoveStationPicksInfo->font();
	font.setPointSize(font.pointSize()-1);
	_ui.labelRemoveStationPicksInfo->setFont(font);

	font = _ui.labelRemoveAllPicksInfo->font();
	font.setPointSize(font.pointSize()-1);
	_ui.labelRemoveAllPicksInfo->setFont(font);

	/*
	// Deactivate this feature for now
	_ui.cbLimitStationCount->setVisible(false);
	_ui.spinLimitStationCount->setVisible(false);
	_ui.labelLimitStations->setVisible(false);
	*/

	PickerView::Config::UncertaintyProfiles::iterator it;
	for ( it = _pickerConfig.uncertaintyProfiles.begin();
	      it != _pickerConfig.uncertaintyProfiles.end(); ++it ) {
		_ui.listPickUncertainties->addItem(it.key());
	}
	_ui.listPickUncertainties->setCurrentIndex(0);

	_ui.listPickUncertainties->setEnabled(_ui.listPickUncertainties->count() > 0);
	_ui.labelPickUncertainties->setEnabled(_ui.listPickUncertainties->count() > 0);

	if ( _pickerConfig.repickerSignalStart ) {
		_ui.cbRepickerStart->setChecked(true);
		_ui.editRepickerStart->setValue(*_pickerConfig.repickerSignalStart);
	}

	if ( _pickerConfig.repickerSignalEnd ) {
		_ui.cbRepickerEnd->setChecked(true);
		_ui.editRepickerEnd->setValue(*_pickerConfig.repickerSignalEnd);
	}

	_ui.saveButton->setVisible(false);
}


PickerSettings::~PickerSettings() {}


void PickerSettings::setSaveEnabled(bool e) {
	_ui.saveButton->setVisible(e);
}


void PickerSettings::save() {
	_saveSettings = true;
	accept();
}


int PickerSettings::exec() {
	_saveSettings = false;
	return QDialog::exec();
}


bool PickerSettings::saveSettings() const {
	return _saveSettings;
}


void PickerSettings::adjustPreTime(int value) {
	_ui.preTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(value*60));
}


void PickerSettings::adjustPostTime(int value) {
	_ui.postTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(value*60));
}


void PickerSettings::adjustLength(int value) {
	_ui.minimumLengthTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(value*60));
}


void PickerSettings::adjustPreSlider(const QTime &t) {
	int value = QTime(0, 0, 0, 0).secsTo(t) / 60;
	_ui.slPreOffset->setValue(value);
}


void PickerSettings::adjustPostSlider(const QTime &t) {
	int value = QTime(0, 0, 0, 0).secsTo(t) / 60;
	_ui.slPostOffset->setValue(value);
}


void PickerSettings::adjustLengthSlider(const QTime &t) {
	int value = QTime(0, 0, 0, 0).secsTo(t) / 60;
	_ui.slMinimumLength->setValue(value);
}


void PickerSettings::adjustAmplitudePreTime(int value) {
	_ui.preAmplitudeTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(value*60));
}


void PickerSettings::adjustAmplitudePostTime(int value) {
	_ui.postAmplitudeTimeEdit->setTime(QTime(0, 0, 0, 0).addSecs(value*60));
}


void PickerSettings::adjustAmplitudePreSlider(const QTime &t) {
	int value = QTime(0, 0, 0, 0).secsTo(t) / 60;
	_ui.slAmplitudePreOffset->setValue(value);
}


void PickerSettings::adjustAmplitudePostSlider(const QTime &t) {
	int value = QTime(0, 0, 0, 0).secsTo(t) / 60;
	_ui.slAmplitudePostOffset->setValue(value);
}


void PickerSettings::addPickFilter() {
	_pickerFilterModel->insertRows(_pickerFilterModel->rowCount(), 1);
	_ui.tableFilter->setCurrentIndex(_pickerFilterModel->index(_pickerFilterModel->rowCount()-1, 0));
}


void PickerSettings::removePickFilter() {
	QModelIndex index = _ui.tableFilter->currentIndex();
	if ( !index.isValid() ) {
		return;
	}
	_pickerFilterModel->removeRows(index.row(), 1);
	if ( index.row() >= _pickerFilterModel->rowCount() ) {
		_ui.tableFilter->setCurrentIndex(_pickerFilterModel->index(_pickerFilterModel->rowCount()-1, index.column()));
	}
	else {
		_ui.tableFilter->setCurrentIndex(index);
	}
}


void PickerSettings::movePickFilterUp() {
	QModelIndex index = _ui.tableFilter->currentIndex();
	int row = index.row();
	if ( row > 0 ) {
		PickerView::Config::FilterList::value_type prev = _pickerConfig.filters[row-1];
		PickerView::Config::FilterList::value_type curr = _pickerConfig.filters[row];

		_pickerFilterModel->setData(_pickerFilterModel->index(row-1, 0), curr.first, Qt::EditRole);
		_pickerFilterModel->setData(_pickerFilterModel->index(row-1, 1), curr.second, Qt::EditRole);

		_pickerFilterModel->setData(_pickerFilterModel->index(row, 0), prev.first, Qt::EditRole);
		_pickerFilterModel->setData(_pickerFilterModel->index(row, 1), prev.second, Qt::EditRole);

		_ui.tableFilter->setCurrentIndex(_pickerFilterModel->index(row-1, index.column()));
	}
}


void PickerSettings::movePickFilterDown() {
	QModelIndex index = _ui.tableFilter->currentIndex();
	int row = _ui.tableFilter->currentIndex().row();
	if ( row < _pickerFilterModel->rowCount()-1 ) {
		PickerView::Config::FilterList::value_type next = _pickerConfig.filters[row+1];
		PickerView::Config::FilterList::value_type curr = _pickerConfig.filters[row];

		_pickerFilterModel->setData(_pickerFilterModel->index(row+1, 0), curr.first, Qt::EditRole);
		_pickerFilterModel->setData(_pickerFilterModel->index(row+1, 1), curr.second, Qt::EditRole);

		_pickerFilterModel->setData(_pickerFilterModel->index(row, 0), next.first, Qt::EditRole);
		_pickerFilterModel->setData(_pickerFilterModel->index(row, 1), next.second, Qt::EditRole);

		_ui.tableFilter->setCurrentIndex(_pickerFilterModel->index(row+1, index.column()));
	}
}


void PickerSettings::addAmplitudeFilter() {
	_amplitudeFilterModel->insertRows(_amplitudeFilterModel->rowCount(), 1);
	_ui.tableAFilter->setCurrentIndex(_amplitudeFilterModel->index(_amplitudeFilterModel->rowCount()-1, 0));
}


void PickerSettings::removeAmplitudeFilter() {
	QModelIndex index = _ui.tableAFilter->currentIndex();
	if ( !index.isValid() ) {
		return;
	}
	_amplitudeFilterModel->removeRows(index.row(), 1);
	if ( index.row() >= _amplitudeFilterModel->rowCount() ) {
		_ui.tableAFilter->setCurrentIndex(_amplitudeFilterModel->index(_amplitudeFilterModel->rowCount()-1, index.column()));
	}
	else {
		_ui.tableAFilter->setCurrentIndex(index);
	}
}


void PickerSettings::moveAmplitudeFilterUp() {
	QModelIndex index = _ui.tableAFilter->currentIndex();
	int row = index.row();
	if ( row > 0 ) {
		AmplitudeView::Config::FilterList::value_type prev = _amplitudeConfig.filters[row-1];
		AmplitudeView::Config::FilterList::value_type curr = _amplitudeConfig.filters[row];

		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row-1, 0), curr.first, Qt::EditRole);
		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row-1, 1), curr.second, Qt::EditRole);

		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row, 0), prev.first, Qt::EditRole);
		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row, 1), prev.second, Qt::EditRole);

		_ui.tableAFilter->setCurrentIndex(_amplitudeFilterModel->index(row-1, index.column()));
	}
}


void PickerSettings::moveAmplitudeFilterDown() {
	QModelIndex index = _ui.tableAFilter->currentIndex();
	int row = _ui.tableAFilter->currentIndex().row();
	if ( row < _amplitudeFilterModel->rowCount()-1 ) {
		AmplitudeView::Config::FilterList::value_type next = _amplitudeConfig.filters[row+1];
		AmplitudeView::Config::FilterList::value_type curr = _amplitudeConfig.filters[row];

		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row+1, 0), curr.first, Qt::EditRole);
		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row+1, 1), curr.second, Qt::EditRole);

		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row, 0), next.first, Qt::EditRole);
		_amplitudeFilterModel->setData(_amplitudeFilterModel->index(row, 1), next.second, Qt::EditRole);

		_ui.tableAFilter->setCurrentIndex(_amplitudeFilterModel->index(row+1, index.column()));
	}
}


PickerView::Config PickerSettings::pickerConfig() const {
	_pickerConfig.recordURL = _ui.editRecordSource->text();

	_pickerConfig.showCrossHair = _ui.cbShowCrossHair->isChecked();
	_pickerConfig.ignoreUnconfiguredStations = _ui.cbIgnoreUnconfiguredStations->isChecked();
	_pickerConfig.loadAllComponents = _ui.cbAllComponents->isChecked();
	_pickerConfig.loadAllPicks = _ui.cbLoadAllPicks->isChecked();
	_pickerConfig.showDataInSensorUnit = _ui.cbShowSensorUnits->isChecked();
	_pickerConfig.showArrivalResiduals = _ui.cbShowArrivalResiduals->isChecked();
	_pickerConfig.loadStrongMotionData = _ui.cbStrongMotion->isChecked();
	_pickerConfig.limitStations = _ui.cbLimitStationCount->isChecked();
	_pickerConfig.limitStationCount = _ui.spinLimitStationCount->value();
	_pickerConfig.showAllComponents = _ui.cbShowAllComponents->isChecked();
	_pickerConfig.allComponentsMaximumStationDistance = _ui.maximumDistanceEdit->value();
	_pickerConfig.removeAutomaticStationPicks = _ui.cbRemoveAllAutomaticStationPicks->isChecked();
	_pickerConfig.removeAutomaticPicks = _ui.cbRemoveAllAutomaticPicks->isChecked();

	_pickerConfig.usePerStreamTimeWindows = _ui.cbUsePerStreamTimeWindow->isChecked();
	int msecs = QTime(0, 0, 0, 0).msecsTo(_ui.preTimeEdit->time());
	_pickerConfig.preOffset = Core::TimeSpan(msecs / 1000, (msecs % 1000) * 1000);
	msecs = QTime(0, 0, 0, 0).msecsTo(_ui.postTimeEdit->time());
	_pickerConfig.postOffset = Core::TimeSpan(msecs / 1000, (msecs % 1000) * 1000);
	msecs = QTime(0, 0, 0, 0).msecsTo(_ui.minimumLengthTimeEdit->time());
	_pickerConfig.minimumTimeWindow = Core::TimeSpan(msecs / 1000, (msecs % 1000) * 1000);;

	_pickerConfig.alignmentPosition = _ui.slWaveformAlignment->value()*0.01;
	if ( _pickerConfig.alignmentPosition < 0 ) {
		_pickerConfig.alignmentPosition = 0;
	}
	else if ( _pickerConfig.alignmentPosition > 1 ) {
		_pickerConfig.alignmentPosition = 1;
	}

	_pickerConfig.initialAlignment = _ui.cbInitialAlignment->currentText().trimmed();
	if ( _pickerConfig.initialAlignment.isEmpty() ) {
		_pickerConfig.initialAlignment = "OT";
	}

	_pickerConfig.defaultAddStationsDistance = _ui.spinAddStationsDistance->value();
	_pickerConfig.hideStationsWithoutData = _ui.cbHideStationsWithoutData->isChecked();
	_pickerConfig.hideDisabledStations = _ui.cbHideDisabledStations->isChecked();
	_pickerConfig.ignoreDisabledStations =
	_amplitudeConfig.ignoreDisabledStations = _ui.cbIgnoreDisabledStations->isChecked();

	_pickerConfig.uncertaintyProfile = _ui.listPickUncertainties->currentText();

	if ( _ui.cbRepickerStart->isChecked() ) {
		_pickerConfig.repickerSignalStart = _ui.editRepickerStart->value();
	}
	else {
		_pickerConfig.repickerSignalStart = Core::None;
	}

	if ( _ui.cbRepickerEnd->isChecked() ) {
		_pickerConfig.repickerSignalEnd = _ui.editRepickerEnd->value();
	}
	else {
		_pickerConfig.repickerSignalEnd = Core::None;
	}

	_pickerConfig.integrationFilter = _ui.editIntegrationPreFilter->text();
	_pickerConfig.onlyApplyIntegrationFilterOnce = _ui.checkIntegrationPreFilterOnce->isChecked();

	return _pickerConfig;
}


AmplitudeView::Config PickerSettings::amplitudeConfig() const {
	_amplitudeConfig.recordURL = _ui.editRecordSource->text();
	_amplitudeConfig.preOffset = Core::TimeSpan(QTime(0, 0, 0, 0).secsTo(_ui.preAmplitudeTimeEdit->time()), 0);
	_amplitudeConfig.postOffset = Core::TimeSpan(QTime(0, 0, 0, 0).secsTo(_ui.postAmplitudeTimeEdit->time()), 0);
	_amplitudeConfig.defaultAddStationsDistance = _ui.spinAddStationsDistance->value();
	_amplitudeConfig.hideStationsWithoutData = _ui.cbHideStationsWithoutData->isChecked();
	_amplitudeConfig.loadStrongMotionData = _ui.cbStrongMotion->isChecked();
	return _amplitudeConfig;
}


OriginLocatorView::Config PickerSettings::locatorConfig() const {
	_locatorConfig.reductionVelocityP = _ui.spinPVel->value();
	_locatorConfig.drawMapLines = _ui.cbMaplines->isChecked();
	_locatorConfig.drawGridLines = _ui.cbPlotGridlines->isChecked();
	_locatorConfig.computeMissingTakeOffAngles = _ui.cbComputeMissingTakeOffAngles->isChecked();
	return _locatorConfig;
}


}

}
