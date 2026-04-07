#include "mainwindow.h"

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QBrush>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QHeaderView>
#include <QHash>
#include <QIcon>
#include <QProcess>
#include <QRegularExpression>
#include <QRubberBand>
#include <QSignalBlocker>
#include <QItemSelectionModel>
#include <QMimeData>
#include <QPalette>
#include <QPainter>
#include <QDropEvent>
#include <QPixmap>
#include <QSettings>
#include <QSet>
#include <QSpinBox>
#include <QSizePolicy>
#include <QStandardPaths>
#include <QStyle>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QTimeEdit>
#include <QTextStream>
#include <QUrl>
#include <QVBoxLayout>
#include <QUuid>

#include <algorithm>
#include <functional>
#include <limits>

namespace {
constexpr auto kVigilanteSystemConfigPath = "/etc/vigilante.conf";
constexpr auto kVigilanteSystemBlacklistPath = "/etc/vigilante.blacklist";

// Timer intervals
constexpr int kSyncIntervalMs = 20 * 1000;               // 20s
constexpr int kBackupIntervalMs = 60 * 60 * 1000;         // 1h
constexpr int kWaterIndicatorIntervalMs = 30 * 1000;      // 30s
constexpr int kVigilanteStatusIntervalMs = 60 * 1000;     // 60s
constexpr int kPomodoroTickIntervalMs = 1000;              // 1s

// Single-shot delays
constexpr int kTrayToggleDebounceMs = 80;
constexpr int kAutoSyncDebounceMs = 1200;

QString vigilanteLocalDirPath() {
    return QDir::homePath() + "/.local/share/lembrei-desktop/vigilante";
}

QString vigilanteLocalConfigPath() {
    return vigilanteLocalDirPath() + "/vigilante.conf";
}

QString vigilanteLocalBlacklistPath() {
    return vigilanteLocalDirPath() + "/vigilante.blacklist";
}

QHash<QString, QString> readShellConfigFile(const QString &path) {
    QHash<QString, QString> values;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return values;
    }

    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString rawLine = stream.readLine().trimmed();
        if (rawLine.isEmpty() || rawLine.startsWith('#')) {
            continue;
        }

        const int separatorIndex = rawLine.indexOf('=');
        if (separatorIndex <= 0) {
            continue;
        }

        const QString key = rawLine.left(separatorIndex).trimmed();
        QString value = rawLine.mid(separatorIndex + 1).trimmed();
        if (value.startsWith('"') && value.endsWith('"') && value.size() >= 2) {
            value = value.mid(1, value.size() - 2);
        }
        values.insert(key, value);
    }

    return values;
}

void ensureLocalVigilanteEnvironment() {
    QDir dir;
    dir.mkpath(vigilanteLocalDirPath());

    const QString localBlacklist = vigilanteLocalBlacklistPath();
    if (!QFileInfo::exists(localBlacklist)) {
        if (QFileInfo::exists(kVigilanteSystemBlacklistPath)) {
            QFile::copy(kVigilanteSystemBlacklistPath, localBlacklist);
        } else {
            QFile file(localBlacklist);
            if (file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
                QTextStream stream(&file);
                stream << "# Adicione um processo por linha\n";
            }
        }
    }

    const QString localConfig = vigilanteLocalConfigPath();
    if (!QFileInfo::exists(localConfig)) {
        const QHash<QString, QString> systemConfig = readShellConfigFile(kVigilanteSystemConfigPath);
        QFile file(localConfig);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            QTextStream stream(&file);
            stream << "BLACKLIST=\"" << localBlacklist << "\"\n";
            stream << "ENABLE_DAILY_LIMIT=" << systemConfig.value("ENABLE_DAILY_LIMIT", "1") << "\n";
            stream << "ENABLE_NIGHT_BLOCK=" << systemConfig.value("ENABLE_NIGHT_BLOCK", "1") << "\n";
            stream << "ACTIVE_DAYS=" << systemConfig.value("ACTIVE_DAYS", "1,2,3,4,5") << "\n";
            stream << "LIMITE_MINUTOS=" << systemConfig.value("LIMITE_MINUTOS", "120") << "\n";
            stream << "HORA_PROIBIDA_INICIO=" << systemConfig.value("HORA_PROIBIDA_INICIO", "22") << "\n";
            stream << "MINUTO_PROIBIDO_INICIO=" << systemConfig.value("MINUTO_PROIBIDO_INICIO", "0") << "\n";
            stream << "HORA_PROIBIDA_FIM=" << systemConfig.value("HORA_PROIBIDA_FIM", "7") << "\n";
            stream << "MINUTO_PROIBIDO_FIM=" << systemConfig.value("MINUTO_PROIBIDO_FIM", "0") << "\n";
        }
    }
}

bool queryVigilanteServiceAvailability(QString *detailOut = nullptr) {
    QProcess process;
    process.start("systemctl", {"list-unit-files", "vigilante.timer", "--no-legend", "--no-pager"});

    if (!process.waitForFinished(2000)) {
        if (detailOut) {
            *detailOut = "Não foi possível consultar o systemd neste ambiente.";
        }
        return false;
    }

    const QString stdOut = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    const QString stdErr = QString::fromUtf8(process.readAllStandardError()).trimmed();

    if (stdOut.startsWith("vigilante.timer")) {
        if (detailOut) {
            *detailOut = "Integração externa disponível.";
        }
        return true;
    }

    if (detailOut) {
        *detailOut = stdErr.isEmpty()
            ? "O serviço externo vigilante.timer não está instalado neste sistema."
            : stdErr;
    }
    return false;
}

class TaskListTableWidget final : public QTableWidget {
public:
    using DropHandler = std::function<void(const QStringList &)>;
    using EmptyAreaClickHandler = std::function<void()>;

    explicit TaskListTableWidget(QWidget *parent = nullptr) : QTableWidget(parent) {
        setDragEnabled(true);
        setAcceptDrops(true);
        setDropIndicatorShown(true);
        setDragDropMode(QAbstractItemView::DragDrop);
        setDefaultDropAction(Qt::MoveAction);
        viewport()->setAcceptDrops(true);
        m_rubberBand = new QRubberBand(QRubberBand::Rectangle, viewport());
        m_rubberBand->hide();
    }

    void setTaskDropHandler(DropHandler handler) {
        m_dropHandler = std::move(handler);
    }

    void setEmptyAreaClickHandler(EmptyAreaClickHandler handler) {
        m_emptyAreaClickHandler = std::move(handler);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event && event->button() == Qt::LeftButton) {
            m_dragStartPos = event->pos();

            const QModelIndex index = indexAt(event->pos());
            if (!index.isValid()) {
                m_rubberSelecting = true;
                m_rubberOrigin = event->pos();
                m_rubberBand->setGeometry(QRect(m_rubberOrigin, QSize()));
                m_rubberBand->show();
                clearSelection();
                if (m_emptyAreaClickHandler) {
                    m_emptyAreaClickHandler();
                }
                return;
            }
        }
        QTableWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        if (m_rubberSelecting && event) {
            const QRect rect = normalizedRubberRect(m_rubberOrigin, event->pos());
            m_rubberBand->setGeometry(rect);
            updateRubberBandSelection(rect);
            return;
        }

        if (!event || !(event->buttons() & Qt::LeftButton)) {
            QTableWidget::mouseMoveEvent(event);
            return;
        }

        if ((event->pos() - m_dragStartPos).manhattanLength() < QApplication::startDragDistance()) {
            QTableWidget::mouseMoveEvent(event);
            return;
        }

        const int dragRow = rowAt(m_dragStartPos.y());
        if (dragRow < 0) {
            QTableWidget::mouseMoveEvent(event);
            return;
        }

        if (!selectionModel() || !selectionModel()->isRowSelected(dragRow, QModelIndex())) {
            clearSelection();
            selectRow(dragRow);
        }

        startDrag(Qt::MoveAction);
        return;
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (m_rubberSelecting) {
            m_rubberSelecting = false;
            m_rubberBand->hide();
            // Simple click on empty area should only clear selection.
            if (event && (event->pos() - m_rubberOrigin).manhattanLength() >= QApplication::startDragDistance()) {
                updateRubberBandSelection(normalizedRubberRect(m_rubberOrigin, event->pos()));
            }
            return;
        }

