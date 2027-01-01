#include "classeswidget.h"
#include "drawing/classitem.h"

#include <plugins/Event/src/eventplugin.h>
#include <quickevent/core/classdef.h>
#include <qf/core/sql/query.h>
#include <qf/gui/dialogs/messagebox.h>
#include <qf/gui/framework/mainwindow.h>
#include <qf/gui/model/sqltablemodel.h>

#include <yaml-cpp/yaml.h>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFile>
#include <QFormLayout>
#include <QListWidget>
#include <QStandardPaths>

#include <algorithm>
#include <limits>
#include <utility>

namespace {
using drawing::ClassData;
using quickevent::core::ClassDef;
using qf::core::Exception;

struct Regulations
{
	Q_DECLARE_TR_FUNCTIONS(Regulations)
public:
	enum Severity { Off, Warning, Error };
	struct Interval {
		int upToEntries;
		int minutes;
		bool exact;
	};
	Severity missingStart, courseOverlap, firstControlOverlap;
	QStringList requiredClasses, freeStarts;
	QList<Interval> intervals;

	static Regulations load(const QString &path);
	QStringList validate(const QList<ClassData> &classes, const Event::StageConfig &stage, bool mass_start) const;
};

Regulations Regulations::load(const QString &path)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
		QF_EXCEPTION(file.errorString());
	const auto docs = YAML::LoadAll(file.readAll().toStdString());
	if(docs.size() != 1 || !docs.front().IsMap())
		QF_EXCEPTION(tr("Expected one YAML document containing a mapping."));
	const auto &root = docs.front();
	auto checkKeys = [](const YAML::Node &map, QStringList allowed) {
		if(!map.IsMap())
			QF_EXCEPTION(tr("Expected a mapping."));
		for(const auto &item : map) {
			const auto key = QString::fromStdString(item.first.as<std::string>());
			if(!allowed.removeOne(key))
				QF_EXCEPTION(tr("Unknown or duplicate key: %1").arg(key));
		}
	};
	checkKeys(root, {"missingStart", "courseOverlap", "firstControlOverlap", "requiredClasses", "freeStarts", "intervals"});
	auto severity = [&root](const char *key) {
		const auto value = root[key].as<std::string>();
		if(value == "off") return Off;
		if(value == "warning") return Warning;
		if(value == "error") return Error;
		throw Exception(tr("%1 must be off, warning or error.").arg(key));
	};
	auto names = [&root](const char *key) {
		QStringList result;
		if(!root[key].IsSequence())
			QF_EXCEPTION(tr("%1 must be a list.").arg(key));
		for(const auto &item : root[key]) {
			const auto name = QString::fromStdString(item.as<std::string>()).trimmed();
			if(!item.IsScalar() || name.isEmpty() || result.contains(name))
				QF_EXCEPTION(tr("Invalid or duplicate class in %1: %2").arg(key, name));
			result << name;
		}
		return result;
	};
	Regulations r;
	r.missingStart = severity("missingStart");
	r.courseOverlap = severity("courseOverlap");
	r.firstControlOverlap = severity("firstControlOverlap");
	r.requiredClasses = names("requiredClasses");
	r.freeStarts = names("freeStarts");
	const auto bands = root["intervals"];
	if(!bands.IsSequence())
		QF_EXCEPTION(tr("intervals must be a list."));
	int previous = 0;
	for(const auto &band : bands) {
		checkKeys(band, {"upToEntries", "minimum", "exact"});
		const bool exact = band["exact"].IsDefined();
		if(exact == band["minimum"].IsDefined())
			QF_EXCEPTION(tr("Specify either minimum or exact for each interval."));
		const int minutes = band[exact ? "exact" : "minimum"].as<int>();
		const bool last = r.intervals.size() + 1 == int(bands.size());
		const int limit = last ? std::numeric_limits<int>::max() : band["upToEntries"].as<int>();
		if(minutes <= 0 || limit <= previous || (last && band["upToEntries"]))
			QF_EXCEPTION(tr("Use positive intervals and increasing entry limits. Omit the limit only on the last band."));
		r.intervals.append({limit, minutes, exact});
		previous = limit;
	}
	return r;
}