        QTableWidget::mouseReleaseEvent(event);
    }

    void startDrag(Qt::DropActions supportedActions) override {
        Q_UNUSED(supportedActions);

        if (!selectionModel()) {
            return;
        }

        QSet<QString> uniqueIds;
        QString firstTitle;
        const QModelIndexList selectedRows = selectionModel()->selectedRows(0);
        for (const QModelIndex &index : selectedRows) {
            const QTableWidgetItem *titleItem = item(index.row(), 0);
            if (!titleItem) {
                continue;
            }

            if (firstTitle.isEmpty()) {
                firstTitle = titleItem->text().trimmed();
            }

            const QString id = titleItem->data(Qt::UserRole).toString().trimmed();
            if (!id.isEmpty()) {
                uniqueIds.insert(id);
            }
        }

        if (uniqueIds.isEmpty()) {
            return;
        }

        auto *mimeData = new QMimeData();
        mimeData->setData(kTaskIdsMimeType, uniqueIds.values().join('\n').toUtf8());

        auto *drag = new QDrag(this);
        drag->setMimeData(mimeData);
        drag->setPixmap(buildDragPixmap(firstTitle, uniqueIds.size()));
        drag->setHotSpot(QPoint(18, 18));
        drag->exec(Qt::MoveAction);
    }

    void dragEnterEvent(QDragEnterEvent *event) override {
        if (event->mimeData()->hasFormat(kTaskIdsMimeType) && event->source() != this) {
            setDragHighlight(true);
            event->acceptProposedAction();
            return;
        }

        setDragHighlight(false);
        QTableWidget::dragEnterEvent(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override {
        if (event->mimeData()->hasFormat(kTaskIdsMimeType) && event->source() != this) {
            setDragHighlight(true);
            event->acceptProposedAction();
            return;
        }

        setDragHighlight(false);
        QTableWidget::dragMoveEvent(event);
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override {
        setDragHighlight(false);
        QTableWidget::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent *event) override {
        setDragHighlight(false);

        if (!event->mimeData()->hasFormat(kTaskIdsMimeType) || event->source() == this) {
            QTableWidget::dropEvent(event);
            return;
        }

        QStringList ids = parseIdsFromMime(event->mimeData());
        if (ids.isEmpty()) {
            ids = parseIdsFromSourceSelection(event->source());
        }

        if (ids.isEmpty()) {
            event->ignore();
            return;
        }

        if (m_dropHandler) {
            m_dropHandler(ids);
        }
        event->acceptProposedAction();
    }

private:
    QRect normalizedRubberRect(const QPoint &from, const QPoint &to) const {
        return QRect(from, to).normalized();
    }

    void updateRubberBandSelection(const QRect &rect) {
        if (!selectionModel()) {
            return;
        }

        if (rect.isNull() || rowCount() == 0) {
            return;
        }

        // Rubber selection is row-based: any horizontal drag span should select rows.
        const QRect visibleRect = rect.intersected(viewport()->rect());
        if (visibleRect.isEmpty()) {
            selectionModel()->clearSelection();
            return;
        }

        int startRow = -1;
        int endRow = -1;
        for (int row = 0; row < rowCount(); ++row) {
            const int y = rowViewportPosition(row);
            const int h = rowHeight(row);
            const QRect rowRect(0, y, viewport()->width(), h);
            if (!rowRect.intersects(visibleRect)) {
                continue;
            }

            if (startRow < 0) {
                startRow = row;
            }
            endRow = row;
        }

        if (startRow < 0 || endRow < 0) {
            selectionModel()->clearSelection();
            return;
        }

        if (startRow > endRow) {
            std::swap(startRow, endRow);
        }

        const QModelIndex topLeft = model()->index(startRow, 0);
        const QModelIndex bottomRight = model()->index(endRow, columnCount() - 1);
        const QItemSelection range(topLeft, bottomRight);

        selectionModel()->select(range,
                                 QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }

    QStringList parseIdsFromMime(const QMimeData *mimeData) const {
        if (!mimeData || !mimeData->hasFormat(kTaskIdsMimeType)) {
            return {};
        }

        const QString payload = QString::fromUtf8(mimeData->data(kTaskIdsMimeType));
        QStringList ids = payload.split('\n', Qt::SkipEmptyParts);
        for (QString &id : ids) {
            id = id.trimmed();
        }
        ids.removeAll(QString());
        ids.removeDuplicates();
        return ids;
    }

    QStringList parseIdsFromSourceSelection(QObject *source) const {
        auto *sourceTable = qobject_cast<QTableWidget *>(source);
        if (!sourceTable || !sourceTable->selectionModel()) {
            return {};
        }

        QSet<QString> uniqueIds;
        const QModelIndexList rows = sourceTable->selectionModel()->selectedRows(0);
        for (const QModelIndex &index : rows) {
            const QTableWidgetItem *titleItem = sourceTable->item(index.row(), 0);
            if (!titleItem) {
                continue;
            }

            const QString id = titleItem->data(Qt::UserRole).toString().trimmed();
            if (!id.isEmpty()) {
                uniqueIds.insert(id);
            }
        }

        return uniqueIds.values();
    }

    QPixmap buildDragPixmap(const QString &firstTitle, int count) const {
        const QString safeTitle = firstTitle.isEmpty() ? QStringLiteral("Lembrete") : firstTitle;
        const QString label = count > 1
            ? QString("%1 (+%2)").arg(safeTitle).arg(count - 1)
            : safeTitle;

        QFont font = this->font();
        font.setBold(true);
        QFontMetrics metrics(font);

        const int textWidth = std::min(360, metrics.horizontalAdvance(label));
        const int width = textWidth + 34;
        const int height = metrics.height() + 16;

        QPixmap pixmap(width, height);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(33, 33, 33, 220));
        painter.drawRoundedRect(QRect(0, 0, width, height), 8, 8);
        painter.setPen(QColor(255, 255, 255));
        painter.setFont(font);
        painter.drawText(QRect(12, 8, width - 24, height - 12), Qt::AlignLeft | Qt::AlignVCenter,
                         metrics.elidedText(label, Qt::ElideRight, width - 24));
        return pixmap;
    }

    void setDragHighlight(bool enabled) {
        if (m_dragHighlight == enabled) {
            return;
        }

        m_dragHighlight = enabled;
        if (enabled) {
            setStyleSheet("QTableWidget { border: 2px solid #2e7d32; background-color: rgba(46, 125, 50, 0.10); }");
        } else {
            setStyleSheet(QString());
        }
    }

    static constexpr const char *kTaskIdsMimeType = "application/x-lembrei-task-ids";
    QPoint m_dragStartPos;
    QPoint m_rubberOrigin;
    bool m_dragHighlight = false;
    bool m_rubberSelecting = false;
    QRubberBand *m_rubberBand = nullptr;
    DropHandler m_dropHandler;
    EmptyAreaClickHandler m_emptyAreaClickHandler;
};

struct TaskDialogResult {
    bool accepted = false;
    QString title;
    QString reminderType;
    qint64 dueDateEpochMillis = 0;
    QString weekdaysCsv;
    int timeHour = -1;
    int timeMinute = -1;
    QString notificationSoundUri;
    bool alarmMode = false;
};

struct QuickEntryResult {
    bool accepted = false;
    QString title;
    QString reminderType = "TEMPORARY";
    qint64 dueDateEpochMillis = 0;
    QString weekdaysCsv;
    int timeHour = -1;
    int timeMinute = -1;
    QString error;
};

bool parseHourMinute(const QString &hourRaw, const QString &minuteRaw, int &hourOut, int &minuteOut) {
    bool hourOk = false;
    bool minuteOk = false;
    const int hour = hourRaw.toInt(&hourOk);
    const int minute = minuteRaw.isEmpty() ? 0 : minuteRaw.toInt(&minuteOk);

    if (!hourOk || (!minuteRaw.isEmpty() && !minuteOk)) {
        return false;
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return false;
    }

    hourOut = hour;
    minuteOut = minute;
    return true;
}

int weekdayFromToken(const QString &weekday) {
    const QString token = weekday.trimmed().toLower();
    if (token == "segunda") return 1;
    if (token == "terca") return 2;
    if (token == "quarta") return 3;
    if (token == "quinta") return 4;
    if (token == "sexta") return 5;
    if (token == "sabado") return 6;
    if (token == "domingo") return 7;
    return -1;
}

QDate nextDateForWeekday(int targetWeekday, const QDate &fromDate) {
    const int delta = (targetWeekday - fromDate.dayOfWeek() + 7) % 7;
    return fromDate.addDays(delta == 0 ? 7 : delta);
}

QuickEntryResult parseQuickEntry(const QString &rawText) {
    QuickEntryResult result;
    const QString text = rawText.simplified();
    if (text.isEmpty()) {
        result.error = "Digite algo como: pagar luz amanha 08:00";
        return result;
    }

    const QDateTime now = QDateTime::currentDateTime();

    const QRegularExpression dailyRegex(
        "^(.*)\\s+todo\\s+dia\\s+(\\d{1,2})(?::(\\d{2}))?$",
        QRegularExpression::CaseInsensitiveOption
    );
    QRegularExpressionMatch match = dailyRegex.match(text);
    if (match.hasMatch()) {
        int hour = -1;
        int minute = -1;
        if (!parseHourMinute(match.captured(2), match.captured(3), hour, minute)) {
            result.error = "Horario invalido. Use HH:mm.";
            return result;
        }

        const QString title = match.captured(1).trimmed();
        if (title.isEmpty()) {
            result.error = "Faltou o titulo do lembrete.";
            return result;
        }

        result.accepted = true;
        result.title = title;
        result.reminderType = "FREQUENT";
        result.weekdaysCsv = "1,2,3,4,5,6,7";
        result.timeHour = hour;
        result.timeMinute = minute;
        return result;
    }

    const QRegularExpression weekdayRegex(
        "^(.*)\\s+(segunda|terca|quarta|quinta|sexta|sabado|domingo)\\s+(\\d{1,2})(?::(\\d{2}))?$",
        QRegularExpression::CaseInsensitiveOption
    );
    match = weekdayRegex.match(text);
    if (match.hasMatch()) {
        int hour = -1;
        int minute = -1;
        if (!parseHourMinute(match.captured(3), match.captured(4), hour, minute)) {
            result.error = "Horario invalido. Use HH:mm.";
            return result;
        }

        const QString title = match.captured(1).trimmed();
        const int weekday = weekdayFromToken(match.captured(2));
        if (title.isEmpty() || weekday < 1) {
            result.error = "Entrada rapida invalida.";
            return result;
        }

        QDate dueDate = nextDateForWeekday(weekday, now.date());
        QDateTime due(dueDate, QTime(hour, minute));

        result.accepted = true;
        result.title = title;
        result.reminderType = "TEMPORARY";
        result.dueDateEpochMillis = due.toMSecsSinceEpoch();
        result.timeHour = hour;
        result.timeMinute = minute;
        return result;
    }

    const QRegularExpression relativeRegex(
        "^(.*)\\s+(hoje|amanha)\\s+(\\d{1,2})(?::(\\d{2}))?$",
        QRegularExpression::CaseInsensitiveOption
    );
    match = relativeRegex.match(text);
    if (match.hasMatch()) {
        int hour = -1;
        int minute = -1;
        if (!parseHourMinute(match.captured(3), match.captured(4), hour, minute)) {
            result.error = "Horario invalido. Use HH:mm.";
            return result;
        }

        const QString title = match.captured(1).trimmed();
        const QString when = match.captured(2).toLower();
        if (title.isEmpty()) {
            result.error = "Faltou o titulo do lembrete.";
            return result;
        }

        QDate dueDate = now.date();
        if (when == "amanha") {
            dueDate = dueDate.addDays(1);
        }

        QDateTime due(dueDate, QTime(hour, minute));
        if (when == "hoje" && due <= now) {
            due = due.addDays(1);
        }

        result.accepted = true;
        result.title = title;
        result.reminderType = "TEMPORARY";
        result.dueDateEpochMillis = due.toMSecsSinceEpoch();
        result.timeHour = hour;
        result.timeMinute = minute;
        return result;
    }

    const QRegularExpression dateRegex(
        "^(.*)\\s+(\\d{1,2})/(\\d{1,2})(?:/(\\d{2,4}))?\\s+(\\d{1,2})(?::(\\d{2}))?$",
        QRegularExpression::CaseInsensitiveOption
    );
    match = dateRegex.match(text);
    if (match.hasMatch()) {
        int hour = -1;
        int minute = -1;
        if (!parseHourMinute(match.captured(5), match.captured(6), hour, minute)) {
            result.error = "Horario invalido. Use HH:mm.";
            return result;
        }

        const QString title = match.captured(1).trimmed();
        bool dayOk = false;
        bool monthOk = false;
        bool yearOk = true;
        const int day = match.captured(2).toInt(&dayOk);
        const int month = match.captured(3).toInt(&monthOk);

        int year = now.date().year();
        if (!match.captured(4).isEmpty()) {
            year = match.captured(4).toInt(&yearOk);
            if (yearOk && year < 100) {
                year += 2000;
            }
        }

        if (title.isEmpty() || !dayOk || !monthOk || !yearOk) {
            result.error = "Data invalida.";
            return result;
        }

        const QDate dueDate(year, month, day);
        if (!dueDate.isValid()) {
            result.error = "Data invalida.";
            return result;
        }

        const QDateTime due(dueDate, QTime(hour, minute));
        result.accepted = true;
        result.title = title;
        result.reminderType = "TEMPORARY";
        result.dueDateEpochMillis = due.toMSecsSinceEpoch();
        result.timeHour = hour;
        result.timeMinute = minute;
        return result;
    }

    const QRegularExpression timeOnlyRegex(
        "^(.*)\\s+(\\d{1,2}):(\\d{2})$",
        QRegularExpression::CaseInsensitiveOption
    );
    match = timeOnlyRegex.match(text);
    if (match.hasMatch()) {
        int hour = -1;
        int minute = -1;
        if (!parseHourMinute(match.captured(2), match.captured(3), hour, minute)) {
            result.error = "Horario invalido. Use HH:mm.";
            return result;
        }

        const QString title = match.captured(1).trimmed();
        if (title.isEmpty()) {
            result.error = "Faltou o titulo do lembrete.";
            return result;
        }

        QDateTime due(now.date(), QTime(hour, minute));
        if (due <= now) {
            due = due.addDays(1);
        }

        result.accepted = true;
        result.title = title;
        result.reminderType = "TEMPORARY";
        result.dueDateEpochMillis = due.toMSecsSinceEpoch();
        result.timeHour = hour;
        result.timeMinute = minute;
        return result;
    }

    result.error = "Não consegui interpretar. Exemplos: pagar luz amanhã 08:00, remédio todo dia 21:30";
    return result;
}

QString reminderTypeLabel(const QString &type) {
    return type == "FREQUENT" ? "Recorrente" : "Temporário";
}

QString weekdayNamePt(int dayOfWeek) {
    switch (dayOfWeek) {
    case 1: return "Segunda";
    case 2: return "Terça";
    case 3: return "Quarta";
    case 4: return "Quinta";
    case 5: return "Sexta";
    case 6: return "Sábado";
    case 7: return "Domingo";
    default: return "";
    }
}

QString dueLabel(qint64 dueEpochMillis) {
    const QDateTime due = QDateTime::fromMSecsSinceEpoch(dueEpochMillis).toLocalTime();
    const QDate today = QDate::currentDate();
    const int dayDelta = today.daysTo(due.date());
    const QString hhmm = due.time().toString("HH:mm");

    if (dayDelta == 0) {
        return "Hoje " + hhmm;
    }
    if (dayDelta == 1) {
        return "Amanhã " + hhmm;
    }
    if (dayDelta >= 2 && dayDelta <= 6) {
        return weekdayNamePt(due.date().dayOfWeek()) + " " + hhmm;
    }

    return due.toString("dd/MM/yyyy HH:mm");
}

QString dueLabelDetailed(qint64 dueEpochMillis) {
    const QDateTime due = QDateTime::fromMSecsSinceEpoch(dueEpochMillis).toLocalTime();
    const QDate today = QDate::currentDate();
    const int dayDelta = today.daysTo(due.date());
    const QString hhmm = due.time().toString("HH:mm");

    if (dayDelta == 0) {
        return "Hoje às " + hhmm;
    }
    if (dayDelta == 1) {
        return "Amanhã às " + hhmm;
    }
    if (dayDelta >= 2 && dayDelta <= 6) {
        return weekdayNamePt(due.date().dayOfWeek()) + " às " + hhmm;
    }

    return due.toString("dd/MM/yyyy 'às' HH:mm");
}

QString joinWeekdays(const QList<int> &days) {
    QStringList out;
    for (int d : days) {
        out << QString::number(d);
    }
    return out.join(',');
}

QList<int> parseWeekdays(const QString &csv) {
    QList<int> days;
    for (const QString &part : csv.split(',', Qt::SkipEmptyParts)) {
        bool ok = false;
        const int value = part.trimmed().toInt(&ok);
        if (ok && value >= 1 && value <= 7) {
            days.push_back(value);
        }
    }
    return days;
}

QString normalizeBackendUrl(QString url) {
    url = url.trimmed();
    while (url.endsWith('/')) {
        url.chop(1);
    }
    return url;
}

QString backendHostLabel(const QString &baseUrl) {
    const QUrl url(baseUrl);
    const QString host = url.host().trimmed();
    if (host.isEmpty()) {
        return baseUrl;
    }
    if (host == "127.0.0.1" || host == "::1") {
        return "localhost";
    }
    return host;
}

QString configuredBackendBaseUrl() {
    const QString defaultLocal = "http://127.0.0.1:5041";

    const QByteArray envValue = qgetenv("LEMBREI_API_URL");
    if (!envValue.trimmed().isEmpty()) {
        const QString configured = normalizeBackendUrl(QString::fromUtf8(envValue));
        if (!configured.isEmpty()) {
            return configured;
        }
    }

    QSettings settings("Lembrei", "Desktop");
    settings.beginGroup("server");
    const QString mode = settings.value("mode", "local").toString().trimmed().toLower();
    const QString localUrl = normalizeBackendUrl(settings.value("localUrl", defaultLocal).toString());
    const QString customUrl = normalizeBackendUrl(settings.value("customUrl").toString());
    settings.endGroup();

    if (mode == "custom") {
        if (!customUrl.isEmpty()) {
            return customUrl;
        }
        return localUrl.isEmpty() ? defaultLocal : localUrl;
    }

    return localUrl.isEmpty() ? defaultLocal : localUrl;
}

bool sameSyncState(const Task &a, const Task &b) {
    return a.title == b.title &&
           a.dueDateEpochMillis == b.dueDateEpochMillis &&
           a.deleted == b.deleted &&
           a.reminderType == b.reminderType &&
           a.weekdaysCsv == b.weekdaysCsv &&
           a.timeHour == b.timeHour &&
           a.timeMinute == b.timeMinute &&
           a.completed == b.completed &&
           a.completedForEpochDay == b.completedForEpochDay;
}

qint64 nextMonotonicUpdatedAt(qint64 previousUpdatedAt) {
    const qint64 now = currentEpochMillis();
    return std::max(now, previousUpdatedAt + 1);
}

qint64 combineLocalDateAndTime(const QDate &date, int hour, int minute) {
    return QDateTime(date, QTime(hour, minute)).toMSecsSinceEpoch();
}

qint64 computeNextFrequentDueAfterDate(const QString &weekdaysCsv, int hour, int minute, const QDate &baseDate) {
    const QList<int> days = parseWeekdays(weekdaysCsv);
    if (days.isEmpty() || hour < 0 || hour > 23 || minute < 0 || minute > 59 || !baseDate.isValid()) {
        return QDateTime::currentDateTime().addDays(1).toMSecsSinceEpoch();
    }

    for (int i = 1; i <= 14; ++i) {
        const QDate date = baseDate.addDays(i);
        if (!days.contains(date.dayOfWeek())) {
            continue;
        }
        return combineLocalDateAndTime(date, hour, minute);
    }

    return combineLocalDateAndTime(baseDate.addDays(1), hour, minute);
}

qint64 nextWaterReminderEpoch(const MainWindow::WaterModeState &state, qint64 now) {
    if (!state.enabled || state.intervalMinutes <= 0) {
        return -1;
    }

    const QDateTime nowDt = QDateTime::fromMSecsSinceEpoch(now).toLocalTime();
    const QTime startTime(state.startHour, state.startMinute);
    const QTime endTime(state.endHour, state.endMinute);
    if (!startTime.isValid() || !endTime.isValid() || startTime >= endTime) {
        return -1;
    }

    if (state.pausedUntilEpochMillis > now) {
        qint64 pausedCandidate = state.pausedUntilEpochMillis;
        for (int offset = 0; offset < 14; ++offset) {
            const QDate day = nowDt.date().addDays(offset);
            const qint64 windowStart = combineLocalDateAndTime(day, state.startHour, state.startMinute);
            const qint64 windowEnd = combineLocalDateAndTime(day, state.endHour, state.endMinute);

            if (pausedCandidate <= windowStart) {
                return windowStart;
            }
            if (pausedCandidate < windowEnd) {
                return pausedCandidate;
            }
        }
        return -1;
    }

    if (state.snoozedUntilEpochMillis > now) {
        qint64 snoozedCandidate = state.snoozedUntilEpochMillis;
        for (int offset = 0; offset < 14; ++offset) {
            const QDate day = nowDt.date().addDays(offset);
            const qint64 windowStart = combineLocalDateAndTime(day, state.startHour, state.startMinute);
            const qint64 windowEnd = combineLocalDateAndTime(day, state.endHour, state.endMinute);

            if (snoozedCandidate <= windowStart) {
                return windowStart;
            }
            if (snoozedCandidate < windowEnd) {
                return snoozedCandidate;
            }
        }
        return -1;
    }

    qint64 candidate = now;
    const qint64 intervalMillis = static_cast<qint64>(state.intervalMinutes) * 60LL * 1000LL;
    if (state.lastDrinkEpochMillis > 0) {
        candidate = std::max(candidate, state.lastDrinkEpochMillis + intervalMillis);
    }
    if (state.lastReminderEpochMillis > 0) {
        candidate = std::max(candidate, state.lastReminderEpochMillis + intervalMillis);
    }

    for (int offset = 0; offset < 14; ++offset) {
        const QDate day = nowDt.date().addDays(offset);
        const qint64 windowStart = combineLocalDateAndTime(day, state.startHour, state.startMinute);
        const qint64 windowEnd = combineLocalDateAndTime(day, state.endHour, state.endMinute);

        if (candidate <= windowStart) {
            return windowStart;
        }
        if (candidate < windowEnd) {
            return candidate;
        }
    }

    return -1;
}

void applyReadableDialogSize(QDialog &dialog, int preferredWidth, int preferredHeight = -1) {
    Q_UNUSED(preferredWidth);

    dialog.adjustSize();

    const QSize hint = dialog.sizeHint();
    const int minWidth = std::max(320, hint.width());
    const int minHeight = std::max(180, std::min(hint.height(), 420));
    dialog.setMinimumSize(minWidth, minHeight);

    const int targetWidth = minWidth;
    const int targetHeight = preferredHeight > 0
                                 ? std::max(preferredHeight, minHeight)
                                 : minHeight;
    dialog.resize(targetWidth, targetHeight);
}

TaskDialogResult showTaskDialog(QWidget *parent, const Task *existing = nullptr) {
    TaskDialogResult result;

    QDialog dialog(parent);
    dialog.setWindowTitle(existing ? "Editar tarefa" : "Nova tarefa");

    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout();

    auto *titleEdit = new QLineEdit();
    auto *typeBox = new QComboBox();
    typeBox->addItem("Temporario", "TEMPORARY");
    typeBox->addItem("Recorrente", "FREQUENT");

    auto *dateEdit = new QDateEdit();
    dateEdit->setCalendarPopup(true);
    dateEdit->setDisplayFormat("dd/MM/yyyy");
    dateEdit->setDate(QDate::currentDate());

    auto *timeEdit = new QTimeEdit();
    timeEdit->setTime(QTime::currentTime());
    timeEdit->setDisplayFormat("HH:mm");

    QString selectedSoundUri;
    auto *soundEdit = new QLineEdit();
    soundEdit->setReadOnly(true);
    auto *chooseSoundBtn = new QPushButton("Escolher...");
    auto *clearSoundBtn = new QPushButton("Padrão");
    auto *soundRow = new QWidget();
    auto *soundLayout = new QHBoxLayout(soundRow);
    soundLayout->setContentsMargins(0, 0, 0, 0);
    soundLayout->addWidget(soundEdit, 1);
    soundLayout->addWidget(chooseSoundBtn);
    soundLayout->addWidget(clearSoundBtn);

    auto *alarmModeCheck = new QCheckBox("Modo alarme");

    auto *weekdayGroup = new QGroupBox("Dias (recorrente)");
    auto *weekdayLayout = new QHBoxLayout(weekdayGroup);
    QStringList names = {"Seg", "Ter", "Qua", "Qui", "Sex", "Sab", "Dom"};
    QList<QCheckBox *> checks;
    for (int i = 0; i < names.size(); ++i) {
        auto *c = new QCheckBox(names[i]);
        checks.push_back(c);
        weekdayLayout->addWidget(c);
    }

    form->addRow("Título", titleEdit);
    form->addRow("Tipo", typeBox);
    form->addRow("Data", dateEdit);
    form->addRow("Horario", timeEdit);
    form->addRow("Som", soundRow);
    form->addRow("Alarme", alarmModeCheck);
    layout->addLayout(form);
    layout->addWidget(weekdayGroup);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);

    auto updateModeVisibility = [&]() {
        const bool frequent = typeBox->currentData().toString() == "FREQUENT";
        dateEdit->setEnabled(!frequent);
        weekdayGroup->setEnabled(frequent);
    };

    auto refreshSoundField = [&]() {
        if (selectedSoundUri.trimmed().isEmpty()) {
            soundEdit->setText("Padrão");
            return;
        }

        soundEdit->setText(selectedSoundUri);
    };

    QObject::connect(typeBox, &QComboBox::currentTextChanged, &dialog, updateModeVisibility);

    if (existing) {
        titleEdit->setText(existing->title);
        const int idx = typeBox->findData(existing->reminderType);
        if (idx >= 0) {
            typeBox->setCurrentIndex(idx);
        }

        const QDateTime due = QDateTime::fromMSecsSinceEpoch(existing->dueDateEpochMillis).toLocalTime();
        dateEdit->setDate(due.date());
        timeEdit->setTime(QTime(existing->timeHour >= 0 ? existing->timeHour : due.time().hour(),
                                existing->timeMinute >= 0 ? existing->timeMinute : due.time().minute()));

        for (int day : parseWeekdays(existing->weekdaysCsv)) {
            if (day >= 1 && day <= checks.size()) {
                checks[day - 1]->setChecked(true);
            }
        }

        selectedSoundUri = existing->notificationSoundUri.trimmed();
        alarmModeCheck->setChecked(existing->alarmMode);
    }

    QObject::connect(chooseSoundBtn, &QPushButton::clicked, [&]() {
        const QString chosen = QFileDialog::getOpenFileName(
            &dialog,
            "Selecionar som da notificação",
            selectedSoundUri.isEmpty() ? QDir::homePath() : QFileInfo(selectedSoundUri).absolutePath(),
            "Arquivos de audio (*.wav *.mp3 *.ogg *.oga *.flac *.m4a);;Todos os arquivos (*)"
        );

        if (chosen.isEmpty()) {
            return;
        }

        selectedSoundUri = chosen;
        refreshSoundField();
    });

    QObject::connect(clearSoundBtn, &QPushButton::clicked, [&]() {
        selectedSoundUri.clear();
        refreshSoundField();
    });

    updateModeVisibility();
    refreshSoundField();

    QObject::connect(buttons, &QDialogButtonBox::accepted, [&]() {
    if (titleEdit->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dialog, "Validação", "Título é obrigatório.");
            return;
        }

        const QString reminderType = typeBox->currentData().toString();
        QList<int> selectedDays;
        if (reminderType == "FREQUENT") {
            for (int i = 0; i < checks.size(); ++i) {
                if (checks[i]->isChecked()) {
                    selectedDays.push_back(i + 1);
                }
            }
            if (selectedDays.isEmpty()) {
                QMessageBox::warning(&dialog, "Validacao", "Selecione ao menos um dia da semana.");
                return;
            }
        }

        result.accepted = true;
        result.title = titleEdit->text().trimmed();
        result.reminderType = reminderType;
        result.timeHour = timeEdit->time().hour();
        result.timeMinute = timeEdit->time().minute();
        result.weekdaysCsv = joinWeekdays(selectedDays);
        result.dueDateEpochMillis = QDateTime(dateEdit->date(), timeEdit->time()).toMSecsSinceEpoch();
        result.notificationSoundUri = selectedSoundUri;
        result.alarmMode = alarmModeCheck->isChecked();

        dialog.accept();
    });

    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    applyReadableDialogSize(dialog, 560);

    dialog.exec();
    return result;
}
} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), m_sync(configuredBackendBaseUrl()) {
    if (!initStorage()) {
        QMessageBox::critical(this, "Erro", "Falha ao abrir banco local: " + m_repo.lastError());
    }

    initUi();
    initTray();
    loadWaterModeSettings();

    m_notifications = new NotificationService(m_tray);

    connect(&m_syncTimer, &QTimer::timeout, this, [this]() { syncNow(false); });
    connect(&m_notificationTimer, &QTimer::timeout, this, &MainWindow::runNotifications);
    connect(&m_backupTimer, &QTimer::timeout, this, &MainWindow::runDailyBackup);
    connect(&m_waterTimer, &QTimer::timeout, this, &MainWindow::runWaterReminderCheck);
    connect(&m_pomodoroTimer, &QTimer::timeout, this, &MainWindow::onPomodoroTick);
    connect(&m_vigilanteStatusTimer, &QTimer::timeout, this, &MainWindow::refreshVigilanteStatus);
    connect(&m_waterIndicatorTimer, &QTimer::timeout, this, [this]() {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const qint64 nextDue = nextWaterReminderEpoch(m_waterMode, now);
        updateWaterModeIndicator(nextDue);
    });

    m_syncTimer.start(kSyncIntervalMs);
    m_notificationTimer.setSingleShot(true);
    m_backupTimer.start(kBackupIntervalMs);
    m_waterTimer.setSingleShot(true);
    m_waterIndicatorTimer.start(kWaterIndicatorIntervalMs);
    m_pomodoroTimer.setInterval(kPomodoroTickIntervalMs);
    m_vigilanteStatusTimer.start(kVigilanteStatusIntervalMs);

    loadTasks();
    loadVigilanteSettings();
    loadVigilanteBlacklist();
    refreshVigilanteStatus();
    updatePomodoroUi();
    runDailyBackup();
    scheduleNextNotificationCheck();
    scheduleNextWaterReminder();
    setServerChecking();
    syncNow(false);
}

bool MainWindow::initStorage() {
    return m_repo.open();
}

void MainWindow::initUi() {
    setWindowTitle("Lembrei Desktop (Qt)");
    resize(900, 600);

    auto *root = new QWidget(this);
    auto *layout = new QVBoxLayout(root);

    m_tabWidget = new QTabWidget(root);

    auto *remindersTab = new QWidget(m_tabWidget);
    auto *remindersLayout = new QVBoxLayout(remindersTab);

    auto *buttons = new QHBoxLayout();
    auto *addBtn = new QPushButton("Nova");
    auto *quickAddBtn = new QPushButton("Entrada rápida");
    auto *copyBtn = new QPushButton("Copiar");
    m_pasteButton = new QPushButton("Colar");
    m_editButton = new QPushButton("Editar");
    m_deleteButton = new QPushButton("Excluir");
    auto *syncBtn = new QPushButton("Sincronizar");
    auto *serverBtn = new QPushButton("Servidor");

    addBtn->setIcon(style()->standardIcon(QStyle::SP_FileDialogNewFolder));
    quickAddBtn->setIcon(style()->standardIcon(QStyle::SP_DialogApplyButton));
    copyBtn->setIcon(style()->standardIcon(QStyle::SP_FileDialogContentsView));
    m_pasteButton->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    m_editButton->setIcon(style()->standardIcon(QStyle::SP_FileDialogDetailedView));
    m_deleteButton->setIcon(style()->standardIcon(QStyle::SP_TrashIcon));
    syncBtn->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    serverBtn->setIcon(style()->standardIcon(QStyle::SP_DriveNetIcon));

    const QList<QPushButton *> topButtons = {
        addBtn,
        quickAddBtn,
        copyBtn,
        m_pasteButton,
        m_editButton,
        m_deleteButton,
        syncBtn,
        serverBtn
    };
    for (QPushButton *button : topButtons) {
        if (!button) {
            continue;
        }
        button->setLayoutDirection(Qt::LeftToRight);
        button->setIconSize(QSize(16, 16));
        button->setStyleSheet("QPushButton { text-align: left; padding: 4px 10px; } ");
    }

    buttons->addWidget(addBtn);
    buttons->addWidget(quickAddBtn);
    buttons->addWidget(copyBtn);
    buttons->addWidget(m_pasteButton);
    buttons->addWidget(m_editButton);
    buttons->addWidget(m_deleteButton);
    buttons->addStretch();
    buttons->addWidget(syncBtn);
    buttons->addWidget(serverBtn);

    auto *lists = new QHBoxLayout();

    auto *pendingBox = new QGroupBox("Pendentes");
    auto *pendingLayout = new QVBoxLayout(pendingBox);
    pendingLayout->setContentsMargins(8, 8, 8, 8);
    m_pendingTable = new TaskListTableWidget();
    m_pendingTable->setColumnCount(5);
    m_pendingTable->setHorizontalHeaderLabels({"Título", "Data", "Tipo", "", ""});
    m_pendingTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_pendingTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_pendingTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_pendingTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_pendingTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_pendingTable->setColumnWidth(4, 42);
    m_pendingTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_pendingTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_pendingTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pendingTable->setShowGrid(false);
    m_pendingTable->setFocusPolicy(Qt::NoFocus);
    m_pendingTable->verticalHeader()->setVisible(false);
    m_pendingTable->verticalHeader()->setDefaultSectionSize(
        m_pendingTable->verticalHeader()->defaultSectionSize() + 4);
    pendingLayout->addWidget(m_pendingTable);

    auto *completedBox = new QGroupBox("Concluídos");
    auto *completedLayout = new QVBoxLayout(completedBox);
    completedLayout->setContentsMargins(8, 8, 8, 8);
    m_completedTable = new TaskListTableWidget();
    m_completedTable->setColumnCount(5);
    m_completedTable->setHorizontalHeaderLabels({"Título", "Data", "Tipo", "", ""});
    m_completedTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_completedTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_completedTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_completedTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_completedTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_completedTable->setColumnWidth(4, 42);
    m_completedTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_completedTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_completedTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_completedTable->setShowGrid(false);
    m_completedTable->setFocusPolicy(Qt::NoFocus);
    m_completedTable->verticalHeader()->setVisible(false);
    m_completedTable->verticalHeader()->setDefaultSectionSize(
        m_completedTable->verticalHeader()->defaultSectionSize() + 4);
    completedLayout->addWidget(m_completedTable);

    lists->addWidget(pendingBox);
    lists->addWidget(completedBox);

    m_statusLabel = new QLabel("Pronto");
    m_connectionDot = new QLabel();
    m_connectionDot->setFixedSize(10, 10);
    m_connectionDot->setStyleSheet("border-radius: 5px; background-color: #b26a00;");

    m_connectionLabel = new QLabel("Verificando...");
    m_connectionLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto *statusRow = new QHBoxLayout();
    statusRow->addWidget(m_statusLabel);
    statusRow->addStretch();
    statusRow->addWidget(m_connectionDot);
    statusRow->addWidget(m_connectionLabel);

    m_taskStatusLabel = new QLabel();
    m_taskStatusLabel->setWordWrap(true);
    m_taskStatusLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_taskStatusLabel->setTextFormat(Qt::RichText);
    m_taskStatusLabel->setStyleSheet(
        "QLabel {"
        "background-color: rgba(31, 41, 55, 0.55);"
        "border: 1px solid rgba(148, 163, 184, 0.45);"
        "border-radius: 0px;"
        "padding: 8px 10px;"
        "color: #dbe7ff;"
        "}"
    );
    m_taskStatusLabel->hide();

    remindersLayout->addLayout(buttons);
    remindersLayout->addLayout(lists);
    remindersLayout->addWidget(m_taskStatusLabel);
    remindersLayout->addLayout(statusRow);

    m_tabWidget->addTab(remindersTab, "Lembretes");
    buildPomodoroTab();
    buildVigilanteTab();

    layout->addWidget(m_tabWidget);

    setCentralWidget(root);

    auto *fileMenu = menuBar()->addMenu("Arquivo");
    auto *editMenu = menuBar()->addMenu("Editar");
    auto *viewMenu = menuBar()->addMenu("Exibir");

    auto *copyAction = new QAction("Copiar", this);
    copyAction->setShortcut(QKeySequence::Copy);
    connect(copyAction, &QAction::triggered, this, &MainWindow::copySelectedTask);

    auto *quickAddAction = new QAction("Entrada rápida", this);
    quickAddAction->setShortcut(QKeySequence("Ctrl+Shift+N"));
    connect(quickAddAction, &QAction::triggered, this, &MainWindow::quickAddTask);

    m_pasteAction = new QAction("Colar", this);
    m_pasteAction->setShortcut(QKeySequence::Paste);
    connect(m_pasteAction, &QAction::triggered, this, &MainWindow::pasteCopiedTask);

    auto *deleteAction = new QAction("Excluir", this);
    deleteAction->setShortcuts({QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace)});
    connect(deleteAction, &QAction::triggered, this, &MainWindow::deleteSelectedTask);

    auto *trashAction = new QAction("Lixeira", this);
    trashAction->setShortcut(QKeySequence("Ctrl+Shift+L"));
    connect(trashAction, &QAction::triggered, this, &MainWindow::openTrashDialog);

    auto *waterModeAction = new QAction("Water Mode", this);
    waterModeAction->setIcon(QIcon::fromTheme(waterModeIconName(), style()->standardIcon(QStyle::SP_DriveDVDIcon)));
    waterModeAction->setShortcut(QKeySequence("Ctrl+Shift+W"));
    connect(waterModeAction, &QAction::triggered, this, &MainWindow::openWaterModeDialog);

    auto *serverAction = new QAction("Servidor", this);
    serverAction->setShortcut(QKeySequence("Ctrl+Shift+S"));
    connect(serverAction, &QAction::triggered, this, &MainWindow::openServerSettingsDialog);

    auto *quitAction = new QAction("Sair", this);
    quitAction->setShortcut(QKeySequence::Quit);

    auto *restartAction = new QAction("Reiniciar", this);
    restartAction->setShortcut(QKeySequence("Ctrl+Shift+R"));
    connect(restartAction, &QAction::triggered, this, [this]() {
        const QString program = QCoreApplication::applicationFilePath();
        QStringList args = QCoreApplication::arguments();
        if (!args.isEmpty()) {
            args.removeFirst();
        }

        if (!QProcess::startDetached(program, args)) {
            QMessageBox::warning(this, "Reiniciar", "Não foi possível reiniciar o aplicativo.");
            return;
        }

        if (m_tray) {
            m_tray->hide();
        }
        qApp->quit();
    });

    connect(quitAction, &QAction::triggered, this, [this]() {
        if (m_tray) {
            m_tray->hide();
        }
        qApp->quit();
    });

    fileMenu->addAction(restartAction);
    fileMenu->addSeparator();
    fileMenu->addAction(quitAction);
    editMenu->addAction(copyAction);
    editMenu->addAction(quickAddAction);
    editMenu->addAction(m_pasteAction);
    editMenu->addAction(deleteAction);
    viewMenu->addAction(trashAction);
    viewMenu->addAction(waterModeAction);
    viewMenu->addAction(serverAction);

    auto *pomodoroStartAction = new QAction("Iniciar Pomodoro", this);
    pomodoroStartAction->setShortcut(QKeySequence("Ctrl+Alt+P"));
    connect(pomodoroStartAction, &QAction::triggered, this, &MainWindow::startPomodoro);

    viewMenu->addSeparator();
    viewMenu->addAction(pomodoroStartAction);

    addAction(copyAction);
    addAction(quickAddAction);
    addAction(m_pasteAction);
    addAction(deleteAction);
    addAction(trashAction);
    addAction(waterModeAction);
    addAction(serverAction);
    addAction(pomodoroStartAction);
    addAction(restartAction);
    addAction(quitAction);

    connect(addBtn, &QPushButton::clicked, this, &MainWindow::addTask);
    connect(quickAddBtn, &QPushButton::clicked, this, &MainWindow::quickAddTask);
    connect(copyBtn, &QPushButton::clicked, this, &MainWindow::copySelectedTask);
    connect(m_pasteButton, &QPushButton::clicked, this, &MainWindow::pasteCopiedTask);
    connect(m_editButton, &QPushButton::clicked, this, &MainWindow::editSelectedTask);
    connect(m_deleteButton, &QPushButton::clicked, this, &MainWindow::deleteSelectedTask);
    connect(syncBtn, &QPushButton::clicked, this, [this]() { syncNow(true); });
    connect(serverBtn, &QPushButton::clicked, this, &MainWindow::openServerSettingsDialog);

    m_pendingTable->setContextMenuPolicy(Qt::CustomContextMenu);
    m_completedTable->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(m_pendingTable, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        openContextMenu(m_pendingTable, pos, true);
    });
    connect(m_completedTable, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        openContextMenu(m_completedTable, pos, false);
    });
    connect(m_pendingTable, &QTableWidget::cellClicked, this, &MainWindow::onPendingCellClicked);
    connect(m_completedTable, &QTableWidget::cellClicked, this, &MainWindow::onCompletedCellClicked);
    connect(m_pendingTable, &QTableWidget::cellDoubleClicked, this, &MainWindow::onPendingCellDoubleClicked);
    connect(m_completedTable, &QTableWidget::cellDoubleClicked, this, &MainWindow::onCompletedCellDoubleClicked);

    static_cast<TaskListTableWidget *>(m_pendingTable)->setTaskDropHandler([this](const QStringList &ids) {
        uncompleteTasksByIds(ids);
    });
    static_cast<TaskListTableWidget *>(m_completedTable)->setTaskDropHandler([this](const QStringList &ids) {
        completeTasksByIds(ids);
    });
    static_cast<TaskListTableWidget *>(m_pendingTable)->setEmptyAreaClickHandler([this]() {
        if (m_completedTable && m_completedTable->selectionModel()) {
            QSignalBlocker blocker(m_completedTable->selectionModel());
            m_completedTable->clearSelection();
        }
        refreshSelectionUiState();
        updateTaskFooterStatus();
    });
    static_cast<TaskListTableWidget *>(m_completedTable)->setEmptyAreaClickHandler([this]() {
        if (m_pendingTable && m_pendingTable->selectionModel()) {
            QSignalBlocker blocker(m_pendingTable->selectionModel());
            m_pendingTable->clearSelection();
        }
        refreshSelectionUiState();
        updateTaskFooterStatus();
    });

    connect(m_pendingTable->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        if (!m_pendingTable->selectionModel()->selectedRows().isEmpty()) {
            QSignalBlocker blocker(m_completedTable->selectionModel());
            m_completedTable->clearSelection();
        }
        refreshSelectionUiState();
        updateTaskFooterStatus();
    });
    connect(m_completedTable->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        if (!m_completedTable->selectionModel()->selectedRows().isEmpty()) {
            QSignalBlocker blocker(m_pendingTable->selectionModel());
            m_pendingTable->clearSelection();
        }
        refreshSelectionUiState();
        updateTaskFooterStatus();
    });

    refreshClipboardUiState();
    refreshSelectionUiState();
    updateTaskFooterStatus();
}

void MainWindow::buildPomodoroTab() {
    auto *tab = new QWidget(m_tabWidget);
    auto *layout = new QVBoxLayout(tab);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(14);

    // --- Top: state badge + countdown ---
    auto *headerWidget = new QWidget();
    auto *headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(12);
    headerLayout->addStretch();

    m_pomodoroStateLabel = new QLabel("Foco");
    m_pomodoroStateLabel->setAlignment(Qt::AlignCenter);
    m_pomodoroStateLabel->setStyleSheet(
        "QLabel { font-weight: bold; font-size: 14px; padding: 4px 16px; "
        "border-radius: 12px; background-color: palette(alternate-base); color: #e74c3c; }");

    m_pomodoroCountdownLabel = new QLabel("25:00");
    QFont countdownFont = m_pomodoroCountdownLabel->font();
    countdownFont.setPointSize(std::max(28, countdownFont.pointSize() + 18));
    countdownFont.setBold(true);
    m_pomodoroCountdownLabel->setFont(countdownFont);
    m_pomodoroCountdownLabel->setAlignment(Qt::AlignCenter);
    m_pomodoroCountdownLabel->setStyleSheet(
        "QLabel { padding: 12px 24px; border-radius: 10px; background-color: palette(alternate-base); }");

    headerLayout->addWidget(m_pomodoroStateLabel);
    headerLayout->addStretch();

    // --- Session counter ---
    m_pomodoroSessionLabel = new QLabel("Sessões completas: 0");
    m_pomodoroSessionLabel->setAlignment(Qt::AlignCenter);

    // --- Progress bar ---
    m_pomodoroProgressBar = new QProgressBar();
    m_pomodoroProgressBar->setRange(0, 100);
    m_pomodoroProgressBar->setValue(0);
    m_pomodoroProgressBar->setTextVisible(false);
    m_pomodoroProgressBar->setFixedHeight(6);

    // --- Settings ---
    m_pomodoroSettingsGroup = new QGroupBox("Configurações");
    auto *settingsLayout = new QFormLayout(m_pomodoroSettingsGroup);
    settingsLayout->setHorizontalSpacing(20);
    settingsLayout->setVerticalSpacing(10);

    m_pomodoroFocusSpin = new QSpinBox();
    m_pomodoroFocusSpin->setRange(5, 120);
    m_pomodoroFocusSpin->setValue(25);
    m_pomodoroFocusSpin->setSuffix(" min");

    m_pomodoroBreakSpin = new QSpinBox();
    m_pomodoroBreakSpin->setRange(1, 60);
    m_pomodoroBreakSpin->setValue(5);
    m_pomodoroBreakSpin->setSuffix(" min");

    settingsLayout->addRow("Tempo de foco", m_pomodoroFocusSpin);
    settingsLayout->addRow("Tempo de pausa", m_pomodoroBreakSpin);

    // --- Actions ---
    auto *actions = new QHBoxLayout();
    actions->addStretch();
    m_pomodoroStartButton = new QPushButton("Iniciar");
    m_pomodoroStartButton->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    m_pomodoroPauseButton = new QPushButton("Pausar");
    m_pomodoroPauseButton->setIcon(style()->standardIcon(QStyle::SP_MediaPause));
    m_pomodoroPauseButton->setEnabled(false);
    m_pomodoroResetButton = new QPushButton("Resetar");
    m_pomodoroResetButton->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    actions->addWidget(m_pomodoroStartButton);
    actions->addWidget(m_pomodoroPauseButton);
    actions->addWidget(m_pomodoroResetButton);
    actions->addStretch();

    layout->addStretch();
    layout->addWidget(headerWidget, 0, Qt::AlignHCenter);
    layout->addWidget(m_pomodoroCountdownLabel, 0, Qt::AlignHCenter);
    layout->addWidget(m_pomodoroSessionLabel);
    layout->addWidget(m_pomodoroProgressBar);
    layout->addWidget(m_pomodoroSettingsGroup);
    layout->addLayout(actions);
    layout->addStretch();

    connect(m_pomodoroStartButton, &QPushButton::clicked, this, &MainWindow::startPomodoro);
    connect(m_pomodoroPauseButton, &QPushButton::clicked, this, &MainWindow::pausePomodoro);
    connect(m_pomodoroResetButton, &QPushButton::clicked, this, &MainWindow::resetPomodoro);

    m_tabWidget->addTab(tab, "Pomodoro");
}