QStringList Regulations::validate(const QList<ClassData> &classes, const Event::StageConfig &stage, bool mass_start) const
{
	QStringList findings;
	auto report = [&findings](Severity level, const QString &message) {
		if(level != Off)
			findings << (level == Error ? tr("Error: %1") : tr("Warning: %1")).arg(message);
	};
	QStringList missing = requiredClasses;
	QList<ClassData> scheduled;
	for(const auto &cd : classes) {
		const QString name = cd.className();
		missing.removeOne(name);
		const auto mode = ClassDef::startModeFromString(cd.value("startMode").toString());
		const int interval = cd.startIntervalMin();
		if(mode == ClassDef::StartMode::Auto) {
			const bool free = std::any_of(freeStarts.cbegin(), freeStarts.cend(), [&name](const QString &pattern) {
				return pattern.endsWith('*') ? name.startsWith(pattern.chopped(1)) : name == pattern;
			});
			if(mass_start || free)
				continue;
			if(interval <= 0 && !requiredClasses.contains(name)) {
				if(cd.runsCount() > 0 && (interval != 0 || cd.value("startIntervalMin").isNull()))
					report(Warning, tr("%1: confirm start mode or set an interval.").arg(name));
				continue;
			}
		}
		else if(mode != ClassDef::StartMode::StartList) {
			continue;
		}

		const bool has_start = !cd.value("startTimeMin").isNull();
		if(!has_start)
			report(missingStart, tr("%1: missing start time.").arg(name));
		if(intervals.isEmpty() && interval <= 0)
			report(Warning, tr("%1: missing or non-positive start interval.").arg(name));
		for(const auto &band : intervals) {
			if(cd.runsCount() > band.upToEntries)
				continue;
			if(interval < band.minutes || (band.exact && interval != band.minutes)) {
				const auto actual = cd.value("startIntervalMin").isNull() ? tr("not set") : tr("%1 min").arg(interval);
				const auto expected = band.exact ? tr("exactly %1 min") : tr("at least %1 min");
				report(cd.value("startIntervalMin").isNull() ? Warning : Error,
					tr("%1 (%2 entries): interval %3; expected %4.").arg(name).arg(cd.runsCount()).arg(actual, expected.arg(band.minutes)));
			}
			break;
		}

		if(!has_start || interval <= 0 || cd.runsAndVacantCount(stage.useAllMaps) <= 0 || (courseOverlap == Off && firstControlOverlap == Off))
			continue;
		const auto start = cd.value("startCode").toString();
		if(cd.startSlotIndex() >= 0 && stage.drawingConfig.startSlotConfig(cd.startSlotIndex(), start).ignoreClassClashCheck)
			continue;
		if(!cd.courseId()) {
			report(Warning, tr("%1: no course; cannot check overlaps.").arg(name));
			continue;
		}
		if(firstControlOverlap != Off && !cd.firstCode())
			report(Warning, tr("%1: cannot check first control.").arg(name));
		for(const auto &other : std::as_const(scheduled)) {
			if(other.value("startCode").toString() != start)
				continue;
			const auto clash = cd.clashWith(other, stage.useAllMaps);
			if(clash == ClassData::ClashType::CourseOverlap)
				report(courseOverlap, tr("%1 and %2 overlap on the same course.").arg(other.className(), name));
			else if(clash == ClassData::ClashType::RunnersOverlap && cd.firstCode())
				report(firstControlOverlap, tr("%1 and %2 start simultaneously to first control %3.").arg(other.className(), name).arg(cd.firstCode()));
		}
		scheduled << cd;
	}
	for(const auto &name : missing)
		report(Error, tr("Missing required class: %1").arg(name));
	return findings;
}