void MainWindow::buildVigilanteTab() {
    auto *tab = new QWidget(m_tabWidget);
    auto *layout = new QVBoxLayout(tab);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(14);

    m_vigilanteEnabledCheck = new QCheckBox("Ativar Vigilante");
    QFont enabledFont = m_vigilanteEnabledCheck->font();
    enabledFont.setBold(true);
    enabledFont.setPointSize(std::max(11, enabledFont.pointSize() + 1));
    m_vigilanteEnabledCheck->setFont(enabledFont);

    m_vigilanteInfoLabel = new QLabel();
    m_vigilanteInfoLabel->setWordWrap(true);
    m_vigilanteInfoLabel->setTextFormat(Qt::RichText);
    m_vigilanteInfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_vigilanteInfoLabel->setStyleSheet(
        "QLabel { padding: 8px 10px; border-radius: 6px; background: palette(alternate-base); }");

    m_vigilanteProtectionGroup = new QGroupBox("Proteções");
    auto *protectionLayout = new QVBoxLayout(m_vigilanteProtectionGroup);
    protectionLayout->setContentsMargins(14, 16, 14, 14);
    protectionLayout->setSpacing(12);

    m_vigilanteDailyLimitCheck = new QCheckBox("Ativar limite diário");
    m_vigilanteNightBlockCheck = new QCheckBox("Ativar bloqueio noturno");

    // Day-of-week checkboxes: index 0=Seg(1) ... 6=Dom(7)
    const QString dayLabels[] = {"Seg", "Ter", "Qua", "Qui", "Sex", "Sáb", "Dom"};
    auto *daysWidget = new QWidget();
    auto *daysLayout = new QHBoxLayout(daysWidget);
    daysLayout->setContentsMargins(0, 0, 0, 0);
    daysLayout->setSpacing(6);
    auto *daysLabel = new QLabel("Dias ativos:");
    daysLayout->addWidget(daysLabel);
    for (int i = 0; i < 7; ++i) {
        m_vigilanteDayChecks[i] = new QCheckBox(dayLabels[i]);
        m_vigilanteDayChecks[i]->setChecked(i < 5); // Mon–Fri by default
        daysLayout->addWidget(m_vigilanteDayChecks[i]);
    }
    daysLayout->addStretch();

    auto *form = new QFormLayout();
    form->setHorizontalSpacing(20);
    form->setVerticalSpacing(10);
    m_vigilanteLimitSpin = new QSpinBox();
    m_vigilanteLimitSpin->setRange(30, 720);
    m_vigilanteLimitSpin->setValue(120);
    m_vigilanteLimitSpin->setSuffix(" min");
    m_vigilanteStartTimeEdit = new QTimeEdit(QTime(22, 0));
    m_vigilanteStartTimeEdit->setDisplayFormat("HH:mm");
    m_vigilanteEndTimeEdit = new QTimeEdit(QTime(7, 0));
    m_vigilanteEndTimeEdit->setDisplayFormat("HH:mm");

    form->addRow("Limite diário", m_vigilanteLimitSpin);
    form->addRow("Bloqueio inicia", m_vigilanteStartTimeEdit);
    form->addRow("Bloqueio termina", m_vigilanteEndTimeEdit);

    protectionLayout->addWidget(m_vigilanteDailyLimitCheck);
    protectionLayout->addWidget(m_vigilanteNightBlockCheck);
    protectionLayout->addWidget(daysWidget);
    protectionLayout->addLayout(form);

    m_vigilanteAppsGroup = new QGroupBox("Apps monitorados");
    auto *appsGroupLayout = new QVBoxLayout(m_vigilanteAppsGroup);
    appsGroupLayout->setContentsMargins(14, 16, 14, 14);
    appsGroupLayout->setSpacing(12);
    m_vigilanteAppsList = new QListWidget();
    m_vigilanteAppsList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_vigilanteAppsList->setAlternatingRowColors(true);

    auto *appsButtons = new QHBoxLayout();
    auto *addAppBtn = new QPushButton("Adicionar app");
    auto *removeAppBtn = new QPushButton("Remover selecionados");
    addAppBtn->setIcon(style()->standardIcon(QStyle::SP_FileDialogNewFolder));
    removeAppBtn->setIcon(style()->standardIcon(QStyle::SP_TrashIcon));
    appsButtons->addWidget(addAppBtn);
    appsButtons->addWidget(removeAppBtn);
    appsButtons->addStretch();
    appsGroupLayout->addWidget(m_vigilanteAppsList);
    appsGroupLayout->addLayout(appsButtons);

    // --- Right side: Status Box ---
    m_vigilanteStatusBox = new QGroupBox("Status");
    m_vigilanteStatusBox->setMaximumWidth(180);
    m_vigilanteStatusBox->setMaximumHeight(160);
    auto *statusBoxLayout = new QVBoxLayout(m_vigilanteStatusBox);
    statusBoxLayout->setContentsMargins(14, 16, 14, 14);
    statusBoxLayout->setSpacing(14);

    m_vigilanteRemainingTimeLabel = new QLabel("--:--");
    QFont timeFont = m_vigilanteRemainingTimeLabel->font();
    timeFont.setBold(true);
    timeFont.setPointSize(std::max(22, timeFont.pointSize() + 10));
    m_vigilanteRemainingTimeLabel->setFont(timeFont);
    m_vigilanteRemainingTimeLabel->setAlignment(Qt::AlignCenter);
    m_vigilanteRemainingTimeLabel->setStyleSheet(
        "QLabel { padding: 8px; border-radius: 6px; background-color: palette(alternate-base); }");

    m_vigilanteUsageInfoLabel = new QLabel("Usado hoje: -- / -- min");
    m_vigilanteUsageInfoLabel->setAlignment(Qt::AlignCenter);
    m_vigilanteUsageInfoLabel->setWordWrap(true);

    statusBoxLayout->addWidget(m_vigilanteRemainingTimeLabel);
    statusBoxLayout->addWidget(m_vigilanteUsageInfoLabel);

    // --- Horizontal layout: left (controls) + right (status) ---
    auto *contentLayout = new QHBoxLayout();
    contentLayout->setSpacing(16);
    contentLayout->setContentsMargins(0, 0, 0, 0);

    auto *leftWidget = new QWidget();
    auto *leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(14);
    leftLayout->addWidget(m_vigilanteProtectionGroup);
    leftLayout->addWidget(m_vigilanteAppsGroup, 1);

    contentLayout->addWidget(leftWidget, 1);
    contentLayout->addWidget(m_vigilanteStatusBox, 0);

    auto *mainButtons = new QHBoxLayout();
    m_vigilanteSaveButton = new QPushButton("Salvar configuração");
    m_vigilanteSaveButton->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
    mainButtons->addWidget(m_vigilanteSaveButton);
    mainButtons->addStretch();

    layout->addWidget(m_vigilanteEnabledCheck);
    layout->addWidget(m_vigilanteInfoLabel);
    layout->addLayout(contentLayout, 1);
    layout->addLayout(mainButtons);
    layout->addStretch();

    connect(addAppBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString value = QInputDialog::getText(this,
                                                    "Adicionar app",
                                                    "Nome/classe/processo para bloquear:",
                                                    QLineEdit::Normal,
                                                    QString(),
                                                    &ok)
                                  .trimmed();
        if (!ok || value.isEmpty()) {
            return;
        }
        m_vigilanteAppsList->addItem(value);
    });

    connect(removeAppBtn, &QPushButton::clicked, this, [this]() {
        qDeleteAll(m_vigilanteAppsList->selectedItems());
    });

    connect(m_vigilanteSaveButton, &QPushButton::clicked, this, &MainWindow::saveVigilanteSettings);
    connect(m_vigilanteEnabledCheck, &QCheckBox::toggled, this, [this](bool enabled) {
        updateVigilanteUiState();
        if (!syncVigilanteServiceEnabled(enabled)) {
            return;
        }
        refreshVigilanteStatus();
    });
    connect(m_vigilanteDailyLimitCheck, &QCheckBox::toggled, this, &MainWindow::updateVigilanteUiState);
    connect(m_vigilanteNightBlockCheck, &QCheckBox::toggled, this, &MainWindow::updateVigilanteUiState);

    m_tabWidget->addTab(tab, "Vigilante");
}

void MainWindow::updatePomodoroUi() {
    if (!m_pomodoroCountdownLabel || !m_pomodoroStateLabel) {
        return;
    }

    const int safeSeconds = std::max(0, m_pomodoroRemainingSeconds);
    const int minutes = safeSeconds / 60;
    const int seconds = safeSeconds % 60;
    m_pomodoroCountdownLabel->setText(QString("%1:%2")
                                          .arg(minutes, 2, 10, QChar('0'))
                                          .arg(seconds, 2, 10, QChar('0')));

    const bool onBreak = m_pomodoroOnBreak;
    m_pomodoroStateLabel->setText(onBreak ? "Pausa" : "Foco");

    // Color-code state label and countdown
    const QString focusColor = "#e74c3c";   // red
    const QString breakColor = "#3498db";   // blue
    const QString idleColor  = "#95a5a6";   // gray
    const QString stateColor = m_pomodoroRunning ? (onBreak ? breakColor : focusColor) : idleColor;

    m_pomodoroStateLabel->setStyleSheet(
        QString("QLabel { font-weight: bold; font-size: 14px; padding: 4px 16px; "
                "border-radius: 12px; background-color: palette(alternate-base); color: %1; }")
            .arg(stateColor));

    // Progress bar
    const int totalSeconds = (onBreak ? m_pomodoroBreakSpin->value() : m_pomodoroFocusSpin->value()) * 60;
    const int elapsedSeconds = totalSeconds - safeSeconds;
    const int progressPct = totalSeconds > 0 ? (elapsedSeconds * 100 / totalSeconds) : 0;
    if (m_pomodoroProgressBar) {
        m_pomodoroProgressBar->setValue(m_pomodoroRunning ? progressPct : 0);
    }

    // Button states
    if (m_pomodoroStartButton) {
        m_pomodoroStartButton->setEnabled(!m_pomodoroRunning);
    }
    if (m_pomodoroPauseButton) {
        m_pomodoroPauseButton->setEnabled(m_pomodoroRunning);
    }
}

void MainWindow::onPomodoroTick() {
    if (!m_pomodoroRunning) {
        return;
    }

    m_pomodoroRemainingSeconds -= 1;
    if (m_pomodoroRemainingSeconds > 0) {
        updatePomodoroUi();
        return;
    }

    // Session just finished — increment counter if it was a focus session
    if (!m_pomodoroOnBreak) {
        m_pomodoroCompletedSessions++;
        if (m_pomodoroSessionLabel) {
            m_pomodoroSessionLabel->setText(
                QString("Sessões completas: %1").arg(m_pomodoroCompletedSessions));
        }
    }

    m_pomodoroOnBreak = !m_pomodoroOnBreak;
    m_pomodoroRemainingSeconds = (m_pomodoroOnBreak ? m_pomodoroBreakSpin->value()
                                                     : m_pomodoroFocusSpin->value()) * 60;

    if (m_notifications) {
        m_notifications->triggerActionNotification(
            "Pomodoro",
            m_pomodoroOnBreak ? "Hora de pausar." : "Hora de focar novamente.",
            QString(),
            "clock",
            {},
            nullptr);
    }

    showTransientStatus(m_pomodoroOnBreak ? "Pomodoro: pausa iniciada." : "Pomodoro: foco retomado.");
    updatePomodoroUi();
}

void MainWindow::startPomodoro() {
    if (m_pomodoroRemainingSeconds <= 0) {
        m_pomodoroRemainingSeconds = m_pomodoroFocusSpin->value() * 60;
        m_pomodoroOnBreak = false;
    }
    m_pomodoroRunning = true;
    m_pomodoroTimer.start();
    updatePomodoroUi();
}

void MainWindow::pausePomodoro() {
    m_pomodoroRunning = false;
    m_pomodoroTimer.stop();
    updatePomodoroUi();
}

void MainWindow::resetPomodoro() {
    m_pomodoroRunning = false;
    m_pomodoroOnBreak = false;
    m_pomodoroTimer.stop();
    m_pomodoroRemainingSeconds = m_pomodoroFocusSpin ? m_pomodoroFocusSpin->value() * 60 : 25 * 60;
    m_pomodoroCompletedSessions = 0;
    if (m_pomodoroSessionLabel) {
        m_pomodoroSessionLabel->setText("Sessões completas: 0");
    }
    updatePomodoroUi();
}

void MainWindow::loadVigilanteSettings() {
    ensureLocalVigilanteEnvironment();
    const QHash<QString, QString> config = readShellConfigFile(vigilanteLocalConfigPath());

    const bool dailyLimitEnabled = config.value("ENABLE_DAILY_LIMIT", "1") == "1";
    const bool nightBlockEnabled = config.value("ENABLE_NIGHT_BLOCK", "1") == "1";
    const QString activeDaysCsv = config.value("ACTIVE_DAYS", "1,2,3,4,5");
    const QStringList activeDayParts = activeDaysCsv.split(',', Qt::SkipEmptyParts);
    QSet<int> activeDaySet;
    for (const QString &part : activeDayParts) {
        bool ok = false;
        const int d = part.trimmed().toInt(&ok);
        if (ok && d >= 1 && d <= 7) {
            activeDaySet.insert(d);
        }
    }
    const int limitMinutes = config.value("LIMITE_MINUTOS", "120").toInt();
    const QTime startTime(config.value("HORA_PROIBIDA_INICIO", "22").toInt(),
                          config.value("MINUTO_PROIBIDO_INICIO", "0").toInt());
    const QTime endTime(config.value("HORA_PROIBIDA_FIM", "7").toInt(),
                        config.value("MINUTO_PROIBIDO_FIM", "0").toInt());

    if (m_vigilanteEnabledCheck) {
        const QSignalBlocker blocker(m_vigilanteEnabledCheck);
        m_vigilanteEnabledCheck->setChecked(true);
    }
    if (m_vigilanteDailyLimitCheck) {
        m_vigilanteDailyLimitCheck->setChecked(dailyLimitEnabled);
    }
    if (m_vigilanteNightBlockCheck) {
        m_vigilanteNightBlockCheck->setChecked(nightBlockEnabled);
    }
    for (int i = 0; i < 7; ++i) {
        if (m_vigilanteDayChecks[i]) {
            const QSignalBlocker blocker(m_vigilanteDayChecks[i]);
            m_vigilanteDayChecks[i]->setChecked(activeDaySet.contains(i + 1));
        }
    }
    if (m_vigilanteLimitSpin) {
        m_vigilanteLimitSpin->setValue(limitMinutes);
    }
    if (m_vigilanteStartTimeEdit) {
        m_vigilanteStartTimeEdit->setTime(startTime.isValid() ? startTime : QTime(22, 0));
    }
    if (m_vigilanteEndTimeEdit) {
        m_vigilanteEndTimeEdit->setTime(endTime.isValid() ? endTime : QTime(7, 0));
    }

    updateVigilanteUiState();
    updateVigilanteRemainingTime();
}

void MainWindow::saveVigilanteSettings() {
    if (!saveVigilanteBlacklist()) {
        return;
    }

    ensureLocalVigilanteEnvironment();
    QFile file(vigilanteLocalConfigPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::warning(this,
                             "Vigilante",
                             QString("Falha ao salvar %1.").arg(vigilanteLocalConfigPath()));
        return;
    }

    QTextStream stream(&file);
    const QTime startTime = m_vigilanteStartTimeEdit ? m_vigilanteStartTimeEdit->time() : QTime(22, 0);
    const QTime endTime = m_vigilanteEndTimeEdit ? m_vigilanteEndTimeEdit->time() : QTime(7, 0);
    QStringList activeDayList;
    for (int i = 0; i < 7; ++i) {
        if (m_vigilanteDayChecks[i] && m_vigilanteDayChecks[i]->isChecked()) {
            activeDayList.append(QString::number(i + 1));
        }
    }
    stream << "BLACKLIST=\"" << vigilanteLocalBlacklistPath() << "\"\n";
    stream << "ENABLE_DAILY_LIMIT=" << ((m_vigilanteDailyLimitCheck && m_vigilanteDailyLimitCheck->isChecked()) ? 1 : 0) << "\n";
    stream << "ENABLE_NIGHT_BLOCK=" << ((m_vigilanteNightBlockCheck && m_vigilanteNightBlockCheck->isChecked()) ? 1 : 0) << "\n";
    stream << "ACTIVE_DAYS=" << activeDayList.join(',') << "\n";
    stream << "LIMITE_MINUTOS=" << (m_vigilanteLimitSpin ? m_vigilanteLimitSpin->value() : 120) << "\n";
    stream << "HORA_PROIBIDA_INICIO=" << startTime.hour() << "\n";
    stream << "MINUTO_PROIBIDO_INICIO=" << startTime.minute() << "\n";
    stream << "HORA_PROIBIDA_FIM=" << endTime.hour() << "\n";
    stream << "MINUTO_PROIBIDO_FIM=" << endTime.minute() << "\n";

    showTransientStatus("Configurações do Vigilante salvas.");
}

void MainWindow::loadVigilanteBlacklist() {
    if (!m_vigilanteAppsList) {
        return;
    }

    ensureLocalVigilanteEnvironment();
    m_vigilanteAppsList->clear();
    QFile file(vigilanteLocalBlacklistPath());
    if (!file.exists()) {
        return;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        showTransientStatus("Não foi possível ler a blacklist.");
        return;
    }

    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        m_vigilanteAppsList->addItem(line);
    }

    showTransientStatus(QString("Blacklist carregada (%1 app(s)).").arg(m_vigilanteAppsList->count()));
}

bool MainWindow::saveVigilanteBlacklist() {
    if (!m_vigilanteAppsList) {
        return false;
    }

    ensureLocalVigilanteEnvironment();
    QFile file(vigilanteLocalBlacklistPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::warning(this,
                             "Vigilante",
                             "Falha ao salvar blacklist local do Vigilante.");
        return false;
    }

    QTextStream stream(&file);
    stream << "# Gerado pelo Lembrei Desktop\n";
    for (int i = 0; i < m_vigilanteAppsList->count(); ++i) {
        const QListWidgetItem *item = m_vigilanteAppsList->item(i);
        if (!item) {
            continue;
        }
        const QString value = item->text().trimmed();
        if (!value.isEmpty()) {
            stream << value << "\n";
        }
    }

    return true;
}

void MainWindow::updateVigilanteUiState() {
    QString serviceDetail;
    m_vigilanteServiceAvailable = queryVigilanteServiceAvailability(&serviceDetail);

    const bool vigilanteEnabled = m_vigilanteEnabledCheck && m_vigilanteEnabledCheck->isChecked();
    const bool dailyEnabled = vigilanteEnabled && m_vigilanteDailyLimitCheck && m_vigilanteDailyLimitCheck->isChecked();
    const bool nightEnabled = vigilanteEnabled && m_vigilanteNightBlockCheck && m_vigilanteNightBlockCheck->isChecked();

    if (m_vigilanteInfoLabel) {
        if (m_vigilanteServiceAvailable) {
            m_vigilanteInfoLabel->setText(
                "<span style='color:#1f7a4d; font-weight:600;'>OK</span> Integração opcional disponível.");
            m_vigilanteInfoLabel->setToolTip("O serviço externo vigilante.timer está disponível neste sistema.");
            m_vigilanteInfoLabel->setStyleSheet(
                "QLabel { padding: 8px 10px; border: 1px solid #9fd5b3; border-radius: 6px; "
                "background: #edf8f1; }");
        } else {
            m_vigilanteInfoLabel->setText(
                "<span style='color:#b03a2e; font-weight:700;'>X</span> Serviço indisponível no momento.");
            m_vigilanteInfoLabel->setToolTip(serviceDetail);
            m_vigilanteInfoLabel->setStyleSheet(
                "QLabel { padding: 8px 10px; border: 1px solid #e1b0aa; border-radius: 6px; "
                "background: #fff3f1; }");
        }
    }

    if (m_vigilanteProtectionGroup) {
        m_vigilanteProtectionGroup->setEnabled(m_vigilanteServiceAvailable && vigilanteEnabled);
    }
    if (m_vigilanteAppsGroup) {
        m_vigilanteAppsGroup->setEnabled(m_vigilanteServiceAvailable && vigilanteEnabled);
    }
    if (m_vigilanteEnabledCheck) {
        m_vigilanteEnabledCheck->setEnabled(m_vigilanteServiceAvailable);
        if (!m_vigilanteServiceAvailable) {
            const QSignalBlocker blocker(m_vigilanteEnabledCheck);
            m_vigilanteEnabledCheck->setChecked(false);
        }
    }
    if (m_vigilanteLimitSpin) {
        m_vigilanteLimitSpin->setEnabled(m_vigilanteServiceAvailable && dailyEnabled);
    }
    if (m_vigilanteStartTimeEdit) {
        m_vigilanteStartTimeEdit->setEnabled(m_vigilanteServiceAvailable && nightEnabled);
    }
    if (m_vigilanteEndTimeEdit) {
        m_vigilanteEndTimeEdit->setEnabled(m_vigilanteServiceAvailable && nightEnabled);
    }
    if (m_vigilanteSaveButton) {
        m_vigilanteSaveButton->setEnabled(m_vigilanteServiceAvailable);
    }
}

bool MainWindow::syncVigilanteServiceEnabled(bool enabled) {
    QString serviceDetail;
    if (!queryVigilanteServiceAvailability(&serviceDetail)) {
        QMessageBox::information(
            this,
            "Vigilante",
            "O Vigilante é uma integração opcional com um serviço externo Linux.\n\n"
            + serviceDetail);
        if (m_vigilanteEnabledCheck) {
            const QSignalBlocker blocker(m_vigilanteEnabledCheck);
            m_vigilanteEnabledCheck->setChecked(false);
        }
        updateVigilanteUiState();
        return false;
    }

    QProcess process;
    process.start("systemctl", enabled ? QStringList{"enable", "--now", "vigilante.timer"}
                                        : QStringList{"disable", "--now", "vigilante.timer"});
    process.waitForFinished(4000);

    if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        return true;
    }

    const QString errorText = QString::fromUtf8(process.readAllStandardError()).trimmed();
    QMessageBox::warning(this,
                         "Vigilante",
                         QString("Não foi possível %1 o Vigilante. %2")
                             .arg(enabled ? "ativar" : "desativar",
                                  errorText.isEmpty() ? "Verifique permissões do systemd." : errorText));

    if (m_vigilanteEnabledCheck) {
        const QSignalBlocker blocker(m_vigilanteEnabledCheck);
        m_vigilanteEnabledCheck->setChecked(!enabled);
    }
    updateVigilanteUiState();
    return false;
}

void MainWindow::refreshVigilanteStatus() {
    if (!m_vigilanteEnabledCheck) {
        return;
    }

    QString serviceDetail;
    m_vigilanteServiceAvailable = queryVigilanteServiceAvailability(&serviceDetail);
    if (!m_vigilanteServiceAvailable) {
        const QSignalBlocker blocker(m_vigilanteEnabledCheck);
        m_vigilanteEnabledCheck->setChecked(false);
        updateVigilanteUiState();
        updateVigilanteRemainingTime();
        return;
    }

    QProcess processEnabled;
    processEnabled.start("systemctl", {"is-enabled", "vigilante.timer"});
    processEnabled.waitForFinished(1500);
    const QString enabled = QString::fromUtf8(processEnabled.readAllStandardOutput()).trimmed();

    const QSignalBlocker blocker(m_vigilanteEnabledCheck);
    m_vigilanteEnabledCheck->setChecked(enabled == "enabled");
    updateVigilanteUiState();
    updateVigilanteRemainingTime();
}

void MainWindow::updateVigilanteRemainingTime() {
    if (!m_vigilanteRemainingTimeLabel || !m_vigilanteUsageInfoLabel) {
        return;
    }

    if (!m_vigilanteServiceAvailable) {
        m_vigilanteRemainingTimeLabel->setText("--");
        m_vigilanteRemainingTimeLabel->setStyleSheet(
            "QLabel { color: #7f8c8d; font-weight: 700; padding: 8px; border-radius: 6px; background-color: palette(alternate-base); }");
        m_vigilanteUsageInfoLabel->setText("Serviço externo não instalado");
        return;
    }

    // Check if daily limit is enabled
    const bool dailyEnabled = m_vigilanteDailyLimitCheck && m_vigilanteDailyLimitCheck->isChecked();

    if (!dailyEnabled) {
        m_vigilanteRemainingTimeLabel->setText("∞");
        m_vigilanteRemainingTimeLabel->setStyleSheet(
            "QLabel { padding: 8px; border-radius: 6px; background-color: palette(alternate-base); color: palette(mid); }");
        m_vigilanteUsageInfoLabel->setText("Limite diário desativado");
        return;
    }

    // Read log file asynchronously to avoid blocking the UI thread
    const QString logPath = "/var/log/uso_jogo.log";
    const QString today = QDate::currentDate().toString("yyyy-MM-dd");

    m_vigilanteUsageFuture = std::async(std::launch::async, [logPath, today]() -> int {
        QFile file(logPath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return 0;
        }
        int count = 0;
        QTextStream stream(&file);
        while (!stream.atEnd()) {
            const QString line = stream.readLine();
            if (line.startsWith("[" + today)) {
                count++;
            }
        }
        return count;
    });

    // Poll for result without blocking the UI thread
    QTimer::singleShot(50, this, [this]() {
        if (m_vigilanteUsageFuture.valid()
            && m_vigilanteUsageFuture.wait_for(std::chrono::milliseconds(0))
                   == std::future_status::ready) {
            onVigilanteUsageComputed(m_vigilanteUsageFuture.get());
        } else {
            // Still computing, retry shortly
            QTimer::singleShot(50, this, [this]() {
                if (m_vigilanteUsageFuture.valid()
                    && m_vigilanteUsageFuture.wait_for(std::chrono::milliseconds(0))
                           == std::future_status::ready) {
                    onVigilanteUsageComputed(m_vigilanteUsageFuture.get());
                }
            });
        }
    });
}

void MainWindow::onVigilanteUsageComputed(int usedMinutes) {
    if (!m_vigilanteRemainingTimeLabel || !m_vigilanteUsageInfoLabel) {
        return;
    }

    const int limitMinutes = m_vigilanteLimitSpin ? m_vigilanteLimitSpin->value() : 120;
    const int remainingMinutes = qMax(0, limitMinutes - usedMinutes);
    const int hours = remainingMinutes / 60;
    const int mins = remainingMinutes % 60;

    // Color coding based on remaining time (same thresholds as the vigilante script)
    QString remainingColor;
    if (remainingMinutes <= 0) {
        remainingColor = "color: #e74c3c;"; // Red - limit reached
    } else if (remainingMinutes <= 5) {
        remainingColor = "color: #e67e22;"; // Orange - critical
    } else if (remainingMinutes <= 10) {
        remainingColor = "color: #f39c12;"; // Yellow-orange - warning
    } else if (remainingMinutes <= 30) {
        remainingColor = "color: #3498db;"; // Blue - caution
    } else {
        remainingColor = "color: #2ecc71;"; // Green - OK
    }

    QString timeText;
    if (remainingMinutes <= 0) {
        timeText = "Esgotado";
    } else if (hours > 0) {
        timeText = QString("%1h%2m").arg(hours).arg(mins, 2, 10, QChar('0'));
    } else {
        timeText = QString("%1m").arg(mins);
    }

    m_vigilanteRemainingTimeLabel->setText(timeText);
    m_vigilanteRemainingTimeLabel->setStyleSheet(
        "QLabel { padding: 8px; border-radius: 6px; background-color: palette(alternate-base); " + remainingColor + " }");
    m_vigilanteUsageInfoLabel->setText(
        QString("Usado hoje: %1 / %2 min").arg(usedMinutes).arg(limitMinutes));
}