QStringList regulationFiles(const QDir &user)
{
	const QDir bundled(QCoreApplication::applicationDirPath() + "/regulations");
	const QStringList filters{"*.yaml", "*.yml"};
	if(!user.mkpath("."))
		QF_EXCEPTION(ClassesWidget::tr("Cannot create %1").arg(user.path()));
	// Portable builds and users other than the installer account need a first copy.
	QDirIterator source(bundled.path(), filters, QDir::Files, QDirIterator::Subdirectories);
	while(source.hasNext()) {
		const auto path = source.next();
		const auto destination = user.filePath(bundled.relativeFilePath(path));
		if(!QFile::exists(destination)) {
			QFile file(path);
			if(!user.mkpath(QFileInfo(destination).absolutePath()) || !file.copy(destination))
				QF_EXCEPTION(ClassesWidget::tr("Cannot copy %1: %2").arg(destination, file.errorString()));
		}
	}
	QStringList files;
	QDirIterator it(user.path(), filters, QDir::Files, QDirIterator::Subdirectories);
	while(it.hasNext())
		files << user.relativeFilePath(it.next());
	files.sort();
	if(files.removeOne("default.yaml"))
		files.prepend("default.yaml");
	return files;
}
}

void ClassesWidget::validateClasses()
{
	const auto *event = qf::gui::framework::getPlugin<Event::EventPlugin>();
	if(!event->isEventOpen()) {
		qf::gui::dialogs::MessageBox::showWarning(this, tr("Open an event first."));
		return;
	}
	const int stage_id = selectedStageId();
	const auto stage = event->stageConfig(stage_id);
	const bool mass_start = event->eventConfig().disciplineId == static_cast<int>(Event::EventConfig::Discipline::MassStart);
	const QDir user(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/regulations");
	QDialog dialog(this);
	dialog.setWindowTitle(tr("Validate classes - E%1").arg(stage_id));
	auto *layout = new QFormLayout(&dialog);
	auto *files = new QComboBox(&dialog);
	layout->addRow(tr("Competition:"), files);
	auto *results = new QListWidget(&dialog);
	results->setWordWrap(true);
	layout->addRow(results);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addRow(buttons);

	QList<ClassData> classes;
	try {
		files->addItems(regulationFiles(user));
		if(!files->count())
			QF_EXCEPTION(tr("No regulations found in %1.").arg(user.path()));
		QHash<int, int> starts, controls;
		qf::core::sql::Query q;
		q.exec("SELECT cc.courseId, cc.position, codes.code FROM coursecodes cc "
			"JOIN codes ON codes.id=cc.codeId WHERE cc.position IN (0,1)", Exception::Throw);
		while(q.next()) {
			auto &codes = q.value(1).toInt() == 0 ? starts : controls;
			codes.insert(q.value(0).toInt(), q.value(2).toInt());
		}
		// Use the Classes model, including edits and rows not yet in the layout.
		for(int i = 0; i < m_classesModel->rowCount(); ++i) {
			ClassData cd(m_classesModel->values(i));
			cd.setClassName(cd.value("name").toString());
			cd.setStartSlotIndex(m_classesModel->tableRow(i).value("classdefs.startSlotIndex").toInt());
			cd.setFirstCode(controls.value(cd.courseId()));
			if(starts.contains(cd.courseId()))
				cd.insert("startCode", starts.value(cd.courseId()));
			classes << cd;
		}
	}
	catch(const Exception &e) {
		qf::gui::dialogs::MessageBox::showException(this, e);
		return;
	}
	auto validate = [&]() {
		results->clear();
		try {
			const auto rules = Regulations::load(user.filePath(files->currentText()));
			results->addItems(rules.validate(classes, stage, mass_start));
			if(!results->count())
				results->addItem(tr("No errors or warnings."));
		}
		catch(const YAML::Exception &e) {
			results->addItem(tr("Invalid regulations: %1").arg(QString::fromUtf8(e.what())));
		}
		catch(const Exception &e) {
			results->addItem(tr("Cannot load regulations: %1").arg(e.message()));
		}
	};
	connect(files, &QComboBox::currentIndexChanged, &dialog, validate);
	validate();
	dialog.resize(640, 420);
	dialog.exec();
}