void MainWindow::initTray() {
    m_tray = new QSystemTrayIcon(this);
    m_tray->setIcon(style()->standardIcon(QStyle::SP_MessageBoxInformation));
    m_tray->setToolTip("Lembrei Desktop");

    auto *menu = new QMenu(this);
    QAction *restoreAction = menu->addAction(style()->standardIcon(QStyle::SP_DialogOpenButton), "Abrir");
    QAction *syncAction = menu->addAction(style()->standardIcon(QStyle::SP_BrowserReload), "Sincronizar agora");
    QAction *serverAction = menu->addAction(style()->standardIcon(QStyle::SP_DriveNetIcon), "Servidor...");
    auto *waterMenu = menu->addMenu("Water Mode");
    waterMenu->setIcon(QIcon::fromTheme(waterModeIconName(), style()->standardIcon(QStyle::SP_DriveDVDIcon)));
    m_waterCountdownAction = waterMenu->addAction("Status: --");
    m_waterCountdownAction->setEnabled(false);
    waterMenu->addSeparator();
    m_waterDrankAction = waterMenu->addAction("Bebi agora");
    m_waterSnoozeAction = waterMenu->addAction("Adiar 10 min");
    m_waterPauseAction = waterMenu->addAction("Pausar 1 h");
    waterMenu->addSeparator();
    m_waterSettingsAction = waterMenu->addAction("Configurar...");
    menu->addSeparator();
    QAction *quitAction = menu->addAction(style()->standardIcon(QStyle::SP_DialogCloseButton), "Sair");

    connect(restoreAction, &QAction::triggered, this, [this]() {
        showNormal();
        activateWindow();
    });
    connect(syncAction, &QAction::triggered, this, [this]() { syncNow(true); });
    connect(serverAction, &QAction::triggered, this, &MainWindow::openServerSettingsDialog);
    connect(m_waterDrankAction, &QAction::triggered, this, &MainWindow::markWaterDrankNow);
    connect(m_waterSnoozeAction, &QAction::triggered, this, [this]() { snoozeWaterReminder(10); });
    connect(m_waterPauseAction, &QAction::triggered, this, [this]() { pauseWaterModeForHours(1); });
    connect(m_waterSettingsAction, &QAction::triggered, this, &MainWindow::openWaterModeDialog);
    connect(quitAction, &QAction::triggered, this, [this]() {
        m_tray->hide();
        qApp->quit();
    });

    m_tray->setContextMenu(menu);
    m_tray->show();

    const bool waterEnabled = m_waterMode.enabled;
    m_waterDrankAction->setEnabled(waterEnabled);
    m_waterSnoozeAction->setEnabled(waterEnabled);
    m_waterPauseAction->setEnabled(waterEnabled);

    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Context) {
            return;
        }

        if (reason != QSystemTrayIcon::Trigger
            && reason != QSystemTrayIcon::DoubleClick
            && reason != QSystemTrayIcon::Unknown) {
            return;
        }

        // Waybar may keep tray interactions "stuck" if we change window state
        // immediately inside activation callback. Defer a tiny bit and coalesce duplicates.
        if (m_trayToggleQueued) {
            return;
        }
        m_trayToggleQueued = true;

        QTimer::singleShot(kTrayToggleDebounceMs, this, [this]() {
            m_trayToggleQueued = false;
            if (isVisible() && !isMinimized()) {
                hide();
            } else {
                showNormal();
                activateWindow();
                raise();
            }
        });
    });
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (m_tray && m_tray->isVisible()) {
        hide();
        event->ignore();
        m_tray->showMessage("Lembrei", "Aplicativo minimizado para a bandeja.", QSystemTrayIcon::Information, 3000);
        return;
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::loadTasks() {
    purgeOldDeletedTasks();
    m_tasks = m_repo.loadAll();
    applyDailyRolloverIfNeeded();
    refreshLists();
}

bool MainWindow::persistTask(const Task &task) {
    if (!m_repo.upsert(task)) {
        m_statusLabel->setText("Erro ao salvar local: " + m_repo.lastError());
        return false;
    }
    return true;
}

qint64 MainWindow::currentEpochDay() const {
    return QDate(1970, 1, 1).daysTo(QDate::currentDate());
}

bool MainWindow::isTaskCompletedForToday(const Task &task) const {
    if (task.reminderType == "FREQUENT") {
        return task.completedForEpochDay == currentEpochDay();
    }
    return task.completed;
}

qint64 MainWindow::computeFirstFrequentDue(const QString &weekdaysCsv, int hour, int minute) const {
    const QList<int> days = parseWeekdays(weekdaysCsv);
    const QDateTime now = QDateTime::currentDateTime();

    for (int i = 0; i < 14; ++i) {
        const QDate date = now.date().addDays(i);
        if (!days.contains(date.dayOfWeek())) {
            continue;
        }

        const QDateTime candidate(date, QTime(hour, minute));
        if (candidate > now) {
            return candidate.toMSecsSinceEpoch();
        }
    }

    return now.addDays(1).toMSecsSinceEpoch();
}

QString MainWindow::selectedTaskId(bool completedList) const {
    const QTableWidget *table = completedList ? m_completedTable : m_pendingTable;
    return taskIdAtRow(table, table->currentRow());
}

QString MainWindow::taskIdAtRow(const QTableWidget *table, int row) const {
    if (!table || row < 0 || row >= table->rowCount()) {
        return QString();
    }
    const QTableWidgetItem *titleItem = table->item(row, 0);
    if (!titleItem) {
        return QString();
    }
    return titleItem->data(Qt::UserRole).toString();
}

Task *MainWindow::findTaskById(const QString &id) {
    for (Task &task : m_tasks) {
        if (task.id == id) {
            return &task;
        }
    }
    return nullptr;
}

void MainWindow::refreshLists() {
    QSet<QString> selectedPendingIds;
    QSet<QString> selectedCompletedIds;

    if (m_pendingTable && m_pendingTable->selectionModel()) {
        const QModelIndexList selectedRows = m_pendingTable->selectionModel()->selectedRows(0);
        for (const QModelIndex &index : selectedRows) {
            const QString id = taskIdAtRow(m_pendingTable, index.row());
            if (!id.isEmpty()) {
                selectedPendingIds.insert(id);
            }
        }
    }

    if (m_completedTable && m_completedTable->selectionModel()) {
        const QModelIndexList selectedRows = m_completedTable->selectionModel()->selectedRows(0);
        for (const QModelIndex &index : selectedRows) {
            const QString id = taskIdAtRow(m_completedTable, index.row());
            if (!id.isEmpty()) {
                selectedCompletedIds.insert(id);
            }
        }
    }

    std::sort(m_tasks.begin(), m_tasks.end(), [](const Task &a, const Task &b) {
        return a.dueDateEpochMillis < b.dueDateEpochMillis;
    });

    m_pendingTable->setRowCount(0);
    m_completedTable->setRowCount(0);

    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    for (const Task &task : m_tasks) {
        if (task.deleted) {
            continue;
        }

        const bool overdue = !isTaskCompletedForToday(task) && task.dueDateEpochMillis < now;

        if (isTaskCompletedForToday(task)) {
            const int row = m_completedTable->rowCount();
            m_completedTable->insertRow(row);

            auto *title = new QTableWidgetItem(task.title);
            title->setData(Qt::UserRole, task.id);
            title->setToolTip(task.title);
            QFont font = title->font();
            font.setBold(true);
            title->setFont(font);
            title->setForeground(QBrush(palette().color(QPalette::Disabled, QPalette::Text)));

            QString completedDueText = dueLabel(task.dueDateEpochMillis);
            if (task.reminderType == "FREQUENT" && task.completedForEpochDay == currentEpochDay()) {
                if (task.timeHour >= 0 && task.timeMinute >= 0) {
                    completedDueText = QString("Hoje %1").arg(QTime(task.timeHour, task.timeMinute).toString("HH:mm"));
                } else {
                    completedDueText = "Hoje";
                }
            }
            auto *due = new QTableWidgetItem(completedDueText);
            auto *type = new QTableWidgetItem(reminderTypeLabel(task.reminderType));
            auto *syncStatus = new QTableWidgetItem();
            syncStatus->setFlags(syncStatus->flags() & ~Qt::ItemIsEditable);
            syncStatus->setTextAlignment(Qt::AlignCenter);
            syncStatus->setText("●");
            QFont syncFont = syncStatus->font();
            syncFont.setBold(true);
            syncFont.setPointSize(syncFont.pointSize() + 2);
            syncStatus->setFont(syncFont);
            syncStatus->setForeground(task.dirty ? QBrush(QColor(230, 126, 34))
                                                 : QBrush(QColor(39, 174, 96)));
            syncStatus->setToolTip(task.dirty ? "Não sincronizado" : "Sincronizado");
            auto *undoCheck = new QCheckBox();
            undoCheck->setChecked(true);
            undoCheck->setToolTip("Desmarque para desconcluir o lembrete.");
            auto *undoContainer = new QWidget();
            auto *undoLayout = new QHBoxLayout(undoContainer);
            undoLayout->setContentsMargins(0, 0, 4, 0);
            undoLayout->addWidget(undoCheck);
            undoLayout->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            connect(undoCheck, &QCheckBox::toggled, this, [this, id = task.id](bool checked) {
                if (!checked) {
                    uncompleteTaskById(id);
                }
            });

            m_completedTable->setItem(row, 0, title);
            m_completedTable->setItem(row, 1, due);
            m_completedTable->setItem(row, 2, type);
            m_completedTable->setItem(row, 3, syncStatus);
            m_completedTable->setCellWidget(row, 4, undoContainer);

            if (selectedCompletedIds.contains(task.id)) {
                m_completedTable->selectRow(row);
            }
        } else {
            const int row = m_pendingTable->rowCount();
            m_pendingTable->insertRow(row);

            auto *title = new QTableWidgetItem(task.title);
            title->setData(Qt::UserRole, task.id);
            title->setToolTip(task.title);
            title->setIcon(style()->standardIcon(QStyle::SP_MessageBoxInformation));
            QFont font = title->font();
            font.setBold(true);
            title->setFont(font);

            auto *due = new QTableWidgetItem(dueLabel(task.dueDateEpochMillis));
            auto *type = new QTableWidgetItem(reminderTypeLabel(task.reminderType));

            if (overdue) {
                const QBrush overdueBrush(QColor(198, 40, 40));
                title->setForeground(overdueBrush);
                due->setForeground(overdueBrush);
            }

            auto *syncStatus = new QTableWidgetItem();
            syncStatus->setFlags(syncStatus->flags() & ~Qt::ItemIsEditable);
            syncStatus->setTextAlignment(Qt::AlignCenter);
            syncStatus->setText("●");
            QFont syncFont = syncStatus->font();
            syncFont.setBold(true);
            syncFont.setPointSize(syncFont.pointSize() + 2);
            syncStatus->setFont(syncFont);
            syncStatus->setForeground(task.dirty ? QBrush(QColor(230, 126, 34))
                                                 : QBrush(QColor(39, 174, 96)));
            syncStatus->setToolTip(task.dirty ? "Não sincronizado" : "Sincronizado");
            auto *completeCheck = new QCheckBox();
            completeCheck->setChecked(false);
            completeCheck->setToolTip("Marcar tarefa como concluida.");
            auto *checkContainer = new QWidget();
            auto *checkLayout = new QHBoxLayout(checkContainer);
            checkLayout->setContentsMargins(0, 0, 4, 0);
            checkLayout->addWidget(completeCheck);
            checkLayout->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            connect(completeCheck, &QCheckBox::toggled, this, [this, id = task.id](bool checked) {
                if (checked) {
                    completeTaskById(id);
                }
            });

            m_pendingTable->setItem(row, 0, title);
            m_pendingTable->setItem(row, 1, due);
            m_pendingTable->setItem(row, 2, type);
            m_pendingTable->setItem(row, 3, syncStatus);
            m_pendingTable->setCellWidget(row, 4, checkContainer);

            if (selectedPendingIds.contains(task.id)) {
                m_pendingTable->selectRow(row);
            }
        }
    }

    updateSummaryStatus();
    updateTaskFooterStatus();
    refreshSelectionUiState();
}

void MainWindow::updateSummaryStatus() {
    if (!m_statusLabel || !m_pendingTable || !m_completedTable) {
        return;
    }

    m_statusLabel->setText(QString("Pendentes: %1 • Concluídos: %2")
                               .arg(m_pendingTable->rowCount())
                               .arg(m_completedTable->rowCount()));
}

void MainWindow::updateTaskFooterStatus() {
    if (!m_taskStatusLabel || !m_pendingTable || !m_completedTable) {
        return;
    }

    QString selectedId;

    const auto pickSelectedId = [this](QTableWidget *table) {
        if (!table || !table->selectionModel()) {
            return QString();
        }

        const QModelIndexList rows = table->selectionModel()->selectedRows(0);
        if (rows.isEmpty()) {
            return QString();
        }

        return taskIdAtRow(table, rows.first().row());
    };

    selectedId = pickSelectedId(m_pendingTable);
    if (selectedId.isEmpty()) {
        selectedId = pickSelectedId(m_completedTable);
    }

    if (selectedId.isEmpty()) {
        m_taskStatusLabel->clear();
        m_taskStatusLabel->hide();
        return;
    }

    const Task *selectedTask = nullptr;
    for (const Task &task : m_tasks) {
        if (task.id == selectedId) {
            selectedTask = &task;
            break;
        }
    }

    if (!selectedTask) {
        m_taskStatusLabel->clear();
        m_taskStatusLabel->hide();
        return;
    }

    QString nextOccurrence;
    if (selectedTask->reminderType == "FREQUENT") {
        const qint64 nextDue = computeFirstFrequentDue(selectedTask->weekdaysCsv,
                                                       selectedTask->timeHour,
                                                       selectedTask->timeMinute);
        nextOccurrence = QString(" &nbsp;•&nbsp; <b>Próxima ocorrência:</b> %1").arg(dueLabelDetailed(nextDue).toHtmlEscaped());
    }

    const QString titleEscaped = selectedTask->title.toHtmlEscaped();
    const QString typeEscaped = reminderTypeLabel(selectedTask->reminderType).toHtmlEscaped();

    m_taskStatusLabel->setText(
        QString("<span style='color:#93c5fd;'>ⓘ</span>"
                " &nbsp;<b>Título:</b> %1"
                " &nbsp;•&nbsp; <b>Tipo:</b> %2%3")
            .arg(titleEscaped,
                 typeEscaped,
                 nextOccurrence)
    );
    m_taskStatusLabel->show();
}

void MainWindow::showTransientStatus(const QString &text, int timeoutMs) {
    if (!m_statusLabel) {
        return;
    }

    m_statusLabel->setText(text);
    QTimer::singleShot(timeoutMs, this, [this, text]() {
        if (m_statusLabel && m_statusLabel->text() == text) {
            updateSummaryStatus();
        }
    });
}

void MainWindow::addTask() {
    const TaskDialogResult data = showTaskDialog(this, nullptr);
    if (!data.accepted) {
        return;
    }

    Task task;
    task.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
    task.title = data.title;
    task.reminderType = data.reminderType;
    task.weekdaysCsv = data.weekdaysCsv;
    task.timeHour = data.timeHour;
    task.timeMinute = data.timeMinute;
    task.notificationSoundUri = data.notificationSoundUri;
    task.alarmMode = data.alarmMode;
    task.completed = false;
    task.completedForEpochDay = -1;
    task.deleted = false;
    task.updatedAtEpochMillis = currentEpochMillis();
    task.dirty = true;

    if (task.reminderType == "FREQUENT") {
        task.dueDateEpochMillis = computeFirstFrequentDue(task.weekdaysCsv, task.timeHour, task.timeMinute);
    } else {
        task.dueDateEpochMillis = data.dueDateEpochMillis;
    }

    m_tasks.push_back(task);
    persistTask(task);
    refreshLists();
    scheduleNextNotificationCheck();
    requestAutoSync();
}

void MainWindow::quickAddTask() {
    bool ok = false;
    const QString text = QInputDialog::getText(
        this,
        "Entrada rapida",
        "Exemplos:\n- pagar luz amanha 08:00\n- reuniao segunda 14:30\n- remedio todo dia 21:30",
        QLineEdit::Normal,
        QString(),
        &ok
    );

    if (!ok) {
        return;
    }

    const QuickEntryResult parsed = parseQuickEntry(text);
    if (!parsed.accepted) {
        QMessageBox::warning(this, "Entrada rapida", parsed.error);
        return;
    }

    Task task;
    task.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
    task.title = parsed.title;
    task.reminderType = parsed.reminderType;
    task.weekdaysCsv = parsed.weekdaysCsv;
    task.timeHour = parsed.timeHour;
    task.timeMinute = parsed.timeMinute;
    task.notificationSoundUri.clear();
    task.completed = false;
    task.completedForEpochDay = -1;
    task.deleted = false;
    task.updatedAtEpochMillis = currentEpochMillis();
    task.dirty = true;

    if (task.reminderType == "FREQUENT") {
        task.dueDateEpochMillis = computeFirstFrequentDue(task.weekdaysCsv, task.timeHour, task.timeMinute);
    } else {
        task.dueDateEpochMillis = parsed.dueDateEpochMillis;
    }

    m_tasks.push_back(task);
    persistTask(task);
    refreshLists();
    scheduleNextNotificationCheck();
    m_statusLabel->setText("Lembrete criado via entrada rapida.");
    requestAutoSync();
}

void MainWindow::copySelectedTask() {
    copyTasksByIds(selectedTaskIds());
}

void MainWindow::copyTasksByIds(const QStringList &ids) {
    QList<Task> copied;
    for (const QString &id : ids) {
        Task *task = findTaskById(id);
        if (task) {
            copied.push_back(*task);
        }
    }

    if (copied.isEmpty()) {
        QMessageBox::information(this, "Copiar", "Selecione uma tarefa para copiar.");
        return;
    }

    m_copiedTasks = copied;
    m_hasCopiedTask = true;
    refreshClipboardUiState();
    m_statusLabel->setText(QString("%1 lembrete(s) copiado(s).").arg(m_copiedTasks.size()));
}

void MainWindow::copyTaskById(const QString &id) {
    Task *task = findTaskById(id);
    if (!task) {
        return;
    }

    m_copiedTasks = { *task };
    m_hasCopiedTask = true;
    refreshClipboardUiState();
    m_statusLabel->setText("Lembrete copiado.");
}

void MainWindow::pasteCopiedTask() {
    if (!m_hasCopiedTask) {
        QMessageBox::information(this, "Colar", "Nenhum lembrete copiado.");
        return;
    }

    const qint64 now = currentEpochMillis();
    int pastedCount = 0;

    if (m_copiedTasks.size() > 1) {
        const auto confirm = QMessageBox::question(
            this,
            "Colar",
            QString("Deseja colar %1 lembretes?").arg(m_copiedTasks.size())
        );
        if (confirm != QMessageBox::Yes) {
            return;
        }
    }

    for (const Task &source : m_copiedTasks) {
        Task pasted = source;

        pasted.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
        pasted.title = pasted.title + " (copia)";
        pasted.updatedAtEpochMillis = now;
        pasted.deleted = false;
        pasted.completed = false;
        pasted.completedForEpochDay = -1;
        pasted.lastNotifiedEpochMillis = 0;
        pasted.dirty = true;

        if (pasted.reminderType == "FREQUENT") {
            pasted.dueDateEpochMillis = computeFirstFrequentDue(pasted.weekdaysCsv, pasted.timeHour, pasted.timeMinute);
        } else if (pasted.dueDateEpochMillis <= now) {
            const QDateTime originalDue = QDateTime::fromMSecsSinceEpoch(pasted.dueDateEpochMillis).toLocalTime();
            QDateTime candidate(QDate::currentDate(), originalDue.time());
            if (candidate.toMSecsSinceEpoch() <= now) {
                candidate = candidate.addDays(1);
            }
            pasted.dueDateEpochMillis = candidate.toMSecsSinceEpoch();
        }

        m_tasks.push_back(pasted);
        persistTask(pasted);
        pastedCount += 1;
    }

    refreshLists();
    scheduleNextNotificationCheck();
    m_statusLabel->setText(QString("%1 lembrete(s) colado(s).").arg(pastedCount));
    requestAutoSync();
}

void MainWindow::refreshClipboardUiState() {
    if (m_pasteButton) {
        m_pasteButton->setEnabled(m_hasCopiedTask);
    }
    if (m_pasteAction) {
        m_pasteAction->setEnabled(m_hasCopiedTask);
    }
}

QStringList MainWindow::selectedTaskIds() const {
    QSet<QString> ids;

    const auto collectFrom = [&](QTableWidget *table) {
        if (!table || !table->selectionModel()) {
            return;
        }

        const QModelIndexList rows = table->selectionModel()->selectedRows(0);
        for (const QModelIndex &index : rows) {
            const QString id = taskIdAtRow(table, index.row());
            if (!id.isEmpty()) {
                ids.insert(id);
            }
        }
    };

    collectFrom(m_pendingTable);
    collectFrom(m_completedTable);
    return ids.values();
}

void MainWindow::refreshSelectionUiState() {
    const int selectedCount = selectedTaskIds().size();

    if (m_editButton) {
        m_editButton->setVisible(selectedCount <= 1);
        m_editButton->setEnabled(selectedCount == 1);
    }

    if (m_deleteButton) {
        m_deleteButton->setEnabled(selectedCount >= 1);
    }
}

void MainWindow::editSelectedTask() {
    QString id = selectedTaskId(false);
    if (id.isEmpty()) {
        id = selectedTaskId(true);
    }
    if (id.isEmpty()) {
        QMessageBox::information(this, "Editar", "Selecione uma tarefa.");
        return;
    }

    editTaskById(id);
}

void MainWindow::editTaskById(const QString &id) {
    Task *existingTask = findTaskById(id);
    if (!existingTask) {
        return;
    }

    const Task snapshot = *existingTask;

    m_taskDialogOpen = true;
    const TaskDialogResult data = showTaskDialog(this, &snapshot);
    m_taskDialogOpen = false;

    if (m_syncRequestedWhileRunning) {
        requestAutoSync();
    }
    if (!data.accepted) {
        return;
    }

    Task *task = findTaskById(id);
    if (!task) {
        m_statusLabel->setText("A tarefa foi alterada por sincronizacao. Tente editar novamente.");
        refreshLists();
        return;
    }

    task->title = data.title;
    task->reminderType = data.reminderType;
    task->weekdaysCsv = data.weekdaysCsv;
    task->timeHour = data.timeHour;
    task->timeMinute = data.timeMinute;
    task->notificationSoundUri = data.notificationSoundUri;
    task->alarmMode = data.alarmMode;
    task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
    task->dirty = true;

    if (task->reminderType == "FREQUENT") {
        task->dueDateEpochMillis = computeFirstFrequentDue(task->weekdaysCsv, task->timeHour, task->timeMinute);
    } else {
        task->dueDateEpochMillis = data.dueDateEpochMillis;
    }

    persistTask(*task);
    refreshLists();
    requestAutoSync();
}

void MainWindow::deleteSelectedTask() {
    const QStringList ids = selectedTaskIds();
    if (ids.isEmpty()) {
        return;
    }

    if (ids.size() > 1) {
        const auto confirm = QMessageBox::question(
            this,
            "Excluir",
            QString("Deseja remover %1 lembretes?").arg(ids.size())
        );
        if (confirm != QMessageBox::Yes) {
            return;
        }

        for (const QString &id : ids) {
            Task *task = findTaskById(id);
            if (!task) {
                continue;
            }
            task->deleted = true;
            task->dirty = true;
            task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
            persistTask(*task);
        }

        refreshLists();
        scheduleNextNotificationCheck();
        requestAutoSync();
        return;
    }

    deleteTaskById(ids.first());
}

void MainWindow::setServerConnected(bool connected) {
    if (!m_connectionLabel || !m_connectionDot) {
        return;
    }

    if (connected) {
        m_connectionDot->setStyleSheet("border-radius: 5px; background-color: #2e7d32;");
        m_connectionLabel->setText(QString("Conectado (%1)").arg(backendHostLabel(m_sync.baseUrl())));
        m_connectionLabel->setStyleSheet("");
    } else {
        m_connectionDot->setStyleSheet("border-radius: 5px; background-color: #c62828;");
        m_connectionLabel->setText(QString("Desconectado (%1)").arg(backendHostLabel(m_sync.baseUrl())));
        m_connectionLabel->setStyleSheet("");
    }
}

void MainWindow::setServerChecking() {
    if (!m_connectionLabel || !m_connectionDot) {
        return;
    }
    m_connectionDot->setStyleSheet("border-radius: 5px; background-color: #b26a00;");
    m_connectionLabel->setText("Verificando...");
    m_connectionLabel->setStyleSheet("");
}

void MainWindow::scheduleNextNotificationCheck() {
    qint64 nearestDue = std::numeric_limits<qint64>::max();

    for (const Task &task : m_tasks) {
        if (task.deleted || isTaskCompletedForToday(task)) {
            continue;
        }
        nearestDue = std::min(nearestDue, task.dueDateEpochMillis);
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    int nextDelayMs = 15000;

    if (nearestDue != std::numeric_limits<qint64>::max()) {
        const qint64 delta = nearestDue - now;
        if (delta <= 0) {
            nextDelayMs = 1000;
        } else if (delta <= 5000) {
            nextDelayMs = static_cast<int>(delta);
        } else {
            nextDelayMs = 5000;
        }
    }

    if (nextDelayMs < 500) {
        nextDelayMs = 500;
    }

    m_notificationTimer.start(nextDelayMs);
}

void MainWindow::deleteTaskById(const QString &id) {
    Task *task = findTaskById(id);
    if (!task) {
        return;
    }

    const auto confirm = QMessageBox::question(this, "Excluir", "Tem certeza que deseja excluir?");
    if (confirm != QMessageBox::Yes) {
        return;
    }

    task->deleted = true;
    task->dirty = true;
    task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);

    persistTask(*task);
    refreshLists();
    scheduleNextNotificationCheck();
    requestAutoSync();
}

void MainWindow::completeTaskById(const QString &id) {
    Task *task = findTaskById(id);
    if (!task) {
        return;
    }

    if (task->reminderType == "FREQUENT") {
        task->dueDateEpochMillis = computeNextFrequentDueAfterDate(task->weekdaysCsv,
                                                                    task->timeHour,
                                                                    task->timeMinute,
                                                                    QDate::currentDate());
        task->completedForEpochDay = currentEpochDay();
    } else {
        task->completed = true;
        task->completedForEpochDay = currentEpochDay();
    }

    task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
    task->dirty = true;
    persistTask(*task);
    refreshLists();
    scheduleNextNotificationCheck();
    requestAutoSync();
}

void MainWindow::completeTasksByIds(const QStringList &ids) {
    if (ids.isEmpty()) {
        return;
    }

    QSet<QString> uniqueIds;
    for (const QString &id : ids) {
        const QString normalized = id.trimmed();
        if (!normalized.isEmpty()) {
            uniqueIds.insert(normalized);
        }
    }

    int changedCount = 0;
    for (const QString &id : uniqueIds) {
        Task *task = findTaskById(id);
        if (!task || task->deleted || isTaskCompletedForToday(*task)) {
            continue;
        }

        if (task->reminderType == "FREQUENT") {
            task->dueDateEpochMillis = computeNextFrequentDueAfterDate(task->weekdaysCsv,
                                                                        task->timeHour,
                                                                        task->timeMinute,
                                                                        QDate::currentDate());
            task->completedForEpochDay = currentEpochDay();
            task->completed = false;
        } else {
            task->completed = true;
            task->completedForEpochDay = currentEpochDay();
        }

        task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
        task->dirty = true;
        persistTask(*task);
        changedCount += 1;
    }

    if (changedCount == 0) {
        return;
    }

    refreshLists();
    scheduleNextNotificationCheck();
    m_statusLabel->setText(QString("%1 lembrete(s) concluido(s)." ).arg(changedCount));
    requestAutoSync();
}

void MainWindow::uncompleteTaskById(const QString &id) {
    Task *task = findTaskById(id);
    if (!task) {
        return;
    }

    task->completed = false;
    task->completedForEpochDay = -1;
    task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
    task->dirty = true;
    persistTask(*task);
    refreshLists();
    scheduleNextNotificationCheck();
    requestAutoSync();
}

void MainWindow::uncompleteTasksByIds(const QStringList &ids) {
    if (ids.isEmpty()) {
        return;
    }

    QSet<QString> uniqueIds;
    for (const QString &id : ids) {
        const QString normalized = id.trimmed();
        if (!normalized.isEmpty()) {
            uniqueIds.insert(normalized);
        }
    }

    int changedCount = 0;
    for (const QString &id : uniqueIds) {
        Task *task = findTaskById(id);
        if (!task || task->deleted || (!task->completed && task->completedForEpochDay < 0)) {
            continue;
        }

        task->completed = false;
        task->completedForEpochDay = -1;
        task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
        task->dirty = true;
        persistTask(*task);
        changedCount += 1;
    }

    if (changedCount == 0) {
        return;
    }

    refreshLists();
    scheduleNextNotificationCheck();
    m_statusLabel->setText(QString("%1 lembrete(s) reaberto(s)." ).arg(changedCount));
    requestAutoSync();
}

void MainWindow::snoozeTaskToTomorrowById(const QString &id) {
    Task *task = findTaskById(id);
    if (!task || task->deleted) {
        return;
    }

    const QTime dueTime = QDateTime::fromMSecsSinceEpoch(task->dueDateEpochMillis).toLocalTime().time();
    const QDateTime tomorrowDue(QDate::currentDate().addDays(1), dueTime.isValid() ? dueTime : QTime(9, 0));
    task->dueDateEpochMillis = tomorrowDue.toMSecsSinceEpoch();
    task->completed = false;
    task->completedForEpochDay = -1;
    task->lastNotifiedEpochMillis = 0;
    task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
    task->dirty = true;

    persistTask(*task);
    refreshLists();
    scheduleNextNotificationCheck();
    m_statusLabel->setText("Lembrete adiado para amanha.");
    requestAutoSync();
}

void MainWindow::testTaskById(const QString &id) {
    Task *task = findTaskById(id);
    if (!task || !m_notifications) {
        return;
    }

    m_notifications->triggerTestNotification(*task);
    m_statusLabel->setText("Teste de notificacao enviado.");
}

void MainWindow::openContextMenu(QTableWidget *table, const QPoint &pos, bool withSnooze) {
    const int row = table->rowAt(pos.y());

    QMenu menu(this);
    QAction *addAction = nullptr;
    QAction *pasteAction = nullptr;
    QAction *editAction = nullptr;
    QAction *quickAddAction = nullptr;
    QAction *testAction = nullptr;
    QAction *snoozeTomorrowAction = nullptr;
    QAction *removeAction = nullptr;
    QAction *copyAction = nullptr;

    QStringList menuSelectedIds;
    if (row >= 0) {
        const bool alreadySelected = table->selectionModel() && table->selectionModel()->isRowSelected(row, QModelIndex());
        if (!alreadySelected) {
            table->clearSelection();
            table->selectRow(row);
        }

        const QModelIndexList rows = table->selectionModel()->selectedRows(0);
        for (const QModelIndex &idx : rows) {
            const QString selectedId = taskIdAtRow(table, idx.row());
            if (!selectedId.isEmpty()) {
                menuSelectedIds.push_back(selectedId);
            }
        }

        copyAction = menu.addAction(style()->standardIcon(QStyle::SP_FileDialogContentsView), "Copiar");
        if (menuSelectedIds.size() == 1) {
            editAction = menu.addAction(style()->standardIcon(QStyle::SP_FileDialogDetailedView), "Editar");
            testAction = menu.addAction(style()->standardIcon(QStyle::SP_MediaPlay), "Testar");
            if (withSnooze) {
                menu.addSeparator();
                snoozeTomorrowAction = menu.addAction("Adiar para amanha");
            }
        }
        removeAction = menu.addAction(style()->standardIcon(QStyle::SP_TrashIcon), "Remover");
    } else {
        addAction = menu.addAction(style()->standardIcon(QStyle::SP_FileDialogNewFolder), "Nova tarefa");
        quickAddAction = menu.addAction(style()->standardIcon(QStyle::SP_DialogApplyButton), "Entrada rapida");
        if (m_hasCopiedTask) {
            pasteAction = menu.addAction(style()->standardIcon(QStyle::SP_DialogOpenButton), "Colar");
        }
    }

    QAction *chosen = menu.exec(table->viewport()->mapToGlobal(pos));
    if (!chosen) {
        return;
    }

    if (addAction && chosen == addAction) {
        addTask();
        return;
    }
    if (quickAddAction && chosen == quickAddAction) {
        quickAddTask();
        return;
    }
    if (pasteAction && chosen == pasteAction) {
        pasteCopiedTask();
        return;
    }

    if (chosen == copyAction) {
        copyTasksByIds(menuSelectedIds);
        return;
    }

    const QString id = taskIdAtRow(table, row);
    if (id.isEmpty()) {
        return;
    }

    if (chosen == editAction) {
        editTaskById(id);
    } else if (chosen == testAction) {
        testTaskById(id);
    } else if (chosen == snoozeTomorrowAction) {
        snoozeTaskToTomorrowById(id);
    } else if (chosen == removeAction) {
        if (menuSelectedIds.size() > 1) {
            deleteSelectedTask();
        } else {
            deleteTaskById(id);
        }
    }
}

void MainWindow::onPendingCellClicked(int row, int column) {
    Q_UNUSED(row);
    Q_UNUSED(column);
}

void MainWindow::onCompletedCellClicked(int row, int column) {
    Q_UNUSED(row);
    Q_UNUSED(column);
}

void MainWindow::onPendingCellDoubleClicked(int row, int column) {
    if (column == 4) {
        return;
    }
    editTaskFromTableRow(m_pendingTable, row);
}

void MainWindow::onCompletedCellDoubleClicked(int row, int column) {
    if (column == 4) {
        return;
    }
    editTaskFromTableRow(m_completedTable, row);
}

void MainWindow::editTaskFromTableRow(QTableWidget *table, int row) {
    const QString id = taskIdAtRow(table, row);
    if (id.isEmpty()) {
        return;
    }
    editTaskById(id);
}

void MainWindow::openTrashDialog() {
    applyDailyRolloverIfNeeded();

    QDialog dialog(this);
    dialog.setWindowTitle("Lixeira");

    auto *layout = new QVBoxLayout(&dialog);
    auto *infoLabel = new QLabel("Itens removidos podem ser restaurados para as listas principais.");
    layout->addWidget(infoLabel);

    auto *trashTable = new QTableWidget();
    trashTable->setColumnCount(4);
    trashTable->setHorizontalHeaderLabels({"Titulo", "Data", "Tipo", "Atualizado"});
    trashTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    trashTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    trashTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    trashTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    trashTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    trashTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    trashTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    trashTable->verticalHeader()->setVisible(false);
    layout->addWidget(trashTable);

    auto *buttonRow = new QHBoxLayout();
    auto *restoreSelectedBtn = new QPushButton("Restaurar selecionados");
    auto *restoreAllBtn = new QPushButton("Restaurar todos");
    auto *closeBtn = new QPushButton("Fechar");
    buttonRow->addWidget(restoreSelectedBtn);
    buttonRow->addWidget(restoreAllBtn);
    buttonRow->addStretch();
    buttonRow->addWidget(closeBtn);
    layout->addLayout(buttonRow);

    applyReadableDialogSize(dialog, 760, 420);

    const auto reloadTrashRows = [this, trashTable, infoLabel]() {
        QList<Task> deletedTasks;
        for (const Task &task : m_tasks) {
            if (task.deleted) {
                deletedTasks.push_back(task);
            }
        }

        std::sort(deletedTasks.begin(), deletedTasks.end(), [](const Task &a, const Task &b) {
            return a.updatedAtEpochMillis > b.updatedAtEpochMillis;
        });

        trashTable->setRowCount(0);
        for (const Task &task : deletedTasks) {
            const int row = trashTable->rowCount();
            trashTable->insertRow(row);

            auto *titleItem = new QTableWidgetItem(task.title);
            titleItem->setData(Qt::UserRole, task.id);
            titleItem->setToolTip(task.title);
            auto *dateItem = new QTableWidgetItem(dueLabel(task.dueDateEpochMillis));
            auto *typeItem = new QTableWidgetItem(reminderTypeLabel(task.reminderType));
            const QString updatedText = QDateTime::fromMSecsSinceEpoch(task.updatedAtEpochMillis)
                                            .toLocalTime()
                                            .toString("dd/MM/yyyy HH:mm");
            auto *updatedItem = new QTableWidgetItem(updatedText);

            trashTable->setItem(row, 0, titleItem);
            trashTable->setItem(row, 1, dateItem);
            trashTable->setItem(row, 2, typeItem);
            trashTable->setItem(row, 3, updatedItem);
        }

        infoLabel->setText(QString("%1 item(ns) na lixeira.").arg(deletedTasks.size()));
    };

    const auto restoreByIds = [this, &reloadTrashRows](const QStringList &ids) {
        if (ids.isEmpty()) {
            return;
        }

        const qint64 today = currentEpochDay();
        int restored = 0;

        for (const QString &id : ids) {
            Task *task = findTaskById(id);
            if (!task || !task->deleted) {
                continue;
            }

            task->deleted = false;
            if (task->reminderType == "FREQUENT" && task->completedForEpochDay >= 0
                && task->completedForEpochDay < today) {
                task->completed = false;
                task->completedForEpochDay = -1;
            }

            task->updatedAtEpochMillis = nextMonotonicUpdatedAt(task->updatedAtEpochMillis);
            task->dirty = true;
            persistTask(*task);
            restored += 1;
        }

        if (restored > 0) {
            refreshLists();
            scheduleNextNotificationCheck();
            requestAutoSync();
            m_statusLabel->setText(QString("%1 item(ns) restaurado(s) da lixeira.").arg(restored));
            reloadTrashRows();
        }
    };

    QObject::connect(restoreSelectedBtn, &QPushButton::clicked, [&]() {
        QSet<QString> ids;
        const QModelIndexList rows = trashTable->selectionModel()->selectedRows(0);
        for (const QModelIndex &index : rows) {
            const QTableWidgetItem *item = trashTable->item(index.row(), 0);
            if (!item) {
                continue;
            }
            const QString id = item->data(Qt::UserRole).toString();
            if (!id.isEmpty()) {
                ids.insert(id);
            }
        }
        restoreByIds(ids.values());
    });

    QObject::connect(restoreAllBtn, &QPushButton::clicked, [&]() {
        QStringList ids;
        for (const Task &task : m_tasks) {
            if (task.deleted) {
                ids.push_back(task.id);
            }
        }
        restoreByIds(ids);
    });

    QObject::connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);

    reloadTrashRows();
    dialog.exec();
}

void MainWindow::syncNow(bool showStatus) {
    applyDailyRolloverIfNeeded();

    if (m_taskDialogOpen) {
        m_syncRequestedWhileRunning = true;
        return;
    }

    if (m_syncInProgress) {
        m_syncRequestedWhileRunning = true;
        return;
    }

    m_syncInProgress = true;
    const auto finishSync = [this]() {
        m_syncInProgress = false;
        if (m_syncRequestedWhileRunning) {
            m_syncRequestedWhileRunning = false;
            requestAutoSync();
        }
    };

    const bool shouldShowChecking = showStatus
        || !m_connectionLabel
        || !m_connectionLabel->text().startsWith("Conectado");
    if (shouldShowChecking) {
        setServerChecking();
    }

    const auto fingerprintTasks = [](const QList<Task> &tasks) {
        QStringList rows;
        rows.reserve(tasks.size());
        for (const Task &task : tasks) {
            rows.push_back(QString("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12")
                               .arg(task.id,
                                    task.title,
                                    QString::number(task.dueDateEpochMillis),
                                    QString::number(task.updatedAtEpochMillis),
                                    task.deleted ? "1" : "0",
                                    task.reminderType,
                                    task.weekdaysCsv,
                                    QString::number(task.completed ? 1 : 0),
                                    QString::number(task.completedForEpochDay),
                                    QString::number(task.dirty ? 1 : 0),
                                    task.notificationSoundUri,
                                    QString::number(task.lastNotifiedEpochMillis)));
        }
        std::sort(rows.begin(), rows.end());
        return rows.join("\n");
    };

    const QString uiBeforeSync = fingerprintTasks(m_tasks);

    QHash<QString, Task> localById;
    for (const Task &local : m_tasks) {
        localById.insert(local.id.trimmed().toLower(), local);
    }

    QList<Task> merged;
    QString error;

    if (m_sync.sync(m_tasks, merged, error)) {
        for (Task &task : merged) {
            const Task local = localById.value(task.id.trimmed().toLower());

            // These fields are local-device concerns and must survive server merges.
            if (task.notificationSoundUri.isEmpty() && !local.notificationSoundUri.isEmpty()) {
                task.notificationSoundUri = local.notificationSoundUri;
            }
            task.lastNotifiedEpochMillis = std::max(task.lastNotifiedEpochMillis, local.lastNotifiedEpochMillis);

            task.dirty = false;
        }

        if (m_repo.replaceAll(merged)) {
            m_tasks = merged;
            purgeOldDeletedTasks();
            m_tasks = m_repo.loadAll();
            if (fingerprintTasks(m_tasks) != uiBeforeSync) {
                refreshLists();
            }
            setServerConnected(true);
            if (showStatus) {
                m_statusLabel->setText("Sincronizacao concluida.");
            }
            finishSync();
            return;
        }

        setServerConnected(false);
        m_statusLabel->setText("Erro ao salvar sync local: " + m_repo.lastError());
        finishSync();
        return;
    }

    int pushFailures = 0;
    for (const Task &local : m_tasks) {
        if (!local.dirty) {
            continue;
        }

        Task pushed;
        QString pushError;
        if (!m_sync.upsertTask(local, pushed, pushError)) {
            pushFailures += 1;
        }
    }

    QList<Task> fallback;
    QString fetchError;
    if (m_sync.fetchServerTasks(fallback, fetchError)) {
        QHash<QString, Task> mergedById;

        for (Task &task : fallback) {
            const Task local = localById.value(task.id.trimmed().toLower());

            if (task.notificationSoundUri.isEmpty() && !local.notificationSoundUri.isEmpty()) {
                task.notificationSoundUri = local.notificationSoundUri;
            }
            task.lastNotifiedEpochMillis = std::max(task.lastNotifiedEpochMillis, local.lastNotifiedEpochMillis);

            task.dirty = false;
            mergedById.insert(task.id.trimmed().toLower(), task);
        }

        // Never drop unsynced local changes when fallback mode is active.
        for (const Task &local : m_tasks) {
            const QString key = local.id.trimmed().toLower();
            if (key.isEmpty()) {
                continue;
            }

            auto it = mergedById.find(key);
            if (it == mergedById.end()) {
                mergedById.insert(key, local);
                continue;
            }

            if (local.dirty) {
                if (sameSyncState(local, it.value())) {
                    Task normalized = it.value();
                    if (normalized.notificationSoundUri.isEmpty() && !local.notificationSoundUri.isEmpty()) {
                        normalized.notificationSoundUri = local.notificationSoundUri;
                    }
                    normalized.lastNotifiedEpochMillis = std::max(normalized.lastNotifiedEpochMillis,
                                                                  local.lastNotifiedEpochMillis);
                    normalized.dirty = false;
                    mergedById.insert(key, normalized);
                } else {
                    mergedById.insert(key, local);
                }
            }
        }

        const QList<Task> fallbackMerged = mergedById.values();

        if (m_repo.replaceAll(fallbackMerged)) {
            m_tasks = fallbackMerged;
            purgeOldDeletedTasks();
            m_tasks = m_repo.loadAll();
            if (fingerprintTasks(m_tasks) != uiBeforeSync) {
                refreshLists();
            }
            setServerConnected(pushFailures == 0);
            if (showStatus) {
                if (pushFailures == 0) {
                    m_statusLabel->setText("Sync com fallback concluido.");
                } else {
                    m_statusLabel->setText(QString("Sync parcial: %1 item(ns) pendente(s).").arg(pushFailures));
                }
            }
            finishSync();
            return;
        }
    }

    setServerConnected(false);
    if (showStatus) {
        m_statusLabel->setText("Sync falhou: " + error);
    }
    finishSync();
}

void MainWindow::runNotifications() {
    applyDailyRolloverIfNeeded();

    if (!m_notifications) {
        scheduleNextNotificationCheck();
        return;
    }

    QList<Task> copy = m_tasks;
    if (!m_notifications->processDueNotifications(copy)) {
        scheduleNextNotificationCheck();
        return;
    }

    m_tasks = copy;
    for (const Task &task : m_tasks) {
        persistTask(task);
    }
    refreshLists();
    scheduleNextNotificationCheck();
}

void MainWindow::loadWaterModeSettings() {
    QSettings settings("Lembrei", "Desktop");
    settings.beginGroup("waterMode");
    m_waterMode.enabled = settings.value("enabled", false).toBool();
    m_waterMode.intervalMinutes = settings.value("intervalMinutes", 60).toInt();
    m_waterMode.startHour = settings.value("startHour", 8).toInt();
    m_waterMode.startMinute = settings.value("startMinute", 0).toInt();
    m_waterMode.endHour = settings.value("endHour", 22).toInt();
    m_waterMode.endMinute = settings.value("endMinute", 0).toInt();
    m_waterMode.soundUri = settings.value("soundUri").toString().trimmed();
    m_waterMode.lastReminderEpochMillis = settings.value("lastReminderEpochMillis", 0).toLongLong();
    m_waterMode.lastDrinkEpochMillis = settings.value("lastDrinkEpochMillis", 0).toLongLong();
    m_waterMode.snoozedUntilEpochMillis = settings.value("snoozedUntilEpochMillis", 0).toLongLong();
    m_waterMode.pausedUntilEpochMillis = settings.value("pausedUntilEpochMillis", 0).toLongLong();
    settings.endGroup();
}

void MainWindow::saveWaterModeSettings() const {
    QSettings settings("Lembrei", "Desktop");
    settings.beginGroup("waterMode");
    settings.setValue("enabled", m_waterMode.enabled);
    settings.setValue("intervalMinutes", m_waterMode.intervalMinutes);
    settings.setValue("startHour", m_waterMode.startHour);
    settings.setValue("startMinute", m_waterMode.startMinute);
    settings.setValue("endHour", m_waterMode.endHour);
    settings.setValue("endMinute", m_waterMode.endMinute);
    settings.setValue("soundUri", m_waterMode.soundUri);
    settings.setValue("lastReminderEpochMillis", m_waterMode.lastReminderEpochMillis);
    settings.setValue("lastDrinkEpochMillis", m_waterMode.lastDrinkEpochMillis);
    settings.setValue("snoozedUntilEpochMillis", m_waterMode.snoozedUntilEpochMillis);
    settings.setValue("pausedUntilEpochMillis", m_waterMode.pausedUntilEpochMillis);
    settings.endGroup();
}

void MainWindow::saveServerSettings(const QString &mode, const QString &customUrl) const {
    QSettings settings("Lembrei", "Desktop");
    settings.beginGroup("server");
    settings.setValue("mode", mode);
    settings.setValue("localUrl", "http://127.0.0.1:5041");
    settings.setValue("customUrl", normalizeBackendUrl(customUrl));
    settings.endGroup();
}

QString MainWindow::waterModeIconName() const {
    return QStringLiteral("weather-showers");
}

void MainWindow::scheduleNextWaterReminder() {
    if (!m_waterMode.enabled) {
        m_waterTimer.stop();
        if (m_waterDrankAction) {
            m_waterDrankAction->setEnabled(false);
            m_waterSnoozeAction->setEnabled(false);
            m_waterPauseAction->setEnabled(false);
        }
        updateWaterModeIndicator(-1);
        return;
    }

    if (m_waterDrankAction) {
        m_waterDrankAction->setEnabled(true);
        m_waterSnoozeAction->setEnabled(true);
        m_waterPauseAction->setEnabled(true);
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 nextDue = nextWaterReminderEpoch(m_waterMode, now);
    if (nextDue < 0) {
        m_waterTimer.stop();
        updateWaterModeIndicator(-1);
        return;
    }

    int delayMs = static_cast<int>(std::clamp<qint64>(nextDue - now, 1000, 60LL * 60LL * 1000LL));
    m_waterTimer.start(delayMs);
    updateWaterModeIndicator(nextDue);
}

void MainWindow::updateWaterModeIndicator(qint64 nextDueEpochMillis) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QString statusText;
    QString trayText;

    if (!m_waterMode.enabled) {
        statusText = "desativado";
        trayText = "Water: desativado";
    } else if (m_waterMode.pausedUntilEpochMillis > now) {
        const QString until = QDateTime::fromMSecsSinceEpoch(m_waterMode.pausedUntilEpochMillis)
                                  .toLocalTime()
                                  .toString("HH:mm");
        statusText = "pausado ate " + until;
        trayText = "Water: pausado ate " + until;
    } else if (nextDueEpochMillis < 0) {
        statusText = "fora da janela";
        trayText = "Water: fora da janela";
    } else {
        const qint64 delta = std::max<qint64>(0, nextDueEpochMillis - now);
        const qint64 minutes = (delta + 59999) / 60000;
        const qint64 safeMinutes = std::max<qint64>(1, minutes);
        statusText = QString("em %1 min").arg(safeMinutes);
        trayText = QString("Water: em %1 min").arg(safeMinutes);
    }

    if (m_waterCountdownAction) {
        m_waterCountdownAction->setText("Status: " + statusText);
    }

    if (m_tray) {
        m_tray->setToolTip(QString("Lembrei Desktop | %1").arg(trayText));
    }
}

void MainWindow::runWaterReminderCheck() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 nextDue = nextWaterReminderEpoch(m_waterMode, now);
    if (!m_waterMode.enabled || nextDue < 0) {
        scheduleNextWaterReminder();
        return;
    }

    if (nextDue > now + 1000) {
        scheduleNextWaterReminder();
        return;
    }

    if (m_notifications) {
        m_notifications->triggerActionNotification(
            "Water Mode",
            "Hora de beber agua.",
            m_waterMode.soundUri,
            waterModeIconName(),
            {
                {"drank", "Bebi agora"},
                {"snooze", "Adiar 10 min"},
                {"pause", "Pausar 1 h"}
            },
            [this](const QString &action) {
                if (action == "drank") {
                    markWaterDrankNow();
                } else if (action == "snooze") {
                    snoozeWaterReminder(10);
                } else if (action == "pause") {
                    pauseWaterModeForHours(1);
                }
            });
    }

    m_waterMode.lastReminderEpochMillis = now;
    m_waterMode.snoozedUntilEpochMillis = 0;
    saveWaterModeSettings();
    showTransientStatus("Water Mode: lembrete enviado.");
    scheduleNextWaterReminder();
}

void MainWindow::markWaterDrankNow() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_waterMode.lastDrinkEpochMillis = now;
    m_waterMode.snoozedUntilEpochMillis = 0;
    m_waterMode.pausedUntilEpochMillis = 0;
    saveWaterModeSettings();
    showTransientStatus("Water Mode: agua registrada.");
    scheduleNextWaterReminder();
}

void MainWindow::snoozeWaterReminder(int minutes) {
    if (minutes <= 0) {
        return;
    }

    m_waterMode.snoozedUntilEpochMillis = QDateTime::currentMSecsSinceEpoch()
                                          + (static_cast<qint64>(minutes) * 60LL * 1000LL);
    saveWaterModeSettings();
    showTransientStatus(QString("Water Mode: adiado por %1 min.").arg(minutes));
    scheduleNextWaterReminder();
}

void MainWindow::pauseWaterModeForHours(int hours) {
    if (hours <= 0) {
        return;
    }

    m_waterMode.pausedUntilEpochMillis = QDateTime::currentMSecsSinceEpoch()
                                         + (static_cast<qint64>(hours) * 60LL * 60LL * 1000LL);
    m_waterMode.snoozedUntilEpochMillis = 0;
    saveWaterModeSettings();
    showTransientStatus(QString("Water Mode: pausado por %1 h.").arg(hours));
    scheduleNextWaterReminder();
}

void MainWindow::openWaterModeDialog() {
    QDialog dialog(this);
    dialog.setWindowTitle("Water Mode");

    auto *layout = new QVBoxLayout(&dialog);
    auto *enabledCheck = new QCheckBox("Ativar Water Mode");
    enabledCheck->setChecked(m_waterMode.enabled);

    auto *form = new QFormLayout();
    auto *intervalSpin = new QSpinBox();
    intervalSpin->setRange(15, 240);
    intervalSpin->setSingleStep(15);
    intervalSpin->setSuffix(" min");
    intervalSpin->setValue(m_waterMode.intervalMinutes);

    auto *startTimeEdit = new QTimeEdit(QTime(m_waterMode.startHour, m_waterMode.startMinute));
    startTimeEdit->setDisplayFormat("HH:mm");
    auto *endTimeEdit = new QTimeEdit(QTime(m_waterMode.endHour, m_waterMode.endMinute));
    endTimeEdit->setDisplayFormat("HH:mm");
    QString selectedSoundUri = m_waterMode.soundUri;
    auto *soundEdit = new QLineEdit();
    soundEdit->setReadOnly(true);
    auto *chooseSoundBtn = new QPushButton("Escolher...");
    auto *clearSoundBtn = new QPushButton("Padrão");
    auto *soundRow = new QWidget();
    auto *soundLayout = new QHBoxLayout(soundRow);
    soundLayout->setContentsMargins(0, 0, 0, 0);
    soundLayout->addWidget(soundEdit, 1);
    soundLayout->addWidget(chooseSoundBtn);
    soundLayout->addWidget(clearSoundBtn);

    const auto refreshSoundField = [&]() {
        soundEdit->setText(selectedSoundUri.isEmpty() ? "Padrão do sistema" : selectedSoundUri);
    };
    refreshSoundField();

    QObject::connect(chooseSoundBtn, &QPushButton::clicked, [&]() {
        const QString chosen = QFileDialog::getOpenFileName(
            &dialog,
            "Selecionar som do Water Mode",
            selectedSoundUri.isEmpty() ? QDir::homePath() : QFileInfo(selectedSoundUri).absolutePath(),
            "Arquivos de audio (*.wav *.mp3 *.ogg *.oga *.flac *.m4a);;Todos os arquivos (*)"
        );
        if (chosen.isEmpty()) {
            return;
        }
        selectedSoundUri = chosen;
        refreshSoundField();
    });
    QObject::connect(clearSoundBtn, &QPushButton::clicked, [&]() {
        selectedSoundUri.clear();
        refreshSoundField();
    });

    form->addRow("Intervalo", intervalSpin);
    form->addRow("Inicio da janela", startTimeEdit);
    form->addRow("Fim da janela", endTimeEdit);
    form->addRow("Som", soundRow);

    auto *infoLabel = new QLabel(
        "Acoes rapidas ficam disponiveis na bandeja: Bebi agora, Adiar 10 min e Pausar 1 h.");
    infoLabel->setWordWrap(true);
    infoLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    infoLabel->setMaximumHeight(infoLabel->fontMetrics().lineSpacing() * 3 + 8);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(enabledCheck);
    layout->addLayout(form);
    layout->addWidget(infoLabel);
    layout->addWidget(buttons);

    QObject::connect(buttons, &QDialogButtonBox::accepted, [&]() {
        if (startTimeEdit->time() >= endTimeEdit->time()) {
            QMessageBox::warning(&dialog, "Water Mode", "A janela deve terminar depois do horario inicial.");
            return;
        }

        const bool wasDisabled = !m_waterMode.enabled && enabledCheck->isChecked();
        m_waterMode.enabled = enabledCheck->isChecked();
        m_waterMode.intervalMinutes = intervalSpin->value();
        m_waterMode.startHour = startTimeEdit->time().hour();
        m_waterMode.startMinute = startTimeEdit->time().minute();
        m_waterMode.endHour = endTimeEdit->time().hour();
        m_waterMode.endMinute = endTimeEdit->time().minute();
        m_waterMode.soundUri = selectedSoundUri.trimmed();
        if (wasDisabled) {
            m_waterMode.lastDrinkEpochMillis = QDateTime::currentMSecsSinceEpoch();
            m_waterMode.lastReminderEpochMillis = 0;
        }
        if (!m_waterMode.enabled) {
            m_waterMode.snoozedUntilEpochMillis = 0;
            m_waterMode.pausedUntilEpochMillis = 0;
        }

        saveWaterModeSettings();
        scheduleNextWaterReminder();
        m_statusLabel->setText(m_waterMode.enabled ? "Water Mode ativado." : "Water Mode desativado.");
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    applyReadableDialogSize(dialog, 560);

    dialog.exec();
}

void MainWindow::openServerSettingsDialog() {
    QSettings settings("Lembrei", "Desktop");
    settings.beginGroup("server");
    const QString storedMode = settings.value("mode", "local").toString().trimmed().toLower();
    const QString storedCustom = settings.value("customUrl").toString();
    settings.endGroup();

    QDialog dialog(this);
    dialog.setWindowTitle("Servidor de sincronizacao");

    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout();

    auto *modeBox = new QComboBox();
    modeBox->addItem("Mesmo computador", "local");
    modeBox->addItem("Customizado", "custom");

    const int currentModeIndex = std::max(0, modeBox->findData(storedMode));
    modeBox->setCurrentIndex(currentModeIndex);

    auto *resolvedUrlEdit = new QLineEdit(configuredBackendBaseUrl());
    resolvedUrlEdit->setReadOnly(true);
    auto *customUrlEdit = new QLineEdit(storedCustom);

    auto refreshUi = [&]() {
        const QString selectedMode = modeBox->currentData().toString();
        customUrlEdit->setEnabled(selectedMode == "custom");

        const QString resolved = [&]() {
            if (selectedMode == "custom") {
                const QString normalized = normalizeBackendUrl(customUrlEdit->text());
                if (!normalized.isEmpty()) {
                    return normalized;
                }
            }
            return QString("http://127.0.0.1:5041");
        }();

        resolvedUrlEdit->setText(resolved);
    };

    QObject::connect(modeBox, &QComboBox::currentTextChanged, &dialog, refreshUi);
    QObject::connect(customUrlEdit, &QLineEdit::textChanged, &dialog, refreshUi);
    refreshUi();

    auto *warningLabel = new QLabel(
        "Ao trocar de servidor, os lembretes locais sao preservados e reenviados no proximo sync.");
    warningLabel->setWordWrap(true);
    warningLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    warningLabel->setMaximumHeight(warningLabel->fontMetrics().lineSpacing() * 3 + 8);

    form->addRow("Ambiente", modeBox);
    form->addRow("URL customizada", customUrlEdit);
    form->addRow("URL ativa", resolvedUrlEdit);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addLayout(form);
    layout->addWidget(warningLabel);
    layout->addWidget(buttons);

    applyReadableDialogSize(dialog, 600);

    QObject::connect(buttons, &QDialogButtonBox::accepted, [&]() {
        const QString selectedMode = modeBox->currentData().toString();
        const QString customUrl = normalizeBackendUrl(customUrlEdit->text());
        const QString previousBaseUrl = m_sync.baseUrl();

        saveServerSettings(selectedMode, customUrl);
        const QString nextBaseUrl = configuredBackendBaseUrl();

        if (nextBaseUrl.isEmpty()) {
            QMessageBox::warning(&dialog, "Servidor", "URL do servidor invalida.");
            return;
        }

        m_sync.setBaseUrl(nextBaseUrl);

        if (nextBaseUrl != previousBaseUrl) {
            if (!m_repo.markAllDirty(currentEpochMillis())) {
                QMessageBox::warning(&dialog,
                                     "Servidor",
                                     "Nao foi possivel preparar os lembretes para reenvio: " + m_repo.lastError());
                return;
            }
            m_tasks = m_repo.loadAll();
            setServerChecking();
            m_statusLabel->setText("Servidor alterado. Reenviando lembretes locais...");
            syncNow(true);
        }

        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    dialog.exec();
}

bool MainWindow::applyDailyRolloverIfNeeded() {
    const qint64 today = currentEpochDay();
    if (m_lastRolloverEpochDay == today) {
        return false;
    }

    bool changed = false;
    for (Task &task : m_tasks) {
        if (task.deleted) {
            continue;
        }

        // Auto-delete completed TEMPORARY reminders from the previous day
        if (task.reminderType == "TEMPORARY" && task.completed && task.completedForEpochDay >= 0
            && task.completedForEpochDay < today) {
            task.deleted = true;
            task.dirty = true;
            task.updatedAtEpochMillis = nextMonotonicUpdatedAt(task.updatedAtEpochMillis);
            persistTask(task);
            changed = true;
            continue;
        }

        if (task.reminderType != "FREQUENT") {
            continue;
        }

        if (task.completedForEpochDay >= 0 && task.completedForEpochDay < today) {
            const qint64 previousDue = task.dueDateEpochMillis;
            const QDate completionDate = QDate(1970, 1, 1).addDays(task.completedForEpochDay);
            const qint64 repairedDue = computeNextFrequentDueAfterDate(task.weekdaysCsv,
                                                                        task.timeHour,
                                                                        task.timeMinute,
                                                                        completionDate);

            if (repairedDue > 0 && repairedDue != previousDue) {
                task.dueDateEpochMillis = repairedDue;
                task.updatedAtEpochMillis = nextMonotonicUpdatedAt(task.updatedAtEpochMillis);
                task.dirty = true;
                persistTask(task);
            }

            task.completed = false;
            task.completedForEpochDay = -1;
            changed = true;
        }
    }

    m_lastRolloverEpochDay = today;
    return changed;
}

void MainWindow::runDailyBackup() {
    const qint64 epochDay = currentEpochDay();
    if (m_lastBackupEpochDay == epochDay) {
        return;
    }

    if (backupNow()) {
        m_lastBackupEpochDay = epochDay;
    }
}

bool MainWindow::backupNow() {
    const QString dbPath = m_repo.databasePath();
    if (dbPath.isEmpty() || !QFileInfo::exists(dbPath)) {
        return false;
    }

    const QString backupDirPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/backups";
    QDir backupDir;
    if (!backupDir.mkpath(backupDirPath)) {
        return false;
    }

    const QString backupFileName = QString("lembrei_desktop_%1.db").arg(QDate::currentDate().toString("yyyyMMdd"));
    const QString backupFilePath = backupDirPath + "/" + backupFileName;

    if (!QFileInfo::exists(backupFilePath) && !QFile::copy(dbPath, backupFilePath)) {
        return false;
    }

    QDir dir(backupDirPath);
    const QFileInfoList backups = dir.entryInfoList(QStringList() << "lembrei_desktop_*.db", QDir::Files,
                                                    QDir::Name | QDir::Reversed);
    constexpr int keepBackups = 30;
    for (int i = keepBackups; i < backups.size(); ++i) {
        QFile::remove(backups[i].absoluteFilePath());
    }

    return true;
}

void MainWindow::purgeOldDeletedTasks() {
    const qint64 cutoff = currentEpochMillis() - kDeletedRetentionMillis;
    const int purged = m_repo.purgeDeletedSyncedOlderThan(cutoff);
    if (purged < 0 && m_statusLabel) {
        m_statusLabel->setText("Aviso: limpeza local falhou: " + m_repo.lastError());
    }
}

void MainWindow::requestAutoSync() {
    if (m_taskDialogOpen) {
        m_syncRequestedWhileRunning = true;
        return;
    }

    if (m_syncInProgress) {
        m_syncRequestedWhileRunning = true;
        return;
    }

    if (m_autoSyncPending) {
        return;
    }

    m_autoSyncPending = true;
    QTimer::singleShot(kAutoSyncDebounceMs, this, [this]() {
        m_autoSyncPending = false;
        syncNow(false);
    });
}
